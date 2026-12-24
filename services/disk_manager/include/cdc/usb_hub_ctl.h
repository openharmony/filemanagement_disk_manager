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

#ifndef OHOS_FILEMANAGEMENT_DISK_MANAGER_USB_HUB_CTL_H
#define OHOS_FILEMANAGEMENT_DISK_MANAGER_USB_HUB_CTL_H

#include <chrono>
#include <cstdint>
#include <deque>
#include <future>
#include <mutex>
#include <string>
#include <thread>

#include "nocopyable.h"

namespace OHOS {
namespace DiskManager {
// Physical port number on the car USB hub, same as the portId of the usbd_cdc port power interfaces
enum class UsbHubPort : int32_t {
    UNKNOWN = -1,
    MEDIA = 0,
    DVR = 1,
};

/*
 * USB port control for low-quality external disks that hang IO, only built for car devices (CDC_STORAGE).
 * 1. On external disk IO timeout, reset the port (power off, wait 500ms, power on) to re-enumerate the device;
 * 2. DVR port and media port are rate limited separately: at most 10 resets in any 4 hours,
 *    beyond which SetFault is reported and further resets are ignored;
 * 3. Only one thread may control the ports at a time, other triggers are dropped to avoid
 *    queued timeout threads power cycling the port repeatedly.
 */
class UsbHubCtl final : public NoCopyable {
public:
    static UsbHubCtl &GetInstance();

    // Map DiskType to port: DVR_USB to DVR, USB_FLAG to MEDIA, others to UNKNOWN
    static UsbHubPort GetPortByDiskType(int32_t diskType);

    // Reset the port within the rate limit window; once the limit is reached, report SetFault and skip.
    // caller is used in logs and fault reports to locate the trigger
    void TryResetPort(UsbHubPort port, const std::string &caller);

    // Power down the port directly, also consumes the rate limit quota
    void PowerDownPort(UsbHubPort port, const std::string &caller);

    /*
     * Run func in a detached thread and wait at most timeoutSec seconds.
     * Returns true and stores func's return value in result when it finishes in time.
     * On timeout returns false and leaves result unchanged. The worker keeps running, so func must
     * capture by value and must not reference objects on the caller's stack.
     * reset: when true, a timeout also calls TryResetPort. Default is false, so timeout does not reset the port.
     * Detached workers are capped at MAX_IO_TIMEOUT_THREADS per hub port. DVR and MEDIA are counted
     * separately. At the cap, reset true runs func inline on the caller thread and returns true;
     * reset false does not start func and returns false.
     */
    template <typename Func, typename Result>
    static bool RunWithIoTimeout(Func func, uint32_t timeoutSec, UsbHubPort port,
                                 const std::string &caller, Result &result, bool reset = false)
    {
        if (!TryEnterIoTimeoutThread(port, caller)) {
            if (!reset) {
                return false;
            }
            result = func();
            return true;
        }
        std::packaged_task<Result()> task(std::move(func));
        std::future<Result> fut = task.get_future();
        std::thread([task = std::move(task), port]() mutable {
            task();
            LeaveIoTimeoutThread(port);
        }).detach();
        if (fut.wait_for(std::chrono::seconds(timeoutSec)) == std::future_status::timeout) {
            if (reset) {
                GetInstance().TryResetPort(port, caller + " timeout");
            }
            return false;
        }
        result = fut.get();
        return true;
    }

private:
    UsbHubCtl() = default;
    ~UsbHubCtl() = default;

    using TimePoint = std::chrono::steady_clock::time_point;

    static constexpr uint32_t MAX_IO_TIMEOUT_THREADS = 16U;

    void HandleHubCtl(UsbHubPort port, bool powerDown, const std::string &caller);
    bool ConsumeResetQuota(std::deque<TimePoint> &timestamps);
    void DoPowerDown(UsbHubPort port, const std::string &reason);
    // false: detached workers of this port already at MAX_IO_TIMEOUT_THREADS
    static bool TryEnterIoTimeoutThread(UsbHubPort port, const std::string &caller);
    static void LeaveIoTimeoutThread(UsbHubPort port);

    std::mutex hubCtlMutex_;
    // Both windows below are guarded by hubCtlMutex_
    std::deque<TimePoint> dvrResetTimestamps_;
    std::deque<TimePoint> mediaResetTimestamps_;
};
} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_FILEMANAGEMENT_DISK_MANAGER_USB_HUB_CTL_H
