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

#ifndef OHOS_DISK_MANAGER_DISK_DISK_MANAGER_H
#define OHOS_DISK_MANAGER_DISK_DISK_MANAGER_H

#include "storage_spec_models.h"

#include "disk.h"
#include "crypt_param.h"
#include "partition_types.h"
#include "volume_core.h"
#include "volume_external.h"
#include "mount_param.h"
#include "external_disk_info.h"
#include "external_volume_info.h"
#include "adapter/pc_encryption_adapter.h"

#include <cstdint>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <sys/statvfs.h>
#include <string>
#include <vector>

namespace OHOS {
namespace DiskManager {

struct BurnPrepareResult {
    std::string blockVolId;
    std::string fsType;
    std::string diskId;
};

class DiskManager {
public:
    static DiskManager &GetInstance();

    int32_t Mount(const std::string &volumeId, const MountParam &mountParam = MountParam());
    int32_t Unmount(const std::string &volumeId);
    int32_t ForceUnmount(const std::string &volumeId);
    int32_t Format(const std::string &volumeId, const std::string &fsType);
    int32_t TryToFix(const std::string &volumeId);
    /**
     * 异常卷集中标记入口：仅 UNMOUNTED→DAMAGED 迁移（幂等）；
     * 状态写入持 volumeMapMutex_，广播发布在锁外。
     */
    int32_t MarkVolumeAbnormal(const std::string &volumeId, AbnormalReason reason);
    int32_t SetVolumeDescription(const std::string &fsUuid, const std::string &description);
    int32_t Partition(const std::string &diskId, int32_t type);

    /** Partition/uevent 前置：按 disk.volumeIds 清理 volumeMap_ 与 voldata 映射。 */
    int32_t PurgeVolumesForDisk(const std::string &diskId);

    /**
     * Partition 进行中的 diskId 在 partitioningDiskIds_ 内：
     * change uevent 不处理；手动 Rediscover 时 Format 且不自动 Mount。
     */
    bool IsPartitioning(const std::string &diskId) const;

    int32_t OnDiskCreated(const Disk &disk);
    bool HasDisk(const std::string &diskId);
    bool HasManagedResources() const;

    int32_t OnDiskDestroyed(const std::string &diskId);

    int32_t OnVolumeCreated(const VolumeExternal &volExternal);
    int32_t OnVolumeDestroyed(const std::string &volumeId);

    int32_t ReplacePartitionsForDisk(const std::string &diskId, const std::vector<PartitionRecord> &partitions);

    int32_t GetAllDisks(std::vector<Disk> &out);
    int32_t GetDiskById(const std::string &diskId, Disk &out);
#ifdef CDC_STORAGE
    /** 只取磁盘类型（不拷贝 Disk、不附加卷与加密状态），供车机 uevent 发现登记端口归属；不存在返回 E_NON_EXIST。 */
    int32_t GetDiskTypeById(const std::string &diskId, int32_t &diskType);
#endif
    int32_t UpdateDisk(const Disk &disk);
    int32_t GetAllVolumes(std::vector<VolumeExternal> &out);
    int32_t GetVolumeById(const std::string &volumeId, VolumeExternal &out);
    int32_t GetVolumeByUuid(const std::string &fsUuid, VolumeExternal &out);

    /* Public API：外置存储设备信息查询（三方应用可用，normal 权限） */
    int32_t GetExternalDiskInfos(std::vector<ExternalDiskInfo> &out);
    int32_t GetExternalVolumeInfos(std::vector<ExternalVolumeInfo> &out);

    int32_t UpdateVolumeMetadata(const std::string &volumeId,
                                 const std::string &fsUuid,
                                 const std::string &fsTypeStr,
                                 const std::string &description);

    int32_t SetVolumeDiscState(const std::string &volumeId, CdromState discState);

    int32_t GetFreeSizeOfVolume(const std::string &volumeUuid, int64_t &freeSize);
    int32_t GetTotalSizeOfVolume(const std::string &volumeUuid, int64_t &totalSize);

