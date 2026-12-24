/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "block_info_table.h"
#include "uevent_bootstrap.h"
#include "block_info.h"
#include "partition_types.h"
#include "sysfs_reader.h"

#include "storage_daemon_adapter.h"
#include "disk.h"
#include "disk_manager.h"
#include "partition_table_parser.h"
#include "storage_spec_models.h"
#include "uevent_env_parser.h"
#include "disk_manager_errno.h"
#include "disk_manager_dfx_types.h"
#include "disk_manager_hilog.h"
#include "disk_manager_radar.h"
#include "disk_manager_utils.h"
#include "errors.h"
#include "notification/common_event_publisher.h"
#include "volume_core.h"

#include <cctype>
#include <cerrno>
#ifdef CDC_STORAGE
#include <chrono>
#endif
#include <cinttypes>
#include <cstdint>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <unistd.h>
#include <map>
#include <mutex>
#include <string_view>
#include <sys/stat.h>
#include <sys/sysmacros.h>

namespace OHOS {
namespace DiskManager {
std::list<DiskConfig> UeventBootstrap::diskConfigList_;
std::mutex UeventBootstrap::diskConfigListMutex_;
std::map<std::string, std::vector<PartitionRecord>> UeventBootstrap::diskPartsSnapshot_;
std::mutex UeventBootstrap::diskPartsSnapshotMutex_;

namespace {

constexpr const char *DEV_BLOCK = "/dev/block/";
constexpr bool AUTO_MOUNT_EXTERNAL_VOLUMES = true;
/** 与 DiskManager::Partition 下发 storage_daemon 的 partitionType 一致。 */
constexpr const char *PARTITION_TARGET_FS_TYPE = "f2fs";
constexpr uint32_t NODE_PERM = 0660u;
constexpr uint32_t K_DISK_BLOCK_DEVICE_NODE_MODE = NODE_PERM | static_cast<uint32_t>(S_IFBLK);
constexpr uint32_t K_VOLUME_BLOCK_DEVICE_NODE_MODE = static_cast<uint32_t>(S_IFBLK);
constexpr int DISK_MMC_MAJOR = 179;
constexpr int DISK_CD_MAJOR = 11;
constexpr int32_t MIN_LINES = 32;
constexpr int32_t MAJORID_BLKEXT = 259;
constexpr int32_t MAX_PARTITION = 16;
constexpr int32_t MAX_INTERVAL_PARTITION = 15;
constexpr int32_t MAX_SCSI_VOLUMES = 15;
constexpr int32_t VOL_LENGTH = 3;
constexpr uint64_t BYTES_PER_MB = 1024 * 1024;
constexpr uint64_t MIN_DISK_SIZE_MB = 4;
constexpr uint64_t SECTOR_SIZE = 512;
const int32_t CONFIG_PARAM_NUM = 6;
const std::string CONFIG_PATH = "/system/etc/disk_manager/disk_config";

/**
 * 将 sysfs 读出的字符串安全转为 int32_t。
 * @param str sysfs 属性原始字符串
 * @param base 进制：vid/pid 用 16（idVendor/idProduct 为十六进制 ASCII），
 *             busnum/devnum 用 10（sysfs 中为十进制 ASCII）
 * @return 转换后的 int32_t 值；空串或非法格式返回 0
 */
int32_t ParseSysfsInt(const std::string &str, int base)
{
    if (str.empty()) {
        return 0;
    }
    errno = 0;
    char *endptr = nullptr;
    long result = std::strtol(str.c_str(), &endptr, base);
    if (endptr == str.c_str() || *endptr != '\0' || errno == ERANGE ||
        result < INT32_MIN || result > INT32_MAX) {
        LOGW("ParseSysfsInt convert failed, str=%{public}s base=%{public}d", str.c_str(), base);
        return 0;
    }
    return static_cast<int32_t>(result);
}

/*
 * SD/MMC vendor：key 为 SD 协会 CID Manufacturer ID（manfid，非 USB VID），查表见 disk.cpp。
 * 仅写入 Disk::vendor_ 时转换，内部链路与 extraInfo 保留原始值。
 */
constexpr const char *MMC_DEV_PREFIX = "mmcblk";

std::string ResolveVendorForDisplay(const std::string &devName, const std::string &rawVendor)
{
    return devName.find(MMC_DEV_PREFIX) != 0 ? rawVendor : ResolveMmcVendorName(rawVendor);
}

#ifdef CDC_STORAGE
// it will be decoupled to the car odm
const std::string CDC_DVRDISK_CONFIG_PATH = "/system/etc/disk_manager/cdc_dvrdisk_config";
#endif
constexpr const char *BLOCK_PATH = "/dev/block";
constexpr int DEC_BASE = 10;
constexpr int HEX_BASE = 16;

void ReportCdromDiscoverFault(const std::string &diskId, const std::string &failStage, int32_t err)
{
    VolumeReportInfo info;
    info.WithDiskId(diskId);
    info.extra = "failStage:" + failStage;
    DiskManagerRadar::GetInstance().ReportVolumeFault("UeventBootstrap::CdromDiscover", DFX_STAGE_CDROM_DISCOVER,
                                                      VolumeOpType::OTHER, err, info);
}

CdromState QueryCdromState(const std::string &devPath)
{
    int32_t status = 0;
    int32_t ret = StorageDaemonAdapter::GetInstance().QueryCDStatus(devPath, status);
    if (ret != ERR_OK) {
        LOGE("QueryCdromState QueryCDStatus failed ret=%{public}d", ret);
        return CdromState::QUERY_FAILED;
    }
    if ((static_cast<uint32_t>(status) & 0x01) == 0) {
        return CdromState::NO_DISC;
    }
    if ((static_cast<uint32_t>(status) & 0x02) == 0) {
        return CdromState::NON_EMPTY_DISC;
    }
    return CdromState::EMPTY_DISC;
}

constexpr uint32_t ActionHash(std::string_view sv)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sv.size(); ++i) {
        h ^= static_cast<uint32_t>(static_cast<unsigned char>(sv[i]));
        h *= 16777619u;
    }
    return h;
}

inline uint32_t ActionHashRuntime(const std::string &action)
{
    return ActionHash(std::string_view(action.data(), action.size()));
}

std::string DiskIdFrom(unsigned int maj, unsigned int min)
{
    return std::string("disk-") + std::to_string(maj) + "-" + std::to_string(min);
}

/** diskId 由 DiskIdFrom 生成，调用方保证形如 disk-maj-min。 */
void ParseDiskIdToMajMin(const std::string &diskId, unsigned int &outMaj, unsigned int &outMin)
{
    constexpr size_t prefixLen = 5;
    const size_t lastDash = diskId.rfind('-');
    const std::string majStr = diskId.substr(prefixLen, lastDash - prefixLen);
    const std::string minStr = diskId.substr(lastDash + 1);
    outMaj = static_cast<unsigned int>(std::strtoul(majStr.c_str(), nullptr, DEC_BASE));
    outMin = static_cast<unsigned int>(std::strtoul(minStr.c_str(), nullptr, DEC_BASE));
}

std::string VolIdFromDev(dev_t d)
{
    return std::string("vol-") + std::to_string(major(d)) + "-" + std::to_string(minor(d));
}

std::string BlockPathForId(const std::string &id)
{
    return std::string(DEV_BLOCK) + id;
}

dev_t PartitionDev(unsigned int diskMaj, unsigned int diskMin, uint32_t partIndex)
{
    if (partIndex > MAX_SCSI_VOLUMES) {
        return makedev(MAJORID_BLKEXT, partIndex - MAX_PARTITION);
    }
    return makedev(diskMaj, diskMin + partIndex);
}

int32_t LegacyDiskFlagFromDevPath(const UeventEnv &env)
{
    if (env.major == DISK_CD_MAJOR) {
        return CD_FLAG;
    }
    if (env.devPath.find("usb") != std::string::npos) {
        return USB_FLAG;
    }
    return SD_FLAG;
}

int32_t ResolveInitialDiskFlag(const UeventEnv &env)
{
    uint32_t matchedFlag = UeventBootstrap::MatchConfig(env);
    if (matchedFlag != 0) {
        return static_cast<int32_t>(matchedFlag);
    }
    return LegacyDiskFlagFromDevPath(env);
}

#ifdef CDC_STORAGE
int32_t ResolveDiskTypeForEnv(const std::string &diskId, const UeventEnv &env)
{
    int32_t diskType = DISK_TYPE_UNKNOWN;
    if (DiskManager::GetInstance().GetDiskTypeById(diskId, diskType) != DiskManagerErrNo::E_OK) {
        diskType = ResolveInitialDiskFlag(env);
    }
    StorageDaemonAdapter::GetInstance().NoteDiskType(diskId, diskType);
    return diskType;
}
#endif

void DestroyALLVolume(const std::string &diskId)
{
    LOGI("DestroyALLVolume enter diskId=%{public}s", diskId.c_str());
    std::vector<VolumeExternal> vols;
    (void)DiskManager::GetInstance().GetAllVolumes(vols);
    for (const VolumeExternal &vol : vols) {
        // volID = 0 are generated by GetAllVolumes, do not need destroy
        if (vol.GetDiskId() != diskId || vol.GetId() == "0") {
            continue;
        }
        // Already safely ejected (UNMOUNTED) or never mounted (DAMAGED): skip ForceUnmount
        // to avoid redundant EJECT/UNMOUNTED events for volumes without a mount point.
        const bool isUnmountedLike = (vol.GetState() == UNMOUNTED) || (vol.GetState() == DAMAGED);
        if (!isUnmountedLike) {
            int32_t unmountRet = DiskManager::GetInstance().ForceUnmount(vol.GetId());
            if (unmountRet != E_OK) {
                LOGE("ForceUnmount failed, volId=%{public}s, ret=%{public}d", vol.GetId().c_str(), unmountRet);
            }
        }
        if (!vol.GetMapperPath().empty()) {
            std::string mapperName = vol.GetMapperPath().substr(vol.GetMapperPath().find_last_of('/') + 1);
            DiskManager::GetInstance().DestroyDmCryptVolume(mapperName);
        }
        if (!vol.GetLoopPath().empty()) {
            DiskManager::GetInstance().UnbindBlockLoopDev(vol.GetLoopPath());
        }
        int32_t ret = StorageDaemonAdapter::GetInstance().DestroyBlockDeviceNode(BlockPathForId(vol.GetId()));
        if (ret != E_OK) {
            LOGI("Destroy volume failed vol:%{public}s, ret:%{public}d", vol.GetId().c_str(), ret);
            continue;
        }
        // Fuse and non-Fuse share the same remove events: REMOVED after safe eject or
        // for never-mounted (DAMAGED) volumes, BAD_REMOVAL otherwise.
        CommonEventPublisher::PublishVolumeChange(isUnmountedLike ? REMOVED : BAD_REMOVAL, vol);
        (void)DiskManager::GetInstance().OnVolumeDestroyed(vol.GetId());
    }
}

int32_t DestroyALLDisk(const std::string &diskId)
{
    LOGI("DestroyALLDisk::DestroyALLDisk enter");
    int32_t ret = StorageDaemonAdapter::GetInstance().DestroyBlockDeviceNode(BlockPathForId(diskId));
    if (ret != E_OK) {
        LOGE("DestroyBlockDeviceNode failed, ret=%{public}d", ret);
        return DiskManagerErrNo::E_DESTROY_DEVICE_NODE;
    }
#ifdef CDC_STORAGE
    StorageDaemonAdapter::GetInstance().ForgetDiskType(diskId);
#endif

    Disk diskSnap;
    const bool hadDisk = DiskManager::GetInstance().GetDiskById(diskId, diskSnap) == DiskManagerErrNo::E_OK;
    (void)DiskManager::GetInstance().OnDiskDestroyed(diskId);
    if (hadDisk) {
        CommonEventPublisher::PublishDiskChange(DiskEventKind::REMOVED, diskSnap);
    }
    return DiskManagerErrNo::E_OK;
}

void LogUeventEnvForHandler(const char *handler, const UeventEnv &env)
{
    LOGI("%{public}s uevent: action=%{public}s subsystem=%{public}s devtype=%{public}s major=%{public}u "
         "minor=%{public}u devpath=%{public}s devname=%{public}s ejectRequest=%{public}d sysPath=%{public}s",
         handler, env.action.c_str(), env.subsystem.c_str(), env.devType.c_str(), env.major, env.minor,
         env.devPath.c_str(), env.devName.c_str(), static_cast<int>(env.ejectRequest), env.sysPath.c_str());
}

std::vector<std::string> SplitRawDumpToLines(const std::string &rawDump)
{
    std::vector<std::string> lines;
    if (rawDump.empty()) {
        return lines;
    }

    std::string::size_type start = 0;
    std::string::size_type end = rawDump.find('\n');

    while (end != std::string::npos) {
        if (start < end) {
            lines.push_back(rawDump.substr(start, end - start));
        }
        start = end + 1;
        end = rawDump.find('\n', start);
    }

    if (start < rawDump.size()) {
        lines.push_back(rawDump.substr(start));
    }

    for (auto &i : lines) {
        LOGI("SplitRawDumpToLines lines info:%{public}s", i.c_str());
    }
    return lines;
}

int32_t BuildAndSyncPartitions(const UeventEnv &env,
                               const std::string &diskId,
                               const std::string &diskDevPath,
                               std::vector<PartitionRecord> &parts,
                               bool &isUserData,
                               std::string &tableType)
{
#ifdef CDC_STORAGE
    (void)ResolveDiskTypeForEnv(diskId, env);
#endif
    int32_t err = StorageDaemonAdapter::GetInstance().CreateBlockDeviceNode(
        diskDevPath, K_DISK_BLOCK_DEVICE_NODE_MODE, static_cast<int32_t>(env.major), static_cast<int32_t>(env.minor));
    if (err != ERR_OK) {
        LOGE("CreateDiskBlockDeviceNode disk failed err=%{public}d", err);
        return err;
    }

    std::string rawDump;
    int32_t maxVolume = 0;
    err = StorageDaemonAdapter::GetInstance().ReadPartitionTable(diskDevPath, rawDump, maxVolume);
    if (err != ERR_OK) {
        LOGE("ReadPartitionTable failed err=%{public}d, checking disk size for disk=%{public}s", err, diskId.c_str());
        uint64_t diskSize = 0;
        int32_t sizeErr = StorageDaemonAdapter::GetInstance().GetDiskSize(env.devName, diskSize);
        if (sizeErr == ERR_OK && diskSize > 0 && (diskSize / BYTES_PER_MB) > MIN_DISK_SIZE_MB) {
            LOGI("Disk size=%{public}" PRIu64 " bytes (>4MB), treat as valid storage device, disk=%{public}s",
                 diskSize, diskId.c_str());
            return E_STORAGE_VALID_NODE;
        }
        LOGE("GetDiskSize failed or size too small (size=%{public}" PRIu64 "), abandon disk=%{public}s",
                diskSize, diskId.c_str());
        (void)StorageDaemonAdapter::GetInstance().DestroyBlockDeviceNode(diskDevPath);
#ifdef CDC_STORAGE
        StorageDaemonAdapter::GetInstance().ForgetDiskType(diskId);
#endif
        return err;
    }
    std::vector<std::string> lines = SplitRawDumpToLines(rawDump);
    if (lines.size() > MIN_LINES) {
        auto userdataIt = std::find_if(lines.begin(), lines.end(), [](const std::string &str) {
            return str.find("userdata") != std::string::npos;
        });
        if (userdataIt != lines.end()) {
            isUserData = true;
            LOGI("BuildAndSyncPartitions: detected userdata partition in disk=%{public}s lines=%{public}zu",
                 diskId.c_str(), lines.size());
            auto diskIt = std::find_if(lines.begin(), lines.end(), [](const std::string &str) {
                return str.find("DISK") != std::string::npos;
            });
            rawDump.clear();
            rawDump += (diskIt != lines.end() ? *diskIt : "") + "\n";
            rawDump += *userdataIt;
        }
    }
    bool hasDiskLine = false;
    if (!rawDump.empty()) {
        hasDiskLine = PartitionTableParser::ParseSgdiskDump(rawDump, diskId, tableType, parts);
    }
    if (!hasDiskLine && env.major != DISK_CD_MAJOR) {
        LOGE("ReadPartitionTable output has no DISK line, abandon disk=%{public}s", diskId.c_str());
        (void)StorageDaemonAdapter::GetInstance().DestroyBlockDeviceNode(diskDevPath);
#ifdef CDC_STORAGE
        StorageDaemonAdapter::GetInstance().ForgetDiskType(diskId);
#endif
        return DiskManagerErrNo::DISK_MGR_ERR;
    }
    (void)DiskManager::GetInstance().ReplacePartitionsForDisk(diskId, parts);
    return DiskManagerErrNo::E_OK;
}

std::string BlockInfoToVolumeExtraInfo(const BlockInfo &blockInfo)
{
    auto extras = std::unordered_map<std::string, std::string>{
        {"vendor", blockInfo.vendor}, {"model", blockInfo.model}, {"devnum", blockInfo.devnum},
        {"busnum", blockInfo.busnum}, {"devNode", blockInfo.devNode}, {"scsiBusNum", blockInfo.scsiBusNum},
        {"fwVersion", blockInfo.fwVersion}};
    return BlockInfoTable::ToJsonStringWithExtras(blockInfo, extras);
}

void UpsertDiskAndPublishEvent(const UeventEnv &env,
                               const std::string &diskId,
                               bool publishNewDiskEvent,
                               const std::string &tableType)
{
    if (!publishNewDiskEvent) {
        return;
    }
    BlockInfo blockInfo {};
    const bool hasBlockInfo = BlockInfoTable::GetInstance().TryCopyByDiskId(diskId, blockInfo);
    Disk diskForEvent(diskId, hasBlockInfo ? static_cast<int64_t>(blockInfo.sizeBytes) : 0, env.devName,
                      ResolveInitialDiskFlag(env));
    // 直读sysfs获取USB设备信息（仅DEVPATH含"usb"时遍历，跳过SATA/NVMe设备），仅PC设备执行
    UsbSysfsInfo usbInfo;
    if (env.devPath.find("usb") != std::string::npos) {
        usbInfo = SysfsReader::ReadUsbInfo(env.sysPath, env.devName);
    }
    if (hasBlockInfo) {
        diskForEvent.SetExtraInfo(BlockInfoToVolumeExtraInfo(blockInfo));
    } else {
        blockInfo.diskId = diskId;
        int32_t ret = BlockInfoTable::GetInstance().ReadExtDiskInfoFromDaemon(env.devName, blockInfo);
        if (ret == ERR_OK) {
            diskForEvent.SetSizeBytes(static_cast<int64_t>(blockInfo.sizeBytes));

            diskForEvent.SetExtraInfo(BlockInfoToVolumeExtraInfo(blockInfo));
        }
    }
    // vendor_ 赋值时转换，内部链路与 extraInfo 保留原始值
    diskForEvent.SetVendor(ResolveVendorForDisplay(env.devName, blockInfo.vendor));
    diskForEvent.SetPartitionType(tableType);
    diskForEvent.SetVendorId(ParseSysfsInt(usbInfo.vid, HEX_BASE));
    diskForEvent.SetProductId(ParseSysfsInt(usbInfo.pid, HEX_BASE));
    diskForEvent.SetSerialNumber(usbInfo.serialNumber);
    diskForEvent.SetBusnum(ParseSysfsInt(usbInfo.busnum, DEC_BASE));
    diskForEvent.SetDevAddress(ParseSysfsInt(usbInfo.devnum, DEC_BASE));
    LOGW("UpsertDiskAndPublishEvent diskId=%{public}s vid=0x%{public}s pid=0x%{public}s "
         "vidDec=%{public}d pidDec=%{public}d serialNumber=%{public}s "
         "busnum=%{public}d devnum=%{public}d extraInfo=%{public}s",
         diskId.c_str(), usbInfo.vid.c_str(), usbInfo.pid.c_str(),
         diskForEvent.GetVendorId(), diskForEvent.GetProductId(),
         GetAnonyString(diskForEvent.GetSerialNumber()).c_str(), diskForEvent.GetBusnum(),
         diskForEvent.GetDevAddress(), diskForEvent.GetExtraInfo().c_str());
    diskForEvent.RefreshClassificationFromSysfs(env.sysPath, blockInfo.rotational);
#ifdef CDC_STORAGE
    StorageDaemonAdapter::GetInstance().NoteDiskType(diskId, diskForEvent.GetDiskType());
#endif
    CommonEventPublisher::PublishDiskChange(DiskEventKind::MOUNTED, diskForEvent);
    (void)DiskManager::GetInstance().OnDiskCreated(diskForEvent);
}

int32_t GetMaxMinor(int32_t major)
{
    LOGD("[L3:DiskInfo] GetMaxMinor: >>> ENTER <<< major=%{public}d", major);
    DIR* dir;
    struct dirent* entry;
    int32_t maxMinor = -1;
    if ((dir = opendir(BLOCK_PATH)) == nullptr) {
        LOGE("[L3:DiskInfo] GetMaxMinor: <<< EXIT FAILED <<< open=%{public}s failed, errno=%{public}d",
             BLOCK_PATH, errno);
        return maxMinor;
    }
    while ((entry = readdir(dir)) != nullptr) {
        if (entry->d_name[0] == '.' || strncmp(entry->d_name, "vol", VOL_LENGTH) != 0) {
            continue;
        }
        std::string devicePath = std::string(BLOCK_PATH) + "/" + entry->d_name;
        struct stat statbuf;
        if (stat(devicePath.c_str(), &statbuf) == 0) {
            int32_t majorNum = static_cast<int32_t>major(statbuf.st_rdev);
            int32_t minorNum = static_cast<int32_t>minor(statbuf.st_rdev);

            if (majorNum == major) {
                maxMinor = minorNum > maxMinor ? minorNum : maxMinor;
            }
        }
    }
    closedir(dir);
    LOGD("[L3:DiskInfo] GetMaxMinor: <<< EXIT SUCCESS <<< maxMinor=%{public}d", maxMinor);
    return maxMinor;
}

bool IsInternalDataDiskById(const std::string &diskId)
{
    Disk disk;
    return DiskManager::GetInstance().GetDiskById(diskId, disk) == DiskManagerErrNo::E_OK &&
           disk.IsInternalDataDisk();
}

bool TryLoadBlockInfoForVolume(const Disk &disk, BlockInfo &blockInfo)
{
    if (disk.IsInternalDataDisk()) {
        return BlockInfoTable::GetInstance().TryCopyByDiskId(disk.GetDiskId(), blockInfo);
    }
    blockInfo.diskId = disk.GetDiskId();
    return BlockInfoTable::GetInstance().ReadExtDiskInfoFromDaemon(disk.GetDevName(), blockInfo) == ERR_OK;
}

int32_t CreateAndSetupVolume(const std::string &diskId,
                             dev_t pDev,
                             const bool &isUserData,
                             int32_t partitionNUm)
{
    const std::string volId = VolIdFromDev(pDev);
    const std::string volDevPath = BlockPathForId(volId);
    int32_t err = StorageDaemonAdapter::GetInstance().CreateBlockDeviceNode(volDevPath,
                                                                            K_VOLUME_BLOCK_DEVICE_NODE_MODE,
                                                                            static_cast<int32_t>(major(pDev)),
                                                                            static_cast<int32_t>(minor(pDev)));
    if (err != ERR_OK) {
        LOGE("CreateVolumeBlockDeviceNode vol %{public}s err=%{public}d", volId.c_str(), err);
        return err;
    }
    VolumeExternal volExternal(VolumeCore(volId, EXTERNAL, diskId));
    volExternal.SetUserData(isUserData);
    volExternal.SetPartitionNum(partitionNUm);
    Disk disk;
    if (DiskManager::GetInstance().GetDiskById(diskId, disk) != E_OK) {
        LOGE("Disk with id %{public}s not found", diskId.c_str());
        return E_NON_EXIST;
    }

    BlockInfo blockInfo {};
    if (TryLoadBlockInfoForVolume(disk, blockInfo)) {
        volExternal.SetExtraInfo(BlockInfoToVolumeExtraInfo(blockInfo));
    } else if (disk.IsInternalDataDisk()) {
        LOGW("CreateAndSetupVolume: internal data disk block info cache miss diskId=%{public}s", diskId.c_str());
    }
    (void)DiskManager::GetInstance().OnVolumeCreated(volExternal);
    return ERR_OK;
}

int32_t ReadAndUpdateMetadata(const std::string &volId, const std::string &volDevPath,
                              std::string &uuid, std::string &type, std::string &label)
{
    int32_t err = StorageDaemonAdapter::GetInstance().ReadMetadata(volDevPath, uuid, type, label);
    LOGI("UUID: %{public}s, Type: %{public}s, Label: %{public}s",
         GetAnonyString(uuid).c_str(), type.c_str(), GetAnonyString(label).c_str());
    if (err == ERR_OK) {
        if (!IsUuidValid(uuid)) {
            LOGE("ReadAndUpdateMetadata: uuid is invalid volId=%{public}s uuid=%{public}s",
                 volId.c_str(), GetAnonyString(uuid).c_str());
            return err;
        }
        (void)DiskManager::GetInstance().UpdateVolumeMetadata(volId, uuid, type, label);
    }
    return err;
}

/** 光驱（UDF/ISO9660）与 MTP/PTP 卷不参与卷级异常检测，保持既有静默行为。 */
bool IsAbnormalDetectableFsType(int32_t fsType)
{
    return fsType != MTP && fsType != UDF && fsType != ISO9660 && fsType != PTP;
}

/**
 * 元数据异常检测：读取失败/空值标记 METADATA_READ_FAILED，
 * fsType 不在支持范围标记 FSTYPE_UNSUPPORTED。返回 true 表示已标记异常，调用方应终止发现流程。
 */
bool EvaluateVolumeMetadataAbnormal(const std::string &volId, bool isUserData,
                                    const std::string &uuid, const std::string &type, int32_t metadataErr)
{
    if (isUserData) {
        return false;
    }
    const VolumeExternal probe;
    const int32_t fsType = probe.GetFsTypeByStr(type);
    if (!IsAbnormalDetectableFsType(fsType)) {
        return false;
    }
    if (metadataErr != ERR_OK || uuid.empty() || type.empty()) {
        (void)DiskManager::GetInstance().MarkVolumeAbnormal(volId, METADATA_READ_FAILED);
        return true;
    }
    if (fsType == UNDEFINED) {
        (void)DiskManager::GetInstance().MarkVolumeAbnormal(volId, FSTYPE_UNSUPPORTED);
        return true;
    }
    return false;
}

/** 发现期自动挂载：AUTO_MOUNT/空值门禁保持既有行为，挂载失败标记 MOUNT_FAILED。 */
void MountDiscoveredVolume(const std::string &volId, const std::string &diskId, bool isUserData,
                           const std::string &uuid, const std::string &type)
{
    if (!AUTO_MOUNT_EXTERNAL_VOLUMES || type.empty() || uuid.empty()) {
        LOGI("MountDiscoveredVolume skip mount volId=%{public}s autoMount=%{public}d empty=%{public}d",
             volId.c_str(), AUTO_MOUNT_EXTERNAL_VOLUMES, type.empty() || uuid.empty());
        DiskManagerRadar::GetInstance().ReportDiscoverAutoMountSkipFault(
            {volId, diskId, BlockPathForId(volId), type, uuid, AUTO_MOUNT_EXTERNAL_VOLUMES});
        return;
    }
#ifdef CDC_STORAGE
    // 车机外卡挂载前尽力检查修复，失败不阻断挂载
    if (!isUserData) {
        int32_t checkErr = StorageDaemonAdapter::GetInstance().Check(BlockPathForId(volId), type, true);
        if (checkErr != ERR_OK) {
            LOGW("MountDiscoveredVolume pre-mount check failed volId=%{public}s err=%{public}d, still mount",
                 volId.c_str(), checkErr);
        }
    }
#endif
    int32_t err = DiskManager::GetInstance().Mount(volId, MountParam());
    if (err != ERR_OK) {
        LOGE("MountDiscoveredVolume Mount failed volId=%{public}s err=%{public}d", volId.c_str(), err);
        const VolumeExternal probe;
        if (!isUserData && IsAbnormalDetectableFsType(probe.GetFsTypeByStr(type))) {
            (void)DiskManager::GetInstance().MarkVolumeAbnormal(volId, MOUNT_FAILED);
        }
        return;
    }
    LOGW("MountDiscoveredVolume EXIT SUCCESS volId=%{public}s, diskId=%{public}s",
         volId.c_str(), diskId.c_str());
}

// 拼分区名：nvme 盘名以数字结尾，需加 'p' 分隔再追加分区号（nvme1n1→nvme1n1p1）；
// sd*/hd*/vd* 盘名以字母结尾，直接追加分区号（sda→sda1）。
static std::string BuildPartitionDevName(const std::string &devName, uint32_t partitionNumber)
{
    if (devName.empty()) {
        return std::string();
    }
    constexpr const char *nvmePrefix = "nvme";
    std::string partDevName = devName;
    if (devName.rfind(nvmePrefix, 0) == 0) {
        partDevName += "p";
    }
    partDevName += std::to_string(partitionNumber);
    return partDevName;
}

static dev_t CreateDmLinearForPartition(const std::string &devName, uint32_t partitionNumber)
{
    std::string partDevName = BuildPartitionDevName(devName, partitionNumber);
    std::string partDevPath = std::string("/dev/block/") + partDevName;
    constexpr uint64_t dmReservedSectors = (20 * BYTES_PER_MB) / SECTOR_SIZE;  // 预留 20MB
    std::string sysfsDevName = devName + "/" + partDevName;
    uint64_t totalBytes = 0;
    int32_t sizeErr = StorageDaemonAdapter::GetInstance().GetDiskSize(sysfsDevName, totalBytes);
    if (sizeErr != ERR_OK || totalBytes == 0) {
        LOGE("CreateDmLinearForPartition: GetDiskSize failed, err=%{public}d, partDev=%{public}s",
             sizeErr, partDevName.c_str());
        return makedev(0, 0);
    }
    uint64_t totalSectors = totalBytes / SECTOR_SIZE;
    if (totalSectors <= dmReservedSectors) {
        LOGE("CreateDmLinearForPartition: totalSectors=%{public}llu too small, partDev=%{public}s, skip",
             static_cast<unsigned long long>(totalSectors), partDevPath.c_str());
        return makedev(0, 0);
    }
    uint64_t mappingSectors = totalSectors - dmReservedSectors;
    uint64_t dmDevVal = 0;
    int32_t err = StorageDaemonAdapter::GetInstance().CreateDmLinear(partDevPath, 0, mappingSectors, dmDevVal);
    if (err != ERR_OK || dmDevVal == 0) {
        LOGE("CreateDmLinearForPartition: CreateDmLinear failed, err=%{public}d, partDev=%{public}s",
             err, partDevPath.c_str());
        return makedev(0, 0);
    }
    dev_t dmDev = static_cast<dev_t>(dmDevVal);
    LOGI("CreateDmLinearForPartition: success, partDev=%{public}s, dev=(%{public}u,%{public}u)",
         partDevPath.c_str(), major(dmDev), minor(dmDev));

    return dmDev;
}

static dev_t ResolvePartitionDev(const UeventEnv &env, const std::string &diskId, const PartitionRecord &p,
                                 bool isUserData)
{
    if (IsInternalDataDiskById(diskId)) {
        dev_t dmDev = CreateDmLinearForPartition(env.devName, p.partitionNumber);
        if (dmDev != makedev(0, 0)) {
            return dmDev;
        }
    }
 
    dev_t pDev = makedev(0, 0);
    if (isUserData) {
        int32_t maxMinor = GetMaxMinor(MAJORID_BLKEXT);
        if (maxMinor == -1) {
            pDev = makedev(MAJORID_BLKEXT, static_cast<uint32_t>(p.partitionNumber) - MAX_PARTITION);
        } else {
            pDev = makedev(MAJORID_BLKEXT, static_cast<uint32_t>(maxMinor) + static_cast<uint32_t>(p.partitionNumber) -
                                               MAX_INTERVAL_PARTITION);
        }
    } else {
        pDev = PartitionDev(env.major, env.minor, p.partitionNumber);
    }
 
    return pDev;
}

void DiscoverSinglePartitionVolume(const UeventEnv &env,
                                   const std::string &diskId,
                                   const PartitionRecord &p,
                                   const bool &isUserData)
{
    dev_t pDev = ResolvePartitionDev(env, diskId, p, isUserData);
    const std::string volId = VolIdFromDev(pDev);
    VolumeExternal vol;
    if (DiskManager::GetInstance().GetVolumeById(volId, vol) == E_OK && vol.GetState() == VolumeState::MOUNTED) {
        return;
    }
    if (CreateAndSetupVolume(diskId, pDev, isUserData, static_cast<int32_t>(p.partitionNumber)) !=
        ERR_OK) {
        return;
    }
    std::string uuid;
    std::string type;
    std::string label;
    const std::string volDevPath = BlockPathForId(volId);
    int32_t metadataErr = ReadAndUpdateMetadata(volId, volDevPath, uuid, type, label);
    if (DiskManager::GetInstance().IsPartitioning(diskId)) {
        const int32_t formatRet = DiskManager::GetInstance().Format(volId, PARTITION_TARGET_FS_TYPE);
        if (formatRet != ERR_OK) {
            LOGE("DiscoverSinglePartitionVolume Format failed volId=%{public}s ret=%{public}d", volId.c_str(),
                 formatRet);
        }
        return;
    }
    if (EvaluateVolumeMetadataAbnormal(volId, isUserData, uuid, type, metadataErr)) {
        return;
    }
    MountDiscoveredVolume(volId, diskId, isUserData, uuid, type);
}

void DiscoverWholeDiskVolume(const UeventEnv &env, const std::string &diskId, bool isUserData,
                             const std::string &tableType)
{
    LOGI("DiscoverWholeDiskVolume enter diskId=%{public}s (no valid partition, fallback to whole-disk volume)",
         diskId.c_str());

    const dev_t wholeDev = makedev(env.major, env.minor);
    const std::string volId = VolIdFromDev(wholeDev);
    const std::string diskDevPath = BlockPathForId(diskId);
    const bool isPartitioning = DiskManager::GetInstance().IsPartitioning(diskId);

    std::string uuid;
    std::string type;
    std::string label;
    if (!isPartitioning) {
        int32_t metaRet = StorageDaemonAdapter::GetInstance().ReadMetadata(diskDevPath, uuid, type, label);
        if (metaRet != ERR_OK) {
            if (isUserData || IsInternalDataDiskById(diskId)) {
                LOGI("DiscoverWholeDiskVolume skip abnormal notify for internal data disk=%{public}s",
                     diskId.c_str());
                return;
            }
            if (tableType == "gpt") {
                LOGI("DiscoverWholeDiskVolume keep silent for empty GPT disk=%{public}s", diskId.c_str());
                return;
            }
            LOGI("DiscoverWholeDiskVolume ReadMetadata ret=%{public}d, no FS on whole-disk, publish abnormal event",
                 metaRet);
            CommonEventPublisher::PublishDiskAbnormal(diskId, PARTITION_TABLE_READ_FAILED);
            return;
        }
    }

    if (CreateAndSetupVolume(diskId, wholeDev, false, 0) != ERR_OK) {
        return;
    }

    if (isPartitioning) {
        const int32_t formatRet = DiskManager::GetInstance().Format(volId, PARTITION_TARGET_FS_TYPE);
        if (formatRet != ERR_OK) {
            LOGE("DiscoverWholeDiskVolume Format failed volId=%{public}s ret=%{public}d", volId.c_str(),
                 formatRet);
        }
        return;
    }

    (void)DiskManager::GetInstance().UpdateVolumeMetadata(volId, uuid, type, label);

    if (EvaluateVolumeMetadataAbnormal(volId, false, uuid, type, ERR_OK)) {
        return;
    }
    MountDiscoveredVolume(volId, diskId, false, uuid, type);
}

#ifdef CDC_STORAGE
/** 整盘卷不存在，或处于 Mount 允许重试的状态：未挂载、DAMAGED、格式化失败。已挂载不重入。 */
bool ShouldRetryWholeDiskMount(unsigned int major, unsigned int minor)
{
    const std::string volId = VolIdFromDev(makedev(major, minor));
    VolumeExternal vol;
    if (DiskManager::GetInstance().GetVolumeById(volId, vol) != E_OK) {
        LOGI("ShouldRetryWholeDiskMount volId=%{public}s absent, retry mount", volId.c_str());
        return true;
    }
    const int32_t state = vol.GetState();
    const bool retry = state == VolumeState::UNMOUNTED || state == VolumeState::DAMAGED ||
                       state == VolumeState::FORMAT_FINISH_FAIL;
    LOGI("ShouldRetryWholeDiskMount volId=%{public}s state=%{public}d retry=%{public}d", volId.c_str(), state,
         static_cast<int>(retry));
    return retry;
}
#endif

void HandleAddCD(const UeventEnv &env, const std::string &diskId, CdromState state)
{
    LOGI("HandleAddCD CD exists");
    dev_t pDev = PartitionDev(env.major, env.minor, 0);
    const std::string volId = VolIdFromDev(pDev);
    const std::string volDevPath = BlockPathForId(volId);

    const int32_t setupRet = CreateAndSetupVolume(diskId, pDev, false, 0);
    if (setupRet != ERR_OK) {
        ReportCdromDiscoverFault(diskId, "createVolumeNode", setupRet);
        return;
    }

    std::string uuid;
    std::string type;
    std::string label;
    if (state == CdromState::EMPTY_DISC) {
        uuid = GenerateRandomUuid(diskId);
        type = "udf";
        VolumeExternal volume;
        if (DiskManager::GetInstance().GetVolumeById(volId, volume) == DiskManagerErrNo::E_OK) {
            const std::string extraInfo = volume.GetExtraInfo();
            label = DiskManager::GetInstance().GetDriverType(extraInfo);
            if (label.empty()) {
                label = "DVD RW";
            }
        } else {
            label = "DVD RW";
        }
    } else {
        ReadAndUpdateMetadata(volId, volDevPath, uuid, type, label);
    }
    (void)DiskManager::GetInstance().UpdateVolumeMetadata(volId, uuid, type, label);
    (void)DiskManager::GetInstance().SetVolumeDiscState(volId, state);

    if (type.empty()) {
        LOGE("HandleAddCD type.empty()=%{public}d, uuid.empty()=%{public}d", type.empty(), uuid.empty());
        ReportCdromDiscoverFault(diskId, "metadataTypeEmpty", DiskManagerErrNo::E_PARAMS_INVALID);
        return;
    }

    int32_t err = DiskManager::GetInstance().Mount(volId, MountParam());
    if (err != ERR_OK) {
        LOGE("Mount failed volId=%{public}s", volId.c_str());
        return;
    }
    LOGI("HandleAddCD EXIT SUCCESS");
}

bool EjectAndDestroyCdrom(const std::string &diskId)
{
    const int32_t ret = DiskManager::GetInstance().Eject(diskId);
    if (ret != ERR_OK) {
        LOGE("TryEjectCdrom diskId %{public}s Eject err=%{public}d", diskId.c_str(), ret);
        ReportCdromDiscoverFault(diskId, "autoEject", ret);
        return false;
    }
    DestroyALLVolume(diskId);
    LOGI("TryEjectCdrom diskId %{public}s ejected", diskId.c_str());
    return true;
}

std::string FindMountedVolumePath(const std::string &diskId)
{
    std::vector<VolumeExternal> vols;
    (void)DiskManager::GetInstance().GetAllVolumes(vols);
    for (const VolumeExternal &vol : vols) {
        if (vol.GetDiskId() != diskId || vol.GetId() == "0") {
            continue;
        }
        if (vol.GetState() != VolumeState::MOUNTED) {
            LOGD("TryEjectCdrom diskId %{public}s volumeId %{public}s state=%{public}d, not MOUNTED, skip",
                 diskId.c_str(), vol.GetId().c_str(), vol.GetState());
            continue;
        }
        if (vol.GetPath().empty()) {
            LOGD("TryEjectCdrom diskId %{public}s volumeId %{public}s is MOUNTED but path is empty",
                 diskId.c_str(), vol.GetId().c_str());
            continue;
        }
        LOGI("TryEjectCdrom diskId %{public}s found MOUNTED volumeId %{public}s, will query in-use",
             diskId.c_str(), vol.GetId().c_str());
        return vol.GetPath();
    }
    return "";
}

bool CanEjectMountedCdrom(const std::string &diskId, const std::string &mountPath)
{
    bool isInUse = false;
    LOGI("TryEjectCdrom diskId %{public}s QueryUsbIsInUse mountPath=%{public}s", diskId.c_str(),
         GetAnonyString(mountPath).c_str());
    int32_t queryErr = StorageDaemonAdapter::GetInstance().QueryUsbIsInUse(mountPath, isInUse);
    if (queryErr != ERR_OK) {
        LOGE("TryEjectCdrom diskId %{public}s QueryUsbIsInUse failed mountPath=%{public}s err=%{public}d",
             diskId.c_str(), GetAnonyString(mountPath).c_str(), queryErr);
        return false;
    }
    LOGI("TryEjectCdrom diskId %{public}s QueryUsbIsInUse result isInUse=%{public}d", diskId.c_str(),
         static_cast<int32_t>(isInUse));
    if (isInUse) {
        LOGI("TryEjectCdrom diskId %{public}s mountPath is in use, eject not allowed", diskId.c_str());
        return false;
    }
    return true;
}

void TryEjectCdrom(const std::string &diskId)
{
    LOGI("TryEjectCdrom enter diskId=%{public}s", diskId.c_str());
    Disk disk;
    if (DiskManager::GetInstance().GetDiskById(diskId, disk) != DiskManagerErrNo::E_OK) {
        LOGE("TryEjectCdrom diskId %{public}s not found", diskId.c_str());
        return;
    }
    if (disk.GetCdromState() != CdromState::NON_EMPTY_DISC) {
        LOGI("TryEjectCdrom diskId %{public}s cdromState=%{public}d, not NON_EMPTY_DISC, eject directly",
             diskId.c_str(), static_cast<int32_t>(disk.GetCdromState()));
        (void)EjectAndDestroyCdrom(diskId);
        return;
    }
    std::string mountPath = FindMountedVolumePath(diskId);
    if (!mountPath.empty()) {
        if (!CanEjectMountedCdrom(diskId, mountPath)) {
            LOGI("TryEjectCdrom diskId %{public}s eject blocked, refresh cdrom state", diskId.c_str());
            CdromState state = QueryCdromState(BlockPathForId(diskId));
            Disk latestDisk;
            if (DiskManager::GetInstance().GetDiskById(diskId, latestDisk) == DiskManagerErrNo::E_OK) {
                latestDisk.SetCdromState(state);
                (void)DiskManager::GetInstance().UpdateDisk(latestDisk);
            }
            return;
        }
    } else {
        LOGI("TryEjectCdrom diskId %{public}s no MOUNTED volume with valid path, eject directly", diskId.c_str());
    }
    (void)EjectAndDestroyCdrom(diskId);
}

void DiscoverSinglePartitionVolume4CD(const UeventEnv &env, const std::string &diskId)
{
    LOGI("Diskid=%{public}s, ejectRequest=%{public}d", diskId.c_str(), env.ejectRequest);
    if (env.ejectRequest == true) {
        TryEjectCdrom(diskId);
        return;
    }

    CdromState state = QueryCdromState(BlockPathForId(DiskIdFrom(env.major, env.minor)));
    if (state == CdromState::NO_DISC) {
        DestroyALLVolume(diskId);
        LOGI("CD not exist, cleared");
        return;
    }

    if (state == CdromState::QUERY_FAILED) {
        // SCSI 查询失败，用 ReadMetadata 兜底判断是否有数据
        // 使用 diskDevPath（/dev/block/disk-11-0），该节点已在 DiscoverCdromVolumes 中创建
        std::string uuid;
        std::string type;
        std::string label;
        const std::string diskDevPath = BlockPathForId(diskId);
        int32_t metaRet = StorageDaemonAdapter::GetInstance().ReadMetadata(diskDevPath, uuid, type, label);
        if (metaRet == ERR_OK && !type.empty()) {
            LOGI("SCSI query failed but ReadMetadata succeeded, treat as NON_EMPTY_DISC");
            state = CdromState::NON_EMPTY_DISC;
        } else {
            LOGE("SCSI query and ReadMetadata both failed, treat as NO_DISC");
            DestroyALLVolume(diskId);
            return;
        }
    }

    Disk disk;
    if (DiskManager::GetInstance().GetDiskById(diskId, disk) == DiskManagerErrNo::E_OK) {
        disk.SetCdromState(state);
        (void)DiskManager::GetInstance().UpdateDisk(disk);
    }
    HandleAddCD(env, diskId, state);
}

int32_t DiscoverCdromVolumes(const UeventEnv &env, const std::string &diskId, bool publishNewDiskEvent)
{
    LOGI("DiscoverCdromVolumes enter diskId=%{public}s publishNew=%{public}d",
         diskId.c_str(), static_cast<int>(publishNewDiskEvent));

    const std::string diskDevPath = BlockPathForId(diskId);
    int32_t err = StorageDaemonAdapter::GetInstance().CreateBlockDeviceNode(
        diskDevPath, K_DISK_BLOCK_DEVICE_NODE_MODE, static_cast<int32_t>(env.major), static_cast<int32_t>(env.minor));
    if (err != ERR_OK) {
        LOGE("DiscoverCdromVolumes CreateBlockDeviceNode failed err=%{public}d", err);
        ReportCdromDiscoverFault(diskId, "createDiskNode", err);
        return err;
    }

    const bool publishNew = publishNewDiskEvent || !DiskManager::GetInstance().HasDisk(diskId);
    UpsertDiskAndPublishEvent(env, diskId, publishNew, "cd");
    DiscoverSinglePartitionVolume4CD(env, diskId);
    return DiskManagerErrNo::E_OK;
}

// 分区同一性只按分区号+分区表类型判等，不携带 MBR 类型字节（fsTypeRaw）：
// 格式化会随目标文件系统更新 MBR 类型字节（FAT32=0x0b/0x0c、exFAT/NTFS=0x07、ext4=0x83），
// 若参与判等，Format 后内核 change uevent 触发的重枚举会把"同一分区换文件系统"误判为
// removed+added，导致卷被销毁重建并意外自动挂载；GPT 解析侧 fsTypeRaw 恒为空且类型 GUID
// 不随文件系统变化，不受影响；跨表转换（MBR<->GPT）经 partitionType 仍判不等。
inline bool PartitionKeyEqual(const PartitionRecord &a, const PartitionRecord &b)
{
    return a.partitionNumber == b.partitionNumber &&
           a.partitionType == b.partitionType;
}

bool ContainsPartition(const std::vector<PartitionRecord> &list, const PartitionRecord &target)
{
    return std::any_of(list.begin(), list.end(),
                       [&](const PartitionRecord &r) { return PartitionKeyEqual(r, target); });
}

#ifdef CDC_STORAGE
constexpr int64_t UEVENT_HANDLE_TIMEOUT_MS = 30 * 1000;

void ReportUeventHandleTimeout(const UeventEnv &env, std::chrono::steady_clock::time_point start, int32_t ret)
{
    const int64_t costMs = static_cast<int64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    if (costMs < UEVENT_HANDLE_TIMEOUT_MS) {
        return;
    }
    int32_t stage = DFX_STAGE_MOUNT;
    std::string funcName = "UeventBootstrap::HandleDiskAdd";
    if (env.action == "remove") {
        stage = DFX_STAGE_UNMOUNT;
        funcName = "UeventBootstrap::HandleDiskRemove";
    } else if (env.action == "change") {
        funcName = "UeventBootstrap::HandleDiskChange";
    }
    const std::string diskId = DiskIdFrom(env.major, env.minor);
    LOGE("%{public}s cost=%{public}" PRId64 "ms exceed threshold, diskId=%{public}s, action=%{public}s, "
        "ret=%{public}d", funcName.c_str(), costMs, diskId.c_str(), env.action.c_str(), ret);
    VolumeReportInfo info;
    info.WithDiskId(diskId).WithDevPath(BlockPathForId(diskId));
    info.extra = "action=" + env.action + ",costMs=" + std::to_string(costMs) + ",ret=" + std::to_string(ret);
    DiskManagerRadar::GetInstance().ReportBehavior(funcName, stage, "TIMEOUT", info, ret);
}
#endif
} // namespace

