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

#include "accesstoken_kit.h"
#include "block_info_table.h"
#include "disk_manager.h"
#include "event_info.h"
#include "sg_collect_client.h"
#include "ipc_skeleton.h"
#include "partition_table_parser.h"
#include "uevent_bootstrap.h"
#include "voldata_uuid_store.h"

#include "storage_daemon_adapter.h"
#include "usb_fuse_adapter.h"
#ifdef EDM_ADAPTER_ENABLE
#include "adapter/edm_adapter.h"
#endif
#include "adapter/pc_encryption_adapter.h"
#ifdef CDC_STORAGE
#include "cdc/usb_hub_ctl.h"
#endif

#include "errors.h"
#include "disk_manager_dfx.h"
#include "disk_manager_errno.h"
#include "disk_manager_hilog.h"
#include "disk_manager_napi_errno.h"
#include "disk_manager_utils.h"
#include "ipc_caller_auth.h"
#include "notification/common_event_publisher.h"

#include <nlohmann/json.hpp>
#include <unordered_map>
#include <chrono>
#include <cctype>
#include <cerrno>
#include <algorithm>
#include <cinttypes>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <fstream>
#include <limits>
#include <mutex>
#include <regex>
#include <set>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <sys/mount.h>
#include <sys/statvfs.h>
#include <sys/xattr.h>
#include <thread>
#include <utility>

#include "parameter.h"
#include "parameters.h"

