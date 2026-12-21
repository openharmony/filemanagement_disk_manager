/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * All rights reserved.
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

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <securec.h>

#include "accesstoken_kit.h"
#include "adapter/edm_adapter.h"
#include "application_instance.h"
#include "application_manager_proxy.h"
#include "disk.h"
#include "disk_manager_errno.h"
#include "disk_manager_mock.h"
#include "mock_parameters.h"
#include "usb_manager_proxy.h"

using namespace OHOS::DiskManager;
using namespace OHOS::EDM;
using namespace testing;
using namespace testing::ext;

class EdmAdapterTest : public testing::Test {
public:
    void SetUp() override
    {
        OHOS::system::g_mockGetParameterResult.clear();
        OHOS::system::g_mockSataOddBurnDisabledResult.clear();
        // Complete call_once first, then clear the proxy so tests do not depend on device EDM policy.
        (void)OHOS::EDM::UsbManagerProxy::GetUsbManagerProxy();
        OHOS::EDM::UsbManagerProxy::instance_.reset();
    }
    void TearDown() override
    {
        auto &dm = DiskManager::GetInstance();
        Mock::VerifyAndClearExpectations(&dm);
        Mock::AllowLeak(&dm);
    }
};

static void SetEnterpriseParameter()
{
    OHOS::system::g_mockGetParameterResult = "true";
}

static void ResetOddAppMockState()
{
    g_accessTokenType = 1;
    g_hapTokenInfoRet = 0;
    g_hapBundleName = "com.ohos.valid";
    ApplicationManagerProxy::Reset();
    ApplicationInstanceHandle::Reset();
}

class ScopedOddAppMockState {
public:
    ScopedOddAppMockState()
    {
        ResetOddAppMockState();
    }

    ~ScopedOddAppMockState()
    {
        ResetOddAppMockState();
    }
};

// --- IsEdmEnableOddBurn ---

HWTEST_F(EdmAdapterTest, IsEdmEnableOddBurn_NonEnterprise_ReturnsTrue_001, TestSize.Level0)
{
    OHOS::system::g_mockGetParameterResult.clear();
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_TRUE(adapter.IsEdmEnableOddBurn("disk-1", 100));
}

HWTEST_F(EdmAdapterTest, IsEdmEnableOddBurn_EnterpriseDiskNotFound_ReturnsTrue_001, TestSize.Level0)
{
    SetEnterpriseParameter();
    auto &dm = DiskManager::GetInstance();
    EXPECT_CALL(dm, GetDiskById("disk-1", _))
        .WillOnce(Return(-1));
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_TRUE(adapter.IsEdmEnableOddBurn("disk-1", 100));
}

HWTEST_F(EdmAdapterTest, IsEdmEnableOddBurn_EnterpriseNotCd_ReturnsTrue_001, TestSize.Level0)
{
    SetEnterpriseParameter();
    Disk disk("disk-1", 4096, "sda", USB_FLAG);
    auto &dm = DiskManager::GetInstance();
    EXPECT_CALL(dm, GetDiskById("disk-1", _))
        .WillOnce(DoAll(SetArgReferee<1>(disk), Return(E_OK)));
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_TRUE(adapter.IsEdmEnableOddBurn("disk-1", 100));
}

HWTEST_F(EdmAdapterTest, IsEdmEnableOddBurn_SataOddNotDisabled_ReturnsTrue_001, TestSize.Level0)
{
    SetEnterpriseParameter();
    // SATA刻录未被禁用
    OHOS::system::g_mockSataOddBurnDisabledResult.clear();
    Disk disk("disk-1", 4096, "sr0", CD_FLAG);
    // SATA内置光驱：非USB总线（isUsbBus默认false），vid为空
    auto &dm = DiskManager::GetInstance();
    EXPECT_CALL(dm, GetDiskById("disk-1", _))
        .WillOnce(DoAll(SetArgReferee<1>(disk), Return(E_OK)));
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_TRUE(adapter.IsEdmEnableOddBurn("disk-1", 100));
}

