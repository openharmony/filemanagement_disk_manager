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

#ifndef OHOS_DISK_MANAGER_VOLUME_EXTERNAL_H
#define OHOS_DISK_MANAGER_VOLUME_EXTERNAL_H

#include "volume_core.h"
#include "disk.h"
#include <map>

namespace OHOS {
namespace DiskManager {
enum FsType {
    UNDEFINED = -1,
    NTFS,
    EXFAT,
    VFAT,
    HMFS,
    F2FS,
    MTP,
    UDF,
    ISO9660,
    PTP,
    EXT4
};

static std::map<int32_t, std::string> FS_TYPE_MAP = {
    {NTFS, "ntfs"},
    {EXFAT, "exfat"},
    {VFAT, "vfat"},
    {HMFS, "hmfs"},
    {F2FS, "f2fs"},
    {MTP, "mtp"},
    {UDF, "udf"},
    {ISO9660, "iso9660"},
    {PTP, "ptp"},
    {EXT4, "ext4"},
};

class VolumeExternal : public VolumeCore {
public:
    VolumeExternal();
    VolumeExternal(VolumeCore vc);

    void SetFlags(int32_t flags);
    void SetFsType(int32_t fsType);
    void SetFsUuid(const std::string &fsUuid);
    void SetPath(const std::string &path);
    void SetDescription(const std::string &description);
    void SetUserData(const bool &isUserData);
    bool GetUserData() const;
    void SetFreeSize(int64_t freeSize);
    int64_t GetFreeSize() const;
    int32_t GetFlags() const;
    int32_t GetFsType() const;
    std::string GetFsTypeString() const;
    std::string GetUuid() const;
    std::string GetPath() const;
    std::string GetDescription() const;
    int32_t GetFsTypeByStr(const std::string &fsTypeStr) const;
    void Reset();
    /* 获取umount的结果，可以通过eject公共事件进行传递 */
    void SetUmountResult(const std::string &umountResult);
    std::string GetUmountResult() const;

    int32_t GetPartitionNum() const;
    void SetPartitionNum(int32_t partitionNum);
    void SetLoopPath(const std::string &loopPath);
    std::string GetLoopPath() const;
    void SetMapperPath(const std::string &mapperPath);
    std::string GetMapperPath() const;
    void SetMountFlag(bool mountFlag);
    bool GetMountFlag() const;
    void SetOffset(uint64_t offset);
    uint64_t GetOffset() const;
    void SetSizeLimit(uint64_t sizeLimit);
    uint64_t GetSizeLimit() const;
    void SetOddBusy(bool isBusy);
    bool IsOddBusy() const;

    bool Marshalling(Parcel &parcel) const override;
    static VolumeExternal *Unmarshalling(Parcel &parcel);

private:
    int32_t fsType_{UNDEFINED};
    int32_t flags_{DISK_TYPE_UNKNOWN};
    std::string fsUuid_;
    std::string path_;
    std::string description_;
    bool isUserData_ = false;
    /* umountResult_用于存放umount的结果，默认为空 */
    std::string umountResult_{""};
    int32_t partitionNum_ = 0;
    int64_t freeSize_ { 0 };
    bool mountFlag_ = false;
    /* 加密U盘关键参数 */
    std::string loopPath_;
    std::string mapperPath_;
    uint64_t offset_{0};
    uint64_t sizeLimit_{0};
    bool isOddBusy_ = false;
};
} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_DISK_MANAGER_VOLUME_EXTERNAL_H
