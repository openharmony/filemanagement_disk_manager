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

#ifndef OHOS_DISK_MANAGER_MOCK_STORAGE_DAEMON_ADAPTER_H
#define OHOS_DISK_MANAGER_MOCK_STORAGE_DAEMON_ADAPTER_H

#include <cstdint>
#include <string>
#include <vector>

#include <gmock/gmock.h>

#include "ipc_types.h"
#include "istorage_daemon.h"

namespace OHOS {
namespace DiskManager {

class MockStorageDaemonAdapter {
public:
    static MockStorageDaemonAdapter &GetInstance();

    MOCK_METHOD(int32_t, Connect, ());
    MOCK_METHOD(int32_t, QueryUsbIsInUse, (const std::string &diskPath, bool &isInUse));
    MOCK_METHOD(int32_t, CreateBlockDeviceNode,
        (const std::string &devPath, uint32_t mode, int32_t major, int32_t minor));
    MOCK_METHOD(int32_t, DestroyBlockDeviceNode, (const std::string &devPath));
    MOCK_METHOD(int32_t, ReadPartitionTable,
        (const std::string &devPath, std::string &output, int32_t &maxVolume));
    MOCK_METHOD(int32_t, QueryCDStatus, (const std::string &devPath, int32_t &status));
    MOCK_METHOD(int32_t, Mount,
        (const std::string &devPath, const std::string &mountPath,
         const std::string &fsType, uint64_t mountFlag, const std::string &mountData));
    MOCK_METHOD(int32_t, Unmount, (const std::string &mountPath, const std::string &fsType, bool force));
    MOCK_METHOD(int32_t, FormatVolume, (const std::string &devPath, const std::string &fsType,
                                        const std::string &diskPath, const std::string &partitionType,
                                        const int32_t partitionNum));
    MOCK_METHOD(int32_t, Check, (const std::string &devPath, const std::string &fsType, bool autoFix));
    MOCK_METHOD(int32_t, Repair, (const std::string &devPath, const std::string &fsType));
    MOCK_METHOD(int32_t, SetLabel,
        (const std::string &devPath, const std::string &fsType, const std::string &label));
    MOCK_METHOD(int32_t, ReadMetadata,
        (const std::string &devPath, std::string &uuid, std::string &type, std::string &label));
    MOCK_METHOD(int32_t, GetCapacity,
        (const std::string &mountPath, int64_t &totalSize, int64_t &freeSize));
    MOCK_METHOD(int32_t, MountFuseDevice, (const std::string &mountPath, int32_t &fuseFd));
    MOCK_METHOD(int32_t, Partition, (const std::string &diskPath, const std::string &partitionType));
    MOCK_METHOD(int32_t, GetBlockInfoByTypeImpl,
        (const std::string &type, std::string &blockInfos, const std::string &diskId));
    int32_t GetBlockInfoByType(const std::string &type, std::string &blockInfos, const std::string &diskId);
    int32_t GetBlockInfoByType(const std::string &type, std::string &blockInfos);
    MOCK_METHOD(int32_t, GetPartitionTableInfo,
        (const std::string &devPath, std::string &execRet));
    MOCK_METHOD(int32_t, CreatePartition,
        (const std::string &devPath, int32_t partitionNum,
         int64_t startSector, int64_t endSector, const std::string &typeCode));
    MOCK_METHOD(int32_t, DeletePartition, (const std::string &devPath, const std::string &diskId,
                int32_t partitionNum));
    MOCK_METHOD(int32_t, FormatPartition,
        (const std::string &devPath, const std::string &fsType,
         const std::string &volumeName, const std::vector<std::string> &cmd, bool quickFormat));
    MOCK_METHOD(int32_t, EnsureProxyReady, (sptr<StorageDaemon::IStorageDaemon> &proxy));
    MOCK_METHOD(int32_t, ResetSdProxy, ());
    MOCK_METHOD(int32_t, Erase, (const std::string &devPath));
    MOCK_METHOD(int32_t, Eject, (const std::string &devName));
    MOCK_METHOD(int32_t, CreateIsoImage, (const std::string &devPath,
                                          const std::string &filePath,
                                          const std::string &fsType,
                                          const std::string &mountPath));
    MOCK_METHOD(int32_t, Burn, (const std::string &devPath, const std::string &burnOptions,
                const std::string &fsType));
    MOCK_METHOD(int32_t, GetVolumeOpProcess, (const std::string &volumeId, int32_t &progressPct));
    MOCK_METHOD(int32_t, GetDiskSize, (const std::string &devName, uint64_t &size));
    MOCK_METHOD(int32_t, ExecuteCommand, (const std::vector<std::string> &, int32_t &, std::vector<std::string> &));
    MOCK_METHOD(int32_t, CreateDmLinear,
        (const std::string &sourceDevPath,
         uint64_t startSector, uint64_t sectorCount, uint64_t &dmDev));
    MOCK_METHOD(int32_t, GetBurnFileList,
        (const std::string &srcDir, int32_t offset, int32_t pageSize,
         std::vector<std::string> &fileList, bool &hasMore));
    MOCK_METHOD(int32_t, GetDiskPowerCycleCount, (const std::string &devName, uint64_t &powerCycleCount));
    MOCK_METHOD(int32_t, GetDiskPowerOnHours, (const std::string &devName, uint64_t &powerOnHours));
#ifdef CDC_STORAGE
    struct NoteDiskTypeCall {
        std::string diskId;
        int32_t diskType;
        std::string devPath;
    };
    void NoteDiskType(const std::string &diskId, int32_t diskType, const std::string &devPath = "")
    {
        noteDiskTypeCalls_.push_back({diskId, diskType, devPath});
    }
    void ForgetDiskType(const std::string &diskId)
    {
        forgetDiskTypeCalls_.push_back(diskId);
    }
    // 手写桩只追加记录，断言前由用例自行 clear
    static inline std::vector<NoteDiskTypeCall> noteDiskTypeCalls_;
    static inline std::vector<std::string> forgetDiskTypeCalls_;
#endif

    static MockStorageDaemonAdapter *mockInstance_;
};

} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_DISK_MANAGER_MOCK_STORAGE_DAEMON_ADAPTER_H