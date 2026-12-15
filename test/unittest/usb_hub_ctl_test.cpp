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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <ipc_object_stub.h>
#include <string_ex.h>

#include "cdc/usb_hub_ctl.h"
#include "cdc/usbd_cdc_client.h"
#include "disk.h"
#include "disk_manager_errno.h"
#include "errors.h"
#include "mock_system_ability_manager.h"

namespace OHOS {
namespace DiskManager {

using namespace testing;
using namespace testing::ext;

namespace {
constexpr int32_t USBD_CDC_SA_ID = 66724;
constexpr uint32_t CODE_RESET_PORT_POWER = 12;
constexpr uint32_t CODE_SET_PORT_POWER = 13;
constexpr const char16_t *USBD_CDC_DESCRIPTOR = u"OHOS.UsbdCdc.IUsbd";
constexpr const char *PROCESS_NAME = "disk_manager";
constexpr const char *CALLER = "ut";
constexpr int32_t DVR_PORT_ID = static_cast<int32_t>(UsbHubPort::DVR);
constexpr int32_t MEDIA_PORT_ID = static_cast<int32_t>(UsbHubPort::MEDIA);
constexpr size_t RESET_MAX_IN_WINDOW = 10;
constexpr auto RESET_WINDOW = std::chrono::hours(4);
constexpr auto EXPIRED_MARGIN = std::chrono::minutes(1);
constexpr uint32_t SHORT_TIMEOUT_S = 1;
constexpr int32_t FINISHED_VALUE = 7;
constexpr int32_t UNTOUCHED_VALUE = -7;
constexpr int32_t STUB_SEND_FAIL = 5;
constexpr int32_t STUB_ERR_CODE = -6;
constexpr int32_t USBD_CDC_SERVICE_FAIL = -2;
constexpr auto STUCK_MAX_WAIT = std::chrono::seconds(10);
constexpr auto WORKER_EXIT_WAIT = std::chrono::milliseconds(100);

// usbd_cdc 本地桩：按 IUsbd IDL 解包请求并记录，按注入值回包
class UsbdCdcStub : public IPCObjectStub {
public:
    UsbdCdcStub() : IPCObjectStub(USBD_CDC_DESCRIPTOR) {}

    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)option;
        lastCode_ = code;
        token_ = data.ReadInterfaceToken();
        portId_ = data.ReadInt32();
        if (code == CODE_SET_PORT_POWER) {
            mode_ = data.ReadInt32();
        }
        processName_ = Str16ToStr8(data.ReadString16());
        if (sendRet_ != ERR_NONE) {
            return sendRet_;
        }
        reply.WriteInt32(errCode_);
        if (writeResult_) {
            reply.WriteInt32(result_);
        }
        return ERR_NONE;
    }

    uint32_t lastCode_ = 0;
    std::u16string token_;
    int32_t portId_ = -1;
    int32_t mode_ = -1;
    std::string processName_;
    int32_t sendRet_ = ERR_NONE;
    int32_t errCode_ = ERR_OK;
    int32_t result_ = E_OK;
    bool writeResult_ = true;
};

// 阻塞到 ReleaseAndWait 才返回的 worker 体，模拟卡住的外卡 IO；状态按值捕获，调用方超时返回后仍有效
class StuckIo {
public:
    StuckIo() : state_(std::make_shared<State>()), done_(state_->done.get_future()) {}

    std::function<int32_t()> Task() const
    {
        auto state = state_;
        return [state]() -> int32_t {
            (void)state->release.wait_for(STUCK_MAX_WAIT);
            state->done.set_value();
            return FINISHED_VALUE;
        };
    }

    void ReleaseAndWait()
    {
        state_->releasePromise.set_value();
        (void)done_.wait_for(STUCK_MAX_WAIT);
        std::this_thread::sleep_for(WORKER_EXIT_WAIT);
    }

private:
    struct State {
        std::promise<void> releasePromise;
        std::shared_future<void> release {releasePromise.get_future().share()};
        std::promise<void> done;
    };
    std::shared_ptr<State> state_;
    std::future<void> done_;
};

// 占满端口的 worker 计数，析构时归还，避免影响后续用例
class PortSlotsGuard {
public:
    explicit PortSlotsGuard(UsbHubPort port) : port_(port)
    {
        while (taken_ < UsbHubCtl::MAX_IO_TIMEOUT_THREADS && UsbHubCtl::TryEnterIoTimeoutThread(port_, CALLER)) {
            ++taken_;
        }
    }