void UeventBootstrap::ComputePartitionDiff(const std::string &diskId,
                                           const std::vector<PartitionRecord> &newParts,
                                           std::vector<PartitionRecord> &added,
                                           std::vector<PartitionRecord> &removed)
{
    std::lock_guard<std::mutex> lock(diskPartsSnapshotMutex_);
    auto it = diskPartsSnapshot_.find(diskId);
    if (it == diskPartsSnapshot_.end()) {
        added = newParts;
        diskPartsSnapshot_[diskId] = newParts;
        return;
    }
    const auto &old = it->second;
    for (const auto &np : newParts) {
        if (!ContainsPartition(old, np)) {
            added.push_back(np);
        }
    }
    for (const auto &op : old) {
        if (!ContainsPartition(newParts, op)) {
            removed.push_back(op);
        }
    }
    diskPartsSnapshot_[diskId] = newParts;
}

void UeventBootstrap::ClearPartitionSnapshot(const std::string &diskId)
{
    std::lock_guard<std::mutex> lock(diskPartsSnapshotMutex_);
    diskPartsSnapshot_.erase(diskId);
}

int32_t UeventBootstrap::OnBlockDiskUevent(const std::string &rawUeventMsg)
{
    LOGI("UeventBootstrap::OnBlockDiskUevent enter external=IDiskManager::OnBlockDiskUevent rawLen=%{public}zu",
         rawUeventMsg.size());

    UeventEnv env;
    if (!UeventEnvParser::Parse(rawUeventMsg, env)) {
        LOGE("OnBlockDiskUevent parse failed rawLen=%{public}zu preview=%{public}s", rawUeventMsg.size(),
             DfxTruncate(rawUeventMsg).c_str());
        VolumeReportInfo faultInfo;
        faultInfo.extra = "ueventMsg=" + DfxTruncate(rawUeventMsg);
        DiskManagerRadar::GetInstance().ReportUeventParseFault(faultInfo);
        return DiskManagerErrNo::E_UEVENT_PARSE_FAILED;
    }
    if (!env.IsBlockDiskEvent()) {
        LOGW("OnBlockDiskUevent skip non-block-disk action=%{public}s", env.action.c_str());
        return DiskManagerErrNo::E_OK;
    }

    LogUeventEnvForHandler("OnBlockDiskUevent", env);

#ifdef CDC_STORAGE
    return HandleBlockDiskUevent(env);
#else
    switch (ActionHashRuntime(env.action)) {
        case ActionHash("remove"):
            return HandleDiskRemove(env);
        case ActionHash("add"):
            return HandleDiskAdd(env);
        case ActionHash("change"):
            return HandleDiskChange(env);
        default:
            LOGI("OnBlockDiskUevent action=%{public}s ignored", env.action.c_str());
            return DiskManagerErrNo::E_OK;
    }
#endif
}

