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

#include "volume_external.h"
#include "disk_manager_hilog.h"

namespace OHOS {
namespace DiskManager {
VolumeExternal::VolumeExternal() {}

VolumeExternal::VolumeExternal(VolumeCore vc)
    : VolumeExternal::VolumeCore(vc.GetId(), vc.GetType(), vc.GetDiskId(),
    vc.GetState(), vc.GetFsType(), vc.GetExtraInfo())
{
}

void VolumeExternal::SetFlags(int32_t flags)
{
    flags_ = flags;
}

void VolumeExternal::SetFsType(int32_t fsType)
{
    fsType_ = fsType;
}

void VolumeExternal::SetFsUuid(const std::string &fsUuid)
{
    fsUuid_ = fsUuid;
}

void VolumeExternal::SetPath(const std::string &path)
{
    path_ = path;
}

void VolumeExternal::SetDescription(const std::string &description)
{
    description_ = description;
}

void VolumeExternal::SetUserData(const bool &isUserData)
{
    isUserData_ = isUserData;
}

bool VolumeExternal::GetUserData() const
{
    return isUserData_;
}

int64_t VolumeExternal::GetFreeSize() const
{
    return freeSize_;
}

void VolumeExternal::SetFreeSize(int64_t freeSize)
{
    freeSize_ = freeSize;
}

int32_t VolumeExternal::GetFlags() const
{
    return flags_;
}

int32_t VolumeExternal::GetFsType() const
{
    return fsType_;
}

std::string VolumeExternal::GetFsTypeString() const
{
    auto it = FS_TYPE_MAP.find(fsType_);
    if (it == FS_TYPE_MAP.end()) {
        return "undefined";
    }
    return FS_TYPE_MAP[fsType_];
}

std::string VolumeExternal::GetUuid() const
{
    return fsUuid_;
}

std::string VolumeExternal::GetPath() const
{
    return path_;
}

std::string VolumeExternal::GetDescription() const
{
    return description_;
}

int32_t VolumeExternal::GetFsTypeByStr(const std::string &fsTypeStr) const
{
    auto it = FS_TYPE_MAP.begin();
    it = std::find_if(FS_TYPE_MAP.begin(), FS_TYPE_MAP.end(), [&](const std::pair<int32_t, std::string> &pair) {
        return pair.second == fsTypeStr;
    });
    if (it != FS_TYPE_MAP.end()) {
        return it->first;
    }
    return -1;
}

void VolumeExternal::Reset()
{
    path_ = "";
}

void VolumeExternal::SetUmountResult(const std::string &umountResult)
{
    umountResult_ = umountResult;
}

std::string VolumeExternal::GetUmountResult() const
{
    return umountResult_;
}

int32_t VolumeExternal::GetPartitionNum() const
{
    return partitionNum_;
}

void VolumeExternal::SetPartitionNum(int32_t partitionNum)
{
    partitionNum_ = partitionNum;
}

std::string VolumeExternal::GetLoopPath() const
{
    return loopPath_;
}

void VolumeExternal::SetLoopPath(const std::string &loopPath)
{
    loopPath_ = loopPath;
}

std::string VolumeExternal::GetMapperPath() const
{
    return mapperPath_;
}

void VolumeExternal::SetMapperPath(const std::string &mapperPath)
{
    mapperPath_ = mapperPath;
}

bool VolumeExternal::GetMountFlag() const
{
    return mountFlag_;
}

void VolumeExternal::SetMountFlag(bool mountFlag)
{
    mountFlag_ = mountFlag;
}

uint64_t VolumeExternal::GetOffset() const
{
    return offset_;
}

void VolumeExternal::SetOffset(uint64_t offset)
{
    offset_ = offset;
}

uint64_t VolumeExternal::GetSizeLimit() const
{
    return sizeLimit_;
}

void VolumeExternal::SetSizeLimit(uint64_t sizeLimit)
{
    sizeLimit_ = sizeLimit;
}

void VolumeExternal::SetOddBusy(bool isBusy)
{
    isOddBusy_ = isBusy;
}

bool VolumeExternal::IsOddBusy() const
{
    return isOddBusy_;
}

VolumeExternal *VolumeExternal::Unmarshalling(Parcel &parcel)
{
    std::unique_ptr<VolumeCore> volumeCorePtr(VolumeCore::Unmarshalling(parcel));
    if (volumeCorePtr == nullptr) {
        LOGE("VolumeExternal Unmarshalling volumeCorePtr is nullptr");
        return nullptr;
    }
    VolumeExternal *obj = new (std::nothrow) VolumeExternal(*volumeCorePtr);
    if (!obj) {
        return nullptr;
    }
    obj->flags_ = parcel.ReadInt32();
    obj->fsType_ = parcel.ReadInt32();
    obj->fsUuid_ = parcel.ReadString();
    obj->path_ = parcel.ReadString();
    obj->description_ = parcel.ReadString();
    obj->partitionNum_ = parcel.ReadInt32();
    obj->loopPath_ = parcel.ReadString();
    obj->mapperPath_ = parcel.ReadString();
    obj->mountFlag_ = parcel.ReadBool();
    obj->offset_ = parcel.ReadUint64();
    obj->sizeLimit_ = parcel.ReadUint64();
    obj->isOddBusy_ = parcel.ReadBool();
    return obj;
}

bool VolumeExternal::Marshalling(Parcel &parcel) const
{
    if (!VolumeCore::Marshalling(parcel)) {
        return false;
    }

    if (!parcel.WriteInt32(flags_)) {
        return false;
    }

    if (!parcel.WriteInt32(fsType_)) {
        return false;
    }

    if (!parcel.WriteString(fsUuid_)) {
        return false;
    }

    if (!parcel.WriteString(path_)) {
        return false;
    }

    if (!parcel.WriteString(description_)) {
        return false;
    }

    if (!parcel.WriteInt32(partitionNum_)) {
        return false;
    }

    if (!parcel.WriteString(loopPath_)) {
        return false;
    }

    if (!parcel.WriteString(mapperPath_)) {
        return false;
    }

    if (!parcel.WriteBool(mountFlag_)) {
        return false;
    }

    if (!parcel.WriteUint64(offset_)) {
        return false;
    }

    if (!parcel.WriteUint64(sizeLimit_)) {
        return false;
    }

    if (!parcel.WriteBool(isOddBusy_)) {
        return false;
    }

    return true;
}
} // namespace DiskManager
} // namespace OHOS
