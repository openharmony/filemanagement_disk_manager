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

#include "storage_daemon_adapter.h"
#include "disk_manager_errno.h"
#include "disk_manager_radar.h"

#include <cinttypes>
#include <iservice_registry.h>
#include <system_ability_definition.h>

#include "disk_manager_hilog.h"
#include "disk_manager_utils.h"
#include "errors.h"

#include <sys/mount.h>
#include <sys/sysmacros.h>
#ifdef CDC_STORAGE
#include <cstdlib>
#include <unordered_map>
#include "cdc/usb_hub_ctl.h"
#include "disk.h"
#endif

namespace OHOS {
namespace DiskManager {
namespace {
int32_t FinishDaemonOp(const char *funcName, int32_t stage, VolumeOpType opType, int32_t ret,
                       VolumeReportInfo info)
{
    if (ret != E_OK) {
        DiskManagerRadar::GetInstance().ReportVolumeFault(funcName, stage, opType, ret, info);
    }
    return ret;
}

int32_t FinishMetadataOp(const char *funcName, int32_t ret, VolumeReportInfo info)
{
    if (ret != E_OK) {
        DiskManagerRadar::GetInstance().ReportMetadataFault(funcName, ret, info);
    }
    return ret;
}

#ifdef CDC_STORAGE
// 与 uevent_bootstrap PartitionDev 一致：同一 major 上分区 minor 落在磁盘 minor 起的 15 个号内。
constexpr unsigned int kMaxScsiPartitionSpan = 15;
constexpr int32_t DEC_BASE = 10;

std::mutex g_diskTypeMutex;
std::unordered_map<std::string, int32_t> g_diskTypeById;
// 别名只记所属 diskId，类型统一从 g_diskTypeById 取；ForgetDiskType 时随盘一起删，避免设备号复用后命中旧盘类型
std::unordered_map<std::string, std::string> g_diskIdByDevPath;

std::string IdFromDevPath(const std::string &devPath)
{
    constexpr char prefix[] = "/dev/block/";
    constexpr size_t prefixLen = sizeof(prefix) - 1;
    if (devPath.compare(0, prefixLen, prefix) == 0) {
        return devPath.substr(prefixLen);
    }
    return devPath;
}

bool ParsePrefixedMajMin(const std::string &id, const char *prefix, unsigned int &maj, unsigned int &min)
{
    if (prefix == nullptr) {
        return false;
    }
    const size_t prefixLen = std::char_traits<char>::length(prefix);
    if (id.size() <= prefixLen || id.compare(0, prefixLen, prefix) != 0) {
        return false;
    }
    const size_t dash = id.rfind('-');
    if (dash == std::string::npos || dash <= prefixLen) {
        return false;
    }
    char *end = nullptr;
    maj = static_cast<unsigned int>(std::strtoul(id.c_str() + prefixLen, &end, DEC_BASE));
    if (end != id.c_str() + dash) {
        return false;
    }
    min = static_cast<unsigned int>(std::strtoul(id.c_str() + dash + 1, &end, DEC_BASE));
    return end == id.c_str() + id.size();
}

int32_t LookupDiskTypeLocked(const std::string &devPath, const std::string &diskId)
{
    if (!diskId.empty()) {
        const auto byId = g_diskTypeById.find(diskId);
        if (byId != g_diskTypeById.end()) {
            return byId->second;
        }
    }
    if (devPath.empty()) {
        return DISK_TYPE_UNKNOWN;
    }
    const auto alias = g_diskIdByDevPath.find(devPath);
    const std::string id = (alias != g_diskIdByDevPath.end()) ? alias->second : IdFromDevPath(devPath);
    const auto byName = g_diskTypeById.find(id);
    if (byName != g_diskTypeById.end()) {
        return byName->second;
    }
    unsigned int volMaj = 0;
    unsigned int volMin = 0;
    if (!ParsePrefixedMajMin(id, "vol-", volMaj, volMin)) {
        return DISK_TYPE_UNKNOWN;
    }
    int32_t found = DISK_TYPE_UNKNOWN;
    unsigned int bestMin = 0;
    bool matched = false;
    for (const auto &item : g_diskTypeById) {
        unsigned int diskMaj = 0;
        unsigned int diskMin = 0;
        if (!ParsePrefixedMajMin(item.first, "disk-", diskMaj, diskMin)) {
            continue;
        }
        if (diskMaj != volMaj || diskMin > volMin || (volMin - diskMin) > kMaxScsiPartitionSpan) {
            continue;
        }
        if (!matched || diskMin >= bestMin) {
            matched = true;
            bestMin = diskMin;
            found = item.second;
        }
    }
    return found;
}

void ResetUsbPortIfNeeded(const std::string &devPath, const std::string &diskId, const std::string &caller)
{
    int32_t diskType = DISK_TYPE_UNKNOWN;
    {
        std::lock_guard<std::mutex> lock(g_diskTypeMutex);
        diskType = LookupDiskTypeLocked(devPath, diskId);
    }
    UsbHubPort port = UsbHubCtl::GetPortByDiskType(diskType);
    if (port != UsbHubPort::UNKNOWN) {
        UsbHubCtl::GetInstance().TryResetPort(port, caller);
    } else {
        LOGW("ResetUsbPortIfNeeded port unknown, devPath=%{public}s, diskId=%{public}s, caller=%{public}s",
             devPath.c_str(), diskId.c_str(), caller.c_str());
    }
}
#endif
} // namespace

StorageDaemonAdapter &StorageDaemonAdapter::GetInstance()
{
    static StorageDaemonAdapter instance;
    return instance;
}

StorageDaemonAdapter::StorageDaemonAdapter()
{
    storageDaemon_ = nullptr;
}

StorageDaemonAdapter::~StorageDaemonAdapter() {}

int32_t StorageDaemonAdapter::Connect()
{
    LOGD("Connect start");
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (storageDaemon_ != nullptr) {
            LOGD("Connect end, proxy already ready");
            return E_OK;
        }
    }
    auto sam = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (sam == nullptr) {
        LOGE("Connect samgr nullptr");
        return E_SA_IS_NULLPTR;
    }
    auto object = sam->GetSystemAbility(STORAGE_MANAGER_DAEMON_ID);
    if (object == nullptr) {
        LOGE("Connect remote object nullptr");
        return E_REMOTE_IS_NULLPTR;
    }
    auto daemon = iface_cast<StorageDaemon::IStorageDaemon>(object);
    if (daemon == nullptr) {
        LOGE("Connect iface_cast failed");
        return E_SERVICE_IS_NULLPTR;
    }
    sptr<SdDeathRecipient> recipient = new (std::nothrow) SdDeathRecipient();
    if (recipient == nullptr) {
        LOGE("Connect death recipient OOM");
        return E_DEATH_RECIPIENT_IS_NULLPTR;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (storageDaemon_ != nullptr) {
        daemon->AsObject()->RemoveDeathRecipient(recipient);
        LOGD("Connect end, proxy already ready");
        return E_OK;
    }
    if (!daemon->AsObject()->AddDeathRecipient(recipient)) {
        LOGE("Connect add death recipient failed");
        return E_ADD_DEATH_RECIPIENT_FAILED;
    }
    storageDaemon_ = daemon;
    deathRecipient_ = recipient;
    LOGD("Connect end");
    return E_OK;
}

int32_t StorageDaemonAdapter::EnsureProxyReady(sptr<StorageDaemon::IStorageDaemon> &proxy)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (storageDaemon_ != nullptr) {
            proxy = storageDaemon_;
            return E_OK;
        }
    }
    int32_t err = Connect();
    if (err != E_OK) {
        return err;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (storageDaemon_ == nullptr) {
        return E_SERVICE_IS_NULLPTR;
    }
    proxy = storageDaemon_;
    return E_OK;
}

int32_t StorageDaemonAdapter::ResetSdProxy()
{
    LOGI("ResetSdProxy");
    std::lock_guard<std::mutex> lock(mutex_);
    if (storageDaemon_ != nullptr && storageDaemon_->AsObject() != nullptr && deathRecipient_ != nullptr) {
        storageDaemon_->AsObject()->RemoveDeathRecipient(deathRecipient_);
    }
    storageDaemon_ = nullptr;
    deathRecipient_ = nullptr;
    return E_OK;
}

void SdDeathRecipient::OnRemoteDied(const wptr<IRemoteObject> &remote)
{
    (void)remote;
    LOGE("storage_daemon OnRemoteDied");
    StorageDaemonAdapter::GetInstance().ResetSdProxy();
}

int32_t StorageDaemonAdapter::QueryUsbIsInUse(const std::string &diskPath, bool &isInUse)
{
    LOGI("QueryUsbIsInUse enter, diskPath=%{public}s", diskPath.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("QueryUsbIsInUse exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->QueryUsbIsInUse(diskPath, isInUse);
    LOGI("QueryUsbIsInUse exit ret=%{public}d isInUse=%{public}d", ret, static_cast<int32_t>(isInUse));
    return ret;
}

int32_t StorageDaemonAdapter::CreateBlockDeviceNode(const std::string &devPath,
                                                    uint32_t mode,
                                                    int32_t major,
                                                    int32_t minor)
{
    LOGI("CreateBlockDeviceNode enter, devPath=%{public}s, mode=%{public}u, major=%{public}d, minor=%{public}d",
         devPath.c_str(), mode, major, minor);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("CreateBlockDeviceNode exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->CreateBlockDeviceNode(devPath, mode, major, minor);
#ifdef CDC_STORAGE
    if (ret == E_TIMEOUT_MOUNT) {
        LOGE("CreateBlockDeviceNode exit timeout, devPath=%{public}s", devPath.c_str());
        ResetUsbPortIfNeeded(devPath, "", "StorageDaemonAdapter::CreateBlockDeviceNode");
    }
#endif
    LOGI("CreateBlockDeviceNode exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::DestroyBlockDeviceNode(const std::string &devPath)
{
    LOGI("DestroyBlockDeviceNode enter, devPath=%{public}s", devPath.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("DestroyBlockDeviceNode exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->DestroyBlockDeviceNode(devPath);
#ifdef CDC_STORAGE
    if (ret == E_TIMEOUT_MOUNT) {
        LOGE("DestroyBlockDeviceNode exit timeout, devPath=%{public}s", devPath.c_str());
    }
#endif
    LOGI("DestroyBlockDeviceNode exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::ReadPartitionTable(const std::string &devPath, std::string &output, int32_t &maxVolume)
{
    LOGI("ReadPartitionTable enter, devPath=%{public}s", devPath.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("ReadPartitionTable exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::ReadPartitionTable", DFX_STAGE_GET_PARTITION_TABLE,
                              VolumeOpType::GET_PARTITION_TABLE, err, info);
    }
    const int32_t ret = proxy->ReadPartitionTable(devPath, output, maxVolume);
    LOGI("ReadPartitionTable exit ret=%{public}d outputLen=%{public}zu maxVolume=%{public}d", ret, output.size(),
         maxVolume);
#ifdef CDC_STORAGE
    if (ret == E_TIMEOUT_MOUNT) {
        LOGE("ReadPartitionTable exit timeout, devPath=%{public}s", devPath.c_str());
        ResetUsbPortIfNeeded(devPath, "", "StorageDaemonAdapter::ReadPartitionTable sgdisk");
        return FinishDaemonOp("StorageDaemonAdapter::ReadPartitionTable", DFX_STAGE_GET_PARTITION_TABLE,
                              VolumeOpType::GET_PARTITION_TABLE, ret, info);
    }
#endif
    return ret;
}

int32_t StorageDaemonAdapter::QueryCDStatus(const std::string &devPath, int32_t &status)
{
    LOGI("QueryCDStatus enter, devPath=%{public}s", devPath.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("QueryCDStatus exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->QueryCDStatus(devPath, status);
    LOGI("QueryCDStatus exit ret=%{public}d status=%{public}d", ret, status);
    return ret;
}

int32_t StorageDaemonAdapter::Mount(const std::string &devPath,
                                    const std::string &mountPath,
                                    const std::string &fsType,
                                    uint64_t mountFlag,
                                    const std::string &mountData)
{
#ifdef CDC_STORAGE
    mountFlag |= (MS_NOSUID | MS_NODEV | MS_NOEXEC | MS_NOATIME);
#endif
    LOGI("Mount enter, devPath=%{public}s, mountPath=%{public}s, fsType=%{public}s, mountFlag=%{public}" PRIu64
         ", mountData=%{public}s",
         devPath.c_str(), GetAnonyString(mountPath).c_str(), fsType.c_str(), mountFlag, mountData.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("Mount exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::Mount", DFX_STAGE_MOUNT, VolumeOpType::MOUNT, err, info);
    }
    const int32_t ret = proxy->Mount(devPath, mountPath, fsType, mountFlag, mountData);
    LOGI("Mount exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::Unmount(const std::string &mountPath, const std::string &fsType, bool force)
{
    LOGI("Unmount enter, mountPath=%{public}s, force=%{public}d",
         GetAnonyString(mountPath).c_str(), static_cast<int32_t>(force));
    VolumeReportInfo info;
    info.WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("Unmount exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::Unmount", DFX_STAGE_UNMOUNT, VolumeOpType::UNMOUNT, err, info);
    }
    const int32_t ret = proxy->Unmount(mountPath, fsType, force);
#ifdef CDC_STORAGE
    if (ret == E_TIMEOUT_MOUNT) {
        LOGE("Unmount exit timeout, mountPath=%{public}s", GetAnonyString(mountPath).c_str());
        return FinishDaemonOp("StorageDaemonAdapter::Unmount", DFX_STAGE_UNMOUNT, VolumeOpType::UNMOUNT,
                              ret, info);
    }
#endif
    LOGI("Unmount exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::FormatVolume(const std::string &devPath, const std::string &fsType,
                                           const std::string &diskPath, const std::string &partitionType,
                                           const int32_t partitionNum)
{
    LOGI("FormatVolume enter, devPath=%{public}s, fsType=%{public}s", devPath.c_str(), fsType.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("FormatVolume exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::FormatVolume", DFX_STAGE_FORMAT, VolumeOpType::FORMAT, err, info);
    }
    const int32_t ret = proxy->FormatVolume(devPath, fsType, diskPath, partitionType, partitionNum);
    LOGI("FormatVolume exit ret=%{public}d", ret);
    return FinishDaemonOp("StorageDaemonAdapter::FormatVolume", DFX_STAGE_FORMAT, VolumeOpType::FORMAT, ret, info);
}

int32_t StorageDaemonAdapter::Check(const std::string &devPath, const std::string &fsType, bool autoFix)
{
    LOGI("Check enter, devPath=%{public}s, fsType=%{public}s, autoFix=%{public}d", devPath.c_str(), fsType.c_str(),
         static_cast<int32_t>(autoFix));
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("Check exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::Check", DFX_STAGE_CHECK, VolumeOpType::CHECK, err, info);
    }
    const int32_t ret = proxy->Check(devPath, fsType, autoFix);
    LOGI("Check exit ret=%{public}d", ret);
    return FinishDaemonOp("StorageDaemonAdapter::Check", DFX_STAGE_CHECK, VolumeOpType::CHECK, ret, info);
}

int32_t StorageDaemonAdapter::Repair(const std::string &devPath, const std::string &fsType)
{
    LOGI("Repair enter, devPath=%{public}s, fsType=%{public}s", devPath.c_str(), fsType.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("Repair exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::Repair", DFX_STAGE_REPAIR, VolumeOpType::REPAIR, err, info);
    }
    const int32_t ret = proxy->Repair(devPath, fsType);
    LOGI("Repair exit ret=%{public}d", ret);
    return FinishDaemonOp("StorageDaemonAdapter::Repair", DFX_STAGE_REPAIR, VolumeOpType::REPAIR, ret, info);
}

int32_t StorageDaemonAdapter::SetLabel(const std::string &devPath, const std::string &fsType, const std::string &label)
{
    LOGI("SetLabel enter, devPath=%{public}s, fsType=%{public}s, label=%{public}s", devPath.c_str(), fsType.c_str(),
         GetAnonyString(label).c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("SetLabel exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::SetLabel", DFX_STAGE_SET_VOLUME_DESCRIPTION,
                              VolumeOpType::SET_VOLUME_DESCRIPTION, err, info);
    }
    const int32_t ret = proxy->SetLabel(devPath, fsType, label);
    LOGI("SetLabel exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::ReadMetadata(const std::string &devPath,
                                           std::string &uuid,
                                           std::string &type,
                                           std::string &label)
{
    LOGI("ReadMetadata enter, devPath=%{public}s", devPath.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("ReadMetadata exit err=%{public}d (proxy not ready)", err);
        return FinishMetadataOp("StorageDaemonAdapter::ReadMetadata", err, info);
    }
    const int32_t ret = proxy->ReadMetadata(devPath, uuid, type, label);
    LOGI("ReadMetadata exit ret=%{public}d uuidLen=%{public}zu type=%{public}s labelLen=%{public}zu", ret, uuid.size(),
         type.c_str(), label.size());
#ifdef CDC_STORAGE
    if (ret == E_TIMEOUT_MOUNT) {
        LOGE("ReadMetadata exit timeout, devPath=%{public}s", devPath.c_str());
        ResetUsbPortIfNeeded(devPath, "", "StorageDaemonAdapter::ReadMetadata blkid");
        return FinishMetadataOp("StorageDaemonAdapter::ReadMetadata", ret, info);
    }
#endif
    info.WithFsType(type);
    return ret;
}

int32_t StorageDaemonAdapter::GetCapacity(const std::string &devPath, int64_t &totalSize, int64_t &freeSize)
{
    LOGI("GetCapacity enter, devPath=%{public}s", devPath.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("GetCapacity exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->GetCapacity(devPath, totalSize, freeSize);
    LOGI("GetCapacity exit ret=%{public}d totalSize=%{public}" PRId64 " freeSize=%{public}" PRId64, ret, totalSize,
         freeSize);
    return ret;
}

int32_t StorageDaemonAdapter::MountFuseDevice(const std::string &mountPath, int32_t &fuseFd)
{
    LOGI("MountFuseDevice enter, mountPath=%{public}s", GetAnonyString(mountPath).c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("MountFuseDevice exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->MountFuseDevice(mountPath, fuseFd);
    LOGI("MountFuseDevice exit ret=%{public}d fuseFd=%{public}d", ret, fuseFd);
    return ret;
}

int32_t StorageDaemonAdapter::Partition(const std::string &diskPath, const std::string &partitionType)
{
    LOGI("Partition enter, diskPath=%{public}s, partitionType=%{public}s", diskPath.c_str(), partitionType.c_str());
    VolumeReportInfo info;
    info.WithDevPath(diskPath);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("Partition exit err=%{public}d (proxy not ready), diskPath=%{public}s", err, diskPath.c_str());
        return FinishDaemonOp("StorageDaemonAdapter::Partition", DFX_STAGE_PARTITION, VolumeOpType::PARTITION, err,
                              info);
    }
    const int32_t ret = proxy->Partition(diskPath, partitionType);
    LOGI("Partition exit ret=%{public}d, diskPath=%{public}s, partitionType=%{public}s", ret, diskPath.c_str(),
         partitionType.c_str());
    return FinishDaemonOp("StorageDaemonAdapter::Partition", DFX_STAGE_PARTITION, VolumeOpType::PARTITION, ret, info);
}

int32_t StorageDaemonAdapter::GetBlockInfoByType(const std::string &type, std::string &blockInfos,
                                                 const std::string &diskId)
{
    LOGI("GetBlockInfoByType enter, type=%{public}s", type.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("GetBlockInfoByType exit err=%{public}d (proxy not ready)", err);
        blockInfos.clear();
        return err;
    }
    const ErrCode ret = proxy->GetBlockInfoByType(type, diskId, blockInfos);
#ifdef CDC_STORAGE
    if (ret == E_TIMEOUT_MOUNT) {
        LOGE("GetBlockInfoByType exit timeout, type=%{public}s, diskId=%{public}s", type.c_str(), diskId.c_str());
        blockInfos.clear();
        ResetUsbPortIfNeeded("", diskId, "StorageDaemonAdapter::GetBlockInfoByType");
    }
#endif
    LOGI("GetBlockInfoByType exit ret=%{public}d bytes=%{public}zu", static_cast<int32_t>(ret), blockInfos.size());
    return static_cast<int32_t>(ret);
}

int32_t StorageDaemonAdapter::GetPartitionTableInfo(const std::string &devPath, std::string &execRet)
{
    LOGI("GetPartitionTableInfo enter, devPath=%{public}s", devPath.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("GetPartitionTableInfo exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::GetPartitionTableInfo", DFX_STAGE_GET_PARTITION_TABLE,
                              VolumeOpType::GET_PARTITION_TABLE, err, info);
    }
    const int32_t ret = proxy->GetPartitionTableInfo(devPath, execRet);
    LOGI("GetPartitionTableInfo exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::CreatePartition(const std::string &devPath, int32_t partitionNum, int64_t startSector,
                                              int64_t endSector, const std::string &typeCode)
{
    LOGI("CreatePartition enter, devPath=%{public}s, partitionNum=%{public}d", devPath.c_str(), partitionNum);
    VolumeReportInfo info;
    info.WithDevPath(devPath);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("CreatePartition exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::CreatePartition", DFX_STAGE_CREATE_PARTITION,
                              VolumeOpType::CREATE_PARTITION, err, info);
    }
    const int32_t ret = proxy->CreatePartition(devPath, partitionNum, startSector, endSector, typeCode);
    LOGI("CreatePartition exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::DeletePartition(const std::string &devPath, const std::string &diskId,
                                              int32_t partitionNum)
{
    LOGI("DeletePartition enter, devPath=%{public}s, diskId=%{public}s, partitionNum=%{public}d",
         devPath.c_str(), diskId.c_str(), partitionNum);
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithDiskId(diskId);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("DeletePartition exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::DeletePartition", DFX_STAGE_DELETE_PARTITION,
                              VolumeOpType::DELETE_PARTITION, err, info);
    }
    const int32_t ret = proxy->DeletePartitionInfo(devPath, diskId, partitionNum);
    LOGI("DeletePartition exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::FormatPartition(const std::string &devPath, const std::string &fsType,
                                              const std::string &volumeName,
                                              const std::vector<std::string> &cmd, bool quickFormat)
{
    LOGI("FormatPartition enter, devPath=%{public}s, fsType=%{public}s, volumeName=%{public}s",
         devPath.c_str(), fsType.c_str(), volumeName.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("FormatPartition exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::FormatPartition", DFX_STAGE_FORMAT_PARTITION,
                              VolumeOpType::FORMAT_PARTITION, err, info);
    }
    const int32_t ret = proxy->FormatPartition(devPath, fsType, volumeName, cmd, quickFormat);
    LOGI("FormatPartition exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::Erase(const std::string &devPath)
{
    LOGI("Erase enter, devPath=%{public}s", devPath.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("Erase exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::Erase", DFX_STAGE_ERASE, VolumeOpType::ERASE, err, info);
    }
    const int32_t ret = proxy->Erase(devPath);
    LOGI("Erase exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::Eject(const std::string &devName)
{
    LOGI("Eject enter, devName=%{public}s", devName.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devName);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("Eject exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::Eject", DFX_STAGE_EJECT, VolumeOpType::EJECT, err, info);
    }
    const int32_t ret = proxy->Eject(devName);
    LOGI("Eject exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::CreateIsoImage(const std::string &devPath,
                                             const std::string &filePath,
                                             const std::string &fsType,
                                             const std::string &mountPath)
{
    LOGI("CreateIsoImage enter, devPath=%{public}s, fsType=%{public}s", devPath.c_str(), fsType.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("CreateIsoImage exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::CreateIsoImage", DFX_STAGE_CREATE_ISO_IMAGE,
                              VolumeOpType::CREATE_ISO_IMAGE, err, info);
    }
    const int32_t ret = proxy->CreateIsoImage(devPath, filePath, fsType, mountPath);
    LOGI("CreateIsoImage exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::Burn(const std::string &devPath,
                                   const std::string &burnOptions,
                                   const std::string &fsType)
{
    LOGI("Burn enter, devPath=%{public}s, burnOptions=%{public}s, fsType=%{public}s",
        devPath.c_str(), burnOptions.c_str(), fsType.c_str());
    VolumeReportInfo info;
    info.WithDevPath(devPath).WithFsType(fsType);
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("Burn exit err=%{public}d (proxy not ready)", err);
        return FinishDaemonOp("StorageDaemonAdapter::Burn", DFX_STAGE_BURN, VolumeOpType::BURN, err, info);
    }
    const int32_t ret = proxy->Burn(devPath, burnOptions, fsType);
    LOGI("Burn exit ret=%{public}d", ret);
    return ret;
}

int32_t StorageDaemonAdapter::GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct)
{
    LOGI("GetVolumeOpProcess enter, volumeId=%{public}s", volumeId.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("GetVolumeOpProcess exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->GetVolumeOpProcess(volumeId, progressPct);
    LOGI("GetVolumeOpProcess exit ret=%{public}d, progressPct=%{public}d", ret, progressPct);
    return ret;
}

int32_t StorageDaemonAdapter::GetDiskSize(const std::string &devName, uint64_t &size)
{
    LOGI("GetDiskSize enter, devName=%{public}s", devName.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("GetDiskSize exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->GetDiskSize(devName, size);
    LOGI("GetDiskSize exit ret=%{public}d size=%{public}" PRIu64, ret, size);
    return ret;
}

int32_t StorageDaemonAdapter::ExecuteCommand(const std::vector<std::string> &cmd, int32_t &execRet,
                                             std::vector<std::string> &output)
{
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("ExecuteCommand exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->ExecuteCommand(cmd, execRet, output);
    if (ret != E_OK) {
        LOGE("ExecuteCommand: exec failed, ret=%{public}d", ret);
        return DISK_MGR_ERR;
    }
    for (const auto &item: output) {
        LOGE("ExecuteCommand exec output: %{public}s", item.c_str());
    }
    if (execRet != E_OK) {
        LOGE("ExecuteCommand: command failed, execRet=%{public}d", execRet);
        return DISK_MGR_ERR;
    }
    LOGI("ExecuteCommand success.");
    return E_OK;
}

int32_t StorageDaemonAdapter::CreateDmLinear(const std::string &sourceDevPath,
                                             uint64_t startSector, uint64_t sectorCount,
                                             uint64_t &dmDev)
{
    LOGI("CreateDmLinear enter, source=%{public}s, start=%{public}llu, count=%{public}llu",
         sourceDevPath.c_str(),
         static_cast<unsigned long long>(startSector), static_cast<unsigned long long>(sectorCount));
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("CreateDmLinear exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    uint64_t dmDevVal = 0;
    const ErrCode ret = proxy->CreateDmLinear(sourceDevPath, startSector, sectorCount, dmDevVal);
    dmDev = dmDevVal;
    LOGI("CreateDmLinear exit ret=%{public}d, dmDev major=%{public}u minor=%{public}u",
         static_cast<int32_t>(ret), major(dmDevVal), minor(dmDevVal));
    return static_cast<int32_t>(ret);
}

int32_t StorageDaemonAdapter::GetBurnFileList(const std::string &srcDir, int32_t offset, int32_t pageSize,
                                              std::vector<std::string> &fileList, bool &hasMore)
{
    LOGI("GetBurnFileList enter, srcDir=%{public}s offset=%{public}d pageSize=%{public}d",
         GetAnonyString(srcDir).c_str(), offset, pageSize);
    hasMore = false;
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("GetBurnFileList exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const ErrCode ret = proxy->GetBurnFileList(srcDir, offset, pageSize, fileList, hasMore);
    LOGI("GetBurnFileList exit ret=%{public}d count=%{public}zu hasMore=%{public}d",
         static_cast<int32_t>(ret), fileList.size(), hasMore);
    return static_cast<int32_t>(ret);
}

int32_t StorageDaemonAdapter::GetDiskPowerCycleCount(const std::string &devName, uint64_t &powerCycleCount)
{
    LOGI("GetDiskPowerCycleCount enter, devName=%{public}s", devName.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("GetDiskPowerCycleCount exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->GetDiskPowerCycleCount(devName, powerCycleCount);
    LOGI("GetDiskPowerCycleCount exit ret=%{public}d count=%{public}" PRIu64, ret, powerCycleCount);
    return ret;
}

#ifdef CDC_STORAGE
void StorageDaemonAdapter::NoteDiskType(const std::string &diskId, int32_t diskType, const std::string &devPath)
{
    if (diskId.empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_diskTypeMutex);
    g_diskTypeById[diskId] = diskType;
    if (!devPath.empty()) {
        g_diskIdByDevPath[devPath] = diskId;
    }
}

void StorageDaemonAdapter::ForgetDiskType(const std::string &diskId)
{
    if (diskId.empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_diskTypeMutex);
    g_diskTypeById.erase(diskId);
    for (auto it = g_diskIdByDevPath.begin(); it != g_diskIdByDevPath.end();) {
        if (it->second == diskId) {
            it = g_diskIdByDevPath.erase(it);
        } else {
            ++it;
        }
    }
}
#endif

int32_t StorageDaemonAdapter::GetDiskPowerOnHours(const std::string &devName, uint64_t &powerOnHours)
{
    LOGI("GetDiskPowerOnHours enter, devName=%{public}s", devName.c_str());
    sptr<StorageDaemon::IStorageDaemon> proxy;
    int32_t err = EnsureProxyReady(proxy);
    if (err != E_OK) {
        LOGE("GetDiskPowerOnHours exit err=%{public}d (proxy not ready)", err);
        return err;
    }
    const int32_t ret = proxy->GetDiskPowerOnHours(devName, powerOnHours);
    LOGI("GetDiskPowerOnHours exit ret=%{public}d hours=%{public}" PRIu64, ret, powerOnHours);
    return ret;
}
} // namespace DiskManager
} // namespace OHOS