#ifdef CDC_STORAGE
int32_t UeventBootstrap::HandleBlockDiskUevent(const UeventEnv &env)
{
    const auto start = std::chrono::steady_clock::now();
    int32_t ret = DiskManagerErrNo::E_OK;
    switch (ActionHashRuntime(env.action)) {
        case ActionHash("remove"):
            ret = HandleDiskRemove(env);
            break;
        case ActionHash("add"):
            ret = HandleDiskAdd(env);
            break;
        case ActionHash("change"):
            ret = HandleDiskChange(env);
            break;
        default:
            LOGI("OnBlockDiskUevent action=%{public}s ignored", env.action.c_str());
            return DiskManagerErrNo::E_OK;
    }
    ReportUeventHandleTimeout(env, start, ret);
    return ret;
}
#endif

int32_t UeventBootstrap::HandleDiskRemove(const UeventEnv &env)
{
    LOGI("UeventBootstrap::HandleDiskRemove enter external=IDiskManager::OnBlockDiskUevent branch=remove");

    const std::string diskId = DiskIdFrom(env.major, env.minor);
    DestroyALLVolume(diskId);
    int32_t ret = DestroyALLDisk(diskId);
    if (ret != E_OK) {
        LOGE("HandleDiskRemove: DestroyALLDisk failed, err=%{public}d", ret);
        return ret;
    }
    ClearPartitionSnapshot(diskId);
    return DiskManagerErrNo::E_OK;
}