namespace OHOS {
namespace DiskManager {
using json = nlohmann::json;

namespace {
constexpr const char *EXTERNAL_MOUNT_ROOT = "/mnt/data/external/";
constexpr const char *EXTERNAL_FUSE_DATA_ROOT = "/mnt/data/external_fuse/";
constexpr const char *EXTERNAL_DVR_ROOT = "/mnt/data/dvr/";
constexpr const char *FUSE_UMOUNT_FS_TYPE = "fuse";
/** SSD/HDD 上 f2fs 分区挂载至 /mnt/data/voldata/dataX 时需要添加的挂载参数 */
constexpr const char *VOLDATA_MOUNT_CONTEXT = "bb_retry";
constexpr const char *DEV_BLOCK_PREFIX = "/dev/block/";
constexpr int64_t BURN_REPORT_EVENT_ID = 0x00F000004;
constexpr int64_t BURN_EDM_CONTROL_EVENT_ID = 0x00F000008;
constexpr const char *BURN_REPORT_VERSION = "1.0";
// PrepareBurn 内部标记：EDM 策略禁止刻录；非错误码，仅 Burn 层据此上报审计事件后对外映射为 E_NOT_SUPPORT。
constexpr int32_t EDM_BURN_DENIED_MARK = -2;
constexpr int32_t LIST_FILES_PAGE_SIZE = 2000;
constexpr int32_t LIST_FILES_MAX_PAGES = 50000;

struct BurnReportParams {
    int32_t userId;
    std::string appId;
    std::string fsType;
    std::string oddType;
    std::vector<std::string> burnFileList;
    int64_t eventId = BURN_REPORT_EVENT_ID;
};

void ApplyOddBusyInfo(VolumeExternal &volExternal, bool isOddBusy,
                      const std::string &callerBundle, int32_t callerUserId)
{
    volExternal.SetOddBusy(isOddBusy);
    json root = json::parse(volExternal.GetExtraInfo(), nullptr, false);
    if (!root.is_object()) {
        root = json::object();
    }
    root["isBusy"] = isOddBusy;
    if (isOddBusy && !callerBundle.empty()) {
        root["callerBundle"] = callerBundle;
        root["callerUserId"] = callerUserId;
    }
    volExternal.SetExtraInfo(root.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

std::string NormalizeDiskBlockPath(const std::string &diskPath)
{
    if (diskPath.size() > std::char_traits<char>::length(DEV_BLOCK_PREFIX) &&
        diskPath.compare(0, std::char_traits<char>::length(DEV_BLOCK_PREFIX), DEV_BLOCK_PREFIX) == 0) {
        return diskPath;
    }
    return std::string(DEV_BLOCK_PREFIX) + diskPath;
}

std::string BuildPartitionDevPath(const std::string &devName, int32_t partitionNum)
{
    std::string partDevName = devName;
    if (!devName.empty() && devName.back() >= '0' && devName.back() <= '9') {
        partDevName += "p";
    }
    partDevName += std::to_string(partitionNum);
    return std::string(DEV_BLOCK_PREFIX) + partDevName;
}

constexpr int32_t TRUE_LEN = 5;
constexpr int32_t RD_ENABLE_LENGTH = 255;
const int32_t MTP_DEVICE_NAME_LEN = 512;
constexpr uint64_t HMFS_FLAG = 0x8000;
constexpr uint32_t BASE_DECIMAL = 10;

// 扇区数与扇区大小安全上界：sectorCount × sectorSize 不超出 int64（无运行时除法）
constexpr int64_t MAX_SECTOR_SIZE = 64 * 1024;
constexpr int64_t MAX_SECTOR_COUNT = std::numeric_limits<int64_t>::max() / (64 * 1024);

// typeCode -> 分区最小容量（字节）：低于最小容量的建分区参数直接拒绝
const std::map<std::string, int64_t> typeCodeMinIntervalMap = {
    {"vfat", 16 * 1024 * 1024},
    {"exfat", 32 * 1024 * 1024},
    {"ntfs", 4 * 1024 * 1024},
    {"ext4", 16 * 1024 * 1024},
    {"f2fs", 16 * 1024 * 1024},
    {"hmfs", 16 * 1024 * 1024},
};

constexpr size_t MAX_DISK_NAME_LEN = 32;
constexpr int32_t WAIT_UEVENT_TIMEOUT = 1 * 60 * 1000;
constexpr size_t VOLUME_DESCRIPTION_MAX_LEN = 512;
constexpr const char *PERSIST_FILEMANAGEMENT_USB_READONLY = "persist.filemanagement.usb.readonly";
const std::map<std::string, std::string> typeCodeMap_ = {
    {"vfat", "0x0700"},
    {"exfat", "0x0700"},
    {"ntfs", "0x0700"},
    {"ext4", "0x8300"},
    {"f2fs", "0x8300"},
    {"hmfs", "0x8300"},
};

const std::set<std::string> LABEL_SUPPORTED_FS_TYPES = {
    "ntfs",
    "exfat",
    "hmfs",
    "f2fs"
};

bool ConvertStringToInt(const std::string &str, int64_t &value)
{
    if (str.empty()) {
        return false;
    }

    errno = 0;
    char* endptr = nullptr;

    int64_t result = std::strtoll(str.c_str(), &endptr, BASE_DECIMAL);

    if (endptr == str.c_str()) {
        return false;
    }
    if (errno == ERANGE && (result == LLONG_MAX || result == LLONG_MIN)) {
        return false;
    }
    if (*endptr != '\0') {
        return false;
    }
    value = result;
    return true;
}

bool ConvertStringToInt32(const std::string &context, int32_t &value)
{
    if (context.empty()) {
        return false;
    }
    std::regex pattern(R"(^([1-9]\d{0,9})$)");
    if (!std::regex_match(context, pattern)) {
        return false;
    }
    char *endptr;
    errno = 0;
    int64_t tollRes = strtoll(context.c_str(), &endptr, BASE_DECIMAL);
    if (errno != 0 || endptr != context.c_str() + context.size()) {
        return false;
    }
    if (tollRes <= 0 || tollRes >= INT32_MAX) {
        return false;
    }
    value = static_cast<int32_t>(tollRes);
    return true;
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
    return lines;
}

std::string NormalizeFsTypeAsciiLower(const std::string &fs)
{
    std::string out;
    out.reserve(fs.size());
    for (unsigned char ch : fs) {
        out += static_cast<char>(std::tolower(ch));
    }
    return out;
}

bool StartsWith(const std::string &value, const std::string &prefix)
{
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

/** useFuseData 分支下不套用 USB 只读持久化参数（与历史行为保持一致）。 */
uint64_t ReadPersistUsbReadonlyMountFlagBits(bool useFuseData)
{
    uint64_t mountFlag = 0;
    if (useFuseData) {
        return mountFlag;
    }
    int handle = static_cast<int>(FindParameter(PERSIST_FILEMANAGEMENT_USB_READONLY));
    if (handle == -1) {
        return mountFlag;
    }
    char rdOnlyEnable[RD_ENABLE_LENGTH] = {"false"};
    auto res = GetParameterValue(handle, rdOnlyEnable, RD_ENABLE_LENGTH);
    if (res >= 0 && strncmp(rdOnlyEnable, "true", TRUE_LEN) == 0) {
        mountFlag |= static_cast<uint64_t>(MS_RDONLY);
    } else {
        mountFlag &= ~static_cast<uint64_t>(MS_RDONLY);
    }
    return mountFlag;
}

int32_t IsDiskSupported(const std::string &diskId)
{
    Disk disk;
    int32_t ret = DiskManager::GetInstance().GetDiskById(diskId, disk);
    if (ret != E_OK || disk.GetDiskType() == CD_FLAG) {
        LOGE("GetDiskById failed or CD not support, diskId=%{public}s ret=%{public}d", diskId.c_str(), ret);
        return E_NOT_SUPPORT;
    }
    return E_OK;
}

void ApplyDefaultVolumeDescriptionIfUnset(VolumeExternal &volExternal, int32_t flag)
{
    if (!volExternal.GetDescription().empty()) {
        return;
    }
    if (flag == DATA_DISK_SSD || flag == DATA_DISK_HDD) {
        return;
    }
    std::string label;
    if (flag == SD_FLAG) {
        label = "MySDCard";
    } else if (flag == USB_FLAG) {
        label = "MyUSB";
    } else if (flag == CD_FLAG) {
        label = "MyDVD";
    } else {
        label = "Default";
    }
    volExternal.SetDescription(label);
}

static void AttachVolumeIdsToDisk(const std::map<std::string, VolumeExternal> &volumeMap, Disk &disk)
{
    std::vector<std::string> ids;
    for (const auto &kv : volumeMap) {
        if (kv.second.GetDiskId() == disk.GetDiskId()) {
            ids.push_back(kv.second.GetId());
        }
    }
    disk.SetVolumeIds(std::move(ids));
}

std::string ResolveVoldataMountPath(const VolumeExternal &volExternal,
                                    const std::string &fsUuid,
                                    bool *voldataMappingCreated)
{
    if (voldataMappingCreated != nullptr) {
        *voldataMappingCreated = false;
    }
    auto &mappingStore = VoldataUuidStore::GetInstance();
    if (mappingStore.Init() != DiskManagerErrNo::E_OK) {
        LOGE("Mount path voldata Init failed vol=%{public}s", volExternal.GetId().c_str());
        return "";
    }
    std::string dataMountPath;
    if (mappingStore.TryGetMountPath(fsUuid, dataMountPath)) {
        LOGI("Mount path voldata existing: path=%{public}s vol=%{public}s uuid=%{public}s",
             GetAnonyString(dataMountPath).c_str(), volExternal.GetId().c_str(), GetAnonyString(fsUuid).c_str());
        return dataMountPath;
    }
    bool created = false;
    const int32_t resolveErr = mappingStore.ResolveMountPath(fsUuid, dataMountPath, created);
    if (resolveErr != DiskManagerErrNo::E_OK) {
        LOGE("Mount path voldata ResolveMountPath failed vol=%{public}s err=%{public}d",
             volExternal.GetId().c_str(), resolveErr);
        return "";
    }
    if (voldataMappingCreated != nullptr) {
        *voldataMappingCreated = created;
    }
    LOGI("Mount path voldata new: path=%{public}s vol=%{public}s uuid=%{public}s created=%{public}d",
         GetAnonyString(dataMountPath).c_str(), volExternal.GetId().c_str(),
         GetAnonyString(fsUuid).c_str(), created ? 1 : 0);
    return dataMountPath;
}

std::string BuildMountDataOptions(bool useVoldataPath)
{
    if (useVoldataPath) {
        return VOLDATA_MOUNT_CONTEXT;
    }
    return "";
}

std::string BuildSafeExternalMountPath(const std::string &suffix)
{
    if (!IsUuidValid(suffix)) {
        return "";
    }
    const std::string mountPath = std::string(EXTERNAL_MOUNT_ROOT) + suffix;
    if (mountPath.length() <= std::string(EXTERNAL_MOUNT_ROOT).length()) {
        return "";
    }
    return mountPath;
}

/** QueryUsbIsInUse 入参：已挂载用实际 path，否则按策略推导 voldata/external 路径。 */
std::string ResolveQueryUsbIsInUseMountPath(const VolumeExternal &volExternal, bool isInternalDataDisk)
{
    if (!volExternal.GetPath().empty()) {
        return volExternal.GetPath();
    }
    const std::string fsNormLower = NormalizeFsTypeAsciiLower(volExternal.GetFsTypeString());
    const std::string fsUuid = volExternal.GetUuid();
    if (isInternalDataDisk && fsNormLower == "f2fs" && IsUuidValid(fsUuid)) {
        std::string voldataPath;
        if (VoldataUuidStore::GetInstance().TryGetMountPath(fsUuid, voldataPath)) {
            return voldataPath;
        }
    }
    if (IsUuidValid(fsUuid)) {
        return std::string(EXTERNAL_MOUNT_ROOT) + fsUuid;
    }
    return "";
}

int32_t ConvertBurnDaemonErr(int32_t err, const std::string &blockVolId)
{
    if (err == E_BURN_NOSPC) {
        LOGE("Burn vol %{public}s no space left on device", blockVolId.c_str());
        return E_BURN_NOSPC;
    }
    if (err == E_FILE_TOO_LARGE) {
        LOGE("Burn vol %{public}s file too large", blockVolId.c_str());
        return E_FILE_TOO_LARGE;
    }
    if (err == E_BURN_VERIFY_FAILED) {
        LOGE("Burn vol %{public}s verify data failed", blockVolId.c_str());
        return E_BURN_VERIFY_FAILED;
    }
    if (err == E_NOT_SUPPORT) {
        LOGE("Burn vol %{public}s not support", blockVolId.c_str());
        return E_NOT_SUPPORT;
    }
    if (err == E_DISC_CLOSE_NOT_SUPPORTED) {
        LOGE("Burn vol %{public}s disc close not supported", blockVolId.c_str());
        return E_DISC_CLOSE_NOT_SUPPORTED;
    }
    if (err == E_INCREMENTAL_BURN_NOT_SUPPORTED) {
        LOGE("Burn vol %{public}s incremental burn not supported", blockVolId.c_str());
        return E_INCREMENTAL_BURN_NOT_SUPPORTED;
    }
    if (err == E_PARAMS_INVALID) {
        LOGE("Burn vol %{public}s invalid burn options", blockVolId.c_str());
        return E_PARAMS_INVALID;
    }
    LOGE("Burn vol %{public}s err=%{public}d", blockVolId.c_str(), err);
    return E_BURN_FAILED;
}
} // namespace

std::string ParseBurnPathFromOptions(const std::string &burnOptions)
{
    std::istringstream ss(burnOptions);
    std::string line;
    while (std::getline(ss, line)) {
        auto pos = line.find('=');
        if (pos == std::string::npos) {
            continue;
        }
        std::string key = line.substr(0, pos);
        if (key == "burnPath") {
            return line.substr(pos + 1);
        }
    }
    return "";
}

std::string ParseFsTypeFromOptions(const std::string &burnOptions)
{
    std::istringstream ss(burnOptions);
    std::string line;
    while (std::getline(ss, line)) {
        auto pos = line.find('=');
        if (pos == std::string::npos) {
            continue;
        }
        std::string key = line.substr(0, pos);
        if (key == "fsType") {
            return line.substr(pos + 1);
        }
    }
    return "";
}

bool ParseIsIsoImageFromOptions(const std::string &burnOptions)
{
    std::istringstream ss(burnOptions);
    std::string line;
    while (std::getline(ss, line)) {
        auto pos = line.find('=');
        if (pos == std::string::npos) {
            continue;
        }
        std::string key = line.substr(0, pos);
        if (key == "isIsoImage") {
            std::string value = line.substr(pos + 1);
            return value == "true" || value == "1";
        }
    }
    return false;
}

void CollectFilesRecursive(const std::string &dirPath, std::vector<std::string> &fileList)
{
    int32_t offset = 0;
    bool hasMore = true;
    for (int32_t page = 0; page < LIST_FILES_MAX_PAGES && hasMore; ++page) {
        std::vector<std::string> pageFiles;
        int32_t ret = StorageDaemonAdapter::GetInstance().GetBurnFileList(
            dirPath, offset, LIST_FILES_PAGE_SIZE, pageFiles, hasMore);
        if (ret != E_OK) {
            LOGW("CollectFilesRecursive: GetBurnFileList failed, dir=%{public}s ret=%{public}d page=%{public}d",
                 GetAnonyString(dirPath).c_str(), ret, page);
            break;
        }
        fileList.insert(fileList.end(), std::make_move_iterator(pageFiles.begin()),
                        std::make_move_iterator(pageFiles.end()));
        offset += static_cast<int32_t>(pageFiles.size());
    }
    LOGI("CollectFilesRecursive: total=%{public}zu hasMore=%{public}d", fileList.size(), hasMore);
}

std::string ResolveOddType(const std::string &diskId)
{
    Disk disk;
    if (DiskManager::GetInstance().GetDiskById(diskId, disk) != E_OK) {
        LOGW("ResolveOddType: disk not found, diskId=%{public}s", GetAnonyString(diskId).c_str());
        return "external";
    }
    return disk.IsUsbBus() ? "external" : "internal";
}

std::vector<std::vector<std::string>> SplitFileListByContent(const std::vector<std::string> &fileList)
{
    constexpr size_t maxContent = 9 * 1024;
    const size_t fixedOverhead = 512;
    std::vector<std::vector<std::string>> batches;
    std::vector<std::string> batch;
    size_t batchSize = fixedOverhead;
    for (const auto &filePath : fileList) {
        size_t entrySize = filePath.size() + 4;
        if (batchSize + entrySize > maxContent && !batch.empty()) {
            batches.push_back(std::move(batch));
            batch.clear();
            batchSize = fixedOverhead;
        }
        batch.push_back(filePath);
        batchSize += entrySize;
    }
    if (!batch.empty()) {
        batches.push_back(std::move(batch));
    }
    if (batches.empty()) {
        batches.emplace_back();
    }
    return batches;
}

int32_t ReportBurnSecurityInfoOne(const BurnReportParams &params,
                                  const std::vector<std::string> &batchFileList,
                                  int32_t batchIndex, int32_t batchTotal, int64_t happenTime)
{
    json contentJson;
    contentJson["userId"] = params.userId;
    contentJson["appId"] = params.appId;
    contentJson["burningType"] = params.fsType;
    contentJson["happenTime"] = happenTime;
    if (!params.oddType.empty()) {
        contentJson["oddType"] = params.oddType;
        contentJson["burnFileList"] = batchFileList;
    }
    LOGI("ReportBurnSecurityInfo: batch=%{public}d/%{public}d files=%{public}zu",
         batchIndex, batchTotal, batchFileList.size());

    std::string content = contentJson.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    OHOS::Security::SecurityGuard::EventInfo eventInfo(params.eventId, BURN_REPORT_VERSION, content);
    LOGI("ReportBurnSecurityInfo: eventId=%{public}" PRId64 " batch=%{public}d/%{public}d "
         "files=%{public}zu contentLen=%{public}zu",
         params.eventId, batchIndex, batchTotal, batchFileList.size(), content.size());
    auto wrappedInfo = std::make_shared<OHOS::Security::SecurityGuard::EventInfo>(eventInfo);
    OHOS::Security::SecurityGuard::NativeDataCollectKit nativeDataCollectKit;
    int32_t reportResult = nativeDataCollectKit.ReportSecurityInfo(wrappedInfo);
    LOGI("ReportBurnSecurityInfo result: reportResult=%{public}d batch=%{public}d/%{public}d",
         reportResult, batchIndex, batchTotal);
    return reportResult;
}

int32_t ReportBurnSecurityInfo(const BurnReportParams &params)
{
    LOGI("ReportBurnSecurityInfo start, totalFiles=%{public}zu", params.burnFileList.size());
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
    int64_t happenTime = ms.count();
    if (params.oddType.empty()) {
        return ReportBurnSecurityInfoOne(params, {}, 1, 1, happenTime);
    }
    auto batches = SplitFileListByContent(params.burnFileList);
    int32_t batchTotal = static_cast<int32_t>(batches.size());
    LOGI("ReportBurnSecurityInfo split into %{public}d batches", batchTotal);
    int32_t lastResult = E_OK;
    for (int32_t i = 0; i < batchTotal; ++i) {
        int32_t ret = ReportBurnSecurityInfoOne(params, batches[i], i + 1, batchTotal, happenTime);
        if (ret != E_OK) {
            lastResult = ret;
        }
    }
    return lastResult;
}

bool DiskManager::ShouldUseVoldataMountPathForDiskUnlocked(const std::string &diskId,
                                                           const std::string &fsNormLower) const
{
    auto dit = diskMap_.find(diskId);
    if (dit == diskMap_.end()) {
        return false;
    }
    if (!dit->second.IsInternalDataDisk()) {
        return false;
    }
    return fsNormLower == "f2fs";
}

void DiskManager::UpdateVoldataMappingAfterFormat(const std::string &diskId,
                                                  const std::string &oldFsUuid,
                                                  const std::string &newFsUuid,
                                                  const std::string &fsType)
{
    const std::string fsNormLower = NormalizeFsTypeAsciiLower(fsType);
    std::shared_lock<std::shared_mutex> diskLock(diskMapMutex_);
    std::shared_lock<std::shared_mutex> volLock(volumeMapMutex_);
    const bool useVoldataPath = ShouldUseVoldataMountPathForDiskUnlocked(diskId, fsNormLower);

    auto &store = VoldataUuidStore::GetInstance();
    if (!useVoldataPath) {
        if (!oldFsUuid.empty() && IsUuidValid(oldFsUuid)) {
            (void)store.RemoveByFsUuid(oldFsUuid);
        }
        return;
    }
    if (oldFsUuid.empty() || newFsUuid.empty() || !IsUuidValid(oldFsUuid) || !IsUuidValid(newFsUuid)) {
        return;
    }
    std::string unused;
    if (!store.TryGetMountPath(oldFsUuid, unused)) {
        return;
    }
    (void)store.ReplaceFsUuid(oldFsUuid, newFsUuid);
}

DiskManager::VolumeMountPolicy DiskManager::ComputeVolumeMountPolicy(const std::string &diskId,
                                                                     const std::string &fsType) const
{
    const std::string fsNormLower = NormalizeFsTypeAsciiLower(fsType);
    std::shared_lock<std::shared_mutex> diskLock(diskMapMutex_);
    std::shared_lock<std::shared_mutex> volLock(volumeMapMutex_);

    VolumeMountPolicy policy;
    policy.useVoldataPath = ShouldUseVoldataMountPathForDiskUnlocked(diskId, fsNormLower);
    bool isInternalDisk = false;
    const auto dit = diskMap_.find(diskId);
    if (dit != diskMap_.end()) {
        isInternalDisk = dit->second.IsInternalDataDisk();
        policy.useDvrPath = (dit->second.GetDiskType() == static_cast<int32_t>(DVR_USB));
    }
    const bool isDataFs = (fsNormLower == "f2fs");
    const bool bypassTobForPcNonDataFs = isInternalDisk && !isDataFs;
    policy.useFuseData = !policy.useVoldataPath && !policy.useDvrPath && !bypassTobForPcNonDataFs &&
                         UsbFuseAdapter::GetInstance().IsUsbFuseEnabledForFsType(fsType);
    return policy;
}

int32_t DiskManager::LookupVolumeByUuidUnlocked(const std::string &fsUuid, VolumeExternal &out) const
{
    for (auto it = volumeMap_.begin(); it != volumeMap_.end(); ++it) {
        const VolumeExternal &volExternal = it->second;
        if (volExternal.GetUuid() == fsUuid) {
            LOGI("VolumeManagerService::GetVolumeByUuid volumeUuid %{public}s exists", GetAnonyString(fsUuid).c_str());
            out = volExternal;
            return DiskManagerErrNo::E_OK;
        }
    }
    return E_NON_EXIST;
}

bool DiskManager::IsUuidOccupiedUnlocked(const std::string &volumeId, const std::string &uuid) const
{
    for (const auto &kv : volumeMap_) {
        if (kv.first != volumeId && kv.second.GetUuid() == uuid) {
            return true;
        }
    }
    return false;
}

std::string DiskManager::DedupFsUuidUnlocked(const std::string &volumeId, const std::string &fsUuid) const
{
    if (!IsUuidOccupiedUnlocked(volumeId, fsUuid)) {
        return fsUuid;
    }
    for (uint32_t seq = 1; ; ++seq) {
        const std::string candidate = fsUuid + UUID_SEQ_SEPARATOR + std::to_string(seq);
        if (!IsUuidOccupiedUnlocked(volumeId, candidate)) {
            LOGI("DedupFsUuidUnlocked: uuid duplicated, resolved volId=%{public}s to %{public}s",
                 volumeId.c_str(), GetAnonyString(candidate).c_str());
            return candidate;
        }
    }
}

int32_t DiskManager::MapToPublicVolumeState(int32_t internalState)
{
    switch (internalState) {
        case VolumeState::MOUNTED:
            return VolumeState::MOUNTED; // mounted
        case VolumeState::CHECKING:
            return VolumeState::CHECKING; // checking
        case VolumeState::EJECTING:
            return VolumeState::EJECTING; // ejecting
        default:
            return VolumeState::UNMOUNTED; // unmounted
    }
}

bool DiskManager::IsOddFsType(const std::string &fsType)
{
    return fsType == "udf" || fsType == "iso9660";
}

int32_t DiskManager::GetOddCapacity(const std::string &devPath, int64_t &totalSize, int64_t &freeSize)
{
    LOGI("get odd size : devPath is %{public}s", devPath.c_str());
    if (devPath.empty()) {
        return DiskManagerErrNo::DISK_MGR_ERR;
    }
    return StorageDaemonAdapter::GetInstance().GetCapacity(devPath, totalSize, freeSize);
}

bool DiskManager::IsPathMounted(std::string path)
{
    if (path.empty()) {
        return true;
    }
    if (!path.empty() && path.back() == '/') {
        path.pop_back();
    }
    std::ifstream inputStream("/proc/mounts", std::ios::in);
    if (!inputStream.is_open()) {
        LOGE("IsPathMounted: open /proc/mounts failed");
        return true;
    }
    std::string tmpLine;
    while (std::getline(inputStream, tmpLine)) {
        std::stringstream ss(tmpLine);
        std::string dst;
        ss >> dst;
        ss >> dst;
        if (path == dst) {
            return true;
        }
    }
    return false;
}

int32_t DiskManager::EnsureFsUuidReady(VolumeExternal &volExternal, std::string &outFsUuid)
{
    outFsUuid = volExternal.GetUuid();
    if (!outFsUuid.empty()) {
        if (!IsUuidValid(outFsUuid)) {
            LOGE("EnsureFsUuidReady: uuid is invalid volId=%{public}s uuid=%{public}s",
                 volExternal.GetId().c_str(), GetAnonyString(outFsUuid).c_str());
            return E_PARAMS_INVALID;
        }
        return DiskManagerErrNo::E_OK;
    }
    std::string uuid;
    std::string type;
    std::string label;
#ifdef CDC_STORAGE
    StorageDaemonAdapter::GetInstance().NoteDiskType(volExternal.GetDiskId(), volExternal.GetFlags(),
                                                     "/dev/block/" + volExternal.GetId());
#endif
    const int32_t err =
        StorageDaemonAdapter::GetInstance().ReadMetadata("/dev/block/" + volExternal.GetId(), uuid, type, label);
    if (err != ERR_OK) {
        LOGE("EnsureFsUuidReady: ReadMetadata failed volId=%{public}s err=%{public}d", volExternal.GetId().c_str(),
             err);
        return err;
    }
    if (!IsUuidValid(uuid)) {
        LOGE("EnsureFsUuidReady: uuid is invalid volId=%{public}s uuid=%{public}s",
             volExternal.GetId().c_str(), GetAnonyString(uuid).c_str());
        return E_PARAMS_INVALID;
    }
    {
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        uuid = DedupFsUuidUnlocked(volExternal.GetId(), uuid);
        auto it = volumeMap_.find(volExternal.GetId());
        if (it != volumeMap_.end()) {
            it->second.SetFsUuid(uuid);
        }
    }
    volExternal.SetFsUuid(uuid);
    outFsUuid = uuid;
    if (!label.empty()) {
        volExternal.SetDescription(label);
    }
    volExternal.SetFsType(volExternal.GetFsTypeByStr(type));
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::MountUsbFuseIfNeeded(const std::string &volumeId,
                                          const std::string &fsType,
                                          const std::string &fsUuid,
                                          bool useFuseData,
                                          bool *fuseMountedOut)
{
    if (fuseMountedOut != nullptr) {
        *fuseMountedOut = false;
    }
    if (!useFuseData) {
        return DiskManagerErrNo::E_OK;
    }
    if (!UsbFuseAdapter::GetInstance().IsUsbFuseEnabledForFsType(fsType)) {
        return DiskManagerErrNo::E_OK;
    }
    if (!IsUuidValid(fsUuid)) {
        LOGE("MountUsbFuseIfNeeded: invalid fsUuid for volumeId=%{public}s", volumeId.c_str());
        return E_PARAMS_INVALID;
    }

    const std::string mountPath = std::string(EXTERNAL_MOUNT_ROOT) + fsUuid;

    int32_t fuseFd = -1;
    int32_t err = StorageDaemonAdapter::GetInstance().MountFuseDevice(mountPath, fuseFd);
    if (err != ERR_OK) {
        LOGE("MountUsbFuseIfNeeded: MountFuseDevice failed err=%{public}d", err);
        return err;
    }
    err = UsbFuseAdapter::GetInstance().NotifyUsbFuseMount(fuseFd, volumeId, fsUuid);
    if (err != DiskManagerErrNo::E_OK) {
        if (fuseFd >= 0) {
            close(fuseFd);
        }
        LOGE("MountUsbFuseIfNeeded: NotifyUsbFuseMount failed err=%{public}d, rollback fuse mount", err);
        (void)StorageDaemonAdapter::GetInstance().Unmount(mountPath, FUSE_UMOUNT_FS_TYPE, true);
        return err;
    }
    if (fuseMountedOut != nullptr) {
        *fuseMountedOut = true;
    }
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::RollbackFuseMount(const std::string &volumeId, const std::string &fsUuid)
{
    if (!IsUuidValid(fsUuid)) {
        LOGE("RollbackFuseMount: invalid fsUuid for volumeId=%{public}s", volumeId.c_str());
        return E_PARAMS_INVALID;
    }
    const std::string fusePath = std::string(EXTERNAL_MOUNT_ROOT) + fsUuid;
    if (IsPathMounted(fusePath)) {
        int32_t err = StorageDaemonAdapter::GetInstance().Unmount(fusePath, FUSE_UMOUNT_FS_TYPE, true);
        if (err != ERR_OK) {
            LOGE("RollbackFuseMount: umount fuse path=%{public}s failed err=%{public}d", fusePath.c_str(), err);
            return err;
        }
    } else {
        LOGI("RollbackFuseMount: fuse path not mounted, only notify daemon volumeId=%{public}s", volumeId.c_str());
    }
    return UsbFuseAdapter::GetInstance().NotifyUsbFuseUmount(volumeId);
}

int32_t DiskManager::UnmountVolumeMountPoints(const VolumeExternal &volExternal, bool force)
{
    const std::string fsType = volExternal.GetFsTypeString();
    const std::string &uuid = volExternal.GetUuid();
    const std::string &volumeId = volExternal.GetId();
    const std::string mountedPath = volExternal.GetPath();
    if (!mountedPath.empty() && StartsWith(mountedPath, std::string(EXTERNAL_FUSE_DATA_ROOT))) {
        // Do not publish volume events here; outer Unmount/Destroy paths own event order
        // (same for Fuse and non-Fuse): safe eject EJECT->UNMOUNTED; remove REMOVED/BAD_REMOVAL.
        int32_t err = StorageDaemonAdapter::GetInstance().Unmount(mountedPath, fsType, force);
        if (err != ERR_OK) {
            return err;
        }
        LOGI("UnmountVolumeMountPoints: umount fuse data path done volumeId=%{public}s", volumeId.c_str());
        const std::string fuseMountPath = BuildSafeExternalMountPath(uuid);
        if (!fuseMountPath.empty()) {
            err = StorageDaemonAdapter::GetInstance().Unmount(fuseMountPath, FUSE_UMOUNT_FS_TYPE, force);
            if (err != ERR_OK) {
                return err;
            }
        } else {
            LOGW("UnmountVolumeMountPoints: invalid fuse mount suffix, skip volumeId=%{public}s", volumeId.c_str());
        }
        return UsbFuseAdapter::GetInstance().NotifyUsbFuseUmount(volExternal.GetId());
    }
    if (!mountedPath.empty()) {
        return StorageDaemonAdapter::GetInstance().Unmount(mountedPath, fsType, force);
    }
    if (fsType == "mtp" || fsType == "ptp") {
        const std::string mountPath = BuildSafeExternalMountPath(volumeId);
        if (mountPath.empty()) {
            LOGW("UnmountVolumeMountPoints: invalid MTP/PTP mount path volumeId=%{public}s, skip", volumeId.c_str());
            return DiskManagerErrNo::E_OK;
        }
        LOGI("UnmountVolumeMountPoints, fsType=%{public}s, volumeId=%{public}s, mountPath=%{public}s",
             fsType.c_str(), volumeId.c_str(), mountPath.c_str());
        return StorageDaemonAdapter::GetInstance().Unmount(mountPath, fsType, force);
    }
    LOGI("UnmountVolumeMountPoints: empty mountedPath for non-MTP volume=%{public}s, skip", volumeId.c_str());
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::ResolveUnmountForceFlag(const VolumeExternal &volExternal, bool &forceUnmount)
{
    std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
    const auto dit = diskMap_.find(volExternal.GetDiskId());
    if (dit == diskMap_.end() || !dit->second.IsInternalDataDisk()) {
        return DiskManagerErrNo::E_OK;
    }
    forceUnmount = false;
    const std::string queryPath = ResolveQueryUsbIsInUseMountPath(volExternal, true);
    if (queryPath.empty()) {
        LOGE("Unmount: QueryUsbIsInUse path unresolved volumeId=%{public}s", volExternal.GetId().c_str());
        return E_PARAMS_INVALID;
    }
    bool isInUse = false;
    const int32_t queryErr = StorageDaemonAdapter::GetInstance().QueryUsbIsInUse(queryPath, isInUse);
    if (queryErr != ERR_OK) {
        LOGE("Unmount: QueryUsbIsInUse failed mountPath=%{public}s err=%{public}d",
             GetAnonyString(queryPath).c_str(), queryErr);
        return queryErr;
    }
    if (isInUse) {
        LOGE("Unmount: internal data disk in use mountPath=%{public}s volumeId=%{public}s",
             GetAnonyString(queryPath).c_str(), volExternal.GetId().c_str());
        return E_UMOUNT_BUSY;
    }
    return DiskManagerErrNo::E_OK;
}

DiskManager::DiskManager() = default;

DiskManager::~DiskManager() = default;

DiskManager &DiskManager::GetInstance()
{
    static DiskManager instance;
    return instance;
}

int32_t DiskManager::MarkVolumeAbnormal(const std::string &volumeId, AbnormalReason reason)
{
    VolumeExternal volExternal;
    {
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("MarkVolumeAbnormal: volumeId=%{public}s not found", volumeId.c_str());
            return E_NON_EXIST;
        }
        if (it->second.GetState() == VolumeState::DAMAGED) {
            LOGI("MarkVolumeAbnormal: volumeId=%{public}s already DAMAGED, skip republish", volumeId.c_str());
            return E_OK;
        }
        if (it->second.GetState() != VolumeState::UNMOUNTED) {
            LOGE("MarkVolumeAbnormal: volumeId=%{public}s state=%{public}d not allowed", volumeId.c_str(),
                 it->second.GetState());
            return E_VOL_STATE;
        }
        it->second.SetState(VolumeState::DAMAGED);
        volExternal = it->second;
    }
    LOGI("MarkVolumeAbnormal: volumeId=%{public}s reason=%{public}d", volumeId.c_str(),
         static_cast<int32_t>(reason));
    CommonEventPublisher::PublishVolumeAbnormal(volExternal, static_cast<int32_t>(reason));
    return E_OK;
}

int32_t DiskManager::Mount(const std::string &volumeId, const MountParam &mountParam)
{
    IpcDfxScope dfx("DiskManager::Mount", DFX_STAGE_MOUNT, VolumeOpType::MOUNT,
                    VolumeReportInfo().WithVolumeId(volumeId));
    if (system::GetParameter("persist.edm.external_storage_card_disable", "") == "true") {
        LOGW("External disk is prohibited!");
        return dfx.Finish(E_NON_EXIST);
    }

    VolumeExternal volExternal;
    int32_t stateBeforeMount = VolumeState::UNMOUNTED;
    {
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("Volume with id %{public}s not found", volumeId.c_str());
            return dfx.Finish(E_NON_EXIST);
        }
        // DAMAGED 视为 UNMOUNTED 的特殊版本：允许重试挂载，MOUNT_FAILED 型可能恢复成功
        if ((it->second.GetState() != VolumeState::UNMOUNTED) &&
            (it->second.GetState() != VolumeState::FORMAT_FINISH_FAIL) &&
            (it->second.GetState() != VolumeState::DAMAGED)) {
            LOGE("Mount: volumeId=%{public}s state=%{public}d not allowed", volumeId.c_str(),
                 it->second.GetState());
            return dfx.Finish(E_VOL_MOUNT_ERR);
        }
        volExternal = it->second;
        stateBeforeMount = volExternal.GetState();
    }
    std::string devPath = CheckVolId(volumeId);
#ifdef EDM_ADAPTER_ENABLE
    if (EdmAdapter::GetInstance().IsEdmControlMountEnabled(volExternal, mountParam)) {
        LOGI("Mount: EDM intercept enabled, skip mount for volumeId=%{public}s", volumeId.c_str());
        return dfx.Finish(E_OK);
    }
#endif
    if (!devPath.empty() && volumeId.find("vol-crypt-") == 0) {
        MountParam param;
        param.SetReadOnly(volExternal.GetMountFlag());
        return dfx.Finish(MountVolumeByPath(volExternal.GetDiskId(), devPath, param));
    }
    const int32_t mountErr = MountVolumeEntry(volExternal, volumeId, mountParam.GetReadOnly());
    {
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            return dfx.Finish(E_NON_EXIST);
        }
        if (mountErr == DiskManagerErrNo::E_OK &&
            it->second.GetState() != VolumeState::UNMOUNTED &&
            it->second.GetState() != VolumeState::FORMAT_FINISH_FAIL &&
            it->second.GetState() != VolumeState::DAMAGED) {
            LOGE("Mount: volumeId=%{public}s state changed during mount", volumeId.c_str());
            return dfx.Finish(E_VOL_MOUNT_ERR);
        }
        // Mount failure rolls back to the state before mount; REPAIR_FINISH_FAIL keeps its own semantics
        if (mountErr != DiskManagerErrNo::E_OK && volExternal.GetState() == VolumeState::UNMOUNTED) {
            LOGI("Mount: roll back to state before mount, volumeId=%{public}s", volumeId.c_str());
            volExternal.SetState(stateBeforeMount);
        }
        if (mountErr != DiskManagerErrNo::E_OK && it->second.GetState() == VolumeState::MOUNTED) {
            LOGW("Mount: volumeId=%{public}s concurrently mounted, skip writeback", volumeId.c_str());
            return dfx.Finish(mountErr);
        }
        it->second = volExternal;
    }
    return dfx.Finish(mountErr);
}

int32_t DiskManager::MountVolumeEntry(VolumeExternal &volExternal, const std::string &volumeId, bool readOnly)
{
    std::string fsUuid;
    int32_t uuidErr = EnsureFsUuidReady(volExternal, fsUuid);
    const std::string fsType = volExternal.GetFsTypeString();
    if (uuidErr != DiskManagerErrNo::E_OK) {
        volExternal.SetState(VolumeState::UNMOUNTED);
        return uuidErr;
    }

    if (ComputeVolumeMountPolicy(volExternal.GetDiskId(), fsType).useVoldataPath) {
        volExternal.SetState(CHECKING);
        SetVolumeStateLocked(volumeId, CHECKING);
        CommonEventPublisher::PublishVolumeResult(CHECKING, volExternal);
        int32_t checkErr = StorageDaemonAdapter::GetInstance().Check("/dev/block/" + volExternal.GetId(), fsType,
            true);
        if (checkErr != ERR_OK) {
            LOGE("Mount: Check failed volId=%{public}s err=%{public}d", volumeId.c_str(), checkErr);
            volExternal.SetState(REPAIR_FINISH_FAIL);
            SetVolumeStateLocked(volumeId, REPAIR_FINISH_FAIL);
            CommonEventPublisher::PublishVolumeResult(REPAIR_FINISH_FAIL, volExternal);
            return checkErr;
        }
        CommonEventPublisher::PublishVolumeResult(REPAIR_FINISH_SUCCESS, volExternal);
        volExternal.SetState(UNMOUNTED);
        SetVolumeStateLocked(volumeId, UNMOUNTED);
    }

    int32_t mountErr = MountVolumeFilesystem(volExternal, fsType, fsUuid, readOnly);
    if (mountErr != DiskManagerErrNo::E_OK) {
        volExternal.SetState(VolumeState::UNMOUNTED);
    }
    return mountErr;
}

std::string DiskManager::BuildMountDataPath(const MountDataPathParams &params)
{
    if (params.policy.useVoldataPath) {
        return ResolveVoldataMountPath(params.volExternal, params.fsUuid, params.voldataMappingCreated);
    }
    if (params.policy.useDvrPath) {
        return std::string(EXTERNAL_DVR_ROOT) + params.fsUuid;
    }
    if (params.policy.useFuseData) {
        return std::string(EXTERNAL_FUSE_DATA_ROOT) + params.fsUuid;
    }
    return std::string(EXTERNAL_MOUNT_ROOT) + params.fsUuid;
}

int32_t DiskManager::MountVolumeSetPath(VolumeExternal &volExternal, std::string& dataMountPath)
{
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    const auto it = volumeMap_.find(volExternal.GetId());
    if (it == volumeMap_.end()) {
        return E_NON_EXIST;
    }

    it->second.SetPath(dataMountPath);
    return ERR_OK;
}

int32_t DiskManager::ExecuteVolumeDataMount(VolumeExternal &volExternal,
                                            const std::string &fsType,
                                            MountDataPathParams &params)
{
    uint64_t mountFlag = ReadPersistUsbReadonlyMountFlagBits(params.policy.useFuseData);
    // MDM精细化管控：readOnly=true时强制只读挂载
    if (params.readOnly) {
        mountFlag |= static_cast<uint64_t>(MS_RDONLY);
    }
    if ((fsType == "hmfs" || fsType == "f2fs") && (volExternal.GetUserData() || !params.policy.useVoldataPath)) {
        mountFlag = HMFS_FLAG;
    }
    const std::string mountData = BuildMountDataOptions(params.policy.useVoldataPath);
    int32_t err = StorageDaemonAdapter::GetInstance().Mount("/dev/block/" + volExternal.GetId(),
                                                            params.dataMountPath, fsType, mountFlag, mountData);
    if (err != ERR_OK) {
        LOGE("MountFs vol %{public}s err=%{public}d", volExternal.GetId().c_str(), err);
        if (params.policy.useVoldataPath && params.voldataMappingCreated != nullptr && *params.voldataMappingCreated) {
            (void)VoldataUuidStore::GetInstance().RemoveByFsUuid(params.fsUuid);
        }
        if (params.fuseMounted) {
            (void)RollbackFuseMount(volExternal.GetId(), params.fsUuid);
        }
        volExternal.SetState(VolumeState::UNMOUNTED);
        return err;
    }
    volExternal.SetPath(params.dataMountPath);
    volExternal.SetState(MOUNTED);
    err = MountVolumeSetPath(volExternal, params.dataMountPath);
    if (err != ERR_OK) {
        LOGE("MountVolumeSetPath failed vol=%{public}s err=%{public}d", volExternal.GetId().c_str(), err);
        (void)StorageDaemonAdapter::GetInstance().Unmount(params.dataMountPath, fsType, true);
        if (params.policy.useVoldataPath && params.voldataMappingCreated != nullptr && *params.voldataMappingCreated) {
            (void)VoldataUuidStore::GetInstance().RemoveByFsUuid(params.fsUuid);
        }
        if (params.fuseMounted) {
            (void)RollbackFuseMount(volExternal.GetId(), params.fsUuid);
        }
        volExternal.SetState(VolumeState::UNMOUNTED);
        return err;
    }

    if (params.diskFlag == DATA_DISK_SSD || params.diskFlag == DATA_DISK_HDD) {
        PcEncryptionAdapter::GetInstance().NotifyVolumeMounted(
            volExternal.GetDiskId(), volExternal.GetId(), params.dataMountPath);
    }
    volExternal.SetFlags(params.diskFlag);
    ApplyDefaultVolumeDescriptionIfUnset(volExternal, params.diskFlag);
    CommonEventPublisher::PublishVolumeChange(MOUNTED, volExternal);
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::MountVolumeFilesystem(VolumeExternal &volExternal,
                                           const std::string &fsType,
                                           const std::string &fsUuid,
                                           bool readOnly)
{
    const VolumeMountPolicy policy = ComputeVolumeMountPolicy(volExternal.GetDiskId(), fsType);

    MountDataPathParams params {volExternal, fsUuid, policy, nullptr};
    params.readOnly = readOnly;
    int32_t fuseErr = MountUsbFuseIfNeeded(volExternal.GetId(), fsType, fsUuid, policy.useFuseData,
                                           &params.fuseMounted);
    if (fuseErr != DiskManagerErrNo::E_OK) {
        return fuseErr;
    }

    bool voldataMappingCreated = false;
    params.voldataMappingCreated = &voldataMappingCreated;
    params.dataMountPath = BuildMountDataPath(params);
    if (params.dataMountPath.empty()) {
        LOGE("MountVolumeFilesystem: build data path failed vol=%{public}s", volExternal.GetId().c_str());
        if (params.fuseMounted) {
            (void)RollbackFuseMount(volExternal.GetId(), fsUuid);
        }
        volExternal.SetState(VolumeState::UNMOUNTED);
        return DiskManagerErrNo::DISK_MGR_ERR;
    }

    {
        std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
        params.diskFlag = ResolveVolumeFlagsUnlocked(volExternal.GetDiskId());
    }

    return ExecuteVolumeDataMount(volExternal, fsType, params);
}

int32_t DiskManager::ResolveVolumeFlagsUnlocked(const std::string &diskId) const
{
    const auto dit = diskMap_.find(diskId);
    if (dit != diskMap_.end()) {
        const int32_t diskType = dit->second.GetDiskType();
        if (diskType != static_cast<int32_t>(DISK_TYPE_UNKNOWN)) {
            return diskType;
        }
    }
    return USB_FLAG;
}

int32_t DiskManager::Unmount(const std::string &volumeId)
{
    IpcDfxScope dfx("DiskManager::Unmount", DFX_STAGE_UNMOUNT, VolumeOpType::UNMOUNT,
                    VolumeReportInfo().WithVolumeId(volumeId));
    VolumeExternal volExternal;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("Volume with id %{public}s not found", volumeId.c_str());
            return dfx.Finish(E_NON_EXIST);
        }
        const int32_t state = it->second.GetState();
        if (state == VolumeState::DAMAGED) {
            // DAMAGED 卷无挂载点，卸载幂等成功，避免阻塞上层分区前置卸载流程
            LOGI("Unmount: damaged volume %{public}s has nothing to unmount, return ok", volumeId.c_str());
            return dfx.Finish(DiskManagerErrNo::E_OK);
        }
        if (state != VolumeState::MOUNTED) {
            LOGE("Unmount: volumeId=%{public}s state=%{public}d not allowed", volumeId.c_str(), state);
            return dfx.Finish(E_VOL_UMOUNT_ERR);
        }
        volExternal = it->second;
    }
    return dfx.Finish(DoUnmountVolume(volExternal, false));
}

int32_t DiskManager::ForceUnmount(const std::string &volumeId)
{
    IpcDfxScope dfx("DiskManager::ForceUnmount", DFX_STAGE_UNMOUNT, VolumeOpType::UNMOUNT,
                    VolumeReportInfo().WithVolumeId(volumeId));
    VolumeExternal volExternal;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("ForceUnmount: volume with id %{public}s not found", volumeId.c_str());
            return dfx.Finish(E_NON_EXIST);
        }
        volExternal = it->second;
    }
    return dfx.Finish(DoUnmountVolume(volExternal, true));
}

int32_t DiskManager::DoUnmountVolume(VolumeExternal &volExternal, bool forceUnmount)
{
    SaveVolumeFreeSize(volExternal);
    const int32_t previousState = NotifyVolumeEjecting(volExternal.GetId(), volExternal);

    bool isInternalDataDisk = false;
    {
        std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
        const auto dit = diskMap_.find(volExternal.GetDiskId());
        isInternalDataDisk = dit != diskMap_.end() && dit->second.IsInternalDataDisk();
    }
    if (isInternalDataDisk) {
        LOGI("Unmount: wait 1s after eject for data disk volumeId=%{public}s", volExternal.GetId().c_str());
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    const int32_t prepErr = ResolveUnmountForceFlag(volExternal, forceUnmount);
    if (prepErr != DiskManagerErrNo::E_OK) {
        (void)NotifyVolumeEjecting(volExternal.GetId(), volExternal, "umountFail");
        RestoreVolumeState(volExternal.GetId(), volExternal, previousState);
        return prepErr;
    }

    const int32_t err = UnmountVolumeMountPoints(volExternal, forceUnmount);
    if (err != ERR_OK) {
        LOGE("Unmount vol %{public}s err=%{public}d", volExternal.GetId().c_str(), err);
        (void)NotifyVolumeEjecting(volExternal.GetId(), volExternal, "umountFail");
        RestoreVolumeState(volExternal.GetId(), volExternal, previousState);
        return err;
    }

    VolumeExternal updated = volExternal;
    updated.SetPath("");
    updated.SetState(UNMOUNTED);
    CommonEventPublisher::PublishVolumeChange(UNMOUNTED, updated);

    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    const auto it = volumeMap_.find(volExternal.GetId());
    if (it == volumeMap_.end()) {
        return E_NON_EXIST;
    }
    const int32_t fsType = updated.GetFsType();
    if (fsType == FsType::MTP || fsType == FsType::PTP) {
        volumeMap_.erase(it);
    } else {
        it->second.SetPath("");
        it->second.SetState(UNMOUNTED);
    }
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::Format(const std::string &volumeId, const std::string &fsType)
{
    IpcDfxScope dfx("DiskManager::Format", DFX_STAGE_FORMAT, VolumeOpType::FORMAT,
                    VolumeReportInfo().WithVolumeId(volumeId).WithFsType(fsType));
    std::string blockVolId;
    std::string diskId;
    std::string oldFsUuid;
    std::string partitionType;
    int32_t partitionNum = 0;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("Volume with id %{public}s not found", volumeId.c_str());
            return dfx.Finish(E_NON_EXIST);
        }
        if (it->second.GetFsType() == FsType::MTP) {
            LOGE("MTP device not support to format.");
            return dfx.Finish(E_NOT_SUPPORT);
        }
        if (IsDiskSupported(it->second.GetDiskId()) != E_OK) {
            LOGE("Not support file system, volumeId=%{public}s", volumeId.c_str());
            return dfx.Finish(E_NOT_SUPPORT);
        }
        // DAMAGED 卷允许经 Format 恢复（UNMOUNTED/FORMAT_FINISH_FAIL/DAMAGED 白名单），其余状态仍拒绝
        if (it->second.GetState() != VolumeState::UNMOUNTED &&
            it->second.GetState() != VolumeState::FORMAT_FINISH_FAIL &&
            it->second.GetState() != VolumeState::DAMAGED) {
            LOGE("Format: volumeId=%{public}s state=%{public}d not unmounted/damaged",
                 volumeId.c_str(), it->second.GetState());
            return dfx.Finish(E_VOL_STATE);
        }
        blockVolId = it->second.GetId();
        diskId = it->second.GetDiskId();
        oldFsUuid = it->second.GetUuid();
        partitionNum = it->second.GetPartitionNum();
    }
    {
        std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
        const auto dit = diskMap_.find(diskId);
        if (dit != diskMap_.end()) {
            partitionType = dit->second.GetPartitionType();
        } else {
            LOGW("Format: disk %{public}s not found, partitionType unavailable", diskId.c_str());
        }
    }
    std::string devPath = CheckVolId(volumeId);
    if (devPath.empty()) {
        return dfx.Finish(E_NON_EXIST);
    }
    int32_t err = StorageDaemonAdapter::GetInstance().FormatVolume(devPath, fsType, "/dev/block/" + diskId,
                                                                   partitionType, partitionNum);
    if (err != ERR_OK) {
        LOGE("Format vol %{public}s err=%{public}d", blockVolId.c_str(), err);
        PublishFormatFailEvent(volumeId);
        return dfx.Finish(err);
    }
    return dfx.Finish(UpdateVolumeAfterFormat(volumeId, fsType, diskId, oldFsUuid, devPath));
}

int32_t DiskManager::TryToFix(const std::string &volumeId)
{
    VolumeExternal volExternal;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("TryToFix: volumeId=%{public}s not found", volumeId.c_str());
            return E_NON_EXIST;
        }
        volExternal = it->second;
    }

