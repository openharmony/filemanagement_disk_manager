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

#include "disk_manager_provider.h"

#include <atomic>
#include <cinttypes>
#include <climits>
#include <condition_variable>
#include <memory>
#include <regex>
#include <sstream>

#include <iservice_registry.h>

#include "block_info_table.h"
#include "disk_manager.h"
#include "disk_manager_dfx.h"
#include "disk_manager_errno.h"
#include "disk_manager_hilog.h"
#include "disk_manager_utils.h"
#include "errors.h"
#include "ipc_caller_auth.h"
#include "ipc_skeleton.h"
#include "partition_types.h"
#include "crypt_param.h"
#include "storage_daemon_adapter.h"
#include "disk_manager_radar.h"
#include "uevent_bootstrap.h"
#include "voldata_uuid_store.h"
#include "account_error_no.h"
#include "sandbox_helper.h"
#include "authorization_client.h"
#include "authorization_common.h"
#include "authorization_callback.h"

namespace OHOS {
namespace DiskManager {

using namespace OHOS::DiskManager;
namespace {
constexpr pid_t STORAGEDAEMON_UID = 0;
constexpr pid_t STORAGE_MANAGER_UID = 1090;
constexpr size_t UEVENT_RAW_MAX_LEN = 4096;
constexpr size_t OP_DIAG_RAW_MAX_LEN = 8192;
constexpr uint32_t IDLE_CHECK_INTERVAL_MS = 3U * 60U * 1000U;
constexpr uint32_t EPOLL_INTERVAL_MS = 10;
#ifdef PC_MANAGER
constexpr pid_t CRYPTO_USB_MGR_SERVICE_UID = 7060;
constexpr pid_t PC_ENC_EXT_SERVICE_UID = 7075;
constexpr size_t MOUNT_DATA_MAX_LEN = 4096;
#endif
// 台式机数据盘格式化鉴权权限名
constexpr const char *FORMAT_DATA_DISK_PRIVILEGE = "ohos.privilege.format_data_disk";
#ifndef AUTH_WAIT_TIMEOUT_SEC
constexpr int32_t AUTH_WAIT_TIMEOUT_SEC = 3600;
#endif
struct AuthState {
    std::mutex mtx;
    std::condition_variable cv;
    int32_t resultCode = 0;
    bool completed = false;
};

class FormatAuthCallback : public AccountSA::AuthorizationCallback {
public:
    explicit FormatAuthCallback(std::shared_ptr<AuthState> state) : state_(std::move(state)) {}
    ~FormatAuthCallback() override = default;

    ErrCode OnResult(int32_t resultCode, const AccountSA::AuthorizationResult &result) override
    {
        {
            std::lock_guard<std::mutex> lock(state_->mtx);
            if (!state_->completed) {
                state_->resultCode = (resultCode != ERR_OK)
                    ? resultCode
                    : static_cast<int32_t>(result.resultCode);
                state_->completed = true;
            }
        }
        state_->cv.notify_one();
        return ERR_OK;
    }

