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

#ifndef OHOS_DISK_MANAGER_STORAGE_DAEMON_MOCK_H
#define OHOS_DISK_MANAGER_STORAGE_DAEMON_MOCK_H

#include <gmock/gmock.h>
#include <string>

#include "adapter/istorage_daemon.h"
#include "errors.h"
#include "iremote_stub.h"

namespace OHOS {
namespace DiskManager {

class StorageDaemonMock final : public IRemoteStub<StorageDaemon::IStorageDaemon> {
public:
    MOCK_METHOD1(AddDeathRecipient, bool(const sptr<IRemoteObject::DeathRecipient> &));
    MOCK_METHOD4(SendRequest, int(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option));
    MOCK_METHOD2(QueryUsbIsInUse, ErrCode(const std::string &diskPath, bool &isInUse));
    MOCK_METHOD4(CreateBlockDeviceNode,
                 ErrCode(const std::string &devPath, uint32_t mode, int32_t major, int32_t minor));
    MOCK_METHOD1(DestroyBlockDeviceNode, ErrCode(const std::string &devPath));
    MOCK_METHOD3(ReadPartitionTable, ErrCode(const std::string &devPath, std::string &output, int32_t &maxVolume));
    MOCK_METHOD2(QueryCDStatus, ErrCode(const std::string &devPath, int32_t &status));
    MOCK_METHOD5(Mount,
                 ErrCode(const std::string &devPath,
                         const std::string &mountPath,
                         const std::string &fsType,
                         uint64_t mountFlag,
                         const std::string &mountData));
    MOCK_METHOD3(Unmount, ErrCode(const std::string &mountPath, const std::string &fsType, bool force));
    MOCK_METHOD5(FormatVolume, ErrCode(const std::string &devPath, const std::string &fsType,
                                       const std::string &diskPath, const std::string &partitionType,
                                       const int32_t partitionNum));
    MOCK_METHOD3(Check, ErrCode(const std::string &devPath, const std::string &fsType, bool autoFix));
    MOCK_METHOD2(Repair, ErrCode(const std::string &devPath, const std::string &fsType));
    MOCK_METHOD3(SetLabel,
                 ErrCode(const std::string &devPath, const std::string &fsType, const std::string &label));
    MOCK_METHOD4(ReadMetadata,
                 ErrCode(const std::string &devPath, std::string &uuid, std::string &type, std::string &label));
    MOCK_METHOD3(GetCapacity, ErrCode(const std::string &mountPath, int64_t &totalSize, int64_t &freeSize));
    MOCK_METHOD2(MountFuseDevice, ErrCode(const std::string &mountPath, int32_t &fuseFd));
    MOCK_METHOD2(Partition, ErrCode(const std::string &diskPath, const std::string &partitionType));
    MOCK_METHOD3(GetBlockInfoByType, ErrCode(const std::string &type, const std::string &diskId,
                                             std::string &blockInfos));
    MOCK_METHOD2(GetPartitionTableInfo, ErrCode(const std::string &, std::string &));
    MOCK_METHOD5(CreatePartition, ErrCode(const std::string &, int32_t, int64_t, int64_t, const std::string &));
    MOCK_METHOD3(DeletePartitionInfo, ErrCode(const std::string &, const std::string &, int32_t));
    MOCK_METHOD5(FormatPartition, ErrCode(const std::string &, const std::string &, const std::string &,
                                           const std::vector<std::string> &, bool));
    MOCK_METHOD1(Erase, ErrCode(const std::string &devPath));
    MOCK_METHOD1(Eject, ErrCode(const std::string &devName));
    MOCK_METHOD4(CreateIsoImage, ErrCode(const std::string &devPath, const std::string &filePath,
        const std::string &fsType, const std::string &mountPath));
    MOCK_METHOD3(Burn, ErrCode(const std::string &devPath, const std::string &burnOptions, const std::string &fsType));
    MOCK_METHOD2(GetVolumeOpProcess, ErrCode(const std::string &volumeId, int32_t &progressPct));
    MOCK_METHOD2(GetDiskSize, ErrCode(const std::string &devName, uint64_t &size));
    MOCK_METHOD3(ExecuteCommand, ErrCode(const std::vector<std::string> &, int32_t &, std::vector<std::string> &));
    MOCK_METHOD4(CreateDmLinear, ErrCode(const std::string &sourceDevPath,
                                          uint64_t startSector, uint64_t sectorCount,
                                          uint64_t &dmDev));
    MOCK_METHOD5(GetBurnFileList, ErrCode(const std::string &srcDir, int32_t offset, int32_t pageSize,
                                          std::vector<std::string> &fileList, bool &hasMore));
    MOCK_METHOD2(GetDiskPowerCycleCount, ErrCode(const std::string &devName, uint64_t &powerCycleCount));
    MOCK_METHOD2(GetDiskPowerOnHours, ErrCode(const std::string &devName, uint64_t &powerOnHours));
};

} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_DISK_MANAGER_STORAGE_DAEMON_MOCK_H