    ~PortSlotsGuard()
    {
        for (uint32_t i = 0; i < taken_; ++i) {
            UsbHubCtl::LeaveIoTimeoutThread(port_);
        }
    }

private:
    UsbHubPort port_;
    uint32_t taken_ = 0;
};
} // namespace

class UsbHubCtlTest : public testing::Test {
public:
    void SetUp() override
    {
        ISystemAbilityBase::sab = nullptr;
        ClearResetWindows();
    }

    void TearDown() override
    {
        ISystemAbilityBase::sab = nullptr;
        ClearResetWindows();
    }

protected:
    static void ClearResetWindows()
    {
        auto &hub = UsbHubCtl::GetInstance();
        hub.dvrResetTimestamps_.clear();
        hub.mediaResetTimestamps_.clear();
    }

    static size_t DvrResets()
    {
        return UsbHubCtl::GetInstance().dvrResetTimestamps_.size();
    }

    static size_t MediaResets()
    {
        return UsbHubCtl::GetInstance().mediaResetTimestamps_.size();
    }
};

/**
 * @tc.name: GetPortByDiskType_Mapping_001
 * @tc.desc: DVR_USB 映射 DVR 口、USB_FLAG 映射媒体口，其余类型不在 hub 上。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, GetPortByDiskType_Mapping_001, TestSize.Level0)
{
    EXPECT_EQ(UsbHubCtl::GetPortByDiskType(DVR_USB), UsbHubPort::DVR);
    EXPECT_EQ(UsbHubCtl::GetPortByDiskType(USB_FLAG), UsbHubPort::MEDIA);
    EXPECT_EQ(UsbHubCtl::GetPortByDiskType(SD_FLAG), UsbHubPort::UNKNOWN);
    EXPECT_EQ(UsbHubCtl::GetPortByDiskType(CD_FLAG), UsbHubPort::UNKNOWN);
    EXPECT_EQ(UsbHubCtl::GetPortByDiskType(DISK_TYPE_UNKNOWN), UsbHubPort::UNKNOWN);
}

/**
 * @tc.name: TryResetPort_UnknownPortSkip_001
 * @tc.desc: 端口未知时不复位，不消耗任何端口的配额。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, TryResetPort_UnknownPortSkip_001, TestSize.Level0)
{
    UsbHubCtl::GetInstance().TryResetPort(UsbHubPort::UNKNOWN, CALLER);
    EXPECT_EQ(DvrResets(), 0u);
    EXPECT_EQ(MediaResets(), 0u);
}

/**
 * @tc.name: TryResetPort_QuotaPerPort_001
 * @tc.desc: 复位按端口分别计配额；usbd_cdc 不可用（samgr 为空）时配额照样消耗。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, TryResetPort_QuotaPerPort_001, TestSize.Level0)
{
    auto &hub = UsbHubCtl::GetInstance();
    hub.TryResetPort(UsbHubPort::DVR, CALLER);
    EXPECT_EQ(DvrResets(), 1u);
    EXPECT_EQ(MediaResets(), 0u);
    hub.TryResetPort(UsbHubPort::MEDIA, CALLER);
    EXPECT_EQ(DvrResets(), 1u);
    EXPECT_EQ(MediaResets(), 1u);
}

/**
 * @tc.name: TryResetPort_QuotaExhausted_001
 * @tc.desc: 4 小时窗口内同一端口最多复位 10 次，超出后忽略。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, TryResetPort_QuotaExhausted_001, TestSize.Level0)
{
    auto &hub = UsbHubCtl::GetInstance();
    for (size_t i = 0; i <= RESET_MAX_IN_WINDOW; ++i) {
        hub.TryResetPort(UsbHubPort::DVR, CALLER);
    }
    EXPECT_EQ(DvrResets(), RESET_MAX_IN_WINDOW);
    EXPECT_EQ(MediaResets(), 0u);
}

/**
 * @tc.name: TryResetPort_WindowExpired_001
 * @tc.desc: 窗口外的历史复位记录被淘汰，配额恢复后可再次复位。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, TryResetPort_WindowExpired_001, TestSize.Level0)
{
    auto &hub = UsbHubCtl::GetInstance();
    const auto expired = std::chrono::steady_clock::now() - RESET_WINDOW - EXPIRED_MARGIN;
    hub.dvrResetTimestamps_.assign(RESET_MAX_IN_WINDOW, expired);
    hub.TryResetPort(UsbHubPort::DVR, CALLER);
    EXPECT_EQ(DvrResets(), 1u);
}

/**
 * @tc.name: TryResetPort_LockBusySkip_001
 * @tc.desc: 已有端口控制在进行（锁被其他线程持有）时直接跳过，不消耗配额。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, TryResetPort_LockBusySkip_001, TestSize.Level0)
{
    auto &hub = UsbHubCtl::GetInstance();
    std::promise<void> locked;
    std::promise<void> unlock;
    std::shared_future<void> unlockFuture = unlock.get_future().share();
    std::thread holder([&hub, &locked, unlockFuture]() {
        std::lock_guard<std::mutex> lock(hub.hubCtlMutex_);
        locked.set_value();
        unlockFuture.wait();
    });
    locked.get_future().wait();
    hub.TryResetPort(UsbHubPort::DVR, CALLER);
    unlock.set_value();
    holder.join();
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: RunWithIoTimeout_Finished_001
 * @tc.desc: 函数按时完成时返回 true 并回填结果，不复位端口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, RunWithIoTimeout_Finished_001, TestSize.Level0)
{
    int32_t result = UNTOUCHED_VALUE;
    EXPECT_TRUE(UsbHubCtl::RunWithIoTimeout([]() { return FINISHED_VALUE; }, SHORT_TIMEOUT_S, UsbHubPort::DVR,
                                            CALLER, result, true));
    EXPECT_EQ(result, FINISHED_VALUE);
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: RunWithIoTimeout_TimeoutDefaultNoReset_001
 * @tc.desc: 超时返回 false 且不改写结果；reset 默认 false，不复位端口（statvfs 等查询场景）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, RunWithIoTimeout_TimeoutDefaultNoReset_001, TestSize.Level0)
{
    StuckIo stuck;
    int32_t result = UNTOUCHED_VALUE;
    EXPECT_FALSE(UsbHubCtl::RunWithIoTimeout(stuck.Task(), SHORT_TIMEOUT_S, UsbHubPort::MEDIA, CALLER, result));
    EXPECT_EQ(result, UNTOUCHED_VALUE);
    EXPECT_EQ(MediaResets(), 0u);
    stuck.ReleaseAndWait();
}

/**
 * @tc.name: RunWithIoTimeout_TimeoutReset_001
 * @tc.desc: reset 为 true 时超时复位对应端口，另一个端口不受影响。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, RunWithIoTimeout_TimeoutReset_001, TestSize.Level0)
{
    StuckIo stuck;
    int32_t result = UNTOUCHED_VALUE;
    EXPECT_FALSE(
        UsbHubCtl::RunWithIoTimeout(stuck.Task(), SHORT_TIMEOUT_S, UsbHubPort::MEDIA, CALLER, result, true));
    EXPECT_EQ(MediaResets(), 1u);
    EXPECT_EQ(DvrResets(), 0u);
    stuck.ReleaseAndWait();
}

/**
 * @tc.name: RunWithIoTimeout_PortCapNoReset_001
 * @tc.desc: 端口 worker 达上限且 reset 为 false 时不启动函数，直接返回 false，调用方不被阻塞。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, RunWithIoTimeout_PortCapNoReset_001, TestSize.Level0)
{
    PortSlotsGuard guard(UsbHubPort::DVR);
    auto ran = std::make_shared<bool>(false);
    int32_t result = UNTOUCHED_VALUE;
    EXPECT_FALSE(UsbHubCtl::RunWithIoTimeout(
        [ran]() {
            *ran = true;
            return FINISHED_VALUE;
        },
        SHORT_TIMEOUT_S, UsbHubPort::DVR, CALLER, result));
    EXPECT_FALSE(*ran);
    EXPECT_EQ(result, UNTOUCHED_VALUE);
}

/**
 * @tc.name: RunWithIoTimeout_PortCapResetInline_001
 * @tc.desc: 端口 worker 达上限且 reset 为 true 时在调用线程同步执行，不把上限误当超时去复位。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, RunWithIoTimeout_PortCapResetInline_001, TestSize.Level0)
{
    PortSlotsGuard guard(UsbHubPort::DVR);
    auto runThread = std::make_shared<std::thread::id>();
    int32_t result = UNTOUCHED_VALUE;
    EXPECT_TRUE(UsbHubCtl::RunWithIoTimeout(
        [runThread]() {
            *runThread = std::this_thread::get_id();
            return FINISHED_VALUE;
        },
        SHORT_TIMEOUT_S, UsbHubPort::DVR, CALLER, result, true));
    EXPECT_EQ(*runThread, std::this_thread::get_id());
    EXPECT_EQ(result, FINISHED_VALUE);
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: RunWithIoTimeout_PortCapIsolated_001
 * @tc.desc: DVR 口 worker 达上限不影响媒体口，媒体口仍在独立 worker 线程执行。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbHubCtlTest, RunWithIoTimeout_PortCapIsolated_001, TestSize.Level0)
{
    PortSlotsGuard guard(UsbHubPort::DVR);
    auto runThread = std::make_shared<std::thread::id>();
    int32_t result = UNTOUCHED_VALUE;
    EXPECT_TRUE(UsbHubCtl::RunWithIoTimeout(
        [runThread]() {
            *runThread = std::this_thread::get_id();
            return FINISHED_VALUE;
        },
        SHORT_TIMEOUT_S, UsbHubPort::MEDIA, CALLER, result));
    EXPECT_NE(*runThread, std::this_thread::get_id());
    EXPECT_EQ(result, FINISHED_VALUE);
}

/*
 * usbd_cdc 客户端 fixture：samgr mock（链接期符号替换，见 testing-guide.md）的 CheckSystemAbility
 * 默认返回本地 UsbdCdcStub，用例按需覆盖 samgr 为空、SA 不在线等场景。
 */