    int32_t Erase(const std::string &volumeId, const std::string &callerBundle,
                  int32_t callerUserId);
    int32_t Eject(const std::string &diskId);
    int32_t CreateIsoImage(const std::string &volumeId, const std::string &filePath);
    int32_t Burn(const std::string &volumeId, const std::string &burnOptions,
                 const std::string &callerBundle, int32_t callerUserId);
    int32_t GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct);

    int32_t NotifyMtpMounted(const std::string &id,
                             const std::string &path,
                             const std::string &desc,
                             const std::string &uuid,
                             const std::string &fsType);
    int32_t NotifyMtpUnmounted(const std::string &id, bool isBadRemove);
    int32_t GetPartitionTable(const std::string &diskId, PartitionTableInfo &out);
    int32_t CreatePartition(const std::string &diskId, const PartitionParams &params);
    int32_t DeletePartition(const std::string &diskId, int32_t partitionNum);
    int32_t FormatPartition(const std::string &diskId, int32_t partitionNum, const FormatParams &params);
    void NotifyPartitionDone(const std::string &diskId);
    std::string GetDiscType(const std::string &extraInfo);
    std::string GetDriverType(const std::string &extraInfo);

    bool DestroyVolumeByDiskIdAndPartNum(const std::string &diskId, int32_t partNum);
    int32_t BindBlockLoopDev(const std::string &diskId, uint64_t offset, uint64_t sizeLimit,
                             std::string &loopPath);
    int32_t CreateDmCryptVolume(const CryptParam &param, const std::string &loopPath, std::string &mapperName);
    int32_t DestroyDmCryptVolume(const std::string &mapperName);
    int32_t UnbindBlockLoopDev(const std::string &loopPath);
    int32_t MountVolumeByPath(const std::string &diskId, const std::string &volPath, const MountParam &mountParam);
    int32_t UmountVolumeByPath(const std::string &diskId, const std::string &volPath);
    int32_t MountDmDevice(const std::string &diskId, const std::string &dmPath, const std::string &dstPath,
                          const std::string &fsType, const MountParam &mountParam);
    int32_t FormatDmDevice(const std::string &diskId, const std::string &dmPath, const std::string &fsType);

private:
    DiskManager();
    ~DiskManager();
    DiskManager(const DiskManager &) = delete;
    DiskManager &operator=(const DiskManager &) = delete;

    struct VolumeMountPolicy {
        bool useVoldataPath = false;
        bool useFuseData = false;
        bool useDvrPath = false;
    };

    struct MountDataPathParams {
        const VolumeExternal &volExternal;
        const std::string &fsUuid;
        const VolumeMountPolicy &policy;
        bool *voldataMappingCreated = nullptr;
        std::string dataMountPath;
        bool fuseMounted = false;
        int32_t diskFlag = 0;
        bool readOnly = false;
    };

    /** 调用方已持 volumeMapMutex_（读锁）。 */
    int32_t LookupVolumeByUuidUnlocked(const std::string &fsUuid, VolumeExternal &out) const;
    /** 按 diskId + cryptPath 查找已存在卷（内部自取 volumeMapMutex_ 读锁）。 */
    bool LookupVolumeByCryptPath(const std::string &diskId, const std::string &cryptPath,
                                 VolumeExternal &out) const;
    /** 调用方已持 volumeMapMutex_（读锁或写锁）。返回去重后的 fsUuid：若与其它卷重复则改写为 原UUID_序号。 */
    std::string DedupFsUuidUnlocked(const std::string &volumeId, const std::string &fsUuid) const;
    /** 调用方已持 volumeMapMutex_（读锁或写锁）。判断 uuid 是否被除 volumeId 外的其它卷占用。 */
    bool IsUuidOccupiedUnlocked(const std::string &volumeId, const std::string &uuid) const;
    bool IsOddFsType(const std::string &fsType);
    int32_t GetOddCapacity(const std::string &devPath, int64_t &totalSize, int64_t &freeSize);
    int32_t CheckBurnOptionsValid(const BurnPrepareResult &prepResult, const std::string &burnOptions);
    void CollectBurnFiles(const std::string &burnOptions, std::vector<std::string> &burnFileList);
    /** 将内部 VolumeState 映射为 Public API 公开状态：0=unmounted, 1=checking, 2=mounted, 3=ejecting。 */
    int32_t MapToPublicVolumeState(int32_t internalState);
    int32_t GetOddFreeSize(const std::string &extraInfo, const std::string &blockVolId,
                           const struct statvfs &diskInfo, int64_t &freeSize);
    bool IsPathMounted(std::string path);
    int32_t EnsureFsUuidReady(VolumeExternal &volExternal, std::string &outFsUuid);
    int32_t MountUsbFuseIfNeeded(const std::string &volumeId,
                                 const std::string &fsType,
                                 const std::string &fsUuid,
                                 bool useFuseData,
                                 bool *fuseMountedOut = nullptr);
    int32_t RollbackFuseMount(const std::string &volumeId, const std::string &fsUuid);
    /** 调用方已按顺序持 diskMapMutex_、volumeMapMutex_ 读锁。 */
    bool ShouldUseVoldataMountPathForDiskUnlocked(const std::string &diskId,
                                                  const std::string &fsNormLower) const;
    VolumeMountPolicy ComputeVolumeMountPolicy(const std::string &diskId, const std::string &fsType) const;

