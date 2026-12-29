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

/*
 * 说明：storage_service 中 IsSystemApp / Convert2JsErrNum 位于 storage_manager_connect.cpp；本仓单独编译以便
 * innerkits（DiskManagerClient）与 NAPI 层解耦，避免静态库依赖 file_api / napi 头。
 */

#include "disk_manager_napi_utils.h"

#include <unordered_map>

#include "accesstoken_kit.h"
#include "disk_manager_napi_errno.h"
#include "ipc_skeleton.h"

namespace OHOS {
namespace DiskManager {

// 错误码映射表：将底层错误码转换为 JS 层错误码
static const std::unordered_map<int32_t, int32_t> errCodeTable {
    { E_PERMISSION_DENIED, E_PERMISSION },
    { E_WRITE_DESCRIPTOR_ERR, E_IPCSS },
    { E_NON_EXIST, E_NOOBJECT },
    { E_PREPARE_DIR, E_PREPARE },
    { E_DESTROY_DIR, E_DELETE },
    { E_VOL_MOUNT_ERR, E_MOUNT_ERR },
    { E_VOL_UMOUNT_ERR, E_UNMOUNT },
    { E_SET_POLICY, E_SET_POLICY },
    { E_USERID_RANGE, E_OUTOFRANGE },
    { E_VOL_STATE, E_VOLUMESTATE },
    { E_UMOUNT_BUSY, E_VOLUMESTATE },
    { E_NOT_SUPPORT, E_SUPPORTEDFS },
    { E_SYS_KERNEL_ERR, E_UNMOUNT },
    { E_NO_CHILD, E_NO_CHILD },
    { E_WRITE_PARCEL_ERR, E_IPCSS },
    { E_WRITE_REPLY_ERR, E_IPCSS },
    { E_SA_IS_NULLPTR, E_IPCSS },
    { E_REMOTE_IS_NULLPTR, E_IPCSS },
    { E_SERVICE_IS_NULLPTR, E_IPCSS },
    { E_BUNDLEMGR_ERROR, E_IPCSS },
    { E_MEDIALIBRARY_ERROR, E_IPCSS },
    { E_DEATH_RECIPIENT_IS_NULLPTR, E_IPCSS },
    { E_PARAMS_INVALID, E_JS_PARAMS_INVALID },
    { E_SYS_APP_PERMISSION_DENIED, E_PERMISSION_SYS },
    { E_SET_EXT_BUNDLE_STATS_ERROR, E_JS_SET_EXT_BUNDLE_STATS_ERROR },
    { E_GET_EXT_BUNDLE_STATS_ERROR, E_JS_GET_EXT_BUNDLE_STATS_ERROR },
    { E_GET_ALL_EXT_BUNDLE_STATS_ERROR, E_JS_GET_ALL_EXT_BUNDLE_STATS_ERROR },
    { E_GET_SYSTEM_DATA_SIZE_ERROR, E_JS_GET_SYSTEM_DATA_SIZE_ERROR },
    { E_GET_INODE_ERROR, E_JS_GET_INODE_ERROR },
    { E_GET_BUNDLE_INODES_ERROR, E_JS_GET_BUNDLE_INODES_ERROR },
    { E_GET_PARTITION_ERROR, E_JS_GET_PARTITION_ERROR },
    { E_CREATE_PARTITION_ERROR, E_JS_CREATE_PARTITION_ERROR },
    { E_DELETE_PARTITION_ERROR, E_JS_DELETE_PARTITION_ERROR },
    { E_FORMAT_PARTITION_ERROR, E_JS_FORMAT_PARTITION_ERROR },
    { E_CREATE_PARTITION_NOT_SUPPORT, E_SUPPORTEDFS },
    { E_DELETE_PARTITION_NOT_SUPPORT, E_SUPPORTEDFS },
    { E_FORMAT_PARTITION_NOT_SUPPORT, E_SUPPORTEDFS },
    { E_EMPTY_DISC, E_JS_EMPTY_DISC },
    { E_ISO_WRITE_FAILED, E_JS_ISO_WRITE_FAILED },
    { E_ERASE_FAILED, E_JS_ERASE_FAILED },
    { E_EJECT_FAILED, E_JS_EJECT_FAILED },
    { E_BURN_FAILED, E_JS_BURN_FAILED },
    { E_BURN_NOSPC, E_JS_BURN_NOSPC },
    { E_FILE_TOO_LARGE, E_JS_FILE_TOO_LARGE },
    { E_BURN_VERIFY_FAILED, E_JS_BURN_VERIFY_FAILED },
    { E_DISC_TYPE_NOT_SUPPORTED, E_JS_DISC_TYPE_NOT_SUPPORTED },
    { E_DISC_CLOSE_NOT_SUPPORTED, E_JS_DISC_CLOSE_NOT_SUPPORTED },
    { E_INCREMENTAL_BURN_NOT_SUPPORTED, E_JS_INCREMENTAL_BURN_NOT_SUPPORTED },
    { E_OPTICAL_DRIVE_BUSY, E_JS_OPTICAL_DRIVE_BUSY },
    { E_QUERY_VOLUME_IN_USE_ERROR, E_JS_QUERY_VOLUME_IN_USE_ERROR }
};

bool IsSystemApp()
{
    uint64_t fullTokenId = OHOS::IPCSkeleton::GetCallingFullTokenID();
    return Security::AccessToken::AccessTokenKit::IsSystemAppByFullTokenID(fullTokenId);
}

bool VerifyCallerPermission(const std::string &permissionName)
{
    Security::AccessToken::AccessTokenID tokenCaller = IPCSkeleton::GetCallingTokenID();
    int32_t res = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenCaller, permissionName);
    if (res == Security::AccessToken::PermissionState::PERMISSION_GRANTED) {
        return true;
    }
    LOGE("VerifyCallerPermission denied, need %{public}s", permissionName.c_str());
    return false;
}

int32_t Convert2JsErrNum(int32_t errNum)
{
    auto it = errCodeTable.find(errNum);
    if (it != errCodeTable.end()) {
        return it->second;
    }
    return errNum;
}

} // namespace DiskManager
} // namespace OHOS