    if (volExternal.GetState() == VolumeState::MOUNTED) {
        const int32_t previousState = NotifyVolumeEjecting(volumeId, volExternal);
        const int32_t umErr = UnmountVolumeMountPoints(volExternal, true);
        if (umErr != ERR_OK) {
            LOGE("TryToFix: Unmount failed volumeId=%{public}s err=%{public}d", volumeId.c_str(), umErr);
            RestoreVolumeState(volumeId, volExternal, previousState);
            return umErr;
        }
        volExternal.SetPath("");
        volExternal.SetState(UNMOUNTED);
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it != volumeMap_.end()) {
            it->second.SetPath("");
            it->second.SetState(UNMOUNTED);
        }
    }

    int32_t rcErr = RepairAndCheckVolume(volExternal, volumeId);
    if (rcErr != E_OK) {
        return rcErr;
    }

    const int32_t mountErr = MountVolumeEntry(volExternal, volumeId);
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    const auto it = volumeMap_.find(volumeId);
    if (it == volumeMap_.end()) {
        return E_NON_EXIST;
    }
    it->second = volExternal;
    return mountErr;
}

int32_t DiskManager::SetVolumeDescription(const std::string &fsUuid, const std::string &description)
{
    VolumeReportInfo info;
    info.fsUuid = fsUuid;
    info.extra = "descLen=" + std::to_string(description.size());
    IpcDfxScope dfx("DiskManager::SetVolumeDescription", DFX_STAGE_SET_VOLUME_DESCRIPTION,
                    VolumeOpType::SET_VOLUME_DESCRIPTION, info);
    std::string blockVolId;
    std::string fsTypeStr;
    std::string diskId;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        VolumeExternal volExternal;
        if (LookupVolumeByUuidUnlocked(fsUuid, volExternal) != E_OK) {
            LOGE("Volume with id %{public}s not found", GetAnonyString(fsUuid).c_str());
            return dfx.Finish(E_NON_EXIST);
        }
        // DAMAGED 视为 UNMOUNTED 的特殊版本：允许修改卷标（label 工具直写元数据区，不依赖挂载）；
        // fsType 能力校验由下方 LABEL_SUPPORTED_FS_TYPES 白名单承担
        if (volExternal.GetState() != VolumeState::UNMOUNTED &&
            volExternal.GetState() != VolumeState::DAMAGED) {
            LOGE("SetVolumeDescription state=%{public}d not unmounted", volExternal.GetState());
            return dfx.Finish(E_VOL_STATE);
        }
        blockVolId = volExternal.GetId();
        fsTypeStr = volExternal.GetFsTypeString();
        diskId = volExternal.GetDiskId();
    }

    if (description.empty() || description.size() > VOLUME_DESCRIPTION_MAX_LEN) {
        LOGE("SetVolumeDescription: description empty or exceeds %{public}zu", VOLUME_DESCRIPTION_MAX_LEN);
        return dfx.Finish(E_PARAMS_INVALID);
    }

    if (IsDiskSupported(diskId) != E_OK) {
        LOGE("SetVolumeDescription: disk not support, diskId=%{public}s", diskId.c_str());
        return dfx.Finish(E_NOT_SUPPORT);
    }

    if (LABEL_SUPPORTED_FS_TYPES.count(fsTypeStr) == 0) {
        LOGE("SetVolumeDescription: fsType not support, fsType=%{public}s", fsTypeStr.c_str());
        return dfx.Finish(E_NOT_SUPPORT);
    }
    std::string devPath = CheckVolId(blockVolId);
    if (devPath.empty()) {
        return dfx.Finish(E_NON_EXIST);
    }
    const int32_t err =
        StorageDaemonAdapter::GetInstance().SetLabel(devPath, fsTypeStr, description);
    if (err != ERR_OK) {
        LOGE("SetLabel vol %{public}s err=%{public}d", blockVolId.c_str(), err);
        return dfx.Finish(err);
    }

    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    const auto it = volumeMap_.find(blockVolId);
    if (it == volumeMap_.end()) {
        return dfx.Finish(E_NON_EXIST);
    }
    it->second.SetDescription(description);
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