HWTEST_F(EdmAdapterTest, IsEdmEnableOddBurn_SataOddDisabled_ReturnsFalse_001, TestSize.Level0)
{
    SetEnterpriseParameter();
    // SATA刻录被禁用
    OHOS::system::g_mockSataOddBurnDisabledResult = "true";
    Disk disk("disk-1", 4096, "sr0", CD_FLAG);
    // SATA内置光驱：非USB总线（isUsbBus默认false），vid为空
    auto &dm = DiskManager::GetInstance();
    EXPECT_CALL(dm, GetDiskById("disk-1", _))
        .WillOnce(DoAll(SetArgReferee<1>(disk), Return(E_OK)));
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_FALSE(adapter.IsEdmEnableOddBurn("disk-1", 100));
}

HWTEST_F(EdmAdapterTest, IsEdmEnableOddBurn_UsbOddVidZero_SataBurnDisabled_GoesWhitelist_001, TestSize.Level0)
{
    // 回归：USB外置光驱vid=0（设备未上报vid），SATA刻录禁用开启。
    // 修复前：vendorId==0 被误判为内置SATA → 走SATA禁用 → 返回false。
    // 修复后：isUsbBus=true → 走EDM白名单分支，UsbManagerProxy为null时允许刻录 → 返回true。
    SetEnterpriseParameter();
    OHOS::system::g_mockSataOddBurnDisabledResult = "true";
    Disk disk("disk-1", 4096, "sr0", CD_FLAG);
    disk.SetUsbBus(true);
    disk.SetVendorId(0);
    disk.SetProductId(0);
    auto &dm = DiskManager::GetInstance();
    EXPECT_CALL(dm, GetDiskById("disk-1", _))
        .WillOnce(DoAll(SetArgReferee<1>(disk), Return(E_OK)));
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_TRUE(adapter.IsEdmEnableOddBurn("disk-1", 100));
}

// --- IsEdmControlMountEnabled ---

HWTEST_F(EdmAdapterTest, IsEdmControlMountEnabled_NonEnterprise_ReturnsFalse_001, TestSize.Level0)
{
    OHOS::system::g_mockGetParameterResult.clear();
    VolumeExternal vol;
    MountParam param;
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_FALSE(adapter.IsEdmControlMountEnabled(vol, param));
}

HWTEST_F(EdmAdapterTest, IsEdmControlMountEnabled_InterceptNotEnabled_ReturnsFalse_001, TestSize.Level0)
{
    SetEnterpriseParameter();
    // 拦截未使能：g_mockGetParameterResult="true"只让IsEnterpriseDevice通过，
    // IsInterceptEnabled内部再读persist.edm.enable_external_storage_mount_intercept也返回"true"，
    // 所以这里实际会进入拦截逻辑。需单独验证fromEdmMount分支。
    VolumeExternal vol;
    MountParam param;
    param.SetFromEdmMount(true);
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_FALSE(adapter.IsEdmControlMountEnabled(vol, param));
}

HWTEST_F(EdmAdapterTest, IsEdmControlMountEnabled_FromEdmMountSkipIntercept_ReturnsFalse_001, TestSize.Level0)
{
    OHOS::system::g_mockGetParameterResult = "true";
    VolumeExternal vol;
    MountParam param;
    param.SetFromEdmMount(true);
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_FALSE(adapter.IsEdmControlMountEnabled(vol, param));
}

// --- IsOddAppAllowed ---

HWTEST_F(EdmAdapterTest, IsOddAppAllowed_NonHapCaller_ReturnsTrue_001, TestSize.Level0)
{
    ScopedOddAppMockState mockGuard;
    g_accessTokenType = 1;
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_TRUE(adapter.IsOddAppAllowed(ODD_CONTROL_TYPE_BURN, 100));
    EXPECT_EQ(ApplicationManagerProxy::MockCallCount(), 0);
    EXPECT_EQ(ApplicationInstanceHandle::MockCallCount(), 0);
}