int32_t UeventBootstrap::DiscoverPartitionsAndVolumes(const UeventEnv &env, bool publishNewDiskEvent)
{
    LOGI("UeventBootstrap::DiscoverPartitionsAndVolumes enter "
         "external=IDiskManager::OnBlockDiskUevent publishNewDisk=%{public}d",
         static_cast<int>(publishNewDiskEvent));

    const std::string diskId = DiskIdFrom(env.major, env.minor);
    const std::string diskDevPath = BlockPathForId(diskId);

    LOGI("ID:%{public}s, Path:%{public}s, action:%{public}s", diskId.c_str(), diskDevPath.c_str(), env.action.c_str());

    if (env.major == DISK_CD_MAJOR) {
        return DiscoverCdromVolumes(env, diskId, publishNewDiskEvent);
    }

    std::vector<PartitionRecord> parts;
    bool isUserData = false;
    std::string tableType;
    int32_t err = BuildAndSyncPartitions(env, diskId, diskDevPath, parts, isUserData, tableType);
    if (err == E_STORAGE_VALID_NODE) {
        UpsertDiskAndPublishEvent(env, diskId, publishNewDiskEvent, tableType);
        LOGI("UpsertDiskAndPublishEvent completed for disk ID: %{public}s, is a valid storage device", diskId.c_str());
        if (!IsInternalDataDiskById(diskId) && !DiskManager::GetInstance().IsPartitioning(diskId)) {
            LOGI("DiscoverPartitionsAndVolumes publish table read failure event diskId=%{public}s", diskId.c_str());
            CommonEventPublisher::PublishDiskAbnormal(diskId, PARTITION_TABLE_READ_FAILED);
        }
        return DiskManagerErrNo::E_OK;
    }
    if (err != ERR_OK) {
        LOGE("BuildAndSyncPartitions failed with error: %{public}d", err);
        if (!publishNewDiskEvent) {
            DestroyALLVolume(diskId);
            ClearPartitionSnapshot(diskId);
        }
        return err;
    }
    LOGI("BuildAndSyncPartitions completed successfully");

    UpsertDiskAndPublishEvent(env, diskId, publishNewDiskEvent, tableType);
    LOGI("UpsertDiskAndPublishEvent completed for disk ID: %{public}s", diskId.c_str());

    // 内置数据盘 Partition() 仅恢复为单一 f2fs，无增删分区场景，直接 discover + Format。
    if (DiskManager::GetInstance().IsPartitioning(diskId) && IsInternalDataDiskById(diskId)) {
        for (const auto &p : parts) {
            DiscoverSinglePartitionVolume(env, diskId, p, isUserData);
        }
        return DiskManagerErrNo::E_OK;
    }

    std::vector<PartitionRecord> addedParts;
    std::vector<PartitionRecord> removedParts;
    ComputePartitionDiff(diskId, parts, addedParts, removedParts);

    for (const auto &rp : removedParts) {
        LOGI("Cleanup volume for removed partition %{public}u on disk %{public}s", rp.partitionNumber,
             diskId.c_str());
        (void)DiskManager::GetInstance().DestroyVolumeByDiskIdAndPartNum(
            diskId, static_cast<int32_t>(rp.partitionNumber));
    }

    for (const auto &p : addedParts) {
        LOGI("Discovering volume for added partition number: %{public}u", p.partitionNumber);
        DiscoverSinglePartitionVolume(env, diskId, p, isUserData);
    }

#ifdef CDC_STORAGE
    // 车机：无分区整盘在未挂载时补发现并挂载,已挂载不重入。
    if (parts.empty() &&
        (publishNewDiskEvent || !removedParts.empty() || ShouldRetryWholeDiskMount(env.major, env.minor))) {
        DiscoverWholeDiskVolume(env, diskId, isUserData, tableType);
    }
#else
    if (parts.empty() && (publishNewDiskEvent || !removedParts.empty())) {
        DiscoverWholeDiskVolume(env, diskId, isUserData, tableType);
    }
#endif

    return DiskManagerErrNo::E_OK;
}