    int32_t MountVolumeFilesystem(VolumeExternal &volExternal, const std::string &fsType,
                                  const std::string &fsUuid, bool readOnly = false);
    int32_t ExecuteVolumeDataMount(VolumeExternal &volExternal, const std::string &fsType, MountDataPathParams &params);

    std::string BuildMountDataPath(const MountDataPathParams &params);

    int32_t UnmountVolumeMountPoints(const VolumeExternal &volExternal, bool force);
    int32_t DoUnmountVolume(VolumeExternal &volExternal, bool forceUnmount);
    /** SSD/HDD 数据盘卸载前 QueryUsbIsInUse 检查（传入挂载路径），并设置 forceUnmount。 */
    int32_t ResolveUnmountForceFlag(const VolumeExternal &volExternal, bool &forceUnmount);
    /** 调用方已持 diskMapMutex_（读锁）。优先父盘 diskType，否则兜底 USB。 */
    int32_t ResolveVolumeFlagsUnlocked(const std::string &diskId) const;

    /** 刻录前查找卷、校验 fsType/burnOptions、EDM 策略检查并在需要时卸载。 */
    int32_t PrepareBurn(const std::string &volumeId, const std::string &burnOptions,
                        int32_t callerUserId, BurnPrepareResult &result);
    void SetOddBusyCallerInfo(const std::string &callerBundle, int32_t callerUserId);
    void GetOddBusyCallerInfo(std::string &callerBundle, int32_t &callerUserId) const;

    /** PC 标准数据盘格式化后，同步 voldata_uuid_store 中 fsUuid 映射。 */
    void UpdateVoldataMappingAfterFormat(const std::string &diskId,
                                         const std::string &oldFsUuid,
                                         const std::string &newFsUuid,
                                         const std::string &fsType);

    /** 不持 map 锁；挂载完成后由 Mount 写回 volumeMap_。 */
    int32_t MountVolumeEntry(VolumeExternal &volExternal, const std::string &volumeId, bool readOnly = false);
    bool SetSectorSize(std::vector<std::string> &content, PartitionTableInfo &info);
    bool SetAlignSector(std::vector<std::string> &content, PartitionTableInfo &info);
    bool SetUsableSector(std::vector<std::string> &content, PartitionTableInfo &info);
    void SetPartitions(std::vector<std::string> &content, PartitionTableInfo &info);
    void SetTableType(std::vector<std::string> &content, PartitionTableInfo &info);
    bool ParsePartitionInfo(const std::string &context, PartitionInfo &info);
    std::string GetFsTypeByDiskIdAndPartNum(const std::string &diskId, int32_t partitionNum);
    bool IsParamsValid(const PartitionParams &params, const PartitionTableInfo &info);
    bool IsDiskNotReady(const std::string &diskId);
    bool IsVolumeMounted(const std::string &diskId, int32_t partitionNum);

