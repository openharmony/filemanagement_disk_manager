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
#include "edm_adapter.h"

#include <string>

#include "parameters.h"
#include "usb_manager_proxy.h"
#include "enterprise_device_mgr_proxy.h"
#include "external_storage_device_info.h"
#include "application_manager_proxy.h"
#include "application_instance.h"

#include "disk_manager.h"
#include "disk_manager_errno.h"
#include "disk_manager_hilog.h"
#include "disk_manager_utils.h"
#include "ipc_caller_auth.h"

namespace OHOS {
namespace DiskManager {

namespace {

/**
 * MDM精细化管控：读取系统参数判断当前设备是否为2B企业设备。
 * @return true=企业设备, false=非企业设备
 */
bool IsEnterpriseDevice()
{
    return OHOS::system::GetParameter("const.edm.is_enterprise_device", "") == "true";
}

/**
 * MDM精细化管控：读取persist.edm.enable_external_storage_mount_intercept判断外置存储挂载拦截是否使能。
 * @return true=拦截已开启, false=未开启
 */
bool IsInterceptEnabled()
{
    bool result = IsEnterpriseDevice() &&
        OHOS::system::GetParameter("persist.edm.enable_external_storage_mount_intercept", "") == "true";
    LOGI("IsInterceptEnabled: result=%{public}s", result ? "true" : "false");
    return result;
}

/**
 * MDM精细化管控：读取persist.edm.disable_sata_odd_burn判断内置光驱刻录是否被禁止。
 * @return true=禁止刻录, false=允许刻录
 */
bool IsSataOddBurnDisabled()
{
    return IsEnterpriseDevice() &&
        OHOS::system::GetParameter("persist.edm.disable_sata_odd_burn", "") == "true";
}

/**
 * MDM精细化管控：仅SD_FLAG/USB_FLAG/CD_FLAG类型受管控。
 * @param diskType 磁盘类型
 * @return true=受管控, false=不受管控
 */
bool IsEdmManagedDiskType(int32_t diskType)
{
    return diskType == DiskType::SD_FLAG || diskType == DiskType::USB_FLAG || diskType == DiskType::CD_FLAG;
}
} // namespace

EdmAdapter &EdmAdapter::GetInstance()
{
    static EdmAdapter instance;
    return instance;
}

EdmAdapter::EdmAdapter() {}

EdmAdapter::~EdmAdapter() {}

bool EdmAdapter::IsEdmEnableOddBurn(const std::string &diskId, int32_t callerUserId)
{
    LOGI("IsEdmEnableOddBurn enter, diskId=%{public}s callerUserId=%{public}d", diskId.c_str(), callerUserId);
    if (!IsEnterpriseDevice()) {
        LOGI("IsEdmEnableOddBurn not enterprise device, diskId=%{public}s", diskId.c_str());
        return true;
    }
    Disk disk;
    if (DiskManager::GetInstance().GetDiskById(diskId, disk) != E_OK) {
        LOGE("IsEdmEnableOddBurn disk not found, diskId=%{public}s", diskId.c_str());
        return true;
    }
    if (disk.GetDiskType() != DiskType::CD_FLAG) {
        LOGI("IsEdmEnableOddBurn not Odd, diskType=%{public}d diskId=%{public}s", disk.GetDiskType(), diskId.c_str());
        return true;
    }
    // 内置光驱刻录管控：内置光驱（非USB总线）受 persist.edm.disable_sata_odd_burn 控制
    // 注：不能用 vendorId==0 判断内置光驱，外置USB光驱未上报vid时vendorId也为0
    bool isBuiltinOdd = !disk.IsUsbBus();
    LOGI("IsEdmEnableOddBurn diskType=%{public}d isUsbBus=%{public}d isBuiltinOdd=%{public}d",
         disk.GetDiskType(), disk.IsUsbBus(), isBuiltinOdd);
    if (isBuiltinOdd) {
        bool burnDisabled = IsSataOddBurnDisabled();
        if (burnDisabled) {
            LOGI("IsEdmEnableOddBurn built-in ODD burn disabled, diskId=%{public}s", diskId.c_str());
            return false; // 内置光驱且刻录被禁用，不刻录
        }
        LOGI("IsEdmEnableOddBurn built-in ODD burn allowed, diskId=%{public}s", diskId.c_str());
        return true; // 内置光驱且刻录未禁用，正常刻录
    }

    // USB外置光驱，查询EDM白名单；vid/pid/sn仅在此分支需要（vid可能为0，由白名单兜底）
    int32_t vid = disk.GetVendorId();
    int32_t pid = disk.GetProductId();
    const std::string &sn = disk.GetSerialNumber();
    LOGI("IsEdmEnableOddBurn external ODD, query EDM whitelist, diskId=%{public}s "
         "vid=%{public}d pid=%{public}d serialNumber=%{public}s extraInfo=%{public}s",
         diskId.c_str(), vid, pid, GetAnonyString(sn).c_str(), disk.GetExtraInfo().c_str());
    if (!IsExternalOddBurnAllowed(callerUserId, pid, vid, sn)) {
        LOGI("IsEdmEnableOddBurn device not in EDM whitelist, burn denied, diskId=%{public}s", diskId.c_str());
        return false;
    }
    LOGI("IsEdmEnableOddBurn EDM whitelist allowed, diskId=%{public}s", diskId.c_str());
    return true;
}

bool EdmAdapter::IsExternalOddBurnAllowed(int32_t userId,
                                          int32_t pid,
                                          int32_t vid,
                                          const std::string &sn)
{
    LOGI("IsExternalOddBurnAllowed call EDM IsAllowedOddBurn, userId=%{public}d vid=%{public}d "
         "pid=%{public}d sn=%{public}s", userId, vid, pid, GetAnonyString(sn).c_str());
    auto usbProxy = EDM::UsbManagerProxy::GetUsbManagerProxy();
    if (usbProxy == nullptr) {
        LOGW("IsExternalOddBurnAllowed UsbManagerProxy is null, allow burn");
        return true;
    }
    bool allowed = usbProxy->IsAllowedOddBurn(userId, vid, pid, sn);
    LOGI("IsExternalOddBurnAllowed EDM IsAllowedOddBurn returned, allowed=%{public}s", allowed ? "true" : "false");
    if (!allowed) {
        LOGI("IsExternalOddBurnAllowed device not in EDM whitelist, burn denied");
        return false; // 不在白名单，禁止刻录
    }
    return true; // 允许刻录
}

bool EdmAdapter::IsOddAppAllowed(int32_t controlType, int32_t callerUserId)
{
    LOGI("IsOddAppAllowed enter, controlType=%{public}d userId=%{public}d", controlType, callerUserId);
    if (!IpcCallerAuth::IsCallingHapToken()) {
        LOGI("IsOddAppAllowed non-HAP caller, allow, controlType=%{public}d", controlType);
        return true;
    }
    if (controlType != ODD_CONTROL_TYPE_BURN && controlType != ODD_CONTROL_TYPE_ERASE) {
        LOGE("IsOddAppAllowed invalid controlType=%{public}d", controlType);
        return false;
    }

    std::string callerBundle = IpcCallerAuth::GetCallingBundleOrNativeProcessName();
    std::string appIdentifier;
    if (!callerBundle.empty()) {
        appIdentifier = EDM::ApplicationInstanceHandle::GetAppIdentifierByBundleName(
            callerBundle, callerUserId);
    }
    LOGI("IsOddAppAllowed appIdentifier %{public}s, bundle=%{public}s userId=%{public}d",
         appIdentifier.empty() ? "empty" : "resolved", callerBundle.c_str(), callerUserId);

    auto proxy = EDM::ApplicationManagerProxy::GetApplicationManagerProxy();
    if (proxy == nullptr) {
        LOGE("IsOddAppAllowed ApplicationManagerProxy is null, deny, controlType=%{public}d", controlType);
        return false;
    }
    bool allowed = proxy->IsAllowedOddApp(controlType, appIdentifier);
    LOGI("IsOddAppAllowed result=%{public}d, controlType=%{public}d bundle=%{public}s",
         allowed, controlType, callerBundle.c_str());
    return allowed;
}

bool EdmAdapter::IsEdmControlMountEnabled(const VolumeExternal &volume, const MountParam &mountParam)
{
    LOGI("IsEdmControlMountEnabled volumeId=%{public}s readOnly=%{public}d fromEdmMount=%{public}d",
         volume.GetId().c_str(), mountParam.GetReadOnly(), mountParam.IsFromEdmMount());
    if (!IsEnterpriseDevice()) {
        LOGI("IsEdmControlMountEnabled not enterprise device, volumeId=%{public}s", volume.GetId().c_str());
        return false;
    }
    if (!IsInterceptEnabled()) {
        LOGI("IsEdmControlMountEnabled intercept not enabled, volumeId=%{public}s", volume.GetId().c_str());
        return false;
    }
    if (mountParam.IsFromEdmMount()) {
        LOGI("IsEdmControlMountEnabled fromEdmMount=true, skip intercept, volumeId=%{public}s",
             volume.GetId().c_str());
        return false;
    }
    Disk disk;
    if (DiskManager::GetInstance().GetDiskById(volume.GetDiskId(), disk) != E_OK) {
        LOGW("IsEdmControlMountEnabled disk not found, volumeId=%{public}s diskId=%{public}s",
             volume.GetId().c_str(), volume.GetDiskId().c_str());
        return false;
    }
    if (!IsEdmManagedDiskType(disk.GetDiskType())) {
        LOGI("IsEdmControlMountEnabled not managed diskType=%{public}d, volumeId=%{public}s",
             disk.GetDiskType(), volume.GetId().c_str());
        return false;
    }
    LOGI("IsEdmControlMountEnabled intercept mount, volumeId=%{public}s diskType=%{public}d "
         "fromEdmMount=%{public}d", volume.GetId().c_str(), disk.GetDiskType(), mountParam.IsFromEdmMount());

    int32_t notifyRet = NotifyExternalStorageDeviceAdd(volume, disk);
    LOGI("IsEdmControlMountEnabled NotifyExternalStorageDeviceAdd ret=%{public}d, volumeId=%{public}s",
         notifyRet, volume.GetId().c_str());
    if (notifyRet != E_OK) {
        LOGW("IsEdmControlMountEnabled notify failed, allow mount, volumeId=%{public}s", volume.GetId().c_str());
        return false;
    }
    return true;
}

int32_t EdmAdapter::NotifyExternalStorageDeviceAdd(const VolumeExternal &volume, const Disk &disk)
{
    EDM::ExternalStorageDeviceInfo edmDeviceInfo;
    edmDeviceInfo.type = disk.GetDiskType();
    edmDeviceInfo.devicePath = volume.GetPath();
    edmDeviceInfo.volumeId = volume.GetId();
    edmDeviceInfo.mountStatus = (volume.GetState() == VolumeState::MOUNTED);
    edmDeviceInfo.vendorId = disk.GetVendorId();
    edmDeviceInfo.productId = disk.GetProductId();
    edmDeviceInfo.serial = disk.GetSerialNumber();
    LOGI("NotifyExternalStorageDeviceAdd volumeId=%{public}s type=%{public}d mountStatus=%{public}d "
         "devPath=%{public}s vid=%{public}d pid=%{public}d",
         edmDeviceInfo.volumeId.c_str(), edmDeviceInfo.type, edmDeviceInfo.mountStatus,
         GetAnonyString(edmDeviceInfo.devicePath).c_str(), edmDeviceInfo.vendorId, edmDeviceInfo.productId);
    auto edmProxy = EDM::EnterpriseDeviceMgrProxy::GetInstance();
    if (edmProxy == nullptr) {
        LOGW("NotifyExternalStorageDeviceAdd EnterpriseDeviceMgrProxy is null");
        return E_REMOTE_IS_NULLPTR;
    }
    int32_t ret = edmProxy->NotifyUnmountExternalStorageDeviceInfo(edmDeviceInfo);
    if (ret != ERR_OK) {
        LOGW("NotifyExternalStorageDeviceAdd failed ret=%{public}d", ret);
        return ret;
    }
 
    LOGI("NotifyExternalStorageDeviceAdd success, volumeId=%{public}s", edmDeviceInfo.volumeId.c_str());
    return E_OK;
}

} // namespace DiskManager
} // namespace OHOS