class UsbdCdcClientTest : public UsbHubCtlTest {
public:
    void SetUp() override
    {
        UsbHubCtlTest::SetUp();
        saMock_ = std::make_shared<SystemAbilityMock>();
        samMock_ = sptr<SystemAbilityManagerMock>(new SystemAbilityManagerMock());
        stub_ = sptr<UsbdCdcStub>(new UsbdCdcStub());
        ISystemAbilityBase::sab = saMock_;
        ON_CALL(*saMock_, GetSystemAbilityManager()).WillByDefault(Return(samMock_));
        ON_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillByDefault(Return(sptr<IRemoteObject>(stub_)));
    }

protected:
    std::shared_ptr<SystemAbilityMock> saMock_;
    sptr<SystemAbilityManagerMock> samMock_;
    sptr<UsbdCdcStub> stub_;
};

/**
 * @tc.name: ResetUsbPortPowerState_SamNull_001
 * @tc.desc: samgr 不可用时返回 E_SA_IS_NULLPTR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, ResetUsbPortPowerState_SamNull_001, TestSize.Level0)
{
    ISystemAbilityBase::sab = nullptr;
    EXPECT_EQ(UsbdCdcClient::ResetUsbPortPowerState(DVR_PORT_ID, PROCESS_NAME), E_SA_IS_NULLPTR);
}

/**
 * @tc.name: ResetUsbPortPowerState_SaAbsent_001
 * @tc.desc: usbd_cdc 未在线（CheckSystemAbility 返回空）时返回 E_REMOTE_IS_NULLPTR，不等待 SA 加载。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, ResetUsbPortPowerState_SaAbsent_001, TestSize.Level0)
{
    EXPECT_CALL(*samMock_, CheckSystemAbility(USBD_CDC_SA_ID)).WillOnce(Return(nullptr));
    EXPECT_EQ(UsbdCdcClient::ResetUsbPortPowerState(DVR_PORT_ID, PROCESS_NAME), E_REMOTE_IS_NULLPTR);
}

/**
 * @tc.name: ResetUsbPortPowerState_Parcel_001
 * @tc.desc: 复位按 IUsbd IDL 打包：IPC code 12、接口描述符、端口号、进程名；成功返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, ResetUsbPortPowerState_Parcel_001, TestSize.Level0)
{
    EXPECT_EQ(UsbdCdcClient::ResetUsbPortPowerState(DVR_PORT_ID, PROCESS_NAME), E_OK);
    EXPECT_EQ(stub_->lastCode_, CODE_RESET_PORT_POWER);
    EXPECT_EQ(stub_->token_, std::u16string(USBD_CDC_DESCRIPTOR));
    EXPECT_EQ(stub_->portId_, DVR_PORT_ID);
    EXPECT_EQ(stub_->processName_, PROCESS_NAME);
}

/**
 * @tc.name: SetUsbPortPowerState_Parcel_001
 * @tc.desc: 设置电源状态按 IDL 打包：IPC code 13，端口号后携带 mode。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, SetUsbPortPowerState_Parcel_001, TestSize.Level0)
{
    EXPECT_EQ(UsbdCdcClient::SetUsbPortPowerState(MEDIA_PORT_ID, USBD_CDC_POWER_ON, PROCESS_NAME), E_OK);
    EXPECT_EQ(stub_->lastCode_, CODE_SET_PORT_POWER);
    EXPECT_EQ(stub_->token_, std::u16string(USBD_CDC_DESCRIPTOR));
    EXPECT_EQ(stub_->portId_, MEDIA_PORT_ID);
    EXPECT_EQ(stub_->mode_, USBD_CDC_POWER_ON);
    EXPECT_EQ(stub_->processName_, PROCESS_NAME);
}

/**
 * @tc.name: ResetUsbPortPowerState_SendFail_001
 * @tc.desc: IPC 发送失败时透传 SendRequest 返回值。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, ResetUsbPortPowerState_SendFail_001, TestSize.Level0)
{
    stub_->sendRet_ = STUB_SEND_FAIL;
    EXPECT_EQ(UsbdCdcClient::ResetUsbPortPowerState(DVR_PORT_ID, PROCESS_NAME), STUB_SEND_FAIL);
}

/**
 * @tc.name: ResetUsbPortPowerState_ErrCode_001
 * @tc.desc: 回包 errCode 失败时透传 errCode，不再读取业务结果。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, ResetUsbPortPowerState_ErrCode_001, TestSize.Level0)
{
    stub_->errCode_ = STUB_ERR_CODE;
    EXPECT_EQ(UsbdCdcClient::ResetUsbPortPowerState(DVR_PORT_ID, PROCESS_NAME), STUB_ERR_CODE);
}

/**
 * @tc.name: ResetUsbPortPowerState_ReplyTruncated_001
 * @tc.desc: 回包缺少业务结果字段时返回 E_DAEMON_IPC_FAILED。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, ResetUsbPortPowerState_ReplyTruncated_001, TestSize.Level0)
{
    stub_->writeResult_ = false;
    EXPECT_EQ(UsbdCdcClient::ResetUsbPortPowerState(DVR_PORT_ID, PROCESS_NAME), E_DAEMON_IPC_FAILED);
}

/**
 * @tc.name: ResetUsbPortPowerState_ServiceFail_001
 * @tc.desc: usbd_cdc 业务返回失败时透传其返回值。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, ResetUsbPortPowerState_ServiceFail_001, TestSize.Level0)
{
    stub_->result_ = USBD_CDC_SERVICE_FAIL;
    EXPECT_EQ(UsbdCdcClient::ResetUsbPortPowerState(DVR_PORT_ID, PROCESS_NAME), USBD_CDC_SERVICE_FAIL);
}

/**
 * @tc.name: TryResetPort_UsbdCdcRequest_001
 * @tc.desc: 复位 DVR 口时以进程名 disk_manager、DVR 端口号调用 usbd_cdc 复位接口并消耗配额。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, TryResetPort_UsbdCdcRequest_001, TestSize.Level0)
{
    UsbHubCtl::GetInstance().TryResetPort(UsbHubPort::DVR, CALLER);
    EXPECT_EQ(stub_->lastCode_, CODE_RESET_PORT_POWER);
    EXPECT_EQ(stub_->portId_, DVR_PORT_ID);
    EXPECT_EQ(stub_->processName_, PROCESS_NAME);
    EXPECT_EQ(DvrResets(), 1u);
}

/**
 * @tc.name: PowerDownPort_UsbdCdcRequest_001
 * @tc.desc: 断电媒体口时调用 usbd_cdc 设置电源接口（mode 为下电），同样消耗该端口配额。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(UsbdCdcClientTest, PowerDownPort_UsbdCdcRequest_001, TestSize.Level0)
{
    UsbHubCtl::GetInstance().PowerDownPort(UsbHubPort::MEDIA, CALLER);
    EXPECT_EQ(stub_->lastCode_, CODE_SET_PORT_POWER);
    EXPECT_EQ(stub_->portId_, MEDIA_PORT_ID);
    EXPECT_EQ(stub_->mode_, USBD_CDC_POWER_OFF);
    EXPECT_EQ(stub_->processName_, PROCESS_NAME);
    EXPECT_EQ(MediaResets(), 1u);
}
} // namespace DiskManager
} // namespace OHOS