int32_t UeventBootstrap::HandleDiskAdd(const UeventEnv &env)
{
    LOGI("UeventBootstrap::HandleDiskAdd enter external=IDiskManager::OnBlockDiskUevent branch=add");

    const std::string diskId = DiskIdFrom(env.major, env.minor);
    const bool publishNew = !DiskManager::GetInstance().HasDisk(diskId);
    return DiscoverPartitionsAndVolumes(env, publishNew);
}

int32_t UeventBootstrap::HandleDiskChange(const UeventEnv &env)
{
    LOGI("UeventBootstrap::HandleDiskChange enter external=IDiskManager::OnBlockDiskUevent branch=change");

    const std::string diskId = DiskIdFrom(env.major, env.minor);
    if (DiskManager::GetInstance().IsPartitioning(diskId) && IsInternalDataDiskById(diskId)) {
        LOGI("HandleDiskChange skipped diskId=%{public}s", diskId.c_str());
        return DiskManagerErrNo::E_OK;
    }

    const bool publishNew = !DiskManager::GetInstance().HasDisk(diskId);
    int32_t ret = DiscoverPartitionsAndVolumes(env, publishNew);
    DiskManager::GetInstance().NotifyPartitionDone(diskId);
    return ret;
}

int32_t UeventBootstrap::RediscoverDiskVolumes(const std::string &diskId)
{
    unsigned int maj = 0;
    unsigned int min = 0;
    ParseDiskIdToMajMin(diskId, maj, min);

    UeventEnv env;
    env.action = "change";
    env.major = maj;
    env.minor = min;
    LOGI("RediscoverDiskVolumes diskId=%{public}s maj=%{public}u min=%{public}u", diskId.c_str(), maj, min);
    return DiscoverPartitionsAndVolumes(env, false);
}