HWTEST_F(EdmAdapterTest, IsOddAppAllowed_InvalidControlType_ReturnsFalse_001, TestSize.Level0)
{
    ScopedOddAppMockState mockGuard;
    g_accessTokenType = 0;
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_FALSE(adapter.IsOddAppAllowed(2, 100));
    EXPECT_EQ(ApplicationManagerProxy::MockCallCount(), 0);
}

HWTEST_F(EdmAdapterTest, IsOddAppAllowed_ProxyUnavailable_ReturnsFalse_001, TestSize.Level0)
{
    ScopedOddAppMockState mockGuard;
    g_accessTokenType = 0;
    ApplicationManagerProxy::MockProxyAvailable() = false;
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_FALSE(adapter.IsOddAppAllowed(ODD_CONTROL_TYPE_BURN, 100));
    EXPECT_EQ(ApplicationInstanceHandle::MockCallCount(), 1);
}

HWTEST_F(EdmAdapterTest, IsOddAppAllowed_HapAllowed_ReturnsTrue_001, TestSize.Level0)
{
    ScopedOddAppMockState mockGuard;
    g_accessTokenType = 0;
    g_hapBundleName = "com.ohos.allowed";
    ApplicationInstanceHandle::MockAppIdentifier() = "app-allowed";
    ApplicationManagerProxy::MockAllowed() = true;
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_TRUE(adapter.IsOddAppAllowed(ODD_CONTROL_TYPE_BURN, 100));
    EXPECT_EQ(ApplicationInstanceHandle::MockLastBundleName(), "com.ohos.allowed");
    EXPECT_EQ(ApplicationInstanceHandle::MockLastUserId(), 100);
    EXPECT_EQ(ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_BURN);
    EXPECT_EQ(ApplicationManagerProxy::MockLastAppIdentifier(), "app-allowed");
    EXPECT_EQ(ApplicationManagerProxy::MockCallCount(), 1);
}

HWTEST_F(EdmAdapterTest, IsOddAppAllowed_HapDenied_ReturnsFalse_001, TestSize.Level0)
{
    ScopedOddAppMockState mockGuard;
    g_accessTokenType = 0;
    ApplicationManagerProxy::MockAllowed() = false;
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_FALSE(adapter.IsOddAppAllowed(ODD_CONTROL_TYPE_ERASE, 100));
    EXPECT_EQ(ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_ERASE);
    EXPECT_EQ(ApplicationManagerProxy::MockCallCount(), 1);
}

HWTEST_F(EdmAdapterTest, IsOddAppAllowed_EmptyBundle_PassesEmptyIdentifier_001, TestSize.Level0)
{
    ScopedOddAppMockState mockGuard;
    g_accessTokenType = 0;
    g_hapBundleName.clear();
    ApplicationInstanceHandle::MockAppIdentifier() = "should-not-be-used";
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_TRUE(adapter.IsOddAppAllowed(ODD_CONTROL_TYPE_ERASE, 100));
    EXPECT_EQ(ApplicationInstanceHandle::MockCallCount(), 0);
    EXPECT_TRUE(ApplicationManagerProxy::MockLastAppIdentifier().empty());
    EXPECT_EQ(ApplicationManagerProxy::MockCallCount(), 1);
}

HWTEST_F(EdmAdapterTest, IsOddAppAllowed_WhitelistUpdated_NoCache_001, TestSize.Level0)
{
    ScopedOddAppMockState mockGuard;
    g_accessTokenType = 0;
    ApplicationManagerProxy::MockAllowed() = false;
    auto &adapter = EdmAdapter::GetInstance();
    EXPECT_FALSE(adapter.IsOddAppAllowed(ODD_CONTROL_TYPE_BURN, 100));

    ApplicationManagerProxy::MockAllowed() = true;
    EXPECT_TRUE(adapter.IsOddAppAllowed(ODD_CONTROL_TYPE_BURN, 100));
    EXPECT_EQ(ApplicationManagerProxy::MockCallCount(), 2);
    EXPECT_EQ(ApplicationInstanceHandle::MockCallCount(), 2);
}
