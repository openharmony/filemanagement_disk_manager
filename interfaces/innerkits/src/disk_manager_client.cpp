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

#include "disk_manager_client.h"

#include <chrono>
#include <condition_variable>
#include <iservice_registry.h>
#include <new>
#include <system_ability_definition.h>

#include "idisk_manager.h"
#include "system_ability_load_callback_stub.h"

#include "disk_manager_hilog.h"
#include "disk_manager_napi_errno.h"
#include "disk_manager_utils.h"

namespace OHOS {
namespace DiskManager {

DiskManagerClient &DiskManagerClient::GetInstance()
{
    static DiskManagerClient instance_;
    return instance_;
}

namespace {
/*
 * LoadSystemAbility 回调的本地兜底上界，并非实际等待时长：
 * - samgr 侧保证拉起结果最迟回调（默认 4s，穿戴产品开 SAMGR_ENABLE_EXTEND_LOAD_TIMEOUT 为 12s，
 *   见 samgr base_system_ability_manager.cpp 的 CHECK_LOADED_DELAY_TIME），成功则 SA 注册即回调，
 *   正常路径远小于本值；
 * - 本值仅防御 samgr 回调异常丢失导致条件变量无限等待的极端场景，不参与正常时延。
 */
constexpr int32_t SA_LOAD_WAIT_TIMEOUT_MS = 30000;
constexpr int32_t IPC_OK = 0;

class DmDeathRecipient : public IRemoteObject::DeathRecipient {
public:
    DmDeathRecipient() = default;
    ~DmDeathRecipient() override = default;
    void OnRemoteDied(const wptr<IRemoteObject> &remote) override
    {
        (void)remote;
        DiskManagerClient::GetInstance().ResetProxy();
    }
};

class DmLoadCallback final : public SystemAbilityLoadCallbackStub {
public:
    void OnLoadSystemAbilitySuccess(int32_t systemAbilityId, const sptr<IRemoteObject> &remoteObject) override
    {
        (void)systemAbilityId;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            finished_ = true;
            success_ = true;
            remoteObject_ = remoteObject;
        }
        cv_.notify_all();
    }

    void OnLoadSystemAbilityFail(int32_t systemAbilityId) override
    {
        (void)systemAbilityId;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            finished_ = true;
            success_ = false;
        }
        cv_.notify_all();
    }

    bool WaitResult(int32_t timeoutMs)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this]() { return finished_; });
    }

    bool IsSuccess() const
    {
        return success_;
    }

    sptr<IRemoteObject> GetRemoteObject() const
    {
        return remoteObject_;
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool finished_ = false;
    bool success_ = false;
    sptr<IRemoteObject> remoteObject_ = nullptr;
};

} // namespace

DiskManagerClient::~DiskManagerClient()
{
    ResetProxy();
}

int32_t DiskManagerClient::ConnectIfPresent(sptr<IDiskManager> &proxy)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (diskManager_ != nullptr) {
        proxy = diskManager_;
        return E_OK;
    }
    SystemAbilityManagerClient &samClient = SystemAbilityManagerClient::GetInstance();
    sptr<ISystemAbilityManager> sam = samClient.GetSystemAbilityManager();
    if (sam == nullptr) {
        LOGE("DiskManagerClient::ConnectIfPresent samgr == nullptr");
        return E_SA_IS_NULLPTR;
    }
    sptr<IRemoteObject> object = sam->CheckSystemAbility(DISK_MANAGER_SA_ID);
    if (object == nullptr) {
        LOGW("ConnectIfPresent: DiskManager SA(8640) not running, will not load");
        return E_SERVICE_IS_NULLPTR;
    }
    return InitProxyLocked(object, proxy);
}