int32_t DiskManager::PurgeVolumesForDisk(const std::string &diskId)
{
    if (!HasDisk(diskId)) {
        return E_DISK_NOT_FOUND;
    }

    std::vector<std::string> volIds;
    std::vector<std::string> fsUuids;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        for (const auto &kv : volumeMap_) {
            if (kv.second.GetDiskId() != diskId) {
                continue;
            }
            volIds.push_back(kv.first);
            const std::string &fsUuid = kv.second.GetUuid();
            if (IsUuidValid(fsUuid)) {
                fsUuids.push_back(fsUuid);
            } else if (!fsUuid.empty()) {
                LOGW("PurgeVolumesForDisk skip invalid fsUuid volId=%{public}s diskId=%{public}s",
                     kv.first.c_str(), diskId.c_str());
            }
        }
    }

    Disk disk;
    bool isInternalDataDisk = (GetDiskById(diskId, disk) == E_OK && disk.IsInternalDataDisk());
    {
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        for (const std::string &volId : volIds) {
            if (isInternalDataDisk) {
                PcEncryptionAdapter::GetInstance().NotifyVolumeFormatted(diskId, volId);
            }
            volumeMap_.erase(volId);
        }
    }

    int32_t ret = DiskManagerErrNo::E_OK;
    for (const std::string &fsUuid : fsUuids) {
        const int32_t removeRet = VoldataUuidStore::GetInstance().RemoveByFsUuid(fsUuid);
        if (removeRet != DiskManagerErrNo::E_OK) {
            LOGE("PurgeVolumesForDisk RemoveByFsUuid failed diskId=%{public}s uuid=%{public}s ret=%{public}d",
                 diskId.c_str(), GetAnonyString(fsUuid).c_str(), removeRet);
            ret = removeRet;
        }
    }
    LOGI("PurgeVolumesForDisk diskId=%{public}s volumes=%{public}zu voldataRemoved=%{public}zu", diskId.c_str(),
         volIds.size(), fsUuids.size());
    return ret;
}

void DiskManager::AddPartitioningDisk(const std::string &diskId)
{
    std::lock_guard<std::mutex> lock(partitionLock_);
    partitioningDiskIds_.insert(diskId);
}

void DiskManager::RemovePartitioningDisk(const std::string &diskId)
{
    std::lock_guard<std::mutex> lock(partitionLock_);
    partitioningDiskIds_.erase(diskId);
}

void DiskManager::NotifyPartitionDone(const std::string &diskId)
{
    std::lock_guard<std::mutex> lock(partitionLock_);
    if (partitionDoneMap_.find(diskId) == partitionDoneMap_.end()) {
        return;
    }
    partitionDoneMap_[diskId] = true;
    partitionCv_.notify_all();
}

void DiskManager::WaitForPartitionDone(const std::string &diskId, int32_t timeoutMs)
{
    std::unique_lock<std::mutex> lock(partitionLock_);
    partitionDoneMap_[diskId] = false;
    auto deadline = std::chrono::system_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!partitionDoneMap_[diskId]) {
        if (partitionCv_.wait_until(lock, deadline) == std::cv_status::timeout) {
            LOGE("WaitForPartitionDone timeout diskId=%{public}s timeoutMs=%{public}d", diskId.c_str(), timeoutMs);
            break;
        }
    }
    partitionDoneMap_.erase(diskId);
}

bool DiskManager::IsPartitioning(const std::string &diskId) const
{
    std::lock_guard<std::mutex> lock(partitionLock_);
    return partitioningDiskIds_.find(diskId) != partitioningDiskIds_.end();
}

