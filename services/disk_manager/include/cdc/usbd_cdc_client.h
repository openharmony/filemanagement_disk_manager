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

#ifndef OHOS_FILEMANAGEMENT_DISK_MANAGER_USBD_CDC_CLIENT_H
#define OHOS_FILEMANAGEMENT_DISK_MANAGER_USBD_CDC_CLIENT_H

#include <cstdint>
#include <string>

#include "message_parcel.h"

namespace OHOS {
namespace DiskManager {
/*
 * Lightweight client of the car usbd_cdc SA (ID 66724), used to reset and power the USB port of
 * external disks and to report a port fault.
 * It does not depend on the usbd_cdc innerkits and packs parcels in the format generated from its IDL
 * (OHOS.UsbdCdc.IUsbd), so the IPC codes in usbd_cdc_client.cpp must be updated when the method order
 * in IUsbd.idl changes.
 * The caller needs the ohos.permission.MANAGE_USB_CONFIG permission.
 */
class UsbdCdcClient final {
public:
    /*
     * Reset the port: usbd_cdc powers it off, waits 500ms and powers it on.
     * Returns E_OK on success; disk_manager or IPC error code on IPC failure; usbd_cdc error code (negative)
     * on service failure.
     */
    static int32_t ResetUsbPortPowerState(int32_t portId, const std::string &processName);

    /*
     * Set the port power state, mode is USBD_CDC_POWER_OFF or USBD_CDC_POWER_ON, return value is the same
     * as ResetUsbPortPowerState.
     * usbd_cdc records processName as the holder on power off, only the same process can power it on again.
     */
    static int32_t SetUsbPortPowerState(int32_t portId, int32_t mode, const std::string &processName);

    /*
     * Report a port fault.
     */
    static int32_t SetFault(int32_t faultModule, int32_t faultType, int32_t portId);

private:
    static int32_t SendRequest(uint32_t code, MessageParcel &data, const char *cmdDesc);
};

constexpr int32_t USBD_CDC_POWER_OFF = 0;
constexpr int32_t USBD_CDC_POWER_ON = 1;
// Ask usbd_cdc to treat the port as a high-risk disk that should be powered down
constexpr int32_t USBD_CDC_FAULT_MODULE_POWER_DOWN = 4;
constexpr int32_t USBD_CDC_FAULT_HIGH_RISK_POWER_DOWN = 3001;
} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_FILEMANAGEMENT_DISK_MANAGER_USBD_CDC_CLIENT_H