void UeventBootstrap::ResetPartitionSnapshotForTest()
{
    std::lock_guard<std::mutex> lock(diskPartsSnapshotMutex_);
    diskPartsSnapshot_.clear();
}

void UeventBootstrap::Init()
{
    LOGI("UeventBootstrap::Init enter");
    ParasConfig();
}

std::vector<std::string> UeventBootstrap::SplitLine(std::string &line, std::string &token)
{
    std::vector<std::string> result;
    std::string::size_type start;
    std::string::size_type end;

    start = 0;
    end = line.find(token);
    while (std::string::npos != end) {
        result.push_back(line.substr(start, end - start));
        start = end + token.size();
        end = line.find(token, start);
    }

    if (start != line.length()) {
        result.push_back(line.substr(start));
    }

    return result;
}

bool UeventBootstrap::ParasConfigFile(const std::string &configPath)
{
    std::ifstream infile(configPath);
    if (!infile) {
        LOGE("Cannot open config");
        return false;
    }

    while (infile) {
        std::string line;
        std::getline(infile, line);
        if (line.empty()) {
            LOGI("Param config complete");
            break;
        }

        std::string token = " ";
        auto split = SplitLine(line, token);
        if (split.size() != CONFIG_PARAM_NUM) {
            LOGE("Invalids config line: number of parameters is incorrect");
            continue;
        }

        auto it = split.begin();
        if (*it != "sysPattern") {
            LOGE("Invalids config line: no sysPattern");
            continue;
        }

        auto sysPattern = *(++it);
        if (*(++it) != "label") {
            LOGE("Invalids config line: no label");
            continue;
        }

        auto label = *(++it);
        if (*(++it) != "flag") {
            LOGE("Invalids config line: no flag");
            continue;
        }

        it++;
        int flag = std::atoi((*it).c_str());
        auto diskConfig = std::make_shared<DiskConfig>(sysPattern, label, flag);
        {
            std::lock_guard<std::mutex> lock(diskConfigListMutex_);
            diskConfigList_.push_back(*diskConfig);
        }
    }

    infile.close();
    return true;
}

