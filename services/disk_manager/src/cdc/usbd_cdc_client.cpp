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

#include "cdc/usbd_cdc_client.h"

#include "disk_manager_errno.h"
#include "disk_manager_hilog.h"
#include "errors.h"
#include "ipc_types.h"
#include "iremote_object.h"
#include "iservice_registry.h"
#include "message_option.h"
#include "string_ex.h"

namespace OHOS {
namespace DiskManager {
namespace {
constexpr int32_t USBD_CDC_SA_ID = 66724;
constexpr const char16_t *USBD_CDC_DESCRIPTOR = u"OHOS.UsbdCdc.IUsbd";
// IUsbd.idl order from MIN_TRANSACTION_ID (1):
// 11 SetUsbModeForUpdate, 12 ResetUsbPortPowerState, 13 SetUsbPortPowerState, 14 SetFault
constexpr uint32_t COMMAND_RESET_USB_PORT_POWER_STATE = 12;
constexpr uint32_t COMMAND_SET_USB_PORT_POWER_STATE = 13;
constexpr uint32_t COMMAND_SET_FAULT = 14;
} // namespace

int32_t UsbdCdcClient::SendRequest(uint32_t code, MessageParcel &data, const char *cmdDesc)
{
    auto samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (samgr == nullptr) {
        LOGE("SendRequest: %{public}s, get samgr failed", cmdDesc);
        return E_SA_IS_NULLPTR;
    }
    // CheckSystemAbility does not wait for SA loading, so the caller is not blocked further when the disk hangs
    sptr<IRemoteObject> remote = samgr->CheckSystemAbility(USBD_CDC_SA_ID);
    if (remote == nullptr) {
        LOGE("SendRequest: %{public}s, usbd_cdc not available", cmdDesc);
        return E_REMOTE_IS_NULLPTR;
    }

    MessageParcel reply;
    MessageOption option(MessageOption::TF_SYNC);
    int32_t ret = remote->SendRequest(code, data, reply, option);
    if (ret != ERR_NONE) {
        LOGE("SendRequest: %{public}s, SendRequest ret=%{public}d", cmdDesc, ret);
        return ret;
    }

    int32_t errCode = ERR_OK;
    if (!reply.ReadInt32(errCode)) {
        LOGE("SendRequest: %{public}s, read errCode failed", cmdDesc);
        return E_DAEMON_IPC_FAILED;
    }
    if (FAILED(errCode)) {
        LOGE("SendRequest: %{public}s, errCode=%{public}d", cmdDesc, errCode);
        return errCode;
    }

    int32_t result = E_DAEMON_IPC_FAILED;
    if (!reply.ReadInt32(result)) {
        LOGE("SendRequest: %{public}s, read result failed", cmdDesc);
        return E_DAEMON_IPC_FAILED;
    }
    if (result != E_OK) {
        LOGW("SendRequest: %{public}s, usbd_cdc returned %{public}d", cmdDesc, result);
    }
    return result;
}

int32_t UsbdCdcClient::ResetUsbPortPowerState(int32_t portId, const std::string &processName)
{
    LOGI("ResetUsbPortPowerState enter, portId=%{public}d, processName=%{public}s", portId, processName.c_str());
    MessageParcel data;
    if (!data.WriteInterfaceToken(USBD_CDC_DESCRIPTOR) || !data.WriteInt32(portId) ||
        !data.WriteString16(Str8ToStr16(processName))) {
        LOGE("ResetUsbPortPowerState write parcel failed");
        return E_DAEMON_IPC_FAILED;
    }
    return SendRequest(COMMAND_RESET_USB_PORT_POWER_STATE, data, "ResetUsbPortPowerState");
}

int32_t UsbdCdcClient::SetUsbPortPowerState(int32_t portId, int32_t mode, const std::string &processName)
{
    LOGI("SetUsbPortPowerState enter, portId=%{public}d, mode=%{public}d, processName=%{public}s",
         portId, mode, processName.c_str());
    MessageParcel data;
    if (!data.WriteInterfaceToken(USBD_CDC_DESCRIPTOR) || !data.WriteInt32(portId) || !data.WriteInt32(mode) ||
        !data.WriteString16(Str8ToStr16(processName))) {
        LOGE("SetUsbPortPowerState write parcel failed");
        return E_DAEMON_IPC_FAILED;
    }
    return SendRequest(COMMAND_SET_USB_PORT_POWER_STATE, data, "SetUsbPortPowerState");
}

int32_t UsbdCdcClient::SetFault(int32_t faultModule, int32_t faultType, int32_t portId)
{
    LOGI("SetFault enter, faultModule=%{public}d, faultType=%{public}d, portId=%{public}d",
         faultModule, faultType, portId);
    MessageParcel data;
    if (!data.WriteInterfaceToken(USBD_CDC_DESCRIPTOR) || !data.WriteInt32(faultModule) ||
        !data.WriteInt32(faultType) || !data.WriteInt32(portId)) {
        LOGE("SetFault write parcel failed");
        return E_DAEMON_IPC_FAILED;
    }
    return SendRequest(COMMAND_SET_FAULT, data, "SetFault");
}
} // namespace DiskManager
} // namespace OHOS