int32_t DiskManager::Partition(const std::string &diskId, int32_t type)
{
    (void)type;
    int32_t ret = IsDiskSupported(diskId);
    if (ret != E_OK) {
        LOGE("Partition failed, not support diskId=%{public}s, ret=%{public}d", diskId.c_str(), ret);
        return ret;
    }
    if (IsDiskNotReady(diskId)) {
        LOGE("Partition failed, disk has mounted volume, diskId=%{public}s", diskId.c_str());
        return E_VOL_STATE;
    }

    AddPartitioningDisk(diskId);
    skipNotifyFormatted_.store(true);
    ret = PurgeVolumesForDisk(diskId);
    if (ret != E_OK) {
        skipNotifyFormatted_.store(false);
        RemovePartitioningDisk(diskId);
        LOGE("Partition failed, purge volumes diskId=%{public}s ret=%{public}d", diskId.c_str(), ret);
        return ret;
    }

    static constexpr const char *partitionFsType = "hmfs";
    const std::string diskPath = NormalizeDiskBlockPath(diskId);
    ret = StorageDaemonAdapter::GetInstance().Partition(diskPath, partitionFsType);
    if (ret != E_OK) {
        skipNotifyFormatted_.store(false);
        RemovePartitioningDisk(diskId);
        LOGE("Partition storage_daemon failed diskId=%{public}s ret=%{public}d", diskId.c_str(), ret);
        return ret;
    }

    ret = UeventBootstrap::RediscoverDiskVolumes(diskId);
    skipNotifyFormatted_.store(false);
    RemovePartitioningDisk(diskId);
    if (ret != E_OK) {
        LOGE("Partition RediscoverDiskVolumes failed diskId=%{public}s ret=%{public}d", diskId.c_str(), ret);
        return ret;
    }
    LOGI("Partition success diskId=%{public}s", diskId.c_str());
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::OnDiskCreated(const Disk &disk)
{
    Disk diskToStore = disk;
    std::unique_lock<std::shared_mutex> diskWriteLock(diskMapMutex_);
    if (diskMap_.find(diskToStore.GetDiskId()) != diskMap_.end()) {
        LOGE("DiskManagerService::OnDiskCreated the disk %{public}s already exists",
             diskToStore.GetDiskId().c_str());
        return DiskManagerErrNo::E_DISK_HAS_EXIST;
    }
    diskMap_.insert(make_pair(diskToStore.GetDiskId(), diskToStore));
    LOGW("DiskManagerService::OnDiskCreated successfully recorded disk %{public}s",
         diskToStore.GetDiskId().c_str());
    return DiskManagerErrNo::E_OK;
}

bool DiskManager::HasDisk(const std::string &diskId)
{
    std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
    return diskMap_.find(diskId) != diskMap_.end();
}

bool DiskManager::HasManagedResources() const
{
    std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
    std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
    LOGW("HasManagedResources: diskCount=%{public}zu volumeCount=%{public}zu",
         diskMap_.size(), volumeMap_.size());
    for (const auto &item : diskMap_) {
        const Disk &disk = item.second;
        LOGW("HasManagedResources: diskId=%{public}s, diskType=%{public}d, sizeBytes=%{public}lld"
             ", devName=%{public}s, volumeCount=%{public}zu",
             item.first.c_str(), disk.GetDiskType(), static_cast<long long>(disk.GetSizeBytes()),
             disk.GetDevName().c_str(), disk.GetVolumeIds().size());
    }
    for (const auto &item : volumeMap_) {
        const VolumeExternal &vol = item.second;
        LOGW("HasManagedResources: volumeId=%{public}s, state=%{public}d, fsType=%{public}s, path=%{public}s,"
             " uuid=%{public}s",
             item.first.c_str(), vol.GetState(), vol.GetFsTypeString().c_str(),
             GetAnonyString(vol.GetPath()).c_str(), GetAnonyString(vol.GetUuid()).c_str());
    }
    return !diskMap_.empty() || !volumeMap_.empty();
}

int32_t DiskManager::OnDiskDestroyed(const std::string &diskId)
{
    std::unique_lock<std::shared_mutex> diskWriteLock(diskMapMutex_);
    if (diskMap_.find(diskId) == diskMap_.end()) {
        LOGE("DiskManager::OnDiskDestroyed the disk %{public}s doesn't exist", diskId.c_str());
        return E_DISK_NOT_FOUND;
    }
    diskMap_.erase(diskId);
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::OnVolumeCreated(const VolumeExternal &volExternal)
{
    VolumeExternal vol = volExternal;
    {
        std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
        vol.SetFlags(ResolveVolumeFlagsUnlocked(volExternal.GetDiskId()));
        ApplyDefaultVolumeDescriptionIfUnset(vol, vol.GetFlags());
    }
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    volumeMap_.insert(make_pair(vol.GetId(), vol));
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::OnVolumeDestroyed(const std::string &volumeId)
{
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    if (volumeMap_.find(volumeId) == volumeMap_.end()) {
        LOGE("DiskManager::OnVolumeDestroyed the vol %{public}s doesn't exist", volumeId.c_str());
        return E_NON_EXIST;
    }
    volumeMap_.erase(volumeId);
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::ReplacePartitionsForDisk(const std::string &diskId, const std::vector<PartitionRecord> &partitions)
{
    (void)diskId;
    (void)partitions;
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetAllDisks(std::vector<Disk> &out)
{
    std::vector<Disk> snaps;
    {
        std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        for (auto &kv : diskMap_) {
            snaps.push_back(kv.second);
        }
        for (auto &disk : snaps) {
            AttachVolumeIdsToDisk(volumeMap_, disk);
            if (disk.GetDiskType() == DATA_DISK_SSD || disk.GetDiskType() == DATA_DISK_HDD) {
                QueryAndAppendEncryptionStatusUnlocked(disk);
            }
        }
    }
    out = std::move(snaps);
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetDiskById(const std::string &diskId, Disk &out)
{
    std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
    std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
    if (diskMap_.find(diskId) == diskMap_.end()) {
        LOGE("DiskManager::GetDiskById id %{public}s not exists", diskId.c_str());
        return E_NON_EXIST;
    }
    out = diskMap_[diskId];
    AttachVolumeIdsToDisk(volumeMap_, out);

    if (out.GetDiskType() == DATA_DISK_SSD || out.GetDiskType() == DATA_DISK_HDD) {
        QueryAndAppendEncryptionStatusUnlocked(out);
    }

    return DiskManagerErrNo::E_OK;
}

#ifdef CDC_STORAGE
int32_t DiskManager::GetDiskTypeById(const std::string &diskId, int32_t &diskType)
{
    std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
    auto it = diskMap_.find(diskId);
    if (it == diskMap_.end()) {
        return E_NON_EXIST;
    }
    diskType = it->second.GetDiskType();
    return DiskManagerErrNo::E_OK;
}
#endif

int32_t DiskManager::UpdateDisk(const Disk &disk)
{
    std::unique_lock<std::shared_mutex> diskWriteLock(diskMapMutex_);
    auto it = diskMap_.find(disk.GetDiskId());
    if (it == diskMap_.end()) {
        LOGE("DiskManager::UpdateDisk id %{public}s not exists", disk.GetDiskId().c_str());
        return E_NON_EXIST;
    }
    it->second = disk;
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetAllVolumes(std::vector<VolumeExternal> &out)
{
    std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
    std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
    std::shared_lock<std::shared_mutex> oddLock(oddMutex_, std::try_to_lock);
    const bool isOddBusy = !oddLock.owns_lock();
    std::string busyCallerBundle;
    int32_t busyCallerUserId = 0;
    if (isOddBusy) {
        GetOddBusyCallerInfo(busyCallerBundle, busyCallerUserId);
    }
    std::vector<VolumeExternal> result;
    std::vector<std::string> dvdDiskIds;
    for (auto it = volumeMap_.begin(); it != volumeMap_.end(); ++it) {
        VolumeExternal volExternal = it->second;
        if (volExternal.GetFsType() == UDF || volExternal.GetFsType() == ISO9660) {
            dvdDiskIds.push_back(volExternal.GetDiskId());
            ApplyOddBusyInfo(volExternal, isOddBusy, busyCallerBundle, busyCallerUserId);
        }
        result.push_back(volExternal);
    }

    for (auto it = diskMap_.begin(); it != diskMap_.end(); ++it) {
        const Disk &disk = it->second;
        if (disk.GetDiskType() != CD_FLAG) {
            continue;
        }
        auto iter = std::find(dvdDiskIds.begin(), dvdDiskIds.end(), disk.GetDiskId());
        if (iter != dvdDiskIds.end()) {
            LOGE("This disk has real volume, diskId: %{public}s", disk.GetDiskId().c_str());
            continue;
        }
        VolumeCore core("0", CD_FLAG, disk.GetDiskId(), MOUNTED, "udf", disk.GetExtraInfo());
        VolumeExternal volExternal(core);
        volExternal.SetFsType(volExternal.GetFsTypeByStr("udf"));
        ApplyOddBusyInfo(volExternal, isOddBusy, busyCallerBundle, busyCallerUserId);
        std::string discType = GetDriverType(disk.GetExtraInfo());
        volExternal.SetDescription(discType.empty() ? "DVD RW" : discType);
        result.push_back(volExternal);
    }
    out = result;
    LOGI("GetAllVolumes - Found %{public}zu volumes:", out.size());
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetExternalDiskInfos(std::vector<ExternalDiskInfo> &out)
{
    std::vector<ExternalDiskInfo> result;
    {
        std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        for (const auto &kv : diskMap_) {
            const Disk &disk = kv.second;
            if (disk.IsInternalDataDisk()) {
                continue;
            }
            ExternalDiskInfo info;
            info.SetDiskId(disk.GetDiskId());
            info.SetDiskType(disk.GetDiskType());
            info.SetVendorId(disk.GetVendorId());
            info.SetProductId(disk.GetProductId());
            std::vector<std::string> volIds;
            for (const auto &volKv : volumeMap_) {
                if (volKv.second.GetDiskId() == disk.GetDiskId()) {
                    volIds.push_back(volKv.second.GetId());
                }
            }
            info.SetVolumeIds(std::move(volIds));
            result.push_back(std::move(info));
        }
    }
    out = std::move(result);
    LOGI("GetExternalDiskInfos - Found %{public}zu external disks", out.size());
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetExternalVolumeInfos(std::vector<ExternalVolumeInfo> &out)
{
    std::vector<ExternalVolumeInfo> result;
    std::set<std::string> externalDiskIds;
    {
        std::shared_lock<std::shared_mutex> diskReadLock(diskMapMutex_);
        for (const auto &kv : diskMap_) {
            if (!kv.second.IsInternalDataDisk()) {
                externalDiskIds.insert(kv.second.GetDiskId());
            }
        }
    }
    std::vector<VolumeExternal> candidates;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        for (const auto &kv : volumeMap_) {
            if (externalDiskIds.find(kv.second.GetDiskId()) != externalDiskIds.end()) {
                candidates.push_back(kv.second);
            }
        }
    }
    for (const auto &vol : candidates) {
        ExternalVolumeInfo info;
        info.SetVolumeId(vol.GetId());
        info.SetUuid(vol.GetUuid());
        info.SetDiskId(vol.GetDiskId());
        info.SetDescription(vol.GetDescription());
        info.SetPath(vol.GetPath());
        info.SetFsType(vol.GetFsTypeString());
        info.SetState(MapToPublicVolumeState(vol.GetState()));
        int64_t totalSize = 0;
        int64_t freeSize = 0;
        if (info.GetState() == VolumeState::MOUNTED) {
            GetTotalSizeOfVolume(vol.GetUuid(), totalSize);
            GetFreeSizeOfVolume(vol.GetUuid(), freeSize);
        }
        info.SetTotalSize(totalSize);
        info.SetFreeSize(freeSize);
        result.push_back(std::move(info));
    }
    out = std::move(result);
    LOGI("GetExternalVolumeInfos - Found %{public}zu external volumes", out.size());
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetVolumeById(const std::string &volumeId, VolumeExternal &out)
{
    std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
    auto it = volumeMap_.find(volumeId);
    if (it == volumeMap_.end()) {
        return E_NON_EXIST;
    }
    LOGI("VolumeManagerService::GetVolumeById volumeid %{public}s exists", volumeId.c_str());
    out = it->second;
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetVolumeByUuid(const std::string &fsUuid, VolumeExternal &out)
{
    std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
    return LookupVolumeByUuidUnlocked(fsUuid, out);
}

int32_t DiskManager::UpdateVolumeMetadata(const std::string &volumeId,
                                          const std::string &fsUuid,
                                          const std::string &fsTypeStr,
                                          const std::string &description)
{
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    auto it = volumeMap_.find(volumeId);
    if (it == volumeMap_.end()) {
        LOGE("Volume with id %{public}s not found", volumeId.c_str());
        return E_NON_EXIST;
    }
    VolumeExternal &volExternal = it->second;
    const std::string resolvedUuid = DedupFsUuidUnlocked(volumeId, fsUuid);
    volExternal.SetFsUuid(resolvedUuid);
    volExternal.SetFsType(volExternal.GetFsTypeByStr(fsTypeStr));
    if (!description.empty()) {
        volExternal.SetDescription(description);
    }
    LOGI("Updated metadata for volume %{public}s: uuid=%{public}s, fsType=%{public}d, description=%{public}s",
         volumeId.c_str(), GetAnonyString(resolvedUuid).c_str(),
         volExternal.GetFsType(), GetAnonyString(description).c_str());
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::SetVolumeDiscState(const std::string &volumeId, CdromState discState)
{
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    auto it = volumeMap_.find(volumeId);
    if (it == volumeMap_.end()) {
        LOGE("SetVolumeDiscState: volume %{public}s not found", volumeId.c_str());
        return E_NON_EXIST;
    }
    VolumeExternal &volExternal = it->second;
    const std::string &extraInfo = volExternal.GetExtraInfo();
    json root = extraInfo.empty() ? json::object() : json::parse(extraInfo, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        root = json::object();
    }
    if (!root.contains("ODD_INFO") || !root["ODD_INFO"].is_object()) {
        root["ODD_INFO"] = json::object();
    }
    root["ODD_INFO"]["DISC_STATE"] = static_cast<int32_t>(discState);
    volExternal.SetExtraInfo(root.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    LOGI("SetVolumeDiscState: volumeId=%{public}s discState=%{public}d", volumeId.c_str(),
         static_cast<int32_t>(discState));
    return DiskManagerErrNo::E_OK;
}

#ifdef CDC_STORAGE
namespace {
constexpr uint32_t STATVFS_IO_TIMEOUT_S = 5U;

int32_t StatvfsTimed(const std::string &path, int32_t diskType, const std::string &caller, struct statvfs &diskInfo)
{
    int ret = 0;
    UsbHubPort port = UsbHubCtl::GetPortByDiskType(diskType);
    if (port != UsbHubPort::UNKNOWN) {
        using StatvfsResult = std::pair<int, struct statvfs>;
        StatvfsResult statResult {};
        if (!UsbHubCtl::RunWithIoTimeout(
            [path]() -> StatvfsResult {
                struct statvfs info {};
                int res = statvfs(path.c_str(), &info);
                return {res, info};
            },
            STATVFS_IO_TIMEOUT_S, port, caller + " statvfs", statResult)) {
            LOGE("%{public}s statvfs timeout, path=%{public}s", caller.c_str(), GetAnonyString(path).c_str());
            return DiskManagerErrNo::E_STATVFS;
        }
        ret = statResult.first;
        diskInfo = statResult.second;
    } else {
        ret = statvfs(path.c_str(), &diskInfo);
    }
    return ret;
}
} // namespace
#endif

int32_t DiskManager::GetFreeSizeOfVolume(const std::string &volumeUuid, int64_t &freeSize)
{
    freeSize = 0;
    std::string path;
    std::string fsType;
    std::string blockVolId;
    std::string extraInfo;
    int32_t diskType = DISK_TYPE_UNKNOWN;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        VolumeExternal vol;
        if (LookupVolumeByUuidUnlocked(volumeUuid, vol) != DiskManagerErrNo::E_OK) {
            return DiskManagerErrNo::E_NON_EXIST;
        }
        path = vol.GetPath();
        fsType = vol.GetFsTypeString();
        blockVolId = vol.GetId();
        extraInfo = vol.GetExtraInfo();
        diskType = vol.GetFlags();
        LOGI("GetFreeSizeOfVolume path is %{public}s", path.c_str());
    }
    if (path.empty()) {
        return DiskManagerErrNo::E_NON_EXIST;
    }
    struct statvfs diskInfo {};
#ifdef CDC_STORAGE
    const int ret = StatvfsTimed(path, diskType, "DiskManager::GetFreeSizeOfVolume", diskInfo);
#else
    const int ret = statvfs(path.c_str(), &diskInfo);
#endif
    LOGI("GetFreeSizeOfVolume statvfs ret=%{public}d", ret);
    if (ret != 0) {
        return DiskManagerErrNo::E_STATVFS;
    }
    if (IsOddFsType(fsType)) {
        return GetOddFreeSize(extraInfo, blockVolId, diskInfo, freeSize);
    }
    freeSize = static_cast<int64_t>(diskInfo.f_bsize) * static_cast<int64_t>(diskInfo.f_bfree);
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetOddFreeSize(const std::string &extraInfo, const std::string &blockVolId,
                                    const struct statvfs &diskInfo, int64_t &freeSize)
{
    std::string discType = GetDiscType(extraInfo);
    if (discType.find("ROM") != std::string::npos) {
        LOGI("GetOddFreeSize discType=%{public}s, ROM type, freeSize=0", discType.c_str());
        freeSize = 0;
        return DiskManagerErrNo::E_OK;
    }
    int64_t totalSize = 0;
    int64_t startTotalSize = static_cast<int64_t>(diskInfo.f_bsize) * static_cast<int64_t>(diskInfo.f_blocks);
    int64_t startFreeSize = static_cast<int64_t>(diskInfo.f_bsize) * static_cast<int64_t>(diskInfo.f_bfree);
    std::unique_lock<std::shared_mutex> volWriteLock(oddMutex_);
    const int32_t oddRet = GetOddCapacity("/dev/block/" + blockVolId, totalSize, freeSize);
    LOGI("GetOddFreeSize startTotalSize=%{public}" PRId64 ", startFreeSize=%{public}" PRId64
         ", totalSize=%{public}" PRId64 ", freeSize=%{public}" PRId64 ", oddRet=%{public}d",
         startTotalSize, startFreeSize, totalSize, freeSize, oddRet);
    if (discType.find("CD") != std::string::npos) {
        LOGI("GetOddFreeSize discType=%{public}s, CD type, return oddRet directly", discType.c_str());
        return oddRet;
    }
    if (freeSize != 0) {
        return oddRet;
    }
    if (startFreeSize == 0) {
        freeSize = totalSize - startTotalSize;
        LOGI("GetOddFreeSize fallback freeSize=%{public}" PRId64, freeSize);
        return DiskManagerErrNo::E_OK;
    }
    freeSize = startFreeSize;
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::GetTotalSizeOfVolume(const std::string &volumeUuid, int64_t &totalSize)
{
    totalSize = 0;
    std::string path;
    std::string fsType;
    std::string blockVolId;
    int32_t diskType = DISK_TYPE_UNKNOWN;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        VolumeExternal vol;
        if (LookupVolumeByUuidUnlocked(volumeUuid, vol) != DiskManagerErrNo::E_OK) {
            return DiskManagerErrNo::E_NON_EXIST;
        }
        path = vol.GetPath();
        fsType = vol.GetFsTypeString();
        blockVolId = vol.GetId();
        diskType = vol.GetFlags();
    }
    if (path.empty()) {
        return DiskManagerErrNo::E_NON_EXIST;
    }
    struct statvfs diskInfo {};
#ifdef CDC_STORAGE
    const int ret = StatvfsTimed(path, diskType, "DiskManager::GetTotalSizeOfVolume", diskInfo);
#else
    const int ret = statvfs(path.c_str(), &diskInfo);
#endif
    LOGI("GetTotalSizeOfVolume statvfs ret=%{public}d", ret);
    if (ret != 0) {
        return DiskManagerErrNo::E_STATVFS;
    }
    if (IsOddFsType(fsType)) {
        int64_t freeSize = 0;
        std::unique_lock<std::shared_mutex> volWriteLock(oddMutex_);
        (void)GetOddCapacity("/dev/block/" + blockVolId, totalSize, freeSize);
        return DiskManagerErrNo::E_OK;
    }
    totalSize = static_cast<int64_t>(diskInfo.f_bsize) * static_cast<int64_t>(diskInfo.f_blocks);
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::Erase(const std::string &volumeId, const std::string &callerBundle,
                           int32_t callerUserId)
{
    IpcDfxScope dfx("DiskManager::Erase", DFX_STAGE_ERASE, VolumeOpType::ERASE,
                    VolumeReportInfo().WithVolumeId(volumeId));
    std::unique_lock<std::shared_mutex> oddLock(oddMutex_, std::try_to_lock);
    if (!oddLock.owns_lock()) {
        LOGE("Erase vol %{public}s concurrent erase not supported", volumeId.c_str());
        return dfx.Finish(E_OPTICAL_DRIVE_BUSY);
    }
    SetOddBusyCallerInfo(callerBundle, callerUserId);
    std::string blockVolId;
    std::string diskId;
    std::string fsType;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("Volume with id %{public}s not found", volumeId.c_str());
            return dfx.Finish(E_PARAMS_INVALID);
        }
        blockVolId = it->second.GetId();
        diskId = it->second.GetDiskId();
        fsType = it->second.GetFsTypeString();
    }
    if (!IsOddFsType(fsType)) {
        LOGE("Erase only support odd fsType, fsType is %{public}s", fsType.c_str());
        return dfx.Finish(E_NOT_SUPPORT);
    }
#ifdef EDM_ADAPTER_ENABLE
    if (!EdmAdapter::GetInstance().IsOddAppAllowed(ODD_CONTROL_TYPE_ERASE,
                                                   IpcCallerAuth::GetCallingUserId())) {
        LOGE("Erase app policy denied, volumeId=%{public}s", volumeId.c_str());
        return dfx.Finish(E_NOT_SUPPORT);
    }
#endif
    int32_t err = StorageDaemonAdapter::GetInstance().Erase("/dev/block/" + blockVolId);
    if (err == E_DISC_TYPE_NOT_SUPPORTED) {
        LOGE("Erase vol %{public}s media not rewritable", blockVolId.c_str());
        return dfx.Finish(E_DISC_TYPE_NOT_SUPPORTED);
    }
    if (err != ERR_OK) {
        LOGE("Erase vol %{public}s err=%{public}d", blockVolId.c_str(), E_ERASE_FAILED);
        return dfx.Finish(E_ERASE_FAILED);
    }
    err = Eject(diskId);
    if (err != ERR_OK) {
        LOGE("Erase-Eject vol %{public}s err=%{public}d", blockVolId.c_str(), E_ERASE_FAILED);
        return dfx.Finish(E_ERASE_FAILED);
    }
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

int32_t DiskManager::Eject(const std::string &diskId)
{
    IpcDfxScope dfx("DiskManager::Eject", DFX_STAGE_EJECT, VolumeOpType::EJECT,
                    VolumeReportInfo().WithDiskId(diskId));
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        LOGE("Disk with id %{public}s not found", diskId.c_str());
        return dfx.Finish(E_NOT_SUPPORT);
    }
    if (disk.GetDiskType() != DiskType::CD_FLAG) {
        LOGE("Eject only support cd disk, diskId is %{public}s", diskId.c_str());
        return dfx.Finish(E_NOT_SUPPORT);
    }
    std::string devName = disk.GetDevName();
    int32_t err = StorageDaemonAdapter::GetInstance().Eject(devName);
    if (err != ERR_OK) {
        LOGE("Eject diskId %{public}s err=%{public}d", diskId.c_str(), E_EJECT_FAILED);
        return dfx.Finish(E_EJECT_FAILED);
    }
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

int32_t DiskManager::CreateIsoImage(const std::string &volumeId,
                                    const std::string &filePath)
{
    IpcDfxScope dfx("DiskManager::CreateIsoImage", DFX_STAGE_CREATE_ISO_IMAGE, VolumeOpType::CREATE_ISO_IMAGE,
                    VolumeReportInfo().WithVolumeId(volumeId));
    std::string blockVolId;
    std::string fsType;
    std::string mountedPath;
    std::string diskId;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("Volume with id %{public}s not found", volumeId.c_str());
            return dfx.Finish(E_NOT_SUPPORT);
        }
        if (it->second.GetState() != VolumeState::MOUNTED) {
            LOGE("Volume with id %{public}s not mounted", volumeId.c_str());
            return dfx.Finish(E_VOL_STATE);
        }
        blockVolId = it->second.GetId();
        fsType = it->second.GetFsTypeString();
        mountedPath = it->second.GetPath();
        diskId = it->second.GetDiskId();
    }
    if (!IsOddFsType(fsType)) {
        LOGE("CreateIsoImage only support odd fsType, fsType is %{public}s", fsType.c_str());
        return dfx.Finish(E_NOT_SUPPORT);
    }
    if (filePath.empty()) {
        LOGE("CreateIsoImage: filePath is empty");
        return dfx.Finish(E_PARAMS_INVALID);
    }
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        LOGE("Disk with id %{public}s not found", diskId.c_str());
        return dfx.Finish(E_PARAMS_INVALID);
    }
    if (disk.GetCdromState() == CdromState::EMPTY_DISC) {
        LOGE("CreateIsoImage: cdrom state is EMPTY_DISC");
        return dfx.Finish(E_EMPTY_DISC);
    }

    int32_t err = StorageDaemonAdapter::GetInstance().CreateIsoImage("/dev/block/" + blockVolId,
                                                                     filePath, fsType, mountedPath);
    if (err != ERR_OK) {
        LOGE("CreateIsoImage vol %{public}s err=%{public}d", blockVolId.c_str(), E_ISO_WRITE_FAILED);
        return dfx.Finish(E_ISO_WRITE_FAILED);
    }
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

std::string DiskManager::GetDiscType(const std::string &extraInfo)
{
    LOGI("GetDiscType: extraInfo=%{public}s", extraInfo.c_str());
    if (extraInfo.empty()) {
        return "";
    }

    json extraInfoJson = json::parse(extraInfo, nullptr, false);
    if (extraInfoJson.is_discarded() || !extraInfoJson.is_object()) {
        LOGW("GetDiscType: Failed to parse extraInfo JSON");
        return "";
    }

    if (!extraInfoJson.contains("ODD_INFO") || !extraInfoJson["ODD_INFO"].is_object()) {
        return "";
    }

    const auto& oddInfo = extraInfoJson["ODD_INFO"];
    if (!oddInfo.contains("DISC_TYPE") || !oddInfo["DISC_TYPE"].is_string()) {
        return "";
    }

    std::string discType = oddInfo["DISC_TYPE"].get<std::string>();
    LOGI("GetDiscType: discType=%{public}s", discType.c_str());
    return discType;
}

std::string DiskManager::GetDriverType(const std::string &extraInfo)
{
    LOGI("GetDriverType: extraInfo=%{public}s", extraInfo.c_str());
    if (extraInfo.empty()) {
        return "";
    }

    json extraInfoJson = json::parse(extraInfo, nullptr, false);
    if (extraInfoJson.is_discarded() || !extraInfoJson.is_object()) {
        LOGW("GetDriverType: Failed to parse extraInfo JSON");
        return "";
    }

    if (!extraInfoJson.contains("ODD_INFO") || !extraInfoJson["ODD_INFO"].is_object()) {
        return "";
    }

    const auto& oddInfo = extraInfoJson["ODD_INFO"];
    if (!oddInfo.contains("DRIVE_TYPE") || !oddInfo["DRIVE_TYPE"].is_string()) {
        return "";
    }

    std::string driverType = oddInfo["DRIVE_TYPE"].get<std::string>();
    LOGI("GetDriverType: driverType=%{public}s", driverType.c_str());
    return driverType;
}

int32_t DiskManager::PrepareBurn(const std::string &volumeId, const std::string &burnOptions,
                                 int32_t callerUserId, BurnPrepareResult &result)
{
    int32_t volState = UNMOUNTED;
    std::string mountPath;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("Volume with id %{public}s not found", volumeId.c_str());
            return E_PARAMS_INVALID;
        }
        result.blockVolId = it->second.GetId();
        result.diskId = it->second.GetDiskId();
        result.fsType = it->second.GetFsTypeString();
        mountPath = it->second.GetPath();
        volState = it->second.GetState();
    }
    if (!IsOddFsType(result.fsType)) {
        LOGE("Burn only support odd fsType, fsType is %{public}s", result.fsType.c_str());
        return E_NOT_SUPPORT;
    }
    if (burnOptions.empty()) {
        LOGE("Burn: burnOptions is empty");
        return E_PARAMS_INVALID;
    }
#ifdef EDM_ADAPTER_ENABLE
    if (!EdmAdapter::GetInstance().IsEdmEnableOddBurn(result.diskId, callerUserId) ||
        !EdmAdapter::GetInstance().IsOddAppAllowed(ODD_CONTROL_TYPE_BURN, callerUserId)) {
        LOGE("Burn EDM policy denied, diskId=%{public}s", result.diskId.c_str());
        return EDM_BURN_DENIED_MARK;
    }
#endif
    // Only mounted volumes need unmounting before burn; skip when already unmounted.
    if (volState == VolumeState::MOUNTED && !mountPath.empty()) {
        int32_t umountErr = StorageDaemonAdapter::GetInstance().Unmount(mountPath, result.fsType, true);
        if (umountErr != ERR_OK) {
            LOGE("Burn: unmount before burn failed volumeId=%{public}s mountPath=%{public}s err=%{public}d",
                volumeId.c_str(), GetAnonyString(mountPath).c_str(), umountErr);
            return E_VOL_UMOUNT_ERR;
        }
        LOGI("Burn: unmount before burn succeeded volumeId=%{public}s", volumeId.c_str());
    }
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::CheckBurnOptionsValid(const BurnPrepareResult &prepResult,
    const std::string &burnOptions)
{
    LOGI("CheckBurnOptionsValid enter, diskId=%{public}s", prepResult.diskId.c_str());
    Disk burnDisk;
    bool isEmptyDisc = false;
    if (GetDiskById(prepResult.diskId, burnDisk) == E_OK) {
        isEmptyDisc = (burnDisk.GetCdromState() == CdromState::EMPTY_DISC);
    }
    std::string burnFsType = ParseFsTypeFromOptions(burnOptions);
    if (burnFsType.empty()) {
        burnFsType = prepResult.fsType;
    }
    std::string burnPath = ParseBurnPathFromOptions(burnOptions);
    if (burnPath.empty()) {
        LOGE("Burn burnPath is empty");
        return E_PARAMS_INVALID;
    }
    std::istringstream ss(burnOptions);
    std::string line;
    while (std::getline(ss, line)) {
        auto pos = line.find('=');
        if (pos == std::string::npos) {
            continue;
        }
        std::string key = line.substr(0, pos);
        std::string val = line.substr(pos + 1);
        if (key == "diskName" && val.size() > MAX_DISK_NAME_LEN) {
            LOGE("Burn diskName length exceeds %{public}zu bytes", MAX_DISK_NAME_LEN);
            return E_PARAMS_INVALID;
        }
        if (key == "diskName" && !val.empty() && val[0] == '-') {
            LOGE("Burn diskName starts with dash");
            return E_PARAMS_INVALID;
        }
    }
    if (burnFsType == "udf" && !isEmptyDisc) {
        LOGE("Burn UDF incremental burn not supported, disc is not empty");
        return E_INCREMENTAL_BURN_NOT_SUPPORTED;
    }
    LOGI("CheckBurnOptionsValid exit OK");
    return E_OK;
}

void DiskManager::CollectBurnFiles(const std::string &burnOptions, std::vector<std::string> &burnFileList)
{
    std::string burnPath = ParseBurnPathFromOptions(burnOptions);
    bool isIsoImage = ParseIsIsoImageFromOptions(burnOptions);
    if (burnPath.empty()) {
        return;
    }
    if (isIsoImage) {
        burnFileList.push_back(burnPath);
    } else {
        CollectFilesRecursive(burnPath, burnFileList);
    }
}

int32_t DiskManager::Burn(const std::string &volumeId, const std::string &burnOptions,
                          const std::string &callerBundle, int32_t callerUserId)
{
    IpcDfxScope dfx("DiskManager::Burn", DFX_STAGE_BURN, VolumeOpType::BURN,
                    VolumeReportInfo().WithVolumeId(volumeId));
    std::unique_lock<std::shared_mutex> oddLock(oddMutex_, std::try_to_lock);
    if (!oddLock.owns_lock()) {
        LOGE("Burn vol %{public}s concurrent burn not supported", volumeId.c_str());
        return dfx.Finish(E_OPTICAL_DRIVE_BUSY);
    }
    SetOddBusyCallerInfo(callerBundle, callerUserId);
    BurnPrepareResult prepResult;
    int32_t prepErr = PrepareBurn(volumeId, burnOptions, callerUserId, prepResult);
    if (prepErr == EDM_BURN_DENIED_MARK) {
        BurnReportParams params{callerUserId, callerBundle, prepResult.fsType, "", {}, BURN_EDM_CONTROL_EVENT_ID};
        ReportBurnSecurityInfo(params);
        return dfx.Finish(E_NOT_SUPPORT);
    }
    if (prepErr != DiskManagerErrNo::E_OK) {
        return dfx.Finish(prepErr);
    }
    int32_t optErr = CheckBurnOptionsValid(prepResult, burnOptions);
    if (optErr != E_OK) {
        return dfx.Finish(optErr);
    }
    std::vector<std::string> burnFileList;
    CollectBurnFiles(burnOptions, burnFileList);
    int32_t err = StorageDaemonAdapter::GetInstance().Burn("/dev/block/" + prepResult.blockVolId, burnOptions,
                                                           prepResult.fsType);
    LOGI("Burn completed: callerBundle=%{public}s callerUserId=%{public}d fsType=%{public}s",
        callerBundle.c_str(), callerUserId, prepResult.fsType.c_str());
    BurnReportParams reportParams{callerUserId, callerBundle, prepResult.fsType,
                                  ResolveOddType(prepResult.diskId), std::move(burnFileList)};
    int32_t reportRet = ReportBurnSecurityInfo(reportParams);
    LOGI("Burn result: reportResult=%{public}d", reportRet);
    if (err != ERR_OK) {
        return dfx.Finish(ConvertBurnDaemonErr(err, prepResult.blockVolId));
    }
    return  dfx.Finish(DiskManagerErrNo::E_OK);
}

void DiskManager::SetOddBusyCallerInfo(const std::string &callerBundle, int32_t callerUserId)
{
    std::lock_guard<std::mutex> lock(oddBusyInfoMutex_);
    oddBusyCallerBundle_ = callerBundle;
    oddBusyCallerUserId_ = callerUserId;
}

void DiskManager::GetOddBusyCallerInfo(std::string &callerBundle, int32_t &callerUserId) const
{
    std::lock_guard<std::mutex> lock(oddBusyInfoMutex_);
    callerBundle = oddBusyCallerBundle_;
    callerUserId = oddBusyCallerUserId_;
}

int32_t DiskManager::GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct)
{
    std::string blockVolId;
    std::string fsType;
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            LOGE("Volume with id %{public}s not found", volumeId.c_str());
            return E_PARAMS_INVALID;
        }
        blockVolId = it->second.GetId();
        fsType = it->second.GetFsTypeString();
    }
    if (!IsOddFsType(fsType)) {
        LOGE("GetVolumeOpProcess only support odd fsType, fsType is %{public}s", fsType.c_str());
        return E_NOT_SUPPORT;
    }
    int32_t err = StorageDaemonAdapter::GetInstance().GetVolumeOpProcess(blockVolId, progressPct);
    if (err != ERR_OK) {
        LOGE("GetVolumeOpProcess vol %{public}s err=%{public}d", blockVolId.c_str(), err);
        return err;
    }
    LOGD("DiskManager GetVolumeOpProcess volumeId = %{public}s, progressPct = %{public}d",
        volumeId.c_str(), progressPct);
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManager::NotifyMtpMounted(const std::string &id,
                                      const std::string &path,
                                      const std::string &desc,
                                      const std::string &uuid,
                                      const std::string &fsType)
{
    LOGI("DiskManager NotifyMtpMounted");
    IpcDfxScope dfx("DiskManager::NotifyMtpMounted", DFX_STAGE_NOTIFY_MTP_MOUNTED,
                    VolumeOpType::NOTIFY_MTP_MOUNTED, VolumeReportInfo().WithVolumeId(id).WithFsType(fsType));
    std::string key = "user.getfriendlyname";
    char *value = (char *)malloc(sizeof(char) * (MTP_DEVICE_NAME_LEN + 1));
    int32_t len = 0;
    if (value != nullptr) {
        len = getxattr(path.c_str(), key.c_str(), value, MTP_DEVICE_NAME_LEN);
        if (len >= 0 && len <= MTP_DEVICE_NAME_LEN) {
            value[len] = '\0';
            LOGI("MTP get namelen=%{public}d, name=%{public}s", len, value);
        } else {
            LOGW("MTP get friendly name failed, len=%{public}d", len);
        }
    }

    VolumeExternal volExternal(VolumeCore(id, 0, ""));
    volExternal.SetPath(path);
    if (fsType == "mtpfs") {
        volExternal.SetFsType(volExternal.GetFsTypeByStr("mtp"));
    } else if (fsType == "gphotofs") {
        volExternal.SetFsType(volExternal.GetFsTypeByStr("ptp"));
    } else {
        LOGW("Unknown type:%{public}s", fsType.c_str());
    }
    volExternal.SetDescription(desc);
    if (len > 0) {
        LOGI("set MTP device name:%{public}s", value);
        volExternal.SetDescription(std::string(value));
    }
    if (value != nullptr) {
        free(value);
        value = nullptr;
    }
    volExternal.SetState(MOUNTED);
    volExternal.SetFsUuid(uuid);
    {
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        volumeMap_.insert(make_pair(volExternal.GetId(), volExternal));
    }
    CommonEventPublisher::PublishVolumeChange(VolumeState::MOUNTED, volExternal);
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

int32_t DiskManager::NotifyMtpUnmounted(const std::string &id, const bool isBadRemove)
{
    LOGI("DiskManager NotifyMtpUnmounted id=%{public}s isBadRemove=%{public}d", GetAnonyString(id).c_str(),
         static_cast<int>(isBadRemove));
    IpcDfxScope dfx("DiskManager::NotifyMtpUnmounted", DFX_STAGE_NOTIFY_MTP_UNMOUNTED,
                    VolumeOpType::NOTIFY_MTP_UNMOUNTED, VolumeReportInfo().WithVolumeId(id));
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    const auto it = volumeMap_.find(id);
    if (it == volumeMap_.end()) {
        LOGE("NotifyMtpUnmounted: volume %{public}s not in map, skip", GetAnonyString(id).c_str());
        return dfx.Finish(E_VOLUME_NOT_FOUND);
    }
    VolumeExternal volExternal = it->second;
    if (!isBadRemove) {
        CommonEventPublisher::PublishVolumeChange(VolumeState::UNMOUNTED, volExternal);
    } else {
        CommonEventPublisher::PublishVolumeChange(VolumeState::BAD_REMOVAL, volExternal);
    }
    volumeMap_.erase(it);
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

int32_t DiskManager::GetPartitionTable(const std::string &diskId, PartitionTableInfo &info)
{
    IpcDfxScope dfx("DiskManager::GetPartitionTable", DFX_STAGE_GET_PARTITION_TABLE,
                    VolumeOpType::GET_PARTITION_TABLE, VolumeReportInfo().WithDiskId(diskId));
    if (!HasDisk(diskId)) {
        LOGE("diskId not exist.");
        return dfx.Finish(E_NON_EXIST);
    }
    std::lock_guard<std::mutex> lock(partitionLock_);
    std::string execRet;
    std::string devPath = "/dev/block/" + diskId;
    int32_t ret = StorageDaemonAdapter::GetInstance().GetPartitionTableInfo(devPath, execRet);
    if (ret != E_OK || execRet.empty()) {
        LOGE("get partition table info failed.");
        return dfx.Finish(E_GET_PARTITION_ERROR);
    }
    std::vector<std::string> tempInfo = SplitRawDumpToLines(execRet);
    if (!SetSectorSize(tempInfo, info)) {
        return dfx.Finish(E_GET_PARTITION_ERROR);
    }
    if (!SetAlignSector(tempInfo, info)) {
        return dfx.Finish(E_GET_PARTITION_ERROR);
    }
    if (!SetUsableSector(tempInfo, info)) {
        return dfx.Finish(E_GET_PARTITION_ERROR);
    }
    info.SetDiskId(diskId);
    SetTableType(tempInfo, info);
    SetPartitions(tempInfo, info);
    info.SetPartitionCount(static_cast<int32_t>(info.GetPartitions().size()));
    partitionTableMap_[info.GetDiskId()] = info;
    LOGI("GetPartitionTable success");
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

void DiskManager::SetPartitions(std::vector<std::string> &content, PartitionTableInfo &tableInfo)
{
    auto count = static_cast<int32_t>(content.size());
    int32_t partitionIndex = -1;
    for (int32_t i = 0; i < count; i++) {
        std::string buf = content[i];
        if (buf.find("Number") == 0 && buf.find("Start") != std::string::npos) {
            partitionIndex = i + 1;
            break;
        }
    }
    if (partitionIndex < 0 || partitionIndex >= count) {
        return;
    }
    // sectorSize 整表共用：文本解析保证非零，超上界则整表不可信
    const int64_t sectorSize = tableInfo.GetSectorSize();
    if (sectorSize > MAX_SECTOR_SIZE) {
        LOGE("sector size abnormal, sectorSize=%{public}lld", static_cast<long long>(sectorSize));
        return;
    }
    std::vector<PartitionInfo> partitions;
    for (int32_t i = partitionIndex; i < count; i++) {
        std::string buf = content[i];
        PartitionInfo info;
        if (ParsePartitionInfo(buf, info)) {
            const int64_t sectorCount = info.GetEndSector() - info.GetStartSector() + 1;
            if (sectorCount <= 0 || sectorCount > MAX_SECTOR_COUNT) {
                LOGE("partition sector count abnormal, partitionNum=%{public}d", info.GetPartitionNum());
                continue;
            }
            int64_t sizeBytes = sectorCount * sectorSize;
            info.SetSizeBytes(sizeBytes);
            info.SetFsType(GetFsTypeByDiskIdAndPartNum(tableInfo.GetDiskId(), info.GetPartitionNum()));
            partitions.push_back(info);
            LOGI("partition info is partitionNum=%{public}d, startSector=%{public}lld, endSector=%{public}lld, "
                 "sizeBytes=%{public}lld, fsType=%{public}s", info.GetPartitionNum(),
                 static_cast<long long>(info.GetStartSector()), static_cast<long long>(info.GetEndSector()),
                 static_cast<long long>(info.GetSizeBytes()), info.GetFsType().c_str());
        }
    }
    tableInfo.SetPartitions(partitions);
}

std::string DiskManager::GetFsTypeByDiskIdAndPartNum(const std::string &diskId, int32_t partitionNum)
{
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        return "";
    }
    for (const auto &item: disk.GetVolumeIds()) {
        VolumeExternal external;
        if (GetVolumeById(item, external) != E_OK) {
            continue;
        }
        if (external.GetPartitionNum() != partitionNum) {
            continue;
        }
        return external.GetFsTypeString();
    }
    return "";
}

bool DiskManager::ParsePartitionInfo(const std::string &context, PartitionInfo &info)
{
    if (context.empty()) {
        return false;
    }
    std::stringstream ss(context);
    std::string item;
    ss >> item;
    if (item.empty()) {
        return false;
    }
    int32_t partitionNum;
    if (!ConvertStringToInt32(item, partitionNum)) {
        LOGE("convert partition num failed, %{public}s", item.c_str());
        return false;
    }
    info.SetPartitionNum(partitionNum);
    ss >> item;
    if (item.empty()) {
        return false;
    }
    int64_t startSector;
    if (!ConvertStringToInt(item, startSector)) {
        LOGE("convert start sector failed, %{public}s", item.c_str());
        return false;
    }
    info.SetStartSector(startSector);
    ss >> item;
    if (item.empty()) {
        return false;
    }
    int64_t endSector;
    if (!ConvertStringToInt(item, endSector)) {
        LOGE("convert end sector failed, %{public}s", item.c_str());
        return false;
    }
    info.SetEndSector(endSector);
    return true;
}

bool DiskManager::SetUsableSector(std::vector<std::string> &content, PartitionTableInfo &info)
{
    auto count = static_cast<int32_t>(content.size());
    std::string prefix = "First usable sector is";
    std::string target;
    for (int32_t i = 0; i < count; i++) {
        std::string buf = content[i];
        if (buf.find(prefix) == 0) {
            target = buf;
            break;
        }
    }
    if (target.empty()) {
        LOGE("not found usable sector");
        return false;
    }
    std::regex pattern(R"(last usable sector is (\d+))");
    std::smatch match;
    if (!std::regex_search(target, match, pattern)) {
        LOGE("usable sector not match, target=%{public}s", target.c_str());
        return false;
    }
    std::string result = match[1].str();
    int64_t lastUsableSector = 0;
    if (!ConvertStringToInt(result, lastUsableSector)) {
        LOGE("convert last usable sector failed, result=%{public}s", result.c_str());
        return false;
    }
    info.SetLastUsableSector(lastUsableSector);
    info.SetTotalSector(lastUsableSector);
    LOGI("parse lastUsableSector success, %{public}lld", static_cast<long long>(lastUsableSector));
    return true;
}

bool DiskManager::SetSectorSize(std::vector<std::string> &content, PartitionTableInfo &info)
{
    auto count = static_cast<int32_t>(content.size());
    std::string prefix = "Sector size ";
    std::string target;
    for (int32_t i = 0; i < count; i++) {
        std::string buf = content[i];
        if (buf.find(prefix) == 0) {
            target = buf;
            break;
        }
    }
    if (target.empty()) {
        LOGE("not found sector size");
        return false;
    }
    std::regex pattern(R"(Sector size\s*\(logical(?:/physical)?\):\s*(\d+))");
    std::smatch match;
    if (!std::regex_search(target, match, pattern)) {
        LOGE("sector size not match, target=%{public}s", target.c_str());
        return false;
    }
    std::string result = match[1].str();
    int32_t sectorSize = 0;
    if (!ConvertStringToInt32(result, sectorSize)) {
        LOGE("convert sector size failed, result=%{public}s", result.c_str());
        return false;
    }
    info.SetSectorSize(sectorSize);
    LOGI("parse sectorSize success, %{public}lld", static_cast<long long>(sectorSize));
    return true;
}

bool DiskManager::SetAlignSector(std::vector<std::string> &content, PartitionTableInfo &info)
{
    auto count = static_cast<int32_t>(content.size());
    std::string prefix = "Partitions will be aligned on";
    std::string target;
    for (int32_t i = 0; i < count; i++) {
        std::string buf = content[i];
        if (buf.find(prefix) == 0) {
            target = buf;
            break;
        }
    }
    if (target.empty()) {
        LOGE("not found align sector");
        return false;
    }
    std::regex pattern(R"(Partitions will be aligned on (\d+)-sector boundaries)");
    std::smatch match;
    if (!std::regex_search(target, match, pattern)) {
        LOGE("align sector not match, target=%{public}s", target.c_str());
        return false;
    }
    std::string result = match[1].str();
    int32_t alignSector = 0;
    if (!ConvertStringToInt32(result, alignSector)) {
        LOGE("convert align sector failed, result=%{public}s", result.c_str());
        return false;
    }
    info.SetAlignSector(alignSector);
    LOGI("parse alignSector success, %{public}lld", static_cast<long long>(alignSector));
    return true;
}

void DiskManager::SetTableType(std::vector<std::string> &content, PartitionTableInfo &info)
{
    auto count = static_cast<int32_t>(content.size());
    std::string prefix = "Found invalid GPT and valid MBR";
    bool isMBR = false;
    for (int32_t i = 0; i < count; i++) {
        std::string buf = content[i];
        if (buf.find(prefix) == 0) {
            LOGI("this disk table type is mbr");
            isMBR = true;
            break;
        }
    }
    info.SetTableType(isMBR ? "MBR" : "GPT");
}

int32_t DiskManager::CreatePartition(const std::string &diskId, const PartitionParams &params)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDiskId(diskId);
    reportInfo.extra = "partitionNum=" + std::to_string(params.GetPartitionNum()) +
                       ",typeCode=" + params.GetTypeCode();
    IpcDfxScope dfx("DiskManager::CreatePartition", DFX_STAGE_CREATE_PARTITION, VolumeOpType::CREATE_PARTITION,
                    reportInfo);
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        return dfx.Finish(E_NON_EXIST);
    }
    if (disk.GetDiskType() != DiskType::SD_FLAG && disk.GetDiskType() != DiskType::USB_FLAG) {
        LOGE("disk type not support, diskType=%{public}d.", disk.GetDiskType());
        return dfx.Finish(E_CREATE_PARTITION_NOT_SUPPORT);
    }
    auto codeIt = typeCodeMap_.find(params.GetTypeCode());
    if (codeIt == typeCodeMap_.end()) {
        LOGE("type code not support, typeCode=%{public}s.", params.GetTypeCode().c_str());
        return dfx.Finish(E_CREATE_PARTITION_NOT_SUPPORT);
    }
    if (IsDiskNotReady(diskId)) {
        return dfx.Finish(E_VOL_STATE);
    }
    {
        std::lock_guard<std::mutex> lock(partitionLock_);
        if (partitionTableMap_.find(diskId) == partitionTableMap_.end()) {
            LOGE("partition table info not exists, id=%{public}s", diskId.c_str());
            return dfx.Finish(E_NON_EXIST);
        }
        PartitionTableInfo info = partitionTableMap_[diskId];
        if (!IsParamsValid(params, info)) {
            return dfx.Finish(E_PARAMS_INVALID);
        }
        int32_t ret = StorageDaemonAdapter::GetInstance().CreatePartition("/dev/block/" + diskId,
            params.GetPartitionNum(), params.GetStartSector(), params.GetEndSector(), codeIt->second);
        if (ret != DiskManagerErrNo::E_OK) {
            LOGE("CreatePartition failed, diskId=%{public}s, err=%{public}d", diskId.c_str(), ret);
            return dfx.Finish(E_CREATE_PARTITION_ERROR);
        }
    }
    LOGI("CreatePartition daemon call success, waiting for uevent diskId=%{public}s", diskId.c_str());
    WaitForPartitionDone(diskId, WAIT_UEVENT_TIMEOUT);
    LOGI("CreatePartition complete diskId=%{public}s", diskId.c_str());
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

bool DiskManager::IsDiskNotReady(const std::string &diskId)
{
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        return true;
    }
    std::vector<std::string> volIds = disk.GetVolumeIds();
    if (volIds.empty()) {
        return false;
    }
    for (const auto &item: volIds) {
        VolumeExternal external;
        if (GetVolumeById(item, external) != E_OK) {
            continue;
        }
        // DAMAGED 卷无挂载点且无法回到 UNMOUNTED，不应拦截分区操作；
        // REPAIR_FINISH_FAIL 表示数据盘修复失败，卷已无有效挂载点，再次分区应放行。
        const int32_t state = external.GetState();
        if (state != UNMOUNTED && state != DAMAGED && state != REPAIR_FINISH_FAIL) {
            LOGE("volume status is not unmounted, id=%{public}s", item.c_str());
            return true;
        }
    }
    return false;
}

bool DiskManager::IsParamsValid(const PartitionParams &params, const PartitionTableInfo &info)
{
    const int64_t sectorSize = info.GetSectorSize();
    if (sectorSize <= 0 || sectorSize > MAX_SECTOR_SIZE || info.GetAlignSector() <= 0) {
        LOGE("invalid sector size or align sector");
        return false;
    }
    int64_t startSector = params.GetStartSector();
    int64_t endSector = params.GetEndSector();
    if (startSector < 0 || endSector < startSector || endSector >= MAX_SECTOR_COUNT) {
        LOGE("sector params invalid, start=%{public}lld, end=%{public}lld",
             static_cast<long long>(startSector), static_cast<long long>(endSector));
        return false;
    }
    if (startSector > info.GetLastUsableSector() || startSector < info.GetAlignSector()) {
        LOGE("start sector out range");
        return false;
    }
    if (((startSector * sectorSize) % info.GetAlignSector()) != 0) {
        LOGE("start sector not align");
        return false;
    }
    if (endSector > info.GetLastUsableSector() || endSector < info.GetAlignSector()) {
        LOGE("end sector out range");
        return false;
    }
    const int64_t sectorInterval = (endSector - startSector + 1) * sectorSize;
    std::string typeCode = params.GetTypeCode();
    const auto minIt = typeCodeMinIntervalMap.find(typeCode);
    if (minIt != typeCodeMinIntervalMap.end() && sectorInterval < minIt->second) {
        LOGE("sector interval below typeCode min size, typeCode=%{public}s", typeCode.c_str());
        return false;
    }
    return true;
}

int32_t DiskManager::DeletePartition(const std::string &diskId, int32_t partitionNum)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDiskId(diskId);
    reportInfo.extra = "partitionNum=" + std::to_string(partitionNum);
    IpcDfxScope dfx("DiskManager::DeletePartition", DFX_STAGE_DELETE_PARTITION, VolumeOpType::DELETE_PARTITION,
                    reportInfo);
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        return dfx.Finish(E_NON_EXIST);
    }
    if (disk.GetDiskType() != DiskType::SD_FLAG && disk.GetDiskType() != DiskType::USB_FLAG) {
        LOGE("disk type not support, diskType=%{public}d.", disk.GetDiskType());
        return dfx.Finish(E_DELETE_PARTITION_NOT_SUPPORT);
    }
    if (IsDiskNotReady(diskId)) {
        return dfx.Finish(E_VOL_STATE);
    }
    {
        std::lock_guard<std::mutex> lock(partitionLock_);
        if (partitionTableMap_.find(diskId) == partitionTableMap_.end()) {
            LOGE("partition table info not exists, id=%{public}s", diskId.c_str());
            return dfx.Finish(E_NON_EXIST);
        }
        PartitionTableInfo info = partitionTableMap_[diskId];
        bool partNumValid = false;
        std::vector<PartitionInfo> infos = info.GetPartitions();
        for (const auto &item: infos) {
            if (item.GetPartitionNum() == partitionNum) {
                partNumValid = true;
                break;
            }
        }
        if (!partNumValid) {
            LOGE("partition num not exists, partitionNum=%{public}d.", partitionNum);
            return dfx.Finish(E_NON_EXIST);
        }
        int32_t ret = StorageDaemonAdapter::GetInstance().DeletePartition(disk.GetSysPath(), diskId, partitionNum);
        if (ret != DiskManagerErrNo::E_OK) {
            LOGE("DeletePartition failed, diskId=%{public}s, err=%{public}d", diskId.c_str(), ret);
            return dfx.Finish(E_DELETE_PARTITION_ERROR);
        }
        DestroyVolumeByDiskIdAndPartNum(diskId, partitionNum);
    }
    LOGI("DeletePartition daemon call success, waiting for uevent diskId=%{public}s", diskId.c_str());
    WaitForPartitionDone(diskId, WAIT_UEVENT_TIMEOUT);
    LOGI("DeletePartition success");
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

int32_t DiskManager::FormatPartition(const std::string &diskId, int32_t partitionNum, const FormatParams &params)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDiskId(diskId).WithFsType(params.GetFsType());
    reportInfo.extra = "partitionNum=" + std::to_string(partitionNum);
    IpcDfxScope dfx("DiskManager::FormatPartition", DFX_STAGE_FORMAT_PARTITION, VolumeOpType::FORMAT_PARTITION,
                    reportInfo);
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        return dfx.Finish(E_NON_EXIST);
    }
    if (disk.GetDiskType() != DiskType::SD_FLAG && disk.GetDiskType() != DiskType::USB_FLAG) {
        LOGE("disk type not support, diskType=%{public}d.", disk.GetDiskType());
        return dfx.Finish(E_FORMAT_PARTITION_NOT_SUPPORT);
    }
    if (IsVolumeMounted(diskId, partitionNum)) {
        return dfx.Finish(E_VOL_STATE);
    }
    VolumeExternal fmtVol = FindVolumeForPartition(disk, partitionNum);
    std::string devPath;
    {
        std::lock_guard<std::mutex> lock(partitionLock_);
        auto tblIt = partitionTableMap_.find(diskId);
        if (tblIt == partitionTableMap_.end()) {
            LOGE("partition table info not exists, id=%{public}s", diskId.c_str());
            return dfx.Finish(E_NON_EXIST);
        }
        for (const auto &item : tblIt->second.GetPartitions()) {
            if (item.GetPartitionNum() == partitionNum) {
                devPath = BuildPartitionDevPath(disk.GetDevName(), partitionNum);
                break;
            }
        }
        if (devPath.empty()) {
            LOGE("partition num not exists, partitionNum=%{public}d.", partitionNum);
            return dfx.Finish(E_NON_EXIST);
        }
    }
    std::string typeIdentifier;
    std::string type = params.GetFsType();
    std::string diskPath = "/dev/block/" + diskId;
    if (type == "ext4") {
        typeIdentifier = std::to_string(partitionNum) + ":" + "0x8300";
    } else if (type == "exfat" || type == "vfat") {
        typeIdentifier = std::to_string(partitionNum) + ":" + "0x0700";
    } else {
        LOGE("FormatPartition: type=%{public}s is not support", type.c_str());
        return dfx.Finish(E_PARAMS_INVALID);
    }
    std::vector<std::string> cmd = {"sgdisk", "-t", typeIdentifier, diskPath};
    int32_t ret = StorageDaemonAdapter::GetInstance().FormatPartition(devPath, params.GetFsType(),
                                                                      params.GetVolumeName(), cmd,
                                                                      params.GetQuickFormat());
    if (ret != DiskManagerErrNo::E_OK) {
        LOGE("FormatPartition failed, diskId=%{public}s, err=%{public}d", diskId.c_str(), ret);
        if (!fmtVol.GetId().empty()) {
            CommonEventPublisher::PublishVolumeResult(FORMAT_FINISH_FAIL, fmtVol);
        }
        return dfx.Finish(E_FORMAT_PARTITION_ERROR);
    }
    LOGI("FormatPartition success");
    RefreshVolumeAfterFormatPartition(fmtVol, params.GetFsType(), diskId);
    return dfx.Finish(DiskManagerErrNo::E_OK);
}

bool DiskManager::IsVolumeMounted(const std::string &diskId, int32_t partitionNum)
{
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        return true;
    }
    std::vector<std::string> volIds = disk.GetVolumeIds();
    if (volIds.empty()) {
        return true;
    }
    for (const auto &item: volIds) {
        VolumeExternal external;
        if (GetVolumeById(item, external) != E_OK) {
            continue;
        }
        // DAMAGED 卷无挂载点且无法回到 UMOUNTED，不应拦截格式化（与 IsDiskNotReady 语义对齐）；
        // REPAIR_FINISH_FAIL 表示数据盘修复失败，卷已无有效挂载点，格式化应放行。
        const int32_t state = external.GetState();
        if (external.GetPartitionNum() == partitionNum && state != UNMOUNTED &&
            state != DAMAGED && state != REPAIR_FINISH_FAIL) {
            LOGE("volume status is not unmounted, id=%{public}s", item.c_str());
            return true;
        }
    }
    return false;
}

void DiskManager::SetVolumeStateLocked(const std::string &volumeId, VolumeState state)
{
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    const auto it = volumeMap_.find(volumeId);
    if (it != volumeMap_.end()) {
        it->second.SetState(state);
    }
}

int32_t DiskManager::UpdateVolumeExternal(const VolumeExternal &volExternal)
{
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    const auto it = volumeMap_.find(volExternal.GetId());
    if (it == volumeMap_.end()) {
        LOGE("UpdateVolumeExternal: volume not found in map, volumeId=%{public}s", volExternal.GetId().c_str());
        return E_NON_EXIST;
    }
    it->second = volExternal;
    return E_OK;
}

void DiskManager::PublishFormatFailEvent(const std::string &volumeId)
{
    SetVolumeStateLocked(volumeId, FORMAT_FINISH_FAIL);
    std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
    auto it = volumeMap_.find(volumeId);
    if (it != volumeMap_.end()) {
        CommonEventPublisher::PublishVolumeResult(FORMAT_FINISH_FAIL, it->second);
    }
}

int32_t DiskManager::UpdateVolumeAfterFormat(const std::string &volumeId, const std::string &fsType,
    const std::string &diskId, const std::string &oldFsUuid, const std::string &devPath)
{
    std::string uuid;
    std::string type;
    std::string label;
    Disk disk;
#ifdef CDC_STORAGE
    if (GetDiskById(diskId, disk) == E_OK) {
        StorageDaemonAdapter::GetInstance().NoteDiskType(diskId, disk.GetDiskType(), devPath);
    }
#endif
    StorageDaemonAdapter::GetInstance().ReadMetadata(devPath, uuid, type, label);
    if (!IsUuidValid(uuid)) {
        LOGE("UpdateVolumeAfterFormat: uuid is invalid volId=%{public}s uuid=%{public}s",
             volumeId.c_str(), GetAnonyString(uuid).c_str());
        return E_PARAMS_INVALID;
    }
    {
        std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
        uuid = DedupFsUuidUnlocked(volumeId, uuid);
    }
    UpdateVoldataMappingAfterFormat(diskId, oldFsUuid, uuid, fsType);
    bool isInternalDataDisk = (GetDiskById(diskId, disk) == E_OK && disk.IsInternalDataDisk());
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    auto it = volumeMap_.find(volumeId);
    if (it == volumeMap_.end()) {
        return E_NON_EXIST;
    }
    it->second.SetFsUuid(uuid);
    it->second.SetDescription(label);
    ApplyDefaultVolumeDescriptionIfUnset(it->second, it->second.GetFlags());
    it->second.SetFsType(it->second.GetFsTypeByStr(fsType));
    it->second.SetState(UNMOUNTED);
    if (isInternalDataDisk && !skipNotifyFormatted_.load()) {
        PcEncryptionAdapter::GetInstance().NotifyVolumeFormatted(diskId, volumeId);
    }
    return E_OK;
}

void DiskManager::RefreshVolumeAfterFormatPartition(const VolumeExternal &fmtVol, const std::string &fsType,
    const std::string &diskId)
{
    if (fmtVol.GetId().empty()) {
        LOGW("RefreshVolumeAfterFormatPartition: no volume in map, skip refresh diskId=%{public}s",
             diskId.c_str());
        return;
    }
    // 使用 vol-x-x 稳定设备节点（daemon mknod 的独立节点）：sgdisk 重写分区表后内核重建
    // /dev/block/sdax 节点的窗口期内，按内核名访问会概率性 realpath 失败（ENOENT）
    std::string devPath = CheckVolId(fmtVol.GetId());
    if (devPath.empty()) {
        LOGW("RefreshVolumeAfterFormatPartition: devPath empty volId=%{public}s", fmtVol.GetId().c_str());
        return;
    }
    int32_t err = UpdateVolumeAfterFormat(fmtVol.GetId(), fsType, diskId, fmtVol.GetUuid(), devPath);
    if (err != E_OK) {
        LOGE("RefreshVolumeAfterFormatPartition failed volId=%{public}s err=%{public}d",
             fmtVol.GetId().c_str(), err);
    }
}

VolumeExternal DiskManager::FindVolumeForPartition(const Disk &disk, int32_t partitionNum)
{
    for (const auto &vid : disk.GetVolumeIds()) {
        VolumeExternal ext;
        if (GetVolumeById(vid, ext) == E_OK && ext.GetPartitionNum() == partitionNum) {
            return ext;
        }
    }
    return VolumeExternal();
}

int32_t DiskManager::RepairAndCheckVolume(VolumeExternal &volExternal, const std::string &volumeId)
{
    const std::string devPath = "/dev/block/" + volExternal.GetId();
    const std::string fsType = volExternal.GetFsTypeString();
    volExternal.SetState(CHECKING);
    SetVolumeStateLocked(volumeId, CHECKING);
    CommonEventPublisher::PublishVolumeResult(CHECKING, volExternal);

    int32_t fixErr = StorageDaemonAdapter::GetInstance().Repair(devPath, fsType);
    if (fixErr != ERR_OK) {
        LOGE("RepairAndCheck: Repair failed volumeId=%{public}s err=%{public}d", volumeId.c_str(), fixErr);
        volExternal.SetState(REPAIR_FINISH_FAIL);
        SetVolumeStateLocked(volumeId, REPAIR_FINISH_FAIL);
        CommonEventPublisher::PublishVolumeResult(REPAIR_FINISH_FAIL, volExternal);
        return fixErr;
    }

    if (ComputeVolumeMountPolicy(volExternal.GetDiskId(), fsType).useVoldataPath) {
        int32_t checkErr = StorageDaemonAdapter::GetInstance().Check(devPath, fsType, true);
        if (checkErr != ERR_OK) {
            LOGE("RepairAndCheck: Check failed volumeId=%{public}s err=%{public}d", volumeId.c_str(), checkErr);
            volExternal.SetState(REPAIR_FINISH_FAIL);
            SetVolumeStateLocked(volumeId, REPAIR_FINISH_FAIL);
            CommonEventPublisher::PublishVolumeResult(REPAIR_FINISH_FAIL, volExternal);
            return checkErr;
        }
    }
    CommonEventPublisher::PublishVolumeResult(REPAIR_FINISH_SUCCESS, volExternal);
    volExternal.SetState(UNMOUNTED);
    SetVolumeStateLocked(volumeId, UNMOUNTED);
    return E_OK;
}

int32_t DiskManager::NotifyVolumeEjecting(const std::string &volumeId,
                                          VolumeExternal &volExternal,
                                          const std::string &umountResult)
{
    const int32_t previousState = volExternal.GetState();
    volExternal.SetState(EJECTING);
    volExternal.SetUmountResult(umountResult);
    {
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        const auto it = volumeMap_.find(volumeId);
        if (it != volumeMap_.end()) {
            it->second.SetState(EJECTING);
            it->second.SetUmountResult(umountResult);
        }
    }
    CommonEventPublisher::PublishVolumeChange(EJECTING, volExternal);
    return previousState;
}

void DiskManager::RestoreVolumeState(const std::string &volumeId, VolumeExternal &volExternal, int32_t state)
{
    volExternal.SetState(state);
    std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
    const auto it = volumeMap_.find(volumeId);
    if (it != volumeMap_.end()) {
        it->second.SetState(state);
    }
}

void DiskManager::SaveVolumeFreeSize(VolumeExternal &volExternal)
{
    int64_t freeSize = 0;
    int32_t ret = GetFreeSizeOfVolume(volExternal.GetUuid(), freeSize);
    if (ret == E_OK) {
        if (freeSize < 0) {
            LOGW("Unmount: invalid freeSize=%{public}lld for volumeId=%{public}s, skip saving",
                static_cast<long long>(freeSize), volExternal.GetId().c_str());
        } else {
            volExternal.SetFreeSize(freeSize);
            LOGI("Unmount: saving freeSize=%{public}lld for volumeId=%{public}s",
                static_cast<long long>(freeSize), volExternal.GetId().c_str());
        }
    } else {
        LOGW("Unmount: failed to get freeSize for volumeId=%{public}s, ret=%{public}d",
            volExternal.GetId().c_str(), ret);
    }
}

bool DiskManager::DestroyVolumeByDiskIdAndPartNum(const std::string &diskId, int32_t partNum)
{
    LOGI("DestroyVolume enter diskId=%{public}s, partNum=%{public}d.", diskId.c_str(), partNum);
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        return false;
    }
    std::vector<std::string> volumeIds = disk.GetVolumeIds();
    VolumeExternal vol;
    bool found = false;
    for (const auto &item: volumeIds) {
        if (GetVolumeById(item, vol) != E_OK) {
            continue;
        }
        if (vol.GetPartitionNum() == partNum) {
            found = true;
            break;
        }
    }
    if (!found) {
        return false;
    }

    const int32_t stateBeforeUnmount = vol.GetState();
    // Already safely ejected (UNMOUNTED) or never mounted (DAMAGED): skip ForceUnmount
    // to avoid redundant EJECT/UNMOUNTED events for volumes without a mount point.
    if (stateBeforeUnmount != UNMOUNTED && stateBeforeUnmount != VolumeState::DAMAGED) {
        const int32_t unmountRet = ForceUnmount(vol.GetId());
        if (unmountRet != E_OK) {
            LOGE("DestroyVolumeByDiskIdAndPartNum: ForceUnmount failed volId=%{public}s ret=%{public}d",
                 vol.GetId().c_str(), unmountRet);
        }
    }

    const std::string devPath = "/dev/block/" + vol.GetId();
    const int32_t ret = StorageDaemonAdapter::GetInstance().DestroyBlockDeviceNode(devPath);
    if (ret != E_OK) {
        LOGI("Destroy volume failed devPath:%{public}s, ret:%{public}d", devPath.c_str(), ret);
        return false;
    }
    // Fuse and non-Fuse share the same remove events: REMOVED after safe eject or
    // for never-mounted (DAMAGED) volumes, BAD_REMOVAL otherwise.
    const bool isSafelyRemoved = (stateBeforeUnmount == UNMOUNTED) ||
        (stateBeforeUnmount == VolumeState::DAMAGED);
    CommonEventPublisher::PublishVolumeChange(isSafelyRemoved ? REMOVED : BAD_REMOVAL, vol);
    (void)OnVolumeDestroyed(vol.GetId());
    LOGI("DestroyVolume end.");
    return true;
}

void DiskManager::QueryAndAppendEncryptionStatusUnlocked(Disk &disk)
{
    const std::vector<std::string> &volumeIds = disk.GetVolumeIds();
    if (volumeIds.empty()) {
        LOGE("QueryAndAppendEncryptionStatusUnlocked: no volumes for disk %{public}s",
             disk.GetDiskId().c_str());
        return;
    }

    std::string volPath;
    for (const auto &volumeId : volumeIds) {
        auto it = volumeMap_.find(volumeId);
        if (it == volumeMap_.end()) {
            continue;
        }
        const std::string &path = it->second.GetPath();
        if (!path.empty() && path.find("/mnt/data/voldata/data") == 0) {
            volPath = path;
            break;
        }
    }

    if (volPath.empty()) {
        LOGE("QueryAndAppendEncryptionStatusUnlocked: no voldata mount path for disk %{public}s",
             disk.GetDiskId().c_str());
        return;
    }

    int32_t encStatus = 0;
    if (!PcEncryptionAdapter::GetInstance().QueryEncryptionStatus(volPath, encStatus)) {
        LOGE("Query encryption status failed for disk %{public}s", disk.GetDiskId().c_str());
        return;
    }

    LOGI("QueryAndAppendEncryptionStatusUnlocked encStatus=%{public}d for disk %{public}s",
         encStatus, disk.GetDiskId().c_str());
    std::unordered_map<std::string, std::string> extraKV;
    extraKV["encryptionStatus"] = std::to_string(encStatus);
    BlockInfo blockInfo;
    if (BlockInfoTable::GetInstance().TryCopyByDiskId(disk.GetDiskId(), blockInfo)) {
        disk.SetExtraInfo(BlockInfoTable::ToJsonStringWithExtras(blockInfo, extraKV));
        LOGI("QueryAndAppendEncryptionStatusUnlocked: encryptionStatus=%{public}d appended to disk extra info, "
             "diskId=%{public}s", encStatus, GetAnonyString(disk.GetDiskId()).c_str());
    }
}

int32_t DiskManager::BindBlockLoopDev(const std::string &diskId, uint64_t offset, uint64_t sizeLimit,
                                      std::string &loopPath)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDevPath(diskId);
    IpcDfxScope dfx("DiskManager::BindBlockLoopDev", DFX_STAGE_BIND_BLOCK_LOOP_DEV, VolumeOpType::BIND_BLOCK_LOOP_DEV,
                    reportInfo);
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        LOGE("BindBlockLoopDev: disk not found, diskId=%{public}s", diskId.c_str());
        return dfx.Finish(E_NON_EXIST);
    }
    if (disk.GetDiskType() != DiskType::USB_FLAG) {
        LOGE("BindBlockLoopDev: disk type not support, diskType=%{public}d.", disk.GetDiskType());
        return dfx.Finish(E_BIND_LOOP_DEV_FAILED);
    }
    if (IsVolumeBind(disk, offset, sizeLimit, loopPath)) {
        return dfx.Finish(E_OK);
    }
    std::vector<std::string> cmd = {"loopctl", "--oh", "-f", "-o", std::to_string(offset), "--sizelimit",
                                    std::to_string(sizeLimit), "--show", "/dev/block/" + diskId};
    std::vector<std::string> output;
    int32_t execRet = 0;
    int32_t ret = StorageDaemonAdapter::GetInstance().ExecuteCommand(cmd, execRet, output);
    if (ret != E_OK || output.empty()) {
        LOGE("BindBlockLoopDev failed, output len %{public}zu", output.size());
        return dfx.Finish(E_BIND_LOOP_DEV_FAILED);
    }
    std::vector<std::string> tempInfo = SplitRawDumpToLines(output[0]);
    if (tempInfo.empty()) {
        LOGE("BindBlockLoopDev failed: parsed output empty, diskId=%{public}s", diskId.c_str());
        return dfx.Finish(E_BIND_LOOP_DEV_FAILED);
    }
    loopPath = tempInfo[0];
    std::string volId = "vol-crypt-" + loopPath.substr(loopPath.find_last_of('/') + 1);
    VolumeCore vc(volId, 0, diskId);
    VolumeExternal volumeExternal(vc);
    volumeExternal.SetLoopPath(loopPath);
    volumeExternal.SetOffset(offset);
    volumeExternal.SetSizeLimit(sizeLimit);
    volumeExternal.SetState(VolumeState::UNMOUNTED);
    OnVolumeCreated(volumeExternal);
    LOGI("BindBlockLoopDev success, loopPath=%{public}s", loopPath.c_str());
    return dfx.Finish(E_OK);
}