    ErrCode OnConnectAbility(const AccountSA::ConnectAbilityInfo &info,
                             const sptr<IRemoteObject> &callback) override
    {
        (void)info;
        (void)callback;
        return ERR_OK;
    }

private:
    std::shared_ptr<AuthState> state_;
};

inline int32_t IpcDfxRet(IpcDfxScope &dfx, int32_t ret)
{
    return dfx.Finish(ret);
}

void ApplyVolumeOpDiagReport(const OpDiagReport &report)
{
    if (report.funcName.find("ReadMetadata") != std::string::npos) {
        DiskManagerRadar::GetInstance().ReportMetadataFault(report.funcName, report.ret, report.info);
        return;
    }
    DiskManagerRadar::GetInstance().ReportVolumeFault(report.funcName, report.bizStage, report.opType, report.ret,
        report.info);
}
} // namespace

REGISTER_SYSTEM_ABILITY_BY_ID(DiskManagerProvider, DISK_MANAGER_SA_ID, false);

DiskManagerProvider::DiskManagerProvider(int32_t saId, bool runOnCreate) : SystemAbility(saId, runOnCreate) {}

DiskManagerProvider::~DiskManagerProvider()
{
    StopIdleMonitor();
}

void DiskManagerProvider::OnStart()
{
    LOGI("OnStart begin");
    UeventBootstrap::Init();
    const int32_t reloadErr = BlockInfoTable::GetInstance().ReloadFromDaemon();
    LOGI("OnStart BlockInfoTable::ReloadFromDaemon ret=%{public}d", reloadErr);
    const int32_t voldataMapErr = VoldataUuidStore::GetInstance().Init();
    LOGI("OnStart VoldataUuidStore::Init ret=%{public}d", voldataMapErr);
    const bool published = SystemAbility::Publish(this);
    if (!published) {
        LOGE("Publish failed");
    }
    StartIdleMonitor();
    LOGW("OnStart end");
}

void DiskManagerProvider::OnStop()
{
    LOGI("OnStop begin");
    StopIdleMonitor();
    LOGW("OnStop end");
}

void DiskManagerProvider::StartIdleMonitor()
{
    LOGI("StartIdleMonitor begin");
    idleMonitorStopped_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(idleTimerMutex_);
        if (idleTimer_ != nullptr) {
            LOGI("StartIdleMonitor: timer already running, skip");
            return;
        }
        idleTimer_ = std::make_unique<Utils::Timer>("DiskManagerIdle", EPOLL_INTERVAL_MS);
        idleTimer_->Setup();
        idleTimerId_ = idleTimer_->Register([this]() { CheckAndUnloadIfIdle(); }, IDLE_CHECK_INTERVAL_MS);
        LOGI("StartIdleMonitor intervalMs=%{public}u", IDLE_CHECK_INTERVAL_MS);
    }
    LOGI("StartIdleMonitor end");
}

void DiskManagerProvider::StopIdleMonitor()
{
    LOGI("StopIdleMonitor begin");
    idleMonitorStopped_.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(idleTimerMutex_);
    if (idleTimer_ == nullptr) {
        LOGI("StopIdleMonitor: timer not running, skip");
        return;
    }
    idleTimer_->Unregister(idleTimerId_);
    idleTimer_->Shutdown();
    idleTimer_.reset();
    idleTimerId_ = 0;
    LOGI("StopIdleMonitor end");
}

void DiskManagerProvider::BeginPendingStorageDaemonCallback()
{
    pendingStorageDaemonCallbackCount_.fetch_add(1, std::memory_order_acq_rel);
}

void DiskManagerProvider::EndPendingStorageDaemonCallback()
{
    pendingStorageDaemonCallbackCount_.fetch_sub(1, std::memory_order_acq_rel);
}

void DiskManagerProvider::CheckAndUnloadIfIdle()
{
    std::lock_guard<std::mutex> lock(unloadUeventMutex_);
    if (idleMonitorStopped_.load(std::memory_order_acquire)) {
        return;
    }
    if (DiskManager::GetInstance().HasManagedResources()) {
        LOGI("CheckAndUnloadIfIdle: managed resources exist, skip unload");
        return;
    }
    const int32_t pendingCallbacks = pendingStorageDaemonCallbackCount_.load(std::memory_order_acquire);
    if (pendingCallbacks > 0) {
        LOGI("CheckAndUnloadIfIdle: pending storage_daemon callback count=%{public}d, skip unload",
             pendingCallbacks);
        return;
    }
    isUnloading_.store(true);
    LOGI("CheckAndUnloadIfIdle: unloading SA");
    auto samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (samgr == nullptr) {
        LOGE("CheckAndUnloadIfIdle: GetSystemAbilityManager failed");
        isUnloading_.store(false);
        return;
    }
    const int32_t ret = samgr->UnloadSystemAbility(DISK_MANAGER_SA_ID);
    if (ret != ERR_OK) {
        LOGE("CheckAndUnloadIfIdle: UnloadSystemAbility failed ret=%{public}d", ret);
        isUnloading_.store(false);
        return;
    }
    LOGW("CheckAndUnloadIfIdle: UnloadSystemAbility success");
}

int32_t DiskManagerProvider::ResolveBurnOptionsPath(const std::string &burnOptions, const std::string &bundleName,
    int32_t userId, std::string &resolvedOptions)
{
    const std::string uriPrefix = "file://";
    std::istringstream ss(burnOptions);
    std::string line;
    std::string result;
    while (std::getline(ss, line)) {
        auto pos = line.find('=');
        if (pos == std::string::npos || line.substr(0, pos) != "burnPath") {
            result += line;
            result += '\n';
            continue;
        }
        std::string value = line.substr(pos + 1);
        if (value.empty()) {
            result += line;
            result += '\n';
            continue;
        }
        if (value.rfind(uriPrefix, 0) != 0) {
            LOGE("ResolveBurnOptionsPath: burnPath is not uri, uri=%{public}s, bundle=%{public}s, "
                "userId=%{public}d", GetAnonyString(value).c_str(), bundleName.c_str(), userId);
            return E_PERMISSION_DENIED;
        }
        size_t start = uriPrefix.size();
        size_t end = value.find('/', start);
        std::string authority =
            (end == std::string::npos) ? value.substr(start) : value.substr(start, end - start);
        if (bundleName.empty() || authority != bundleName) {
            LOGE("ResolveBurnOptionsPath: uri not owned by caller, uri=%{public}s, bundle=%{public}s, "
                "userId=%{public}d", GetAnonyString(value).c_str(), bundleName.c_str(), userId);
            return E_PERMISSION_DENIED;
        }
        std::string path;
        int32_t ret = AppFileService::SandboxHelper::GetPhysicalPath(value, std::to_string(userId), path);
        if (ret != 0 || path.empty()) {
            LOGE("ResolveBurnOptionsPath: convert uri failed, ret=%{public}d, uri=%{public}s, "
                "bundle=%{public}s, userId=%{public}d", ret, GetAnonyString(value).c_str(),
                bundleName.c_str(), userId);
            return E_PARAMS_INVALID;
        }
        result += "burnPath=" + path;
        result += '\n';
    }
    resolvedOptions = std::move(result);
    return E_OK;
}

bool DiskManagerProvider::ValidateBurnOptionsSubfields(const std::string &burnOptions)
{
    if (IsFilePathInvalid(burnOptions)) {
        return false;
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
        if (key == "burnPath" || key == "diskName") {
            if (IsFilePathInvalid(val)) {
                LOGE("ValidateBurnOptionsSubfields: %{public}s value invalid", key.c_str());
                return false;
            }
        }
    }
    return true;
}

bool DiskManagerProvider::CheckStorageDaemonPermission()
{
    return IpcCallerAuth::VerifyNativeCallerMatches("storage_daemon", STORAGEDAEMON_UID);
}

bool DiskManagerProvider::IsStorageManagerCaller() const
{
    return IpcCallerAuth::VerifyNativeCallerMatches("storage_manager", STORAGE_MANAGER_UID);
}

int32_t DiskManagerProvider::Mount(const std::string &volumeId, const MountParam &mountParam)
{
    LOGI("Mount volumeId=%{public}s", volumeId.c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("Mount: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("Mount: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("Mount: volumeId is invalid");
        return E_NON_EXIST;
    }
    const int32_t err = DiskManager::GetInstance().Mount(volumeId, mountParam);
    LOGW("Mount volumeId=%{public}s err=%{public}d", volumeId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::Unmount(const std::string &volumeId)
{
    LOGI("Unmount volumeId=%{public}s", volumeId.c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("Unmount: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("Unmount: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("Unmount: volumeId is invalid");
        return E_NON_EXIST;
    }
    const int32_t err = DiskManager::GetInstance().Unmount(volumeId);
    LOGW("Unmount volumeId=%{public}s err=%{public}d", volumeId.c_str(), err);
    return err;
}

bool DiskManagerProvider::IsDataDisk(const std::string &volumeId) const
{
    // volumeId -> diskId -> Disk::IsInternalDataDisk()
    VolumeExternal vol;
    if (DiskManager::GetInstance().GetVolumeById(volumeId, vol) != E_OK) {
        LOGE("IsDataDisk: volume %{public}s not found", volumeId.c_str());
        return false;
    }
    Disk disk;
    if (DiskManager::GetInstance().GetDiskById(vol.GetDiskId(), disk) != E_OK) {
        LOGE("IsDataDisk: disk %{public}s not found", vol.GetDiskId().c_str());
        return false;
    }
    return disk.IsInternalDataDisk();
}

bool DiskManagerProvider::IsDataDiskByDiskId(const std::string &diskId) const
{
    Disk disk;
    if (DiskManager::GetInstance().GetDiskById(diskId, disk) != E_OK) {
        LOGE("IsDataDiskByDiskId: disk %{public}s not found", diskId.c_str());
        return false;
    }
    return disk.IsInternalDataDisk();
}

int32_t DiskManagerProvider::CheckAdminAuthorization()
{
    auto state = std::make_shared<AuthState>();
    auto callback = std::make_shared<FormatAuthCallback>(state);
    AccountSA::AcquireAuthorizationOptions options;
    options.isReuseNeeded = false;
    options.isInteractionAllowed = true;
    options.subjectInfo.emplace();
    options.subjectInfo->pid = IPCSkeleton::GetCallingPid();
    options.subjectInfo->uid = IPCSkeleton::GetCallingAppUid();
    options.subjectInfo->customName = "";
    ErrCode acquireRet = AccountSA::AuthorizationClient::GetInstance().AcquireAuthorization(
        FORMAT_DATA_DISK_PRIVILEGE, options, callback);
    if (acquireRet != ERR_OK) {
        LOGE("CheckAdminAuthorization: AcquireAuthorization failed, ret=%{public}d", acquireRet);
        return E_PERMISSION_DENIED;
    }

    std::unique_lock<std::mutex> lock(state->mtx);
    auto authTimeout = std::chrono::seconds(AUTH_WAIT_TIMEOUT_SEC);
    bool notified = state->cv.wait_for(lock, authTimeout, [&state]() { return state->completed; });
    if (!notified) {
        LOGE("CheckAdminAuthorization: wait timeout (%{public}ds)", AUTH_WAIT_TIMEOUT_SEC);
        return E_PERMISSION_DENIED;
    }
    if (state->resultCode != AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS) {
        LOGE("CheckAdminAuthorization: authorization denied, resultCode=%{public}d", state->resultCode);
        return E_PERMISSION_DENIED;
    }
    return E_OK;
}

int32_t DiskManagerProvider::Format(const std::string &volumeId, const std::string &fsType)
{
    LOGI("Format volumeId=%{public}s fsType=%{public}s", volumeId.c_str(), fsType.c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("Format: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_FORMAT_MANAGER)) {
        LOGE("Format: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("Format: volumeId is invalid");
        return E_PARAMS_INVALID;
    }
    bool needAdminAuth = IsDataDisk(volumeId);
    if (needAdminAuth) {
        if (dataDiskFormatBusy_.exchange(true)) {
            LOGE("Format: another data-disk format/partition operation in progress");
            return E_BUSY;
        }
        int32_t authRet = CheckAdminAuthorization();
        if (authRet != E_OK) {
            LOGE("Format: admin authorization failed, ret=%{public}d", authRet);
            dataDiskFormatBusy_.store(false);
            return authRet;
        }
    }
    const int32_t err = DiskManager::GetInstance().Format(volumeId, fsType);
    LOGW("Format volumeId=%{public}s err=%{public}d", volumeId.c_str(), err);
    if (needAdminAuth) {
        ErrCode releaseRet = AccountSA::AuthorizationClient::GetInstance().ReleaseAuthorization(
            FORMAT_DATA_DISK_PRIVILEGE);
        if (releaseRet != ERR_OK) {
            LOGE("Format: ReleaseAuthorization failed, ret=%{public}d", releaseRet);
        }
        dataDiskFormatBusy_.store(false);
    }
    return err;
}

int32_t DiskManagerProvider::TryToFix(const std::string &volumeId)
{
    LOGI("TryToFix volumeId=%{public}s", volumeId.c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("TryToFix: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("TryToFix: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("TryToFix: volumeId is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().TryToFix(volumeId);
    LOGW("TryToFix volumeId=%{public}s err=%{public}d", volumeId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::SetVolumeDescription(const std::string &fsUuid, const std::string &description)
{
    LOGI("SetVolumeDescription fsUuid=%{public}s", GetAnonyString(fsUuid).c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("SetVolumeDescription: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("SetVolumeDescription: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsUuidValid(fsUuid)) {
        LOGE("SetVolumeDescription: fsUuid is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().SetVolumeDescription(fsUuid, description);
    LOGW("SetVolumeDescription fsUuid=%{public}s err=%{public}d", GetAnonyString(fsUuid).c_str(), err);
    return err;
}

int32_t DiskManagerProvider::GetAllVolumes(std::vector<VolumeExternal> &vecOfVol)
{
    LOGI("GetAllVolumes");
    bool isSystemApp = IpcCallerAuth::IsCallingSystemApp();
    if (isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_STORAGE_MANAGER)) {
        LOGE("GetAllVolumes: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("GetAllVolumes: permission denied");
        return E_PERMISSION_DENIED;
    }
    int32_t err = DiskManager::GetInstance().GetAllVolumes(vecOfVol);
    LOGI("GetAllVolumes count=%{public}zu err=%{public}d", vecOfVol.size(), err);
    return err;
}

int32_t DiskManagerProvider::GetVolumeByUuid(const std::string &fsUuid, VolumeExternal &vc)
{
    LOGI("GetVolumeByUuid fsUuid=%{public}s", GetAnonyString(fsUuid).c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("GetVolumeByUuid: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_STORAGE_MANAGER)) {
        LOGE("GetVolumeByUuid: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsUuidValid(fsUuid)) {
        LOGE("GetVolumeByUuid: fsUuid is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().GetVolumeByUuid(fsUuid, vc);
    LOGI("GetVolumeByUuid fsUuid=%{public}s err=%{public}d", GetAnonyString(fsUuid).c_str(), err);
    return err;
}

int32_t DiskManagerProvider::GetVolumeById(const std::string &volumeId, VolumeExternal &vc)
{
    LOGI("GetVolumeById volumeId=%{public}s", volumeId.c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("GetVolumeById: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_STORAGE_MANAGER)) {
        LOGE("GetVolumeById: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("GetVolumeById: volumeId is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().GetVolumeById(volumeId, vc);
    LOGI("GetVolumeById volumeId=%{public}s err=%{public}d", volumeId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::GetFreeSizeOfVolume(const std::string &volumeUuid, int64_t &freeSize)
{
    bool isSystemApp = IpcCallerAuth::IsCallingSystemApp();
    if (isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_STORAGE_MANAGER)) {
        LOGE("GetFreeSizeOfVolume: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("GetFreeSizeOfVolume: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsUuidValid(volumeUuid)) {
        LOGE("GetFreeSizeOfVolume: volumeUuid is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().GetFreeSizeOfVolume(volumeUuid, freeSize);
    LOGW("GetFreeSizeOfVolume volumeUuid=%{public}s, freeSize=%{public}lld, err=%{public}d",
         GetAnonyString(volumeUuid).c_str(), static_cast<long long>(freeSize), err);
    return err;
}

int32_t DiskManagerProvider::GetTotalSizeOfVolume(const std::string &volumeUuid, int64_t &totalSize)
{
    bool isSystemApp = IpcCallerAuth::IsCallingSystemApp();
    if (isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_STORAGE_MANAGER)) {
        LOGE("GetTotalSizeOfVolume: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("GetTotalSizeOfVolume: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsUuidValid(volumeUuid)) {
        LOGE("GetTotalSizeOfVolume: volumeUuid is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().GetTotalSizeOfVolume(volumeUuid, totalSize);
    LOGW("GetTotalSizeOfVolume volumeUuid=%{public}s, totalSize=%{public}lld, err=%{public}d",
         GetAnonyString(volumeUuid).c_str(), static_cast<long long>(totalSize), err);
    return err;
}

int32_t DiskManagerProvider::Partition(const std::string &diskId, int32_t type)
{
    LOGI("Partition diskId=%{public}s type=%{public}d", diskId.c_str(), type);
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("Partition: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_FORMAT_MANAGER)) {
        LOGE("Partition: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("Partition: diskId is invalid");
        return E_PARAMS_INVALID;
    }
    bool needAdminAuth = IsDataDiskByDiskId(diskId);
    if (needAdminAuth) {
        if (dataDiskFormatBusy_.exchange(true)) {
            LOGE("Partition: another data-disk format/partition operation in progress");
            return E_BUSY;
        }
        int32_t authRet = CheckAdminAuthorization();
        if (authRet != E_OK) {
            LOGE("Partition: admin authorization failed, ret=%{public}d", authRet);
            dataDiskFormatBusy_.store(false);
            return authRet;
        }
    }
    const int32_t err = DiskManager::GetInstance().Partition(diskId, type);
    LOGW("Partition diskId=%{public}s err=%{public}d", diskId.c_str(), err);
    if (needAdminAuth) {
        ErrCode releaseRet = AccountSA::AuthorizationClient::GetInstance().ReleaseAuthorization(
            FORMAT_DATA_DISK_PRIVILEGE);
        if (releaseRet != ERR_OK) {
            LOGE("Partition: ReleaseAuthorization failed, ret=%{public}d", releaseRet);
        }
        dataDiskFormatBusy_.store(false);
    }
    return err;
}

int32_t DiskManagerProvider::OnBlockDiskUevent(const std::string &rawUeventMsg)
{
    // skip event if SA is unloading to avoid blocking storage_daemon
    if (isUnloading_.load()) {
        LOGW("OnBlockDiskUevent: SA is unloading, skip event");
        return E_SA_IS_UNLOADING;
    }
    std::lock_guard<std::mutex> lock(unloadUeventMutex_);
    if (isUnloading_.load()) {
        LOGW("OnBlockDiskUevent: SA is unloading, skip event");
        return E_SA_IS_UNLOADING;
    }

    VolumeReportInfo info;
    info.extra = DfxTruncate(rawUeventMsg);
    IpcDfxScope dfx("DiskManagerProvider::OnBlockDiskUevent", DFX_STAGE_UEVENT_PARSE, VolumeOpType::OTHER, info);
    LOGW("OnBlockDiskUevent len=%{public}zu", rawUeventMsg.size());
    BeginPendingStorageDaemonCallback();
    if (!CheckStorageDaemonPermission()) {
        EndPendingStorageDaemonCallback();
        return IpcDfxRet(dfx, E_PERMISSION_DENIED);
    }
    if (rawUeventMsg.size() > UEVENT_RAW_MAX_LEN) {
        LOGE("OnBlockDiskUevent: rawUeventMsg msg too long, size=%{public}zu", rawUeventMsg.size());
        EndPendingStorageDaemonCallback();
        return IpcDfxRet(dfx, E_PARAMS_INVALID);
    }
    if (IsFilePathInvalid(rawUeventMsg)) {
        LOGE("rawUeventMsg is invalid.");
        EndPendingStorageDaemonCallback();
        return IpcDfxRet(dfx, E_PARAMS_INVALID);
    }
    const int32_t ret = UeventBootstrap::OnBlockDiskUevent(rawUeventMsg);
    EndPendingStorageDaemonCallback();
    LOGW("OnBlockDiskUevent err=%{public}d", ret);
    return IpcDfxRet(dfx, ret);
}

int32_t DiskManagerProvider::ReportVolumeOpDiag(const std::string &opDiag)
{
    LOGI("ReportVolumeOpDiag len=%{public}zu", opDiag.size());
    BeginPendingStorageDaemonCallback();
    if (!CheckStorageDaemonPermission()) {
        EndPendingStorageDaemonCallback();
        return E_PERMISSION_DENIED;
    }
    if (opDiag.empty() || opDiag.size() > OP_DIAG_RAW_MAX_LEN) {
        EndPendingStorageDaemonCallback();
        return DiskManagerErrNo::E_OK;
    }
    OpDiagReport report = ParseOpDiagReport(opDiag);
    if (report.valid && report.ret != DiskManagerErrNo::E_OK) {
        ApplyVolumeOpDiagReport(report);
    }
    EndPendingStorageDaemonCallback();
    return DiskManagerErrNo::E_OK;
}

int32_t DiskManagerProvider::GetAllDisks(std::vector<Disk> &vecOfDisk)
{
    LOGI("GetAllDisks");
    bool isSystemApp = IpcCallerAuth::IsCallingSystemApp();
    if (isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("GetAllDisks: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("GetAllDisks: permission denied");
        return E_PERMISSION_DENIED;
    }
    const int32_t err = DiskManager::GetInstance().GetAllDisks(vecOfDisk);
    LOGI("GetAllDisks count=%{public}zu err=%{public}d", vecOfDisk.size(), err);
    return err;
}

int32_t DiskManagerProvider::GetDiskById(const std::string &diskId, Disk &disk)
{
    LOGI("GetDiskById diskId=%{public}s.", diskId.c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("GetDiskById: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IsStorageManagerCaller() && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("GetDiskById: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (diskId.empty()) {
        LOGI("diskId is empty.");
        return E_PARAMS_INVALID;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("GetDiskById: diskId is invalid");
        return E_NON_EXIST;
    }
    const int32_t err = DiskManager::GetInstance().GetDiskById(diskId, disk);
    LOGI("GetDiskById diskId=%{public}s err=%{public}d", diskId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::QueryUsbIsInUse(const std::string &diskPath, bool &isInUse)
{
    LOGI("QueryUsbIsInUse pathLen=%{public}zu", diskPath.size());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("the caller is not sysapp");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        return E_PERMISSION_DENIED;
    }
    if (!IsMountPathValid(diskPath)) {
        LOGE("mountPath is invalid.");
        return E_PARAMS_INVALID;
    }
    char realPath[PATH_MAX] = {0};
    if (realpath(diskPath.c_str(), realPath) == nullptr) {
        LOGE("DiskManagerProvider::QueryUsbIsInUse realpath failed, errno=%{public}d", errno);
        return E_PARAMS_INVALID;
    }
    isInUse = true;
    const int32_t err = StorageDaemonAdapter::GetInstance().QueryUsbIsInUse(realPath, isInUse);
    LOGI("QueryUsbIsInUse done err=%{public}d isInUse=%{public}d", err, static_cast<int32_t>(isInUse));
    return err != DiskManagerErrNo::E_OK ? E_QUERY_VOLUME_IN_USE_ERROR : DiskManagerErrNo::E_OK;
}

int32_t DiskManagerProvider::NotifyMtpMounted(const std::string &id,
                                              const std::string &path,
                                              const std::string &desc,
                                              const std::string &uuid,
                                              const std::string &fsType)
{
    LOGI("NotifyMtpMounted id=%{public}s fsType=%{public}s", id.c_str(), fsType.c_str());
    BeginPendingStorageDaemonCallback();
    if (!CheckStorageDaemonPermission()) {
        LOGE("DiskManagerProvider CheckStorageDaemonPermission error");
        EndPendingStorageDaemonCallback();
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(id)) {
        LOGE("id is invalid");
        EndPendingStorageDaemonCallback();
        return E_PARAMS_INVALID;
    }
    if (!IsUuidValid(uuid)) {
        LOGE("uuid is invalid");
        EndPendingStorageDaemonCallback();
        return E_PARAMS_INVALID;
    }
    if (!IsMountPathValid(path)) {
        LOGE("mountPath is invalid.");
        EndPendingStorageDaemonCallback();
        return E_PARAMS_INVALID;
    }
    char realPath[PATH_MAX] = {0};
    if (realpath(path.c_str(), realPath) == nullptr) {
        LOGE("DiskManagerProvider::NotifyMtpMounted realpath failed, errno=%{public}d", errno);
        EndPendingStorageDaemonCallback();
        return E_PARAMS_INVALID;
    }
    int32_t err = DiskManager::GetInstance().NotifyMtpMounted(id, realPath, desc, uuid, fsType);
    EndPendingStorageDaemonCallback();
    LOGW("NotifyMtpMounted id=%{public}s err=%{public}d", id.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::NotifyMtpUnmounted(const std::string &id, bool isBadRemove)
{
    LOGI("NotifyMtpUnmounted id=%{public}s isBadRemove=%{public}d", id.c_str(), static_cast<int>(isBadRemove));
    BeginPendingStorageDaemonCallback();
    if (!CheckStorageDaemonPermission()) {
        LOGE("DiskManagerProvider CheckStorageDaemonPermission error");
        EndPendingStorageDaemonCallback();
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(id)) {
        LOGE("id is invalid");
        EndPendingStorageDaemonCallback();
        return E_PARAMS_INVALID;
    }
    int32_t err = DiskManager::GetInstance().NotifyMtpUnmounted(id, isBadRemove);
    EndPendingStorageDaemonCallback();
    LOGW("NotifyMtpUnmounted id=%{public}s err=%{public}d", id.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::Erase(const std::string &volumeId)
{
    LOGI("Erase volumeId=%{public}s", volumeId.c_str());
    bool isSystemApp = IpcCallerAuth::IsCallingSystemApp();
    if (isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("Erase: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("Erase: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("Erase: volumeId is invalid");
        return E_PARAMS_INVALID;
    }
    std::string callerBundle = IpcCallerAuth::GetCallingBundleOrNativeProcessName();
    int32_t callerUserId = IpcCallerAuth::GetCallingUserId();
    const int32_t err = DiskManager::GetInstance().Erase(volumeId, callerBundle, callerUserId);
    LOGW("Erase volumeId=%{public}s err=%{public}d", volumeId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::Eject(const std::string &diskId)
{
    LOGI("Eject diskId=%{public}s", diskId.c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("Eject: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("Eject: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("Eject: diskId is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().Eject(diskId);
    LOGW("Eject diskId=%{public}s err=%{public}d", diskId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::CreateIsoImage(const std::string &volumeId, const std::string &filePath)
{
    LOGI("CreateIsoImage volumeId=%{public}s pathLen=%{public}zu", volumeId.c_str(), filePath.size());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("CreateIsoImage: caller is not system app");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("CreateIsoImage: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("CreateIsoImage: volumeId is invalid");
        return E_PARAMS_INVALID;
    }
    if (IsFilePathInvalid(filePath)) {
        LOGE("CreateIsoImage: filePath is invalid, path traversal detected");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().CreateIsoImage(volumeId, filePath);
    LOGW("CreateIsoImage volumeId=%{public}s err=%{public}d", volumeId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::BurnForNdk(const std::string &volumeId, const std::string &burnOptions)
{
    LOGI("BurnForNdk volumeId=%{public}s optsLen=%{public}zu", volumeId.c_str(), burnOptions.size());
    std::string callerBundle = IpcCallerAuth::GetCallingBundleOrNativeProcessName();
    int32_t callerUserId = IpcCallerAuth::GetCallingUserId();
    std::string resolvedOptions;
    int32_t ret = ResolveBurnOptionsPath(burnOptions, callerBundle, callerUserId, resolvedOptions);
    if (ret != E_OK) {
        LOGE("BurnForNdk: resolve burnPath failed, ret=%{public}d", ret);
        return ret;
    }
    return Burn(volumeId, resolvedOptions);
}

int32_t DiskManagerProvider::Burn(const std::string &volumeId, const std::string &burnOptions)
{
    LOGI("Burn volumeId=%{public}s optsLen=%{public}zu", volumeId.c_str(), burnOptions.size());
    bool isSystemApp = IpcCallerAuth::IsCallingSystemApp();
    if (isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("Burn: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("Burn: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("Burn: volumeId is invalid");
        return E_PARAMS_INVALID;
    }
    if (!ValidateBurnOptionsSubfields(burnOptions)) {
        LOGE("Burn: burnOptions subfield validation failed");
        return E_PARAMS_INVALID;
    }
    std::string callerBundle = IpcCallerAuth::GetCallingBundleOrNativeProcessName();
    int32_t callerUserId = IpcCallerAuth::GetCallingUserId();
    const int32_t err = DiskManager::GetInstance().Burn(volumeId, burnOptions, callerBundle, callerUserId);
    LOGW("Burn volumeId=%{public}s err=%{public}d", volumeId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct)
{
    LOGI("GetVolumeOpProcess volumeId=%{public}s", volumeId.c_str());
    bool isSystemApp = IpcCallerAuth::IsCallingSystemApp();
    if (isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        LOGE("GetVolumeOpProcess: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!isSystemApp && !IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("GetVolumeOpProcess: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsVolumeIdValid(volumeId)) {
        LOGE("GetVolumeOpProcess: volumeId is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().GetVolumeOpProcess(volumeId, progressPct);
    LOGI("GetVolumeOpProcess volumeId=%{public}s progressPct=%{public}d err=%{public}d",
        volumeId.c_str(), progressPct, err);
    return err;
}

int32_t DiskManagerProvider::GetPartitionTable(const std::string &diskId, PartitionTableInfo &out)
{
    LOGI("GetPartitionTable diskId=%{public}s.", diskId.c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("the caller is not sysapp");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_FORMAT_MANAGER)) {
        LOGE("GetPartitionTable: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (diskId.empty()) {
        LOGI("diskId is empty.");
        return E_PARAMS_INVALID;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("GetPartitionTable: diskId is invalid");
        return E_NON_EXIST;
    }
    const int32_t err = DiskManager::GetInstance().GetPartitionTable(diskId, out);
    LOGI("GetPartitionTable diskId=%{public}s err=%{public}d", diskId.c_str(), err);
    return err;
}

int32_t DiskManagerProvider::CreatePartition(const std::string &diskId, const PartitionParams &params)
{
    LOGI("CreatePartition diskId=%{public}s partitionNum=%{public}d.", diskId.c_str(), params.GetPartitionNum());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("the caller is not sysapp");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_FORMAT_MANAGER)) {
        LOGE("CreatePartition: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("CreatePartition: diskId is invalid");
        return E_PARAMS_INVALID;
    }
    if (params.GetPartitionNum() <= 0) {
        LOGE("CreatePartition: invalid partitionNum=%{public}d", params.GetPartitionNum());
        return E_PARAMS_INVALID;
    }
    if (params.GetStartSector() <= 0 || params.GetEndSector() <= 0 ||
        params.GetStartSector() >= params.GetEndSector()) {
        LOGE("CreatePartition: invalid sector range");
        return E_PARAMS_INVALID;
    }
    if (params.GetTypeCode().empty()) {
        LOGE("CreatePartition: typeCode is empty");
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().CreatePartition(diskId, params);
    LOGW("CreatePartition diskId=%{public}s partitionNum=%{public}d err=%{public}d",
         diskId.c_str(), params.GetPartitionNum(), err);
    return err;
}

int32_t DiskManagerProvider::DeletePartition(const std::string &diskId, int32_t partitionNum)
{
    LOGI("DeletePartition diskId=%{public}s partitionNum=%{public}d", diskId.c_str(), partitionNum);
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("the caller is not sysapp");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_FORMAT_MANAGER)) {
        LOGE("DeletePartition: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("DeletePartition: diskId is invalid");
        return E_PARAMS_INVALID;
    }
    if (partitionNum <= 0) {
        LOGE("DeletePartition: invalid partitionNum=%{public}d", partitionNum);
        return E_PARAMS_INVALID;
    }
    const int32_t err = DiskManager::GetInstance().DeletePartition(diskId, partitionNum);
    LOGW("DeletePartition diskId=%{public}s partitionNum=%{public}d err=%{public}d",
         diskId.c_str(), partitionNum, err);
    return err;
}

int32_t DiskManagerProvider::FormatPartition(const std::string &diskId, int32_t partitionNum,
                                             const FormatParams &params)
{
    LOGI("FormatPartition diskId=%{public}s partitionNum=%{public}d fsType=%{public}s", diskId.c_str(),
         partitionNum, params.GetFsType().c_str());
    if (!IpcCallerAuth::IsCallingSystemApp()) {
        LOGE("the caller is not sysapp");
        return E_SYS_APP_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_FORMAT_MANAGER)) {
        LOGE("FormatPartition: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("FormatPartition: diskId is invalid");
        return E_PARAMS_INVALID;
    }
    if (partitionNum <= 0) {
        LOGE("FormatPartition: invalid partitionNum=%{public}d", partitionNum);
        return E_PARAMS_INVALID;
    }
    if (params.GetFsType().empty()) {
        LOGE("FormatPartition: fsType is empty");
        return E_PARAMS_INVALID;
    }
    if (!params.GetQuickFormat()) {
        LOGE("FormatPartition: quickFormat is invalid");
        return E_PARAMS_INVALID;
    }
    int32_t ret = DiskManager::GetInstance().FormatPartition(diskId, partitionNum, params);
    LOGW("FormatPartition done diskId=%{public}s partitionNum=%{public}d ret=%{public}d",
         diskId.c_str(), partitionNum, ret);
    return ret;
}

int32_t DiskManagerProvider::GetExternalDiskInfos(std::vector<ExternalDiskInfo> &vecOfDiskInfo)
{
    LOGI("GetExternalDiskInfos");
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("GetExternalDiskInfos: permission denied");
        return E_PERMISSION_DENIED;
    }
    const int32_t err = DiskManager::GetInstance().GetExternalDiskInfos(vecOfDiskInfo);
    LOGI("GetExternalDiskInfos count=%{public}zu err=%{public}d", vecOfDiskInfo.size(), err);
    return err;
}

int32_t DiskManagerProvider::GetExternalVolumeInfos(std::vector<ExternalVolumeInfo> &vecOfVolInfo)
{
    LOGI("GetExternalVolumeInfos");
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("GetExternalVolumeInfos: permission denied");
        return E_PERMISSION_DENIED;
    }
    const int32_t err = DiskManager::GetInstance().GetExternalVolumeInfos(vecOfVolInfo);
    LOGI("GetExternalVolumeInfos count=%{public}zu err=%{public}d", vecOfVolInfo.size(), err);
    return err;
}

int32_t DiskManagerProvider::GetLocalDiskInfos(std::vector<LocalDiskInfo> &infos)
{
#ifdef PC_CAPABILITY_ENABLE
    LOGI("GetLocalDiskInfos");
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_GET_STORAGE_VOLUME_INFO)) {
        LOGE("GetLocalDiskInfos: permission denied");
        return E_PERMISSION_DENIED;
    }
    infos = DiskHardwareReader::GetLocalDiskInfos();
    LOGI("GetLocalDiskInfos count=%{public}zu", infos.size());
#else
    LOGE("GetLocalDiskInfos: not supported on non-PC");
    return E_DEVICENOTSUPPORT;
#endif
    return E_OK;
}

int32_t DiskManagerProvider::GetDiskPowerCycleCount(const std::string &sysPath, int32_t &powerCycleCount)
{
#ifdef PC_CAPABILITY_ENABLE
    LOGI("GetDiskPowerCycleCount sysPath=%{public}s", GetAnonyString(sysPath).c_str());
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_ACCESS_DISK_PHY_INFO)) {
        LOGE("GetDiskPowerCycleCount: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (sysPath.empty() || sysPath.find("/sys/block/") != 0) {
        LOGE("GetDiskPowerCycleCount: invalid sysPath");
        return E_PARAMS_INVALID;
    }
    std::string devName = sysPath.substr(strlen("/sys/block/"));
    if (devName.empty() || devName.find('/') != std::string::npos || devName.find("..") != std::string::npos) {
        LOGE("GetDiskPowerCycleCount: invalid devName");
        return E_PARAMS_INVALID;
    }
    uint64_t count = 0;
    int32_t err = StorageDaemonAdapter::GetInstance().GetDiskPowerCycleCount(devName, count);
    if (err != E_OK) {
        LOGE("GetDiskPowerCycleCount: IPC failed, err=%{public}d", err);
        return E_DISK_PHY_INFO_UNKNOWN;
    }
    powerCycleCount = static_cast<int32_t>(count);
#else
    LOGE("GetDiskPowerCycleCount: not supported on non-PC");
    return E_DEVICENOTSUPPORT;
#endif
    return E_OK;
}

int32_t DiskManagerProvider::GetDiskPowerOnHours(const std::string &sysPath, int32_t &powerOnHours)
{
#ifdef PC_CAPABILITY_ENABLE
    LOGI("GetDiskPowerOnHours sysPath=%{public}s", GetAnonyString(sysPath).c_str());
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_ACCESS_DISK_PHY_INFO)) {
        LOGE("GetDiskPowerOnHours: permission denied");
        return E_PERMISSION_DENIED;
    }
    if (sysPath.empty() || sysPath.find("/sys/block/") != 0) {
        LOGE("GetDiskPowerOnHours: invalid sysPath");
        return E_PARAMS_INVALID;
    }
    std::string devName = sysPath.substr(strlen("/sys/block/"));
    if (devName.empty() || devName.find('/') != std::string::npos || devName.find("..") != std::string::npos) {
        LOGE("GetDiskPowerOnHours: invalid devName");
        return E_PARAMS_INVALID;
    }
    uint64_t hours = 0;
    int32_t err = StorageDaemonAdapter::GetInstance().GetDiskPowerOnHours(devName, hours);
    if (err != E_OK) {
        LOGE("GetDiskPowerOnHours: IPC failed, err=%{public}d", err);
        return E_DISK_PHY_INFO_UNKNOWN;
    }
    powerOnHours = static_cast<int32_t>(hours);
#else
    LOGE("GetDiskPowerOnHours: not supported on non-PC");
    return E_DEVICENOTSUPPORT;
#endif
    return E_OK;
}

int32_t DiskManagerProvider::BindBlockLoopDev(const std::string &diskId, uint64_t offset, uint64_t sizeLimit,
                                              std::string &loopPath)
{
    LOGI("BindBlockLoopDev diskId=%{public}s offset=%{public}" PRIu64 " sizeLimit=%{public}" PRIu64,
         diskId.c_str(), offset, sizeLimit);
#ifdef PC_MANAGER
    std::lock_guard<std::mutex> lock(cryptVolMutex_);
    int32_t appUid = IpcCallerAuth::GetCallingAppUid();
    if (appUid != CRYPTO_USB_MGR_SERVICE_UID) {
        LOGE("BindBlockLoopDev: call uid %{public}d is invalid", appUid);
        return E_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        return E_PERMISSION_DENIED;
    }
    if (offset == 0 || sizeLimit == 0) {
        LOGE("BindBlockLoopDev: invalid offset or sizeLimit");
        return E_PARAMS_INVALID;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("BindBlockLoopDev: diskId is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t ret = DiskManager::GetInstance().BindBlockLoopDev(diskId, offset, sizeLimit, loopPath);
    LOGW("BindBlockLoopDev done diskId=%{public}s ret=%{public}d", diskId.c_str(), ret);
    if (ret != E_OK) {
        return E_BIND_LOOP_DEV_FAILED;
    }
    return E_OK;
#else
    LOGI("BindBlockLoopDev: <<< EXIT <<< not support");
    return E_NOT_SUPPORT;
#endif
}

int32_t DiskManagerProvider::CreateDmCryptVolume(const CryptParam &param, const std::string &loopPath,
                                                 std::string &mapperName)
{
    LOGI("CreateDmCryptVolume loopPath=%{public}s mapperName=%{public}s", loopPath.c_str(), mapperName.c_str());
#ifdef PC_MANAGER
    std::lock_guard<std::mutex> lock(cryptVolMutex_);
    int32_t appUid = IpcCallerAuth::GetCallingAppUid();
    if (appUid != CRYPTO_USB_MGR_SERVICE_UID) {
        LOGE("CreateDmCryptVolume: call uid %{public}d is invalid", appUid);
        return E_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        return E_PERMISSION_DENIED;
    }
    if (loopPath.empty() || IsFilePathInvalid(loopPath) || loopPath.find("/dev/block/") != 0) {
        LOGE("CreateDmCryptVolume: loopPath is invalid");
        return E_PARAMS_INVALID;
    }
    static const std::regex mapperNamePattern(R"(^[A-Za-z0-9]{1,127}$)");
    if (!std::regex_match(mapperName, mapperNamePattern)) {
        LOGE("CreateDmCryptVolume: mapperName is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t ret = DiskManager::GetInstance().CreateDmCryptVolume(param, loopPath, mapperName);
    LOGW("CreateDmCryptVolume done loopPath=%{public}s mapperName=%{public}s ret=%{public}d",
         loopPath.c_str(), mapperName.c_str(), ret);
    if (ret != E_OK) {
        return E_CREATE_DM_CRYPT_VOLUME_FAILED;
    }
    return E_OK;
#else
    LOGI("CreateDmCryptVolume: <<< EXIT <<< not support");
    return E_NOT_SUPPORT;
#endif
}

int32_t DiskManagerProvider::DestroyDmCryptVolume(const std::string &mapperName)
{
    LOGI("DestroyDmCryptVolume mapperName=%{public}s", mapperName.c_str());
#ifdef PC_MANAGER
    std::lock_guard<std::mutex> lock(cryptVolMutex_);
    int32_t appUid = IpcCallerAuth::GetCallingAppUid();
    if (appUid != CRYPTO_USB_MGR_SERVICE_UID) {
        LOGE("DestroyDmCryptVolume: call uid %{public}d is invalid", appUid);
        return E_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        return E_PERMISSION_DENIED;
    }
    static const std::regex mapperNamePattern(R"(^[A-Za-z0-9]{1,128}$)");
    if (!std::regex_match(mapperName, mapperNamePattern)) {
        LOGE("DestroyDmCryptVolume: mapperName is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t ret = DiskManager::GetInstance().DestroyDmCryptVolume(mapperName);
    LOGW("DestroyDmCryptVolume done mapperName=%{public}s ret=%{public}d",
         mapperName.c_str(), ret);
    if (ret != E_OK) {
        return E_DESTROY_DM_CRYPT_VOLUME_FAILED;
    }
    return E_OK;
#else
    LOGI("DestroyDmCryptVolume: <<< EXIT <<< not support");
    return E_NOT_SUPPORT;
#endif
}

int32_t DiskManagerProvider::UnbindBlockLoopDev(const std::string &loopPath)
{
    LOGI("UnbindBlockLoopDev loopPath=%{public}s", loopPath.c_str());
#ifdef PC_MANAGER
    std::lock_guard<std::mutex> lock(cryptVolMutex_);
    int32_t appUid = IpcCallerAuth::GetCallingAppUid();
    if (appUid != CRYPTO_USB_MGR_SERVICE_UID) {
        LOGE("UnbindBlockLoopDev: call uid %{public}d is invalid", appUid);
        return E_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        return E_PERMISSION_DENIED;
    }
    if (loopPath.empty() || IsFilePathInvalid(loopPath) || loopPath.find("/dev/block/") != 0) {
        LOGE("UnbindBlockLoopDev: loopPath is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t ret = DiskManager::GetInstance().UnbindBlockLoopDev(loopPath);
    LOGW("UnbindBlockLoopDev done loopPath=%{public}s ret=%{public}d", loopPath.c_str(), ret);
    if (ret != E_OK) {
        return E_UNBIND_LOOP_DEV_FAILED;
    }
    return E_OK;
#else
    LOGI("UnbindBlockLoopDev: <<< EXIT <<< not support");
    return E_NOT_SUPPORT;
#endif
}

int32_t DiskManagerProvider::MountVolumeByPath(const std::string &diskId, const std::string &volPath,
                                               const MountParam &param)
{
    LOGI("MountVolumeByPath diskId=%{public}s volPath=%{public}s readOnly=%{public}d", diskId.c_str(), volPath.c_str(),
         param.GetReadOnly());
#ifdef PC_MANAGER
    std::lock_guard<std::mutex> lock(cryptVolMutex_);
    int32_t appUid = IpcCallerAuth::GetCallingAppUid();
    if (appUid != CRYPTO_USB_MGR_SERVICE_UID) {
        LOGE("MountVolumeByPath: call uid %{public}d is invalid", appUid);
        return E_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("MountVolumeByPath: diskId is invalid");
        return E_PARAMS_INVALID;
    }
    if (volPath.empty() || IsFilePathInvalid(volPath) || (volPath.find("/dev/block/") != 0 &&
        volPath.find("/dev/mapper/") != 0)) {
        LOGE("MountVolumeByPath: volPath is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t ret = DiskManager::GetInstance().MountVolumeByPath(diskId, volPath, param);
    LOGW("MountVolumeByPath done diskId=%{public}s volPath=%{public}s ret=%{public}d",
         diskId.c_str(), volPath.c_str(), ret);
    if (ret != E_OK) {
        return E_MOUNT_VOL_BY_PATH_FAILED;
    }
    return E_OK;
#else
    LOGI("MountVolumeByPath: <<< EXIT <<< not support");
    return E_NOT_SUPPORT;
#endif
}

int32_t DiskManagerProvider::UmountVolumeByPath(const std::string &diskId, const std::string &volPath)
{
    LOGI("UmountVolumeByPath diskId=%{public}s volPath=%{public}s", diskId.c_str(), volPath.c_str());
#ifdef PC_MANAGER
    std::lock_guard<std::mutex> lock(cryptVolMutex_);
    int32_t appUid = IpcCallerAuth::GetCallingAppUid();
    if (appUid != CRYPTO_USB_MGR_SERVICE_UID) {
        LOGE("UmountVolumeByPath: call uid %{public}d is invalid", appUid);
        return E_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_MOUNT_MANAGER)) {
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("UmountVolumeByPath: diskId is invalid");
        return E_PARAMS_INVALID;
    }
    if (volPath.empty() || IsFilePathInvalid(volPath) || (volPath.find("/dev/block/") != 0 &&
        volPath.find("/dev/mapper/") != 0)) {
        LOGE("UmountVolumeByPath: volPath is invalid");
        return E_PARAMS_INVALID;
    }
    const int32_t ret = DiskManager::GetInstance().UmountVolumeByPath(diskId, volPath);
    LOGW("UmountVolumeByPath done diskId=%{public}s volPath=%{public}s ret=%{public}d",
         diskId.c_str(), volPath.c_str(), ret);
    if (ret != E_OK) {
        return E_UMOUNT_VOL_BY_PATH_FAILED;
    }
    return E_OK;
#else
    LOGI("UmountVolumeByPath: <<< EXIT <<< not support");
    return E_NOT_SUPPORT;
#endif
}

int32_t DiskManagerProvider::MountDmDevice(const std::string &diskId, const std::string &dmPath,
                                           const std::string &dstPath, const std::string &fsType,
                                           const MountParam &mountParam)
{
    LOGI("MountDmDevice diskId=%{public}s dmPath=%{public}s dstPath=%{public}s fsType=%{public}s "
         "readOnly=%{public}d",
         diskId.c_str(), dmPath.c_str(), dstPath.c_str(), fsType.c_str(), mountParam.GetReadOnly());
#ifdef PC_MANAGER
    std::lock_guard<std::mutex> lock(dmDevMutex_);
    int32_t uid = IpcCallerAuth::GetCallingAppUid();
    if (uid != PC_ENC_EXT_SERVICE_UID) {
        LOGE("MountDmDevice: call uid %{public}d is invalid", uid);
        return E_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_FORMAT_MANAGER)) {
        LOGE("MountDmDevice: verify permission %{public}s failed", PERMISSION_FORMAT_MANAGER.c_str());
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("MountDmDevice: diskId is invalid, diskId=%{public}s", diskId.c_str());
        return E_PARAMS_INVALID;
    }
    if (IsFilePathInvalid(dmPath) || dmPath.find("/dev/block/") != 0) {
        LOGE("MountDmDevice: dmPath is invalid, dmPath=%{public}s", dmPath.c_str());
        return E_PARAMS_INVALID;
    }
    if (IsFilePathInvalid(dstPath)) {
        LOGE("MountDmDevice: dstPath is invalid, dstPath=%{public}s", dstPath.c_str());
        return E_PARAMS_INVALID;
    }
    if (fsType != "ext4") {
        LOGE("MountDmDevice: fsType is not ext4, fsType=%{public}s", fsType.c_str());
        return E_PARAMS_INVALID;
    }
    if (mountParam.GetMountData().length() > MOUNT_DATA_MAX_LEN) {
        LOGE("MountDmDevice: mountData is too long, length=%{public}zu", mountParam.GetMountData().length());
        return E_PARAMS_INVALID;
    }
    const int32_t ret = DiskManager::GetInstance().MountDmDevice(diskId, dmPath, dstPath, fsType, mountParam);
    LOGW("MountDmDevice done diskId=%{public}s dmPath=%{public}s ret=%{public}d",
         diskId.c_str(), dmPath.c_str(), ret);
    return ret;
#else
    LOGI("MountDmDevice: <<< EXIT <<< not support");
    return E_NOT_SUPPORT;
#endif
}

int32_t DiskManagerProvider::FormatDmDevice(const std::string &diskId, const std::string &dmPath,
                                            const std::string &fsType)
{
    LOGI("FormatDmDevice diskId=%{public}s dmPath=%{public}s fsType=%{public}s", diskId.c_str(),
         dmPath.c_str(), fsType.c_str());
#ifdef PC_MANAGER
    std::lock_guard<std::mutex> lock(dmDevMutex_);
    int32_t uid = IpcCallerAuth::GetCallingAppUid();
    if (uid != PC_ENC_EXT_SERVICE_UID) {
        LOGE("FormatDmDevice: call uid %{public}d is invalid", uid);
        return E_PERMISSION_DENIED;
    }
    if (!IpcCallerAuth::VerifyCallerPermission(PERMISSION_FORMAT_MANAGER)) {
        LOGE("FormatDmDevice: verify permission %{public}s failed", PERMISSION_FORMAT_MANAGER.c_str());
        return E_PERMISSION_DENIED;
    }
    if (!IsDiskIdValid(diskId)) {
        LOGE("FormatDmDevice: diskId is invalid, diskId=%{public}s", diskId.c_str());
        return E_PARAMS_INVALID;
    }
    if (IsFilePathInvalid(dmPath) || dmPath.find("/dev/block/") != 0) {
        LOGE("FormatDmDevice: dmPath is invalid, dmPath=%{public}s", dmPath.c_str());
        return E_PARAMS_INVALID;
    }
    if (fsType != "ext4") {
        LOGE("FormatDmDevice: fsType is not ext4, fsType=%{public}s", fsType.c_str());
        return E_PARAMS_INVALID;
    }
    const int32_t ret = DiskManager::GetInstance().FormatDmDevice(diskId, dmPath, fsType);
    LOGW("FormatDmDevice done diskId=%{public}s dmPath=%{public}s ret=%{public}d",
         diskId.c_str(), dmPath.c_str(), ret);
    return ret;
#else
    LOGI("FormatDmDevice: <<< EXIT <<< not support");
    return E_NOT_SUPPORT;
#endif
}
} // namespace DiskManager
} // namespace OHOS
