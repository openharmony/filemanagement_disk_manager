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

#include "storage_daemon_proxy.h"
#include "errors.h"
#include "message_option.h"
#include "message_parcel.h"
#include "string_ex.h"

#include "disk_manager_hilog.h"

namespace OHOS {
namespace StorageDaemon {
constexpr int32_t MAX_FILE_LIST_COUNT = 3000;
StorageDaemonProxy::StorageDaemonProxy(const sptr<IRemoteObject> &impl) : IRemoteProxy<IStorageDaemon>(impl) {}

int32_t StorageDaemonProxy::SendRequestToDaemon(uint32_t code, MessageParcel &data, MessageParcel &reply,
                                                MessageOption &option)
{
    auto remote = Remote();
    if (remote == nullptr) {
        LOGE("StorageDaemonProxy: remote is null, code=%{public}u", code);
        return ERR_TRANSACTION_FAILED;
    }
    return remote->SendRequest(code, data, reply, option);
}

ErrCode StorageDaemonProxy::QueryUsbIsInUse(const std::string &diskPath, bool &isInUse)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;

    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(diskPath))) {
        LOGE("QueryUsbIsInUse: write diskPath failed");
        return ERR_INVALID_DATA;
    }

    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::COMMAND_QUERY_USB_IS_IN_USE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }

    int32_t result = reply.ReadInt32();
    if (result != ERR_OK) {
        return result;
    }
    isInUse = reply.ReadBool();
    return result;
}

ErrCode StorageDaemonProxy::CreateBlockDeviceNode(const std::string &devPath,
                                                  uint32_t mode,
                                                  int32_t major,
                                                  int32_t minor)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath)) || !data.WriteUint32(mode) || !data.WriteInt32(major) ||
        !data.WriteInt32(minor)) {
        LOGE("CreateBlockDeviceNode: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_CREATE_BLOCK_DEVICE_NODE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::DestroyBlockDeviceNode(const std::string &devPath)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("DestroyBlockDeviceNode: write devPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_DESTROY_BLOCK_DEVICE_NODE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::ReadPartitionTable(const std::string &devPath, std::string &output, int32_t &maxVolume)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    output.clear();
    maxVolume = 0;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("ReadPartitionTable: write devPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_READ_PARTITION_TABLE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    output = Str16ToStr8(reply.ReadString16());
    maxVolume = reply.ReadInt32();
    return res;
}

ErrCode StorageDaemonProxy::QueryCDStatus(const std::string &devPath, int32_t &status)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    status = 0;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("QueryCDStatus: write devPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_CD_STATUS), data, reply, option);
    if (ret != ERR_NONE) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    status = reply.ReadInt32();
    return res;
}

ErrCode StorageDaemonProxy::Mount(const std::string &devPath,
                                  const std::string &mountPath,
                                  const std::string &fsType,
                                  uint64_t mountFlag,
                                  const std::string &mountData)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath)) || !data.WriteString16(Str8ToStr16(mountPath)) ||
        !data.WriteString16(Str8ToStr16(fsType)) || !data.WriteUint64(mountFlag) ||
        !data.WriteString16(Str8ToStr16(mountData))) {
        LOGE("Mount: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_MOUNT), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::Unmount(const std::string &mountPath, const std::string &fsType, bool force)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(mountPath)) || !data.WriteString16(Str8ToStr16(fsType)) ||
        !data.WriteBool(force)) {
        LOGE("Unmount: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_UNMOUNT), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::FormatVolume(const std::string &devPath, const std::string &fsType,
                                         const std::string &diskPath, const std::string &partitionType,
                                         const int32_t partitionNum)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath)) || !data.WriteString16(Str8ToStr16(fsType)) ||
        !data.WriteString16(Str8ToStr16(diskPath)) || !data.WriteString16(Str8ToStr16(partitionType)) ||
        !data.WriteInt32(partitionNum)) {
        LOGE("FormatVolume: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_FORMAT_VOLUME), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::Check(const std::string &devPath, const std::string &fsType, bool autoFix)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath)) || !data.WriteString16(Str8ToStr16(fsType)) ||
        !data.WriteBool(autoFix)) {
        LOGE("Check: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_CHECK), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::Repair(const std::string &devPath, const std::string &fsType)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath)) || !data.WriteString16(Str8ToStr16(fsType))) {
        LOGE("Repair: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_REPAIR), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::SetLabel(const std::string &devPath,
                                     const std::string &fsType,
                                     const std::string &label)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath)) || !data.WriteString16(Str8ToStr16(fsType)) ||
        !data.WriteString16(Str8ToStr16(label))) {
        LOGE("SetLabel: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_SET_LABEL), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::ReadMetadata(const std::string &devPath,
                                         std::string &uuid,
                                         std::string &type,
                                         std::string &label)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    uuid.clear();
    type.clear();
    label.clear();
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("ReadMetadata: write devPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_READ_METADATA), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    uuid = Str16ToStr8(reply.ReadString16());
    type = Str16ToStr8(reply.ReadString16());
    label = Str16ToStr8(reply.ReadString16());
    return ERR_OK;
}

ErrCode StorageDaemonProxy::GetCapacity(const std::string &devPath, int64_t &totalSize, int64_t &freeSize)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    totalSize = 0;
    freeSize = 0;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("GetCapacity: write devPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_CAPACITY), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    if (!reply.ReadInt64(totalSize) || !reply.ReadInt64(freeSize)) {
        LOGE("GetCapacity: read sizes from reply failed");
        return ERR_INVALID_DATA;
    }
    return ERR_OK;
}