int32_t DiskManagerClient::Connect(sptr<IDiskManager> &proxy)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (diskManager_ != nullptr) {
            proxy = diskManager_;
            return E_OK;
        }
    }
    SystemAbilityManagerClient &samClient = SystemAbilityManagerClient::GetInstance();
    sptr<ISystemAbilityManager> sam = samClient.GetSystemAbilityManager();
    if (sam == nullptr) {
        LOGE("DiskManagerClient::Connect samgr == nullptr");
        return E_SA_IS_NULLPTR;
    }
    sptr<IRemoteObject> object = sam->CheckSystemAbility(DISK_MANAGER_SA_ID);
    if (object == nullptr) {
        sptr<DmLoadCallback> loadCallback = new (std::nothrow) DmLoadCallback();
        if (loadCallback == nullptr) {
            LOGE("Connect load callback null");
            return E_SERVICE_IS_NULLPTR;
        }
        int32_t loadRet = sam->LoadSystemAbility(DISK_MANAGER_SA_ID, loadCallback);
        if (loadRet != IPC_OK) {
            LOGE("Connect LoadSystemAbility failed ret=%{public}d", loadRet);
            return E_REMOTE_IS_NULLPTR;
        }
        bool callbackNotified = loadCallback->WaitResult(SA_LOAD_WAIT_TIMEOUT_MS);
        if (!callbackNotified || !loadCallback->IsSuccess()) {
            LOGE("Connect wait LoadSystemAbility callback failed timeout=%{public}dms", SA_LOAD_WAIT_TIMEOUT_MS);
            return E_REMOTE_IS_NULLPTR;
        }
        object = loadCallback->GetRemoteObject();
        if (object == nullptr) {
            LOGE("Connect LoadSystemAbility object == nullptr");
            return E_REMOTE_IS_NULLPTR;
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (diskManager_ != nullptr) {
        proxy = diskManager_;
        return E_OK;
    }
    return InitProxyLocked(object, proxy);
}

int32_t DiskManagerClient::InitProxyLocked(const sptr<IRemoteObject> &object, sptr<IDiskManager> &proxy)
{
    diskManager_ = iface_cast<IDiskManager>(object);
    if (diskManager_ == nullptr) {
        LOGE("DiskManagerClient::InitProxyLocked iface_cast IDiskManager failed");
        return E_SERVICE_IS_NULLPTR;
    }
    deathRecipient_ = new (std::nothrow) DmDeathRecipient();
    if (deathRecipient_ == nullptr) {
        LOGE("DiskManagerClient::InitProxyLocked death recipient null");
        diskManager_ = nullptr;
        return E_SERVICE_IS_NULLPTR;
    }
    sptr<IRemoteObject> remote = diskManager_->AsObject();
    if (remote != nullptr) {
        remote->AddDeathRecipient(deathRecipient_);
    }
    proxy = diskManager_;
    return E_OK;
}

int32_t DiskManagerClient::ResetProxy()
{
    LOGI("ResetProxy");
    std::lock_guard<std::mutex> lock(mutex_);
    if (diskManager_ != nullptr && deathRecipient_ != nullptr) {
        sptr<IRemoteObject> ao = diskManager_->AsObject();
        if (ao != nullptr) {
            ao->RemoveDeathRecipient(deathRecipient_);
        }
    }
    diskManager_ = nullptr;
    deathRecipient_ = nullptr;
    return E_OK;
}

int32_t DiskManagerClient::Mount(const std::string &volumeId, const MountParam &mountParam)
{
    LOGI("Mount volumeId=%{public}s", volumeId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    int32_t ret = dm.Mount(volumeId, mountParam);
    return ret;
}

int32_t DiskManagerClient::Unmount(const std::string &volumeId)
{
    LOGI("Unmount volumeId=%{public}s", volumeId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.Unmount(volumeId);
}

int32_t DiskManagerClient::Format(const std::string &volumeId, const std::string &fsType)
{
    LOGI("Format volumeId=%{public}s fsType=%{public}s", volumeId.c_str(), fsType.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.Format(volumeId, fsType);
}

int32_t DiskManagerClient::SetVolumeDescription(const std::string &fsUuid, const std::string &description)
{
    LOGI("SetVolumeDescription fsUuid=%{public}s", GetAnonyString(fsUuid).c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.SetVolumeDescription(fsUuid, description);
}

int32_t DiskManagerClient::GetAllVolumes(std::vector<VolumeExternal> &vecOfVol)
{
    LOGI("GetAllVolumes enter");
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        vecOfVol.clear();
        return E_OK;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetAllVolumes(vecOfVol);
}

int32_t DiskManagerClient::GetVolumeByUuid(const std::string &uuid, VolumeExternal &vc)
{
    LOGI("GetVolumeByUuid uuid=%{public}s", GetAnonyString(uuid).c_str());
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        return E_NON_EXIST;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetVolumeByUuid(uuid, vc);
}

int32_t DiskManagerClient::GetVolumeById(const std::string &volumeId, VolumeExternal &vc)
{
    LOGI("GetVolumeById volumeId=%{public}s", volumeId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        return E_NON_EXIST;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetVolumeById(volumeId, vc);
}

int32_t DiskManagerClient::GetFreeSizeOfVolume(const std::string &volumeUuid, int64_t &freeSize)
{
    LOGI("GetFreeSizeOfVolume volumeUuid=%{public}s", GetAnonyString(volumeUuid).c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetFreeSizeOfVolume(volumeUuid, freeSize);
}

int32_t DiskManagerClient::GetTotalSizeOfVolume(const std::string &volumeUuid, int64_t &totalSize)
{
    LOGI("GetTotalSizeOfVolume volumeUuid=%{public}s", GetAnonyString(volumeUuid).c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetTotalSizeOfVolume(volumeUuid, totalSize);
}

int32_t DiskManagerClient::Partition(const std::string &diskId, int32_t type)
{
    LOGI("Partition diskId=%{public}s type=%{public}d", diskId.c_str(), type);
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.Partition(diskId, type);
}

int32_t DiskManagerClient::GetAllDisks(std::vector<Disk> &vecOfDisk)
{
    LOGI("GetAllDisks enter");
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        vecOfDisk.clear();
        return E_OK;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetAllDisks(vecOfDisk);
}

int32_t DiskManagerClient::GetDiskById(const std::string &diskId, Disk &disk)
{
    LOGI("GetDiskById diskId=%{public}s", diskId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetDiskById(diskId, disk);
}

int32_t DiskManagerClient::GetExternalDiskInfos(std::vector<ExternalDiskInfo> &vecOfDiskInfo)
{
    LOGI("GetExternalDiskInfos enter");
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        vecOfDiskInfo.clear();
        return E_OK;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetExternalDiskInfos(vecOfDiskInfo);
}

int32_t DiskManagerClient::GetExternalVolumeInfos(std::vector<ExternalVolumeInfo> &vecOfVolInfo)
{
    LOGI("GetExternalVolumeInfos enter");
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        vecOfVolInfo.clear();
        return E_OK;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetExternalVolumeInfos(vecOfVolInfo);
}

int32_t DiskManagerClient::GetLocalDiskInfos(std::vector<LocalDiskInfo> &infos)
{
    LOGI("GetLocalDiskInfos enter");
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        infos.clear();
        return E_OK;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetLocalDiskInfos(infos);
}

int32_t DiskManagerClient::GetDiskPowerCycleCount(const std::string &sysPath, int32_t &powerCycleCount)
{
    LOGI("GetDiskPowerCycleCount enter");
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        return E_NON_EXIST;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetDiskPowerCycleCount(sysPath, powerCycleCount);
}

int32_t DiskManagerClient::GetDiskPowerOnHours(const std::string &sysPath, int32_t &powerOnHours)
{
    LOGI("GetDiskPowerOnHours enter");
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err == E_SERVICE_IS_NULLPTR) {
        return E_NON_EXIST;
    }
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetDiskPowerOnHours(sysPath, powerOnHours);
}

int32_t DiskManagerClient::Erase(const std::string &volumeId)
{
    LOGI("Erase volumeId=%{public}s", volumeId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.Erase(volumeId);
}

int32_t DiskManagerClient::Eject(const std::string &diskId)
{
    LOGI("Eject diskId=%{public}s", diskId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.Eject(diskId);
}

int32_t DiskManagerClient::CreateIsoImage(const std::string &volumeId, const std::string &filePath)
{
    LOGI("CreateIsoImage volumeId=%{public}s", volumeId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.CreateIsoImage(volumeId, filePath);
}

int32_t DiskManagerClient::Burn(const std::string &volumeId, const std::string &burnOptions)
{
    LOGI("Burn volumeId=%{public}s, burnOptions=%{public}s", volumeId.c_str(), burnOptions.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.Burn(volumeId, burnOptions);
}

int32_t DiskManagerClient::BurnForNdk(const std::string &volumeId, const std::string &burnOptions)
{
    LOGI("BurnForNdk volumeId=%{public}s optsLen=%{public}zu", volumeId.c_str(), burnOptions.size());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.BurnForNdk(volumeId, burnOptions);
}

int32_t DiskManagerClient::GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct)
{
    LOGI("GetVolumeOpProcess volumeId=%{public}s", volumeId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetVolumeOpProcess(volumeId, progressPct);
}

int32_t DiskManagerClient::TryToFix(const std::string &volumeId)
{
    LOGI("TryToFix volumeId=%{public}s", volumeId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.TryToFix(volumeId);
}

int32_t DiskManagerClient::QueryUsbIsInUse(const std::string &diskPath, bool &isInUse)
{
    LOGI("QueryUsbIsInUse diskPath=%{public}s", diskPath.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.QueryUsbIsInUse(diskPath, isInUse);
}

int32_t DiskManagerClient::OnBlockDiskUevent(const std::string &rawUeventMsg)
{
    LOGI("OnBlockDiskUevent len=%{public}zu", rawUeventMsg.size());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.OnBlockDiskUevent(rawUeventMsg);
}

int32_t DiskManagerClient::ReportVolumeOpDiag(const std::string &opDiag)
{
    LOGI("ReportVolumeOpDiag len=%{public}zu", opDiag.size());
    sptr<IDiskManager> proxy;
    int32_t err = ConnectIfPresent(proxy);
    if (err != E_OK) {
        LOGE("ReportVolumeOpDiag: connect failed err=%{public}d", err);
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.ReportVolumeOpDiag(opDiag);
}

int32_t DiskManagerClient::NotifyMtpMounted(const std::string &id, const std::string &path, const std::string &desc,
                                            const std::string &uuid, const std::string &fsType)
{
    LOGI("NotifyMtpMounted id=%{public}s, path=%{public}s, desc=%{public}s",
         id.c_str(), GetAnonyString(path).c_str(), GetAnonyString(desc).c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    err = dm.NotifyMtpMounted(id, path, desc, uuid, fsType);
    if (err != E_OK) {
        LOGE("NotifyMtpMounted failed, id=%{public}s, ret=%{public}d", id.c_str(), err);
        return err;
    }
    LOGI("NotifyMtpMounted success, id=%{public}s", id.c_str());
    return E_OK;
}

int32_t DiskManagerClient::NotifyMtpUnmounted(const std::string &id, const bool isBadRemove)
{
    LOGI("NotifyMtpUnmounted id=%{public}s, isBadRemove=%{public}d", id.c_str(), isBadRemove);
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    err = dm.NotifyMtpUnmounted(id, isBadRemove);
    if (err != E_OK) {
        LOGE("NotifyMtpUnmounted failed, id=%{public}s, ret=%{public}d", id.c_str(), err);
        return err;
    }
    LOGI("NotifyMtpUnmounted success, id=%{public}s", id.c_str());
    return E_OK;
}

// ---------- Partition management APIs (@since 26.0.0) ----------

int32_t DiskManagerClient::GetPartitionTable(const std::string &diskId, PartitionTableInfo &out)
{
    LOGI("GetPartitionTable diskId=%{public}s", diskId.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.GetPartitionTable(diskId, out);
}

int32_t DiskManagerClient::CreatePartition(const std::string &diskId, const PartitionParams &params)
{
    LOGI("CreatePartition diskId=%{public}s partitionNum=%{public}d", diskId.c_str(), params.GetPartitionNum());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.CreatePartition(diskId, params);
}

int32_t DiskManagerClient::DeletePartition(const std::string &diskId, int32_t partitionNum)
{
    LOGI("DeletePartition diskId=%{public}s partitionNum=%{public}d", diskId.c_str(), partitionNum);
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.DeletePartition(diskId, partitionNum);
}

int32_t DiskManagerClient::FormatPartition(const std::string &diskId, int32_t partitionNum, const FormatParams &params)
{
    LOGI("FormatPartition diskId=%{public}s partitionNum=%{public}d fsType=%{public}s",
         diskId.c_str(), partitionNum, params.GetFsType().c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.FormatPartition(diskId, partitionNum, params);
}

int32_t DiskManagerClient::BindBlockLoopDev(const std::string &sysPath, uint64_t offset, uint64_t sizeLimit,
                                            std::string &loopPath)
{
    LOGI("BindBlockLoopDev sysPath=%{public}s", sysPath.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.BindBlockLoopDev(sysPath, offset, sizeLimit, loopPath);
}

int32_t DiskManagerClient::CreateDmCryptVolume(const CryptParam &param, const std::string &loopPath,
                                               std::string &mapperName)
{
    LOGI("CreateDmCryptVolume loopPath=%{public}s, mapperName=%{public}s", loopPath.c_str(), mapperName.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.CreateDmCryptVolume(param, loopPath, mapperName);
}

int32_t DiskManagerClient::DestroyDmCryptVolume(const std::string &mapperName)
{
    LOGI("DestroyDmCryptVolume mapperName=%{public}s", mapperName.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.DestroyDmCryptVolume(mapperName);
}

int32_t DiskManagerClient::UnbindBlockLoopDev(const std::string &loopPath)
{
    LOGI("UnbindBlockLoopDev loopPath=%{public}s", loopPath.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.UnbindBlockLoopDev(loopPath);
}

int32_t DiskManagerClient::MountVolumeByPath(const std::string &diskId, const std::string &volPath,
                                             const MountParam &mountParam)
{
    LOGI("MountVolumeByPath diskId=%{public}s volPath=%{public}s", diskId.c_str(), volPath.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.MountVolumeByPath(diskId, volPath, mountParam);
}

int32_t DiskManagerClient::UmountVolumeByPath(const std::string &diskId, const std::string &volPath)
{
    LOGI("UmountVolumeByPath diskId=%{public}s volPath=%{public}s", diskId.c_str(), volPath.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.UmountVolumeByPath(diskId, volPath);
}

int32_t DiskManagerClient::MountDmDevice(const std::string &diskId, const std::string &dmPath,
                                         const std::string &dstPath, const std::string &fsType,
                                         const MountParam &mountParam)
{
    LOGI("MountDmDevice diskId=%{public}s dmPath=%{public}s", diskId.c_str(), dmPath.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.MountDmDevice(diskId, dmPath, dstPath, fsType, mountParam);
}

int32_t DiskManagerClient::FormatDmDevice(const std::string &diskId, const std::string &dmPath,
                                          const std::string &fsType)
{
    LOGI("FormatDmDevice diskId=%{public}s dmPath=%{public}s", diskId.c_str(), dmPath.c_str());
    sptr<IDiskManager> proxy;
    int32_t err = Connect(proxy);
    if (err != E_OK) {
        return err;
    }
    IDiskManager &dm = *proxy;
    return dm.FormatDmDevice(diskId, dmPath, fsType);
}
} // namespace DiskManager
} // namespace OHOS
