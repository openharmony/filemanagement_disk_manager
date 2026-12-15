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

#include "cdc/usb_hub_ctl.h"

#include <atomic>

#include "cdc/usbd_cdc_client.h"
#include "disk.h"
#include "disk_manager_errno.h"
#include "disk_manager_hilog.h"
#include "disk_manager_radar.h"

namespace OHOS {
namespace DiskManager {
namespace {
constexpr uint32_t HUB_CTL_RESET_MAX_IN_WINDOW = 10U;
constexpr auto HUB_CTL_RESET_WINDOW = std::chrono::hours(4);

std::atomic<uint32_t>& IoTimeoutCounter(UsbHubPort port)
{
    static std::atomic<uint32_t> mediaThreads{0};
    static std::atomic<uint32_t> dvrThreads{0};
    static std::atomic<uint32_t> unknownThreads{0};
    switch (port) {
        case UsbHubPort::DVR:
            return dvrThreads;
        case UsbHubPort::MEDIA:
            return mediaThreads;
        default:
            return unknownThreads;
    }
}

// usbd_cdc only accepts the whitelisted process name "disk_manager" for port reset, and a powered down port
// can only be powered on by the same name, so both reset and power down use it
constexpr const char *PROCESS_NAME = "disk_manager";

const char *GetPortName(UsbHubPort port)
{
    switch (port) {
        case UsbHubPort::DVR:
            return "dvr";
        case UsbHubPort::MEDIA:
            return "media";
        default:
            return "unknown";
    }
}

void ReportHubCtlEvent(const std::string &funcName, int32_t ret, const std::string &msg)
{
    if (ret == E_OK) {
        LOGI("%{public}s: %{public}s", funcName.c_str(), msg.c_str());
    } else {
        LOGE("%{public}s: %{public}s, ret=%{public}d", funcName.c_str(), msg.c_str(), ret);
    }
    VolumeReportInfo info;
    info.extra = msg;
    const std::string status = (ret == E_OK) ? "SUCCESS" : "FAIL";
    DiskManagerRadar::GetInstance().ReportBehavior(funcName, DFX_STAGE_MOUNT, status, info, ret);
}
} // namespace

bool UsbHubCtl::TryEnterIoTimeoutThread(UsbHubPort port, const std::string &caller)
{
    std::atomic<uint32_t> &runningThreads = IoTimeoutCounter(port);
    const uint32_t running = runningThreads.fetch_add(1, std::memory_order_relaxed);
    if (running >= MAX_IO_TIMEOUT_THREADS) {
        runningThreads.fetch_sub(1, std::memory_order_relaxed);
        LOGW("RunWithIoTimeout: %{public}s port threads reach limit %{public}u, caller=%{public}s",
             GetPortName(port), MAX_IO_TIMEOUT_THREADS, caller.c_str());
        return false;
    }
    return true;
}

void UsbHubCtl::LeaveIoTimeoutThread(UsbHubPort port)
{
    IoTimeoutCounter(port).fetch_sub(1, std::memory_order_relaxed);
}

UsbHubCtl &UsbHubCtl::GetInstance()
{
    static UsbHubCtl instance;
    return instance;
}

UsbHubPort UsbHubCtl::GetPortByDiskType(int32_t diskType)
{
    switch (diskType) {
        case DiskType::DVR_USB:
            return UsbHubPort::DVR;
        case DiskType::USB_FLAG:
            return UsbHubPort::MEDIA;
        default:
            LOGW("GetPortByDiskType: diskType=%{public}d is not on usb hub port", diskType);
            return UsbHubPort::UNKNOWN;
    }
}

void UsbHubCtl::TryResetPort(UsbHubPort port, const std::string &caller)
{
    HandleHubCtl(port, false, caller);
}

void UsbHubCtl::PowerDownPort(UsbHubPort port, const std::string &caller)
{
    HandleHubCtl(port, true, caller);
}

bool UsbHubCtl::ConsumeResetQuota(std::deque<TimePoint> &timestamps)
{
    const auto now = std::chrono::steady_clock::now();
    while (!timestamps.empty() && (now - timestamps.front()) >= HUB_CTL_RESET_WINDOW) {
        timestamps.pop_front();
    }
    if (timestamps.size() >= HUB_CTL_RESET_MAX_IN_WINDOW) {
        return false;
    }
    timestamps.push_back(now);
    return true;
}

void UsbHubCtl::DoPowerDown(UsbHubPort port, const std::string &reason)
{
    int32_t ret = UsbdCdcClient::SetUsbPortPowerState(static_cast<int32_t>(port), USBD_CDC_POWER_OFF, PROCESS_NAME);
    std::string msg = std::string(GetPortName(port)) + " port power down, reason: " + reason;
    ReportHubCtlEvent("UsbHubCtl::PowerDown", ret, msg);
}

void UsbHubCtl::HandleHubCtl(UsbHubPort port, bool powerDown, const std::string &caller)
{
    const std::string callerName = caller.empty() ? "unknown" : caller;
    if (port == UsbHubPort::UNKNOWN) {
        LOGW("HandleHubCtl: unknown port, skip, caller: %{public}s", callerName.c_str());
        return;
    }

    std::unique_lock<std::mutex> lock(hubCtlMutex_, std::try_to_lock);
    if (!lock.owns_lock()) {
        ReportHubCtlEvent("UsbHubCtl::HandleHubCtl", E_OK, "another hub ctl in progress, skip, caller: " + callerName);
        return;
    }

    auto &timestamps = (port == UsbHubPort::DVR) ? dvrResetTimestamps_ : mediaResetTimestamps_;
    if (!ConsumeResetQuota(timestamps)) {
        const int32_t ret = UsbdCdcClient::SetFault(USBD_CDC_FAULT_MODULE_POWER_DOWN,
            USBD_CDC_FAULT_HIGH_RISK_POWER_DOWN, static_cast<int32_t>(port));
        std::string reason = "reset reached limit " + std::to_string(HUB_CTL_RESET_MAX_IN_WINDOW) +
                             " in window, caller: " + callerName;
        ReportHubCtlEvent("SetFault", ret, reason);
        return;
    }
    if (powerDown) {
        DoPowerDown(port, callerName);
        return;
    }

    int32_t ret = UsbdCdcClient::ResetUsbPortPowerState(static_cast<int32_t>(port), PROCESS_NAME);
    std::string msg = std::string(GetPortName(port)) + " port reset, window=" + std::to_string(timestamps.size()) +
                      "/" + std::to_string(HUB_CTL_RESET_MAX_IN_WINDOW) + ", caller: " + callerName;
    ReportHubCtlEvent("ResetUsbPortPowerState", ret, msg);
}
} // namespace DiskManager
} // namespace OHOS
