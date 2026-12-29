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

#ifndef OHOS_FILEMANAGEMENT_DISK_MANAGER_ERRNO_H
#define OHOS_FILEMANAGEMENT_DISK_MANAGER_ERRNO_H

#include <cstdint>

namespace OHOS {
namespace DiskManager {

// 与 storage_service 的 STORAGE_SERVICE_SYS_CAP_TAG(13600000) 错开；合入主线时请与平台错误码分配表对齐后固化。
constexpr int32_t DISK_MANAGER_SYS_CAP_TAG = 13610000;

// 本部件对外 int32_t 返回值语义与 IStorageManager 等保持一致时可与全局 E_OK(0) 混用。
enum DiskManagerErrNo : int32_t {
    E_OK = 0,
    DISK_MGR_ERR = -1,

    E_SA_IS_NULLPTR = 10,
    E_REMOTE_IS_NULLPTR = 11,
    E_SERVICE_IS_NULLPTR = 12,
    E_DEATH_RECIPIENT_IS_NULLPTR = 13,
    E_ADD_DEATH_RECIPIENT_FAILED = 14,

    E_DISK_NOT_FOUND = 20,
    E_VOLUME_NOT_FOUND = 21,
    E_UEVENT_PARSE_FAILED = 22,
    E_DAEMON_IPC_FAILED = 23,
    E_DISK_HAS_EXIST = 24,
    E_DESTROY_DEVICE_NODE = 25,
    E_STORAGE_VALID_NODE = 26,
    E_SA_IS_UNLOADING = 27,
    E_DEVICENOTSUPPORT = 801,

    /** 与 storage_service_errno.h / VolumeStorageStatusService 数值一致（13600000 基址）。 */
    E_PERMISSION_DENIED = 13600000 + 1,
    E_PARAMS_INVALID = 13600000 + 2,
    E_NON_EXIST = 13600000 + 4,
    E_NOT_SUPPORT = 13600000 + 7,
    E_SYS_APP_PERMISSION_DENIED = 13600000 + 25,
    E_STATVFS = 13600000 + 1204,
    E_TIMEOUT_MOUNT = 13600000 + 1719,

    E_DISK_PHY_INFO_UNKNOWN = 13900042,

    E_OTHER_MOUNT = 13600000 + 1715,

    // partition errno
    E_VOL_STATE = 13600000 + 1701,
    E_NO_CHILD = 13600000 + 1705,
    E_GET_PARTITION_ERROR = 13600000 + 1739,
    E_CREATE_PARTITION_NOT_SUPPORT = 13600000 + 1740,
    E_CREATE_PARTITION_TIMEOUT = 13600000 + 1741,
    E_CREATE_PARTITION_ERROR = 13600000 + 1742,
    E_DELETE_PARTITION_NOT_SUPPORT = 13600000 + 1743,
    E_DELETE_PARTITION_TIMEOUT = 13600000 + 1744,
    E_DELETE_PARTITION_ERROR = 13600000 + 1745,
    E_GET_PARTITION_TIMEOUT = 13600000 + 1746,
    E_SET_USABLE_SECTOR_ERROR = 13600000 + 1747,
    E_FORMAT_PARTITION_NOT_SUPPORT = 13600000 + 1748,
    E_FORMAT_PARTITION_TIMEOUT = 13600000 + 1749,
    E_FORMAT_PARTITION_ERROR = 13600000 + 1750,
    E_QUERY_VOLUME_IN_USE_ERROR = 13600000 + 1751,

    // burn errno
    E_EMPTY_DISC = 13600000 + 1801,
    E_ISO_WRITE_FAILED = 13600000 + 1802,
    E_ERASE_FAILED = 13600000 + 1803,
    E_DISC_TYPE_NOT_SUPPORTED = 13600000 + 1831,
    E_EJECT_FAILED = 13600000 + 1804,
    E_BURN_FAILED = 13600000 + 1805,
    E_BURN_NOSPC = 13600000 + 1806,
    E_FILE_TOO_LARGE = 13600000 + 1807,
    E_BURN_VERIFY_FAILED = 13600000 + 30,
    E_DISC_CLOSE_NOT_SUPPORTED = 13600000 + 1832,
    E_INCREMENTAL_BURN_NOT_SUPPORTED = 13600000 + 1833,
    E_OPTICAL_DRIVE_BUSY = 13600000 + 1834,

    // crypto device errno
    E_BIND_LOOP_DEV_FAILED = 13600000 + 1901,
    E_CREATE_DM_CRYPT_VOLUME_FAILED = 13600000 + 1902,
    E_DESTROY_DM_CRYPT_VOLUME_FAILED = 13600000 + 1903,
    E_UNBIND_LOOP_DEV_FAILED = 13600000 + 1904,
    E_MOUNT_VOL_BY_PATH_FAILED = 13600000 + 1905,
    E_UMOUNT_VOL_BY_PATH_FAILED = 13600000 + 1906,

    // data disk format reentrancy errno
    E_BUSY = 13600000 + 1907,

    // dm device errno
    E_FSTYPE_NOT_EXIST = 13600000 + 2001,
    E_FSTYPE_MISMATCH = 13600000 + 2002,
    E_DM_MOUNT_FAILED = 13600000 + 2003,
    E_DM_FORMAT_FAILED = 13600000 + 2004,
};

} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_FILEMANAGEMENT_DISK_MANAGER_ERRNO_H