int32_t DiskManager::CreateDmCryptVolume(const CryptParam &param, const std::string &loopPath, std::string &mapperName)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDevPath(loopPath);
    IpcDfxScope dfx("DiskManager::CreateDmCryptVolume", DFX_STAGE_CREATE_DM_CRYPT_VOLUME,
                    VolumeOpType::CREATE_DM_CRYPT_VOLUME, reportInfo);
    std::string volId = "vol-crypt-" + loopPath.substr(loopPath.find_last_of('/') + 1);
    VolumeExternal volumeExternal;
    if (GetVolumeById(volId, volumeExternal) != E_OK) {
        LOGE("CreateDmCryptVolume failed, this loopPath not bind");
        return dfx.Finish(E_NON_EXIST);
    }
    if (!volumeExternal.GetMapperPath().empty()) {
        mapperName = volumeExternal.GetMapperPath();
        LOGI("CreateDmCryptVolume success, loopPath has created, mapperPath=%{public}s", mapperName.c_str());
        return dfx.Finish(E_OK);
    }
    std::vector<std::string> cmd = {"cryptsetup", "open", "--type", param.GetType(),
                                    "--cipher", param.GetCipher(),
                                    "--key-size", std::to_string(param.GetKeySize()),
                                    "--key-file", param.GetKeyFile(), loopPath, mapperName};
    std::vector<std::string> output;
    int32_t execRet = 0;
    int32_t ret = StorageDaemonAdapter::GetInstance().ExecuteCommand(cmd, execRet, output);
    if (ret != E_OK) {
        LOGE("CreateDmCryptVolume failed, err=%{public}d", ret);
        return dfx.Finish(E_CREATE_DM_CRYPT_VOLUME_FAILED);
    }
    volumeExternal.SetMapperPath("/dev/mapper/" + mapperName);
    int32_t updateErr = UpdateVolumeExternal(volumeExternal);
    if (updateErr != E_OK) {
        return dfx.Finish(updateErr);
    }
    mapperName = volumeExternal.GetMapperPath();
    LOGI("CreateDmCryptVolume success, mapperPath=%{public}s", mapperName.c_str());
    return dfx.Finish(E_OK);
}

