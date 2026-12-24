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

#ifndef OHOS_FILEMANAGEMENT_DISK_MANAGER_STORAGE_DAEMON_ADAPTER_H
#define OHOS_FILEMANAGEMENT_DISK_MANAGER_STORAGE_DAEMON_ADAPTER_H

#include <mutex>
#include <string>

#include "istorage_daemon.h"
#include "nocopyable.h"
#include "refbase.h"

namespace OHOS {
namespace DiskManager {

class SdDeathRecipient;

/**
 * 连接 storage_daemon 并透传 IStorageDaemon 调用。
 */
class StorageDaemonAdapter : public NoCopyable {
    friend class SdDeathRecipient;

public:
    static StorageDaemonAdapter &GetInstance();

    int32_t Connect();
    int32_t QueryUsbIsInUse(const std::string &diskPath, bool &isInUse);
    int32_t CreateBlockDeviceNode(const std::string &devPath, uint32_t mode, int32_t major, int32_t minor);
    int32_t DestroyBlockDeviceNode(const std::string &devPath);
    int32_t ReadPartitionTable(const std::string &devPath, std::string &output, int32_t &maxVolume);
    int32_t QueryCDStatus(const std::string &devPath, int32_t &status);
    int32_t Mount(const std::string &devPath,
                  const std::string &mountPath,
                  const std::string &fsType,
                  uint64_t mountFlag,
                  const std::string &mountData = "");
    int32_t Unmount(const std::string &mountPath, const std::string &fsType, bool force);
    int32_t FormatVolume(const std::string &devPath, const std::string &fsType,
                         const std::string &diskPath, const std::string &partitionType,
                         const int32_t partitionNum);
    int32_t Check(const std::string &devPath, const std::string &fsType, bool autoFix);
    int32_t Repair(const std::string &devPath, const std::string &fsType);
    int32_t SetLabel(const std::string &devPath, const std::string &fsType, const std::string &label);
    int32_t ReadMetadata(const std::string &devPath, std::string &uuid, std::string &type, std::string &label);
    int32_t GetCapacity(const std::string &devPath, int64_t &totalSize, int64_t &freeSize);
    int32_t MountFuseDevice(const std::string &mountPath, int32_t &fuseFd);
    int32_t Partition(const std::string &diskPath, const std::string &partitionType);
    /** 调用 storage_daemon GetBlockInfoByType（出参载荷格式见 storage_daemon / IStorageDaemon 约定）。 */
    int32_t GetBlockInfoByType(const std::string &type, std::string &blockInfos, const std::string &diskId = "");
#ifdef CDC_STORAGE
    /** 登记 diskId 的 diskType；devPath 非空时同时登记为该盘的别名。超时复位时按 diskId 或 devPath 反查 */
    void NoteDiskType(const std::string &diskId, int32_t diskType, const std::string &devPath = "");
    /** 删除 diskId 的 diskType 及其名下全部 devPath 别名 */
    void ForgetDiskType(const std::string &diskId);
#endif
    int32_t GetPartitionTableInfo(const std::string &devPath, std::string &execRet);
    int32_t CreatePartition(const std::string &devPath, int32_t partitionNum,
                            int64_t startSector, int64_t endSector,
                            const std::string &typeCode);
    int32_t DeletePartition(const std::string &devPath, const std::string &diskId, int32_t partitionNum);
    int32_t FormatPartition(const std::string &devPath, const std::string &fsType, const std::string &volumeName,
                            const std::vector<std::string> &cmd, bool quickFormat);
    
    int32_t Erase(const std::string &devPath);
    int32_t Eject(const std::string &devName);
    int32_t CreateIsoImage(const std::string &devPath,
                           const std::string &filePath,
                           const std::string &fsType,
                           const std::string &mountPath);
    int32_t Burn(const std::string &devPath, const std::string &burnOptions, const std::string &fsType);
    int32_t GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct);
    int32_t GetDiskSize(const std::string &devName, uint64_t &size);
    int32_t ExecuteCommand(const std::vector<std::string> &cmd, int32_t &execRet,
                           std::vector<std::string> &output);
    int32_t CreateDmLinear(const std::string &sourceDevPath,
                           uint64_t startSector, uint64_t sectorCount,
                           uint64_t &dmDev);
    int32_t GetBurnFileList(const std::string &srcDir, int32_t offset, int32_t pageSize,
                           std::vector<std::string> &fileList, bool &hasMore);
    int32_t GetDiskPowerCycleCount(const std::string &devName, uint64_t &powerCycleCount);
    int32_t GetDiskPowerOnHours(const std::string &devName, uint64_t &powerOnHours);

private:
    StorageDaemonAdapter();
    ~StorageDaemonAdapter();

    /** 取得可用的 storage_daemon 代理副本：锁内拷贝、锁外 IPC，避免业务方法与死亡回调置空 proxy 的竞争。 */
    int32_t EnsureProxyReady(sptr<StorageDaemon::IStorageDaemon> &proxy);
    int32_t ResetSdProxy();

    sptr<StorageDaemon::IStorageDaemon> storageDaemon_;
    sptr<IRemoteObject::DeathRecipient> deathRecipient_ = nullptr;
    std::mutex mutex_;
};

class SdDeathRecipient : public IRemoteObject::DeathRecipient {
public:
    SdDeathRecipient() = default;
    ~SdDeathRecipient() override = default;
    void OnRemoteDied(const wptr<IRemoteObject> &object) override;
};

} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_FILEMANAGEMENT_DISK_MANAGER_STORAGE_DAEMON_ADAPTER_H