ErrCode StorageDaemonProxy::MountFuseDevice(const std::string &mountPath, int32_t &fuseFd)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    fuseFd = -1;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(mountPath))) {
        LOGE("MountFuseDevice: write mountPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_MOUNT_FUSE_DEVICE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    int fd = reply.ReadFileDescriptor();
    if (fd < 0) {
        LOGE("MountFuseDevice: read fuseFd from reply failed, fd=%{public}d", fd);
        return ERR_INVALID_DATA;
    }
    fuseFd = static_cast<int32_t>(fd);
    return ERR_OK;
}

ErrCode StorageDaemonProxy::GetBlockInfoByType(const std::string &type, const std::string &diskId,
                                               std::string &blockInfos)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    blockInfos.clear();
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(type))) {
        LOGE("GetBlockInfoByType: write type failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(diskId))) {
        LOGE("GetBlockInfoByType: write diskId failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_BLOCK_INFO_BY_TYPE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    blockInfos = Str16ToStr8(reply.ReadString16());
    return ERR_OK;
}

ErrCode StorageDaemonProxy::Partition(const std::string &diskPath, const std::string &partitionType)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(diskPath)) || !data.WriteString16(Str8ToStr16(partitionType))) {
        LOGE("Partition: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_PARTITION), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::GetPartitionTableInfo(const std::string &devPath, std::string &execRet)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("GetPartitionTableInfo: write devPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_PARTITION_TABLE_INFO), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    execRet = Str16ToStr8(reply.ReadString16());
    return res;
}