int32_t DiskManager::DestroyDmCryptVolume(const std::string &mapperName)
{
    VolumeReportInfo reportInfo;
    std::string mapperPath = "/dev/mapper/" + mapperName;
    reportInfo.WithDevPath(mapperPath);
    IpcDfxScope dfx("DiskManager::DestroyDmCryptVolume", DFX_STAGE_DESTROY_DM_CRYPT_VOLUME,
                    VolumeOpType::DESTROY_DM_CRYPT_VOLUME, reportInfo);
    std::vector<std::string> cmd = {"cryptsetup", "close", mapperPath};
    std::vector<std::string> output;
    int32_t execRet = 0;
    int32_t ret = StorageDaemonAdapter::GetInstance().ExecuteCommand(cmd, execRet, output);
    if (ret != E_OK) {
        LOGE("DestroyDmCryptVolume failed, err=%{public}d", ret);
        return dfx.Finish(E_DESTROY_DM_CRYPT_VOLUME_FAILED);
    }
    {
        std::unique_lock<std::shared_mutex> volWriteLock(volumeMapMutex_);
        for (auto &item : volumeMap_) {
            if (item.second.GetMapperPath() == mapperPath) {
                item.second.SetMapperPath("");
                break;
            }
        }
    }
    LOGI("DestroyDmCryptVolume success");
    return dfx.Finish(E_OK);
}