    void AddPartitioningDisk(const std::string &diskId);
    void RemovePartitioningDisk(const std::string &diskId);

    void WaitForPartitionDone(const std::string &diskId, int32_t timeoutMs);

    void SaveVolumeFreeSize(VolumeExternal &volume);
    /**
     * @brief 卸载前置 EJECTING 状态并发送 COMMON_EVENT_VOLUME_EJECT
     * @param volumeId 卷ID
     * @param volExternal 卷外部对象引用
     * @param umountResult 卸载结果信息，默认为空字符串
     * @return 返回操作前状态
     */
    int32_t NotifyVolumeEjecting(const std::string &volumeId,
                                 VolumeExternal &volExternal, const std::string &umountResult = "");
    void RestoreVolumeState(const std::string &volumeId, VolumeExternal &volExternal, int32_t state);
    void SetVolumeStateLocked(const std::string &volumeId, VolumeState state);
    void PublishFormatFailEvent(const std::string &volumeId);
    int32_t UpdateVolumeAfterFormat(const std::string &volumeId, const std::string &fsType,
                                 const std::string &diskId, const std::string &oldFsUuid,
                                 const std::string &devPath);
    /** FormatPartition 成功后刷新 volumeMap_ 中卷的 uuid/fstype/label；刷新失败仅告警，不影响返回值。 */
    void RefreshVolumeAfterFormatPartition(const VolumeExternal &fmtVol, const std::string &fsType,
                                           const std::string &diskId);
    /** 将挂载/卸载后修改的 VolumeExternal 整体回写 volumeMap_（自取写锁）。返回 E_OK / E_NON_EXIST。 */
    int32_t UpdateVolumeExternal(const VolumeExternal &volExternal);
    VolumeExternal FindVolumeForPartition(const Disk &disk, int32_t partitionNum);
    int32_t RepairAndCheckVolume(VolumeExternal &volExternal, const std::string &volumeId);
    int32_t MountVolumeSetPath(VolumeExternal &volExternal, std::string& dataMountPath);

    /**
     * 查询并追加加密状态到 Disk 的 extraInfo 字段。
     * 仅在数据盘（DATA_DISK_SSD/DATA_DISK_HDD）时调用。
     * 失败时静默处理，不影响 Disk 对象的其他字段。
     * 注意：调用此函数前必须已持有 volumeMapMutex_ 读锁。
     */
    void QueryAndAppendEncryptionStatusUnlocked(Disk &disk);
    int32_t InitVolume(VolumeExternal &volExternal, const std::string &volPath);
    /** InitVolume + StorageDaemonAdapter::Mount，返回 errno（E_OK 表示成功），错误码由调用方经 IpcDfxScope 上报。 */
    int32_t InitAndMountVolume(VolumeExternal &volExternal, const std::string &volPath, uint64_t mountFlag);
    std::string CheckVolId(const std::string &volId);
    bool IsVolumeBind(const Disk &disk, uint64_t offset, uint64_t sizeLimit, std::string &loopPath);

    int32_t QueryDmDeviceFsType(const std::string &dmPath, std::string &fsType);

    /**
     * diskMapMutex_ 与 volumeMapMutex_ 相互独立。
     * 若同一流程需两把锁，必须按此顺序一次性加锁：先 disk，后 volume。
     */
    mutable std::shared_mutex diskMapMutex_;
    std::map<std::string, Disk> diskMap_;

    mutable std::shared_mutex volumeMapMutex_;
    std::map<std::string, VolumeExternal> volumeMap_;

    mutable std::mutex partitionLock_;
    std::condition_variable partitionCv_;
    std::map<std::string, bool> partitionDoneMap_;
    std::map<std::string, PartitionTableInfo> partitionTableMap_;
    std::set<std::string> partitioningDiskIds_;
    mutable std::shared_mutex oddMutex_;
    mutable std::mutex oddBusyInfoMutex_;
    std::string oddBusyCallerBundle_;
    int32_t oddBusyCallerUserId_ = 0;
    std::atomic<bool> skipNotifyFormatted_ {false};
};

} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_DISK_MANAGER_DISK_DISK_MANAGER_H
