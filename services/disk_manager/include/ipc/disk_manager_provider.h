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

#ifndef OHOS_FILEMANAGEMENT_DISK_MANAGER_PROVIDER_H
#define OHOS_FILEMANAGEMENT_DISK_MANAGER_PROVIDER_H

#include "disk_manager_stub.h"
#include "crypt_param.h"
#include "mount_param.h"
#include "partition_types.h"
#include "external_disk_info.h"
#include "external_volume_info.h"
#include "local_disk_info.h"
#include "disk_hardware_reader.h"
#include "system_ability.h"
#include "system_ability_definition.h"
#include "timer.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace OHOS {
namespace DiskManager {
class DiskManagerProvider : public SystemAbility, public DiskManagerStub {
    DECLARE_SYSTEM_ABILITY(DiskManagerProvider)

public:
    explicit DiskManagerProvider(int32_t saId = DISK_MANAGER_SA_ID, bool runOnCreate = false);
    ~DiskManagerProvider() override;

    void OnStart() override;
    void OnStop() override;

    int32_t Mount(const std::string &volumeId, const MountParam &mountParam = MountParam()) override;
    int32_t Unmount(const std::string &volumeId) override;
    int32_t Format(const std::string &volumeId, const std::string &fsType) override;
    int32_t TryToFix(const std::string &volumeId) override;
    int32_t SetVolumeDescription(const std::string &fsUuid, const std::string &description) override;
    int32_t GetAllVolumes(std::vector<VolumeExternal> &vecOfVol) override;
    int32_t GetVolumeByUuid(const std::string &fsUuid, VolumeExternal &vc) override;
    int32_t GetVolumeById(const std::string &volumeId, VolumeExternal &vc) override;
    int32_t GetFreeSizeOfVolume(const std::string &volumeUuid, int64_t &freeSize) override;
    int32_t GetTotalSizeOfVolume(const std::string &volumeUuid, int64_t &totalSize) override;
    int32_t Partition(const std::string &diskId, int32_t type) override;
    int32_t GetAllDisks(std::vector<Disk> &vecOfDisk) override;
    int32_t GetDiskById(const std::string &diskId, Disk &disk) override;
    int32_t QueryUsbIsInUse(const std::string &diskPath, bool &isInUse) override;
    int32_t OnBlockDiskUevent(const std::string &rawUeventMsg) override;
    int32_t ReportVolumeOpDiag(const std::string &opDiag) override;
    int32_t Erase(const std::string &volumeId) override;
    int32_t Eject(const std::string &diskId) override;
    int32_t CreateIsoImage(const std::string &volumeId, const std::string &filePath) override;
    int32_t Burn(const std::string &volumeId, const std::string &burnOptions) override;
    int32_t BurnForNdk(const std::string &volumeId, const std::string &burnOptions) override;
    int32_t GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct) override;
    int32_t NotifyMtpMounted(const std::string &id,
                             const std::string &path,
                             const std::string &desc,
                             const std::string &uuid,
                             const std::string &fsType) override;
    int32_t NotifyMtpUnmounted(const std::string &id, bool isBadRemove) override;

    // Partition management APIs (new_api @since 26.0.0)
    int32_t GetPartitionTable(const std::string &diskId, PartitionTableInfo &out) override;
    int32_t CreatePartition(const std::string &diskId, const PartitionParams &params) override;
    int32_t DeletePartition(const std::string &diskId, int32_t partitionNum) override;
    int32_t FormatPartition(const std::string &diskId, int32_t partitionNum, const FormatParams &params) override;

    // Public API: external storage device info query (normal permission, no system app required)
    int32_t GetExternalDiskInfos(std::vector<ExternalDiskInfo> &vecOfDiskInfo) override;
    int32_t GetExternalVolumeInfos(std::vector<ExternalVolumeInfo> &vecOfVolInfo) override;

    // Public API: local disk hardware info query (PC products only)
    int32_t GetLocalDiskInfos(std::vector<LocalDiskInfo> &infos) override;
    int32_t GetDiskPowerCycleCount(const std::string &sysPath, int32_t &powerCycleCount) override;
    int32_t GetDiskPowerOnHours(const std::string &sysPath, int32_t &powerOnHours) override;

    // crypto disk inner APIs
    int32_t BindBlockLoopDev(const std::string &diskId, uint64_t offset, uint64_t sizeLimit,
                             std::string &loopPath) override;
    int32_t CreateDmCryptVolume(const CryptParam &param, const std::string &loopPath,
                                std::string &mapperName) override;
    int32_t DestroyDmCryptVolume(const std::string &mapperName) override;
    int32_t UnbindBlockLoopDev(const std::string &loopPath) override;
    int32_t MountVolumeByPath(const std::string &diskId, const std::string &volPath,
                              const MountParam &param) override;
    int32_t UmountVolumeByPath(const std::string &diskId, const std::string &volPath) override;
    int32_t MountDmDevice(const std::string &diskId, const std::string &dmPath, const std::string &dstPath,
                          const std::string &fsType, const MountParam &mountParam) override;
    int32_t FormatDmDevice(const std::string &diskId, const std::string &dmPath,
                           const std::string &fsType) override;

private:
    int32_t ResolveBurnOptionsPath(const std::string &burnOptions, const std::string &bundleName,
        int32_t userId, std::string &resolvedOptions);
    bool ValidateBurnOptionsSubfields(const std::string &burnOptions);
    bool CheckStorageDaemonPermission();
    bool IsStorageManagerCaller() const;
    bool IsDataDisk(const std::string &volumeId) const;
    bool IsDataDiskByDiskId(const std::string &diskId) const;
    // 台式机数据盘格式化管理员鉴权：AcquireAuthorization 后用 condition_variable wait_for（带超时）等待回调，
    // 成功返回 E_OK，失败/取消/超时返回 ERR_JS_AUTHORIZATION_DENIED。须在 IPC 线程中调用。
    int32_t CheckAdminAuthorization();

    void StartIdleMonitor();
    void StopIdleMonitor();
    void CheckAndUnloadIfIdle();
    void BeginPendingStorageDaemonCallback();
    void EndPendingStorageDaemonCallback();

    std::mutex idleTimerMutex_;
    std::unique_ptr<Utils::Timer> idleTimer_;
    uint32_t idleTimerId_ = 0;
    std::atomic<bool> idleMonitorStopped_{false};
    std::atomic<int32_t> pendingStorageDaemonCallbackCount_{0};

    // mutex to serialize CheckAndUnloadIfIdle and OnBlockDiskUevent to prevent race condition
    std::mutex unloadUeventMutex_;
    std::mutex cryptVolMutex_;
    std::mutex dmDevMutex_;
    std::atomic<bool> isUnloading_{false};

    // 全局防重入标志：台式机数据盘 Format/Partition 共享，CAS true 抢占，操作完成后重置。
    std::atomic<bool> dataDiskFormatBusy_{false};
};
} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_FILEMANAGEMENT_DISK_MANAGER_PROVIDER_H