int32_t DiskManager::UnbindBlockLoopDev(const std::string &loopPath)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDevPath(loopPath);
    IpcDfxScope dfx("DiskManager::UnbindBlockLoopDev", DFX_STAGE_UNBIND_BLOCK_LOOP_DEV,
                    VolumeOpType::UNBIND_BLOCK_LOOP_DEV, reportInfo);
    std::vector<std::string> cmd = {"loopctl", "-d", loopPath};
    std::vector<std::string> output;
    int32_t execRet = 0;
    int32_t ret = StorageDaemonAdapter::GetInstance().ExecuteCommand(cmd, execRet, output);
    if (ret != E_OK) {
        LOGE("UnbindBlockLoopDev failed, err=%{public}d", ret);
        return dfx.Finish(E_UNBIND_LOOP_DEV_FAILED);
    }
    std::string volId = "vol-crypt-" + loopPath.substr(loopPath.find_last_of('/') + 1);
    OnVolumeDestroyed(volId);
    LOGI("UnbindBlockLoopDev success, loopPath=%{public}s", loopPath.c_str());
    return dfx.Finish(E_OK);
}

int32_t DiskManager::MountVolumeByPath(const std::string &diskId, const std::string &volPath,
                                       const MountParam &mountParam)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDiskId(diskId);
    reportInfo.WithDevPath(volPath);
    IpcDfxScope dfx("DiskManager::MountVolumeByPath", DFX_STAGE_MOUNT_VOL_BY_PATH,
                    VolumeOpType::MOUNT_VOL_BY_PATH, reportInfo);
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        LOGE("MountVolumeByPath: disk not found, diskId=%{public}s", diskId.c_str());
        return dfx.Finish(E_NON_EXIST);
    }
    if (disk.GetDiskType() != DiskType::USB_FLAG) {
        LOGE("MountVolumeByPath: disk type not support, diskType=%{public}d.", disk.GetDiskType());
        return dfx.Finish(E_MOUNT_VOL_BY_PATH_FAILED);
    }
    VolumeExternal volExternal;
    if (!LookupVolumeByCryptPath(diskId, volPath, volExternal)) {
        LOGE("MountVolumeByPath: volume not exist.");
        return dfx.Finish(E_NON_EXIST);
    }
    if (volExternal.GetState() == VolumeState::MOUNTED) {
        LOGE("MountVolumeByPath: volume status is mounted.");
        return dfx.Finish(E_VOL_STATE);
    }
    uint64_t mountFlag = ReadPersistUsbReadonlyMountFlagBits(false);
    if (mountParam.GetReadOnly()) {
        mountFlag |= static_cast<uint64_t>(MS_RDONLY);
    }
#ifdef CDC_STORAGE
    StorageDaemonAdapter::GetInstance().NoteDiskType(diskId, disk.GetDiskType(), volPath);
#endif
    int32_t res = InitAndMountVolume(volExternal, volPath, mountFlag);
    if (res != E_OK) {
        LOGI("MountVolumeByPath: mount failed, err=%{public}d", res);
        return dfx.Finish(res);
    }
    volExternal.SetState(VolumeState::MOUNTED);
    volExternal.SetFlags(disk.GetDiskType());
    volExternal.SetMountFlag(mountParam.GetReadOnly());
    int32_t updateErr = UpdateVolumeExternal(volExternal);
    if (updateErr != E_OK) {
        return dfx.Finish(updateErr);
    }
    CommonEventPublisher::PublishVolumeChange(MOUNTED, volExternal);
    LOGI("MountVolumeByPath: mount success");
    return dfx.Finish(E_OK);
}

int32_t DiskManager::UmountVolumeByPath(const std::string &diskId, const std::string &volPath)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDiskId(diskId);
    reportInfo.WithDevPath(volPath);
    IpcDfxScope dfx("DiskManager::UmountVolumeByPath", DFX_STAGE_UMOUNT_VOL_BY_PATH,
                    VolumeOpType::UMOUNT_VOL_BY_PATH, reportInfo);
    Disk disk;
    if (GetDiskById(diskId, disk) != E_OK) {
        LOGE("UmountVolumeByPath: disk not found, diskId=%{public}s", diskId.c_str());
        return dfx.Finish(E_NON_EXIST);
    }
    if (disk.GetDiskType() != DiskType::USB_FLAG) {
        LOGE("UmountVolumeByPath: disk type not support, diskType=%{public}d.", disk.GetDiskType());
        return dfx.Finish(E_UMOUNT_VOL_BY_PATH_FAILED);
    }
    VolumeExternal volExternal;
    if (!LookupVolumeByCryptPath(diskId, volPath, volExternal)) {
        LOGE("UmountVolumeByPath: volume not exist.");
        return dfx.Finish(E_NON_EXIST);
    }
    // DAMAGED 卷无挂载点，与 UNMOUNTED 同等按"已卸载"拒绝，避免空转 DoUnmountVolume
    if (volExternal.GetState() == VolumeState::UNMOUNTED ||
        volExternal.GetState() == VolumeState::DAMAGED) {
        LOGE("UmountVolumeByPath: volume has unmounted, state=%{public}d", volExternal.GetState());
        return dfx.Finish(E_VOL_STATE);
    }
    int32_t res = DoUnmountVolume(volExternal, false);
    if (res != E_OK) {
        LOGE("UmountVolumeByPath: umount failed, err=%{public}d", res);
        return dfx.Finish(res);
    }
    LOGI("UmountVolumeByPath: umount success");
    return dfx.Finish(E_OK);
}

bool DiskManager::LookupVolumeByCryptPath(const std::string &diskId, const std::string &cryptPath,
                                          VolumeExternal &out) const
{
    std::shared_lock<std::shared_mutex> volReadLock(volumeMapMutex_);
    for (const auto &item : volumeMap_) {
        if (item.second.GetDiskId() == diskId &&
            (item.second.GetLoopPath() == cryptPath || item.second.GetMapperPath() == cryptPath)) {
            out = item.second;
            return true;
        }
    }
    return false;
}

int32_t DiskManager::InitAndMountVolume(VolumeExternal &volExternal, const std::string &volPath, uint64_t mountFlag)
{
    int32_t res = InitVolume(volExternal, volPath);
    if (res != E_OK) {
        return res;
    }
    res = StorageDaemonAdapter::GetInstance().Mount(volPath, volExternal.GetPath(),
                                                    volExternal.GetFsTypeString(), mountFlag, "");
    if (res != E_OK) {
        LOGE("MountVolumeByPath: mount failed volId=%{public}s err=%{public}d", volPath.c_str(), res);
        return res;
    }
    return E_OK;
}

int32_t DiskManager::InitVolume(VolumeExternal &volExternal, const std::string &volPath)
{
    std::string uuid;
    std::string type;
    std::string label;
    int32_t err = StorageDaemonAdapter::GetInstance().ReadMetadata(volPath, uuid, type, label);
    if (err != E_OK) {
        LOGE("InitVolume: ReadMetadata failed err=%{public}d", err);
        return err;
    }
    if (!IsUuidValid(uuid)) {
        LOGE("InitVolume: uuid is invalid, uuid=%{public}s", GetAnonyString(uuid).c_str());
        return E_PARAMS_INVALID;
    }
    volExternal.SetFsUuid(uuid);
    if (label.empty()) {
        volExternal.SetDescription("MyUSB");
    } else {
        volExternal.SetDescription(label);
    }
    volExternal.SetFsType(volExternal.GetFsTypeByStr(type));
    volExternal.SetPath(std::string(EXTERNAL_MOUNT_ROOT) + uuid);
    return E_OK;
}

std::string DiskManager::CheckVolId(const std::string &volId)
{
    if (volId.empty()) {
        LOGE("CheckVolId: volId is empty");
        return "";
    }
    VolumeExternal external;
    if (GetVolumeById(volId, external) != E_OK) {
        LOGE("CheckVolId: volId not exist, volId = %{public}s", volId.c_str());
        return "";
    }
    if (volId.find("vol-crypt-") == 0) {
        if (!external.GetMapperPath().empty()) {
            return external.GetMapperPath();
        }
        if (!external.GetLoopPath().empty()) {
            return external.GetLoopPath();
        }
        return "";
    }
    return "/dev/block/" + volId;
}

bool DiskManager::IsVolumeBind(const Disk &disk, uint64_t offset, uint64_t sizeLimit, std::string &loopPath)
{
    std::vector<std::string> volumeIds = disk.GetVolumeIds();
    if (volumeIds.empty()) {
        return false;
    }
    for (const auto &item: volumeIds) {
        VolumeExternal vol;
        if (GetVolumeById(item, vol) != E_OK) {
            continue;
        }
        if (vol.GetOffset() == offset && vol.GetSizeLimit() == sizeLimit) {
            loopPath = vol.GetLoopPath();
            LOGI("IsVolumeBind: found bind loopPath=%{public}s", loopPath.c_str());
            return true;
        }
    }
    LOGI("IsVolumeBind: volume not bind");
    return false;
}

int32_t DiskManager::QueryDmDeviceFsType(const std::string &dmPath, std::string &fsType)
{
    std::string uuid;
    std::string label;
    (void)StorageDaemonAdapter::GetInstance().ReadMetadata(dmPath, uuid, fsType, label);
    if (fsType.empty()) {
        LOGW("QueryDmDeviceFsType: no filesystem found, dmPath=%{public}s", dmPath.c_str());
        return E_FSTYPE_NOT_EXIST;
    }
    return E_OK;
}

int32_t DiskManager::MountDmDevice(const std::string &diskId, const std::string &dmPath,
                                   const std::string &dstPath, const std::string &fsType,
                                   const MountParam &mountParam)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDiskId(diskId).WithDevPath(dmPath).WithFsType(fsType);
    IpcDfxScope dfx("DiskManager::MountDmDevice", DFX_STAGE_MOUNT_DM_DEVICE,
                    VolumeOpType::MOUNT_DM_DEVICE, reportInfo);
    LOGI("MountDmDevice diskId=%{public}s dmPath=%{public}s dstPath=%{public}s fsType=%{public}s",
         diskId.c_str(), dmPath.c_str(), dstPath.c_str(), fsType.c_str());
    if (!HasDisk(diskId)) {
        LOGE("MountDmDevice: disk not found, diskId=%{public}s", diskId.c_str());
        return dfx.Finish(E_NON_EXIST);
    }
    std::string actualFsType;
    int32_t err = QueryDmDeviceFsType(dmPath, actualFsType);
    if (err != E_OK) {
        return dfx.Finish(err);
    }
    if (actualFsType != fsType) {
        LOGE("MountDmDevice: fsType mismatch, actual=%{public}s expected=%{public}s",
             actualFsType.c_str(), fsType.c_str());
        return dfx.Finish(E_FSTYPE_MISMATCH);
    }
    uint64_t mountFlag = 0;
    if (mountParam.GetReadOnly()) {
        LOGW("MountDmDevice: mountParam is readonly");
        mountFlag |= static_cast<uint64_t>(MS_RDONLY);
    }
    err = StorageDaemonAdapter::GetInstance().Mount(dmPath, dstPath, fsType, mountFlag,
                                                    mountParam.GetMountData());
    if (err != E_OK) {
        LOGE("MountDmDevice: mount failed, err=%{public}d", err);
        return dfx.Finish(E_DM_MOUNT_FAILED);
    }
    LOGI("MountDmDevice: mount success");
    return dfx.Finish(E_OK);
}

int32_t DiskManager::FormatDmDevice(const std::string &diskId, const std::string &dmPath,
                                    const std::string &fsType)
{
    VolumeReportInfo reportInfo;
    reportInfo.WithDiskId(diskId).WithDevPath(dmPath).WithFsType(fsType);
    IpcDfxScope dfx("DiskManager::FormatDmDevice", DFX_STAGE_FORMAT_DM_DEVICE,
                    VolumeOpType::FORMAT_DM_DEVICE, reportInfo);
    LOGI("FormatDmDevice diskId=%{public}s dmPath=%{public}s fsType=%{public}s", diskId.c_str(),
         dmPath.c_str(), fsType.c_str());
    if (!HasDisk(diskId)) {
        LOGE("FormatDmDevice: disk not found, diskId=%{public}s", diskId.c_str());
        return dfx.Finish(E_NON_EXIST);
    }
    int32_t err = StorageDaemonAdapter::GetInstance().FormatVolume(dmPath, fsType, "/dev/block/" + diskId,
                                                                   "", 0);
    if (err != E_OK) {
        LOGE("FormatDmDevice: format failed, err=%{public}d", err);
        return dfx.Finish(E_DM_FORMAT_FAILED);
    }
    LOGI("FormatDmDevice: format success");
    return dfx.Finish(E_OK);
}
} // namespace DiskManager
} // namespace OHOS
