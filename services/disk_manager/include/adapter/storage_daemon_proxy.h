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

#ifndef OHOS_STORAGEDAEMON_STORAGE_DAEMON_PROXY_H
#define OHOS_STORAGEDAEMON_STORAGE_DAEMON_PROXY_H

#include "iremote_proxy.h"
#include "istorage_daemon.h"

namespace OHOS {
namespace StorageDaemon {

class StorageDaemonProxy : public IRemoteProxy<IStorageDaemon> {
public:
    explicit StorageDaemonProxy(const sptr<IRemoteObject> &impl);
    ~StorageDaemonProxy() = default;

    ErrCode QueryUsbIsInUse(const std::string &diskPath, bool &isInUse) override;

    ErrCode CreateBlockDeviceNode(const std::string &devPath,
                                  uint32_t mode,
                                  int32_t major,
                                  int32_t minor) override;
    ErrCode DestroyBlockDeviceNode(const std::string &devPath) override;
    ErrCode ReadPartitionTable(const std::string &devPath, std::string &output, int32_t &maxVolume) override;
    ErrCode QueryCDStatus(const std::string &devPath, int32_t &status) override;
    ErrCode Mount(const std::string &devPath,
                  const std::string &mountPath,
                  const std::string &fsType,
                  uint64_t mountFlag,
                  const std::string &mountData) override;
    ErrCode Unmount(const std::string &mountPath, const std::string &fsType, bool force) override;
    ErrCode FormatVolume(const std::string &devPath, const std::string &fsType,
                         const std::string &diskPath, const std::string &partitionType,
                         const int32_t partitionNum) override;
    ErrCode Check(const std::string &devPath, const std::string &fsType, bool autoFix) override;
    ErrCode Repair(const std::string &devPath, const std::string &fsType) override;
    ErrCode SetLabel(const std::string &devPath, const std::string &fsType, const std::string &label) override;
    ErrCode ReadMetadata(const std::string &devPath,
                         std::string &uuid,
                         std::string &type,
                         std::string &label) override;
    ErrCode GetCapacity(const std::string &devPath, int64_t &totalSize, int64_t &freeSize) override;
    ErrCode MountFuseDevice(const std::string &mountPath, int32_t &fuseFd) override;
    ErrCode Partition(const std::string &diskPath, const std::string &partitionType) override;
    ErrCode GetBlockInfoByType(const std::string &type, const std::string &diskId, std::string &blockInfos) override;
    ErrCode GetPartitionTableInfo(const std::string &devPath, std::string &execRet) override;
    ErrCode CreatePartition(const std::string &devPath, int32_t partitionNum, int64_t startSector, int64_t endSector,
                            const std::string &typeCode) override;
    ErrCode DeletePartitionInfo(const std::string &devPath, const std::string &diskId, int32_t partitionNum) override;
    ErrCode FormatPartition(const std::string &devPath, const std::string &fsType, const std::string &volumeName,
                            const std::vector<std::string> &cmd, bool quickFormat) override;
    ErrCode Erase(const std::string &devPath) override;
    ErrCode Eject(const std::string &devName) override;
    ErrCode CreateIsoImage(const std::string &devPath,
                           const std::string &filePath,
                           const std::string &fsType,
                           const std::string &mountPath) override;
    ErrCode Burn(const std::string &devPath, const std::string &burnOptions, const std::string &fsType) override;
    ErrCode GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct) override;
    ErrCode GetDiskSize(const std::string &devName, uint64_t &size) override;
    ErrCode ExecuteCommand(const std::vector<std::string> &cmd, int32_t &execRet,
                           std::vector<std::string> &output) override;
    ErrCode CreateDmLinear(const std::string &sourceDevPath,
                           uint64_t startSector, uint64_t sectorCount,
                           uint64_t &dmDev) override;
    ErrCode GetBurnFileList(const std::string &srcDir, int32_t offset, int32_t pageSize,
                           std::vector<std::string> &fileList, bool &hasMore) override;
    ErrCode GetDiskPowerCycleCount(const std::string &devName, uint64_t &powerCycleCount) override;
    ErrCode GetDiskPowerOnHours(const std::string &devName, uint64_t &powerOnHours) override;

private:
    int32_t SendRequestToDaemon(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option);
    static inline BrokerDelegator<StorageDaemonProxy> delegator_;
};

} // namespace StorageDaemon
} // namespace OHOS

#endif // OHOS_STORAGEDAEMON_STORAGE_DAEMON_PROXY_H