bool UeventBootstrap::ParasConfig()
{
    LOGI("UeventBootstrap::ParasConfig enter");
#ifdef CDC_STORAGE
    if (!ParasConfigFile(CDC_DVRDISK_CONFIG_PATH)) {
        LOGE("ParasConfigFile failed: %{public}s", CDC_DVRDISK_CONFIG_PATH.c_str());
    }
#endif
    return ParasConfigFile(CONFIG_PATH);
}


uint32_t UeventBootstrap::MatchConfig(const UeventEnv &env)
{
    LOGI("DiskManager::MatchConfig enter");
    std::string devPath = env.devPath;
    unsigned int major = (unsigned int)env.major;
    uint32_t flag = 0;
    std::lock_guard<std::mutex> lock(diskConfigListMutex_);
    for (auto config : diskConfigList_) {
        if (config.IsMatch(devPath)) {
            LOGI("DiskManager::MatchConfig: devPath=%{public}s, matched", devPath.c_str());
            uint32_t flag = static_cast<uint32_t>(config.GetFlag());
            if (major == DISK_MMC_MAJOR) {
                flag |= SD_FLAG;
            } else if (major == DISK_CD_MAJOR) {
                flag |= CD_FLAG;
            } else {
                flag = ((flag != static_cast<uint32_t>(DVR_USB)) ? (flag | USB_FLAG) : flag);
            }
            return flag;
        }
    }

    LOGI("DiskManager::MatchConfig: No matching configuration found");
    return flag;
}
} // namespace DiskManager
} // namespace OHOS