ErrCode StorageDaemonProxy::CreatePartition(const std::string &devPath, int32_t partitionNum, int64_t startSector,
                                            int64_t endSector, const std::string &typeCode)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("CreatePartition: write devPath failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteInt32(partitionNum)) {
        LOGE("CreatePartition: write partitionNum failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteInt64(startSector)) {
        LOGE("CreatePartition: write startSector failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteInt64(endSector)) {
        LOGE("CreatePartition: write endSector failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(typeCode))) {
        LOGE("CreatePartition: write typeCode failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_CREATE_PARTITION), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::DeletePartitionInfo(const std::string &devPath, const std::string &diskId,
                                                int32_t partitionNum)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("DeletePartitionInfo: write devPath failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(diskId))) {
        LOGE("DeletePartitionInfo: write diskId failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteInt32(partitionNum)) {
        LOGE("DeletePartitionInfo: write partitionNum failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_DELETE_PARTITION), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::FormatPartition(const std::string &devPath, const std::string &fsType,
                                            const std::string &volumeName,
                                            const std::vector<std::string> &cmd, bool quickFormat)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("FormatPartition: write devPath failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(fsType))) {
        LOGE("FormatPartition: write fsType failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(volumeName))) {
        LOGE("FormatPartition: write volumeName failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteInt32(static_cast<int32_t>(cmd.size()))) {
        LOGE("FormatPartition: write cmd size failed");
        return ERR_INVALID_DATA;
    }
    for (const auto &arg : cmd) {
        if (!data.WriteString16(Str8ToStr16(arg))) {
            LOGE("FormatPartition: write cmd arg failed");
            return ERR_INVALID_DATA;
        }
    }
    if (!data.WriteBool(quickFormat)) {
        LOGE("FormatPartition: write quickFormat failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_FORMAT_PARTITION), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::Erase(const std::string &devPath)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("Erase: write devPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_ERASE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::Eject(const std::string &devName)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devName))) {
        LOGE("Eject: write devName failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_EJECT), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::CreateIsoImage(const std::string &devPath,
                                           const std::string &filePath,
                                           const std::string &fsType,
                                           const std::string &mountPath)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("CreateIsoImage: write devPath failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(filePath))) {
        LOGE("CreateIsoImage: write filePath failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(fsType))) {
        LOGE("CreateIsoImage: write fsType failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(mountPath))) {
        LOGE("CreateIsoImage: write mountPath failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_CREATE_ISO_IMAGE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::Burn(const std::string &devPath,
                                 const std::string &burnOptions,
                                 const std::string &fsType)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devPath))) {
        LOGE("Burn: write devPath failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(burnOptions))) {
        LOGE("Burn: write burnOptions failed");
        return ERR_INVALID_DATA;
    }
    if (!data.WriteString16(Str8ToStr16(fsType))) {
        LOGE("Burn: write fsType failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret =
        SendRequestToDaemon(static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_BURN), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    return reply.ReadInt32();
}

ErrCode StorageDaemonProxy::GetVolumeOpProcess(const std::string &volumeId, int32_t &progressPct)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    progressPct = 0;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(volumeId))) {
        LOGE("GetVolumeOpProcess: write volumeId failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_VOLUME_OP_PROCESS), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    if (!reply.ReadInt32(progressPct)) {
        LOGE("GetVolumeOpProcess: read progressPct from reply failed");
        return ERR_INVALID_DATA;
    }
    return ERR_OK;
}

ErrCode StorageDaemonProxy::GetDiskSize(const std::string &devName, uint64_t &size)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    size = 0;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devName))) {
        LOGE("GetDiskSize: write devName failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_DISK_SIZE), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    if (!reply.ReadUint64(size)) {
        LOGE("GetDiskSize: read size from reply failed");
        return ERR_INVALID_DATA;
    }
    return ERR_OK;
}

ErrCode StorageDaemonProxy::ExecuteCommand(const std::vector<std::string> &cmd, int32_t &execRet,
                                           std::vector<std::string> &output)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteInt32(static_cast<int32_t>(cmd.size()))) {
        LOGE("ExecuteCommand: write cmd size failed");
        return ERR_INVALID_DATA;
    }
    for (const auto &s : cmd) {
        if (!data.WriteString16(Str8ToStr16(s))) {
            LOGE("ExecuteCommand: write cmd arg failed");
            return ERR_INVALID_DATA;
        }
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_EXECUTE_COMMAND), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    execRet = reply.ReadInt32();
    output.clear();
    int32_t outputSize = reply.ReadInt32();
    output.reserve(outputSize);
    for (int32_t i = 0; i < outputSize; ++i) {
        output.push_back(Str16ToStr8(reply.ReadString16()));
    }
    return ERR_OK;
}

ErrCode StorageDaemonProxy::CreateDmLinear(const std::string &sourceDevPath,
                                           uint64_t startSector, uint64_t sectorCount,
                                           uint64_t &dmDev)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    dmDev = 0;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(sourceDevPath)) ||
        !data.WriteUint64(startSector) || !data.WriteUint64(sectorCount)) {
        LOGE("CreateDmLinear: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_CREATE_DM_LINEAR), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    if (!reply.ReadUint64(dmDev)) {
        LOGE("CreateDmLinear: read dmDev from reply failed");
        return ERR_INVALID_DATA;
    }
    return ERR_OK;
}

ErrCode StorageDaemonProxy::GetBurnFileList(const std::string &srcDir, int32_t offset, int32_t pageSize,
                                            std::vector<std::string> &fileList, bool &hasMore)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    fileList.clear();
    hasMore = false;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(srcDir)) || !data.WriteInt32(offset) || !data.WriteInt32(pageSize)) {
        LOGE("GetBurnFileList: write params failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_BURN_FILE_LIST), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    int32_t count = reply.ReadInt32();
    if (count < 0 || count > MAX_FILE_LIST_COUNT) {
        LOGE("GetBurnFileList: invalid count=%{public}d", count);
        return ERR_INVALID_DATA;
    }
    int32_t emptyCount = 0;
    fileList.reserve(static_cast<size_t>(count));
    for (int32_t i = 0; i < count; ++i) {
        std::string path = Str16ToStr8(reply.ReadString16());
        if (!path.empty()) {
            fileList.push_back(std::move(path));
        } else {
            emptyCount++;
        }
    }
    hasMore = reply.ReadBool();
    if (emptyCount > 0) {
        LOGW("GetBurnFileList: parcel truncated, count=%{public}d emptyCount=%{public}d valid=%{public}zu "
             "hasMore=%{public}d offset=%{public}d pageSize=%{public}d",
             count, emptyCount, fileList.size(), hasMore, offset, pageSize);
    }
    LOGI("GetBurnFileList: reply count=%{public}d valid=%{public}zu empty=%{public}d hasMore=%{public}d",
         count, fileList.size(), emptyCount, hasMore);
    return ERR_OK;
}

ErrCode StorageDaemonProxy::GetDiskPowerCycleCount(const std::string &devName, uint64_t &powerCycleCount)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    powerCycleCount = 0;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devName))) {
        LOGE("GetDiskPowerCycleCount: write devName failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_DISK_POWER_CYCLE_COUNT), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    if (!reply.ReadUint64(powerCycleCount)) {
        LOGE("GetDiskPowerCycleCount: read powerCycleCount from reply failed");
        return ERR_INVALID_DATA;
    }
    return ERR_OK;
}

ErrCode StorageDaemonProxy::GetDiskPowerOnHours(const std::string &devName, uint64_t &powerOnHours)
{
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    powerOnHours = 0;
    if (!data.WriteInterfaceToken(IStorageDaemon::GetDescriptor())) {
        LOGE("StorageDaemonProxy: write interface token failed");
        return ERR_TRANSACTION_FAILED;
    }
    if (!data.WriteString16(Str8ToStr16(devName))) {
        LOGE("GetDiskPowerOnHours: write devName failed");
        return ERR_INVALID_DATA;
    }
    int32_t ret = SendRequestToDaemon(
        static_cast<uint32_t>(IStorageDaemonIpcCode::ADDON_GET_DISK_POWER_ON_HOURS), data, reply, option);
    if (ret != ERR_OK) {
        return ret;
    }
    int32_t res = reply.ReadInt32();
    if (res != ERR_OK) {
        return res;
    }
    if (!reply.ReadUint64(powerOnHours)) {
        LOGE("GetDiskPowerOnHours: read powerOnHours from reply failed");
        return ERR_INVALID_DATA;
    }
    return ERR_OK;
}
} // namespace StorageDaemon
} // namespace OHOS
