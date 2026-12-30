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

#include "disk.h"
#include "disk_manager_client.h"
#include "disk_manager_errno.h"
#include "disk_manager_napi_errno.h"
#include "disk_manager_stub_mock.h"
#include "mock_system_ability_manager.h"
#include "partition_types.h"
#include "volume_external.h"

namespace OHOS {
namespace DiskManager {

using namespace testing;
using namespace testing::ext;
using OHOS::ISystemAbilityBase;
using OHOS::SystemAbilityManagerMock;
using OHOS::SystemAbilityMock;

namespace {
constexpr const char *TEST_VOLUME_ID = "vol-test-001";
constexpr const char *TEST_DISK_ID = "disk-test-001";
constexpr const char *TEST_FS_UUID = "uuid-test-001";
constexpr const char *TEST_FS_TYPE = "vfat";
constexpr const char *TEST_DESCRIPTION = "test-volume";
constexpr int32_t TEST_PARTITION_TYPE = 0;
} // namespace

class DiskManagerClientTest : public testing::Test {
public:
    static void SetUpTestCase(void)
    {
        GTEST_LOG_(INFO) << "DiskManagerClientTest SetUpTestCase";
    }

    static void TearDownTestCase(void)
    {
        GTEST_LOG_(INFO) << "DiskManagerClientTest TearDownTestCase";
    }

    void SetUp() override
    {
        GTEST_LOG_(INFO) << "DiskManagerClientTest SetUp";
        saMock_ = std::make_shared<SystemAbilityMock>();
        ISystemAbilityBase::sab = saMock_;
        samMock_ = sptr(new SystemAbilityManagerMock());
        dmStubMock_ = sptr(new DiskManagerStubMock());

        ON_CALL(*saMock_, GetSystemAbilityManager()).WillByDefault(Return(samMock_));
        ON_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillByDefault(Return(nullptr));
        ON_CALL(*samMock_, LoadSystemAbility(_, An<const sptr<ISystemAbilityLoadCallback> &>()))
            .WillByDefault(Return(-1));

        DiskManagerClient::GetInstance().ResetProxy();
    }

    void TearDown() override
    {
        GTEST_LOG_(INFO) << "DiskManagerClientTest TearDown";
        DiskManagerClient::GetInstance().ResetProxy();
        ISystemAbilityBase::sab = nullptr;
        saMock_ = nullptr;
        samMock_ = nullptr;
        dmStubMock_ = nullptr;
    }

    static inline std::shared_ptr<SystemAbilityMock> saMock_ = nullptr;
    static inline sptr<SystemAbilityManagerMock> samMock_ = nullptr;
    static inline sptr<DiskManagerStubMock> dmStubMock_ = nullptr;
};

/**
 * @tc.name: ResetProxyTest001
 * @tc.desc: 测试 ResetProxy 方法正常调用，返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, ResetProxyTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ResetProxyTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    int32_t ret = client.ResetProxy();
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "ResetProxyTest001 End";
}

/**
 * @tc.name: ResetProxyTest002
 * @tc.desc: 测试多次调用 ResetProxy，每次应返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, ResetProxyTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ResetProxyTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    for (int i = 0; i < 3; ++i) {
        int32_t ret = client.ResetProxy();
        EXPECT_EQ(ret, E_OK);
    }

    GTEST_LOG_(INFO) << "ResetProxyTest002 End";
}

/**
 * @tc.name: MountTest001
 * @tc.desc: 测试 Mount 方法传入空 volumeId，预期返回连接错误码（服务不可达）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, MountTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "MountTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Mount("");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "MountTest001 End";
}

/**
 * @tc.name: MountTest002
 * @tc.desc: 测试 Mount 方法传入有效 volumeId，无系统服务时预期返回 E_SA_IS_NULLPTR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, MountTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "MountTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Mount(TEST_VOLUME_ID);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "MountTest002 End";
}

/**
 * @tc.name: MountTest003
 * @tc.desc: 测试 Mount 方法在 SA 可用时转发到 stub 两参 Mount，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, MountTest003, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "MountTest003 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, Mount(_, _)).WillOnce(Return(E_OK));

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Mount(TEST_VOLUME_ID);
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "MountTest003 End";
}

/**
 * @tc.name: UnmountTest001
 * @tc.desc: 测试 Unmount 方法传入空 volumeId，预期返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, UnmountTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "UnmountTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Unmount("");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "UnmountTest001 End";
}

/**
 * @tc.name: UnmountTest002
 * @tc.desc: 测试 Unmount 方法传入有效 volumeId，无系统服务时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, UnmountTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "UnmountTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Unmount(TEST_VOLUME_ID);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "UnmountTest002 End";
}

/**
 * @tc.name: FormatTest001
 * @tc.desc: 测试 Format 方法传入空 volumeId，预期返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, FormatTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Format("", TEST_FS_TYPE);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "FormatTest001 End";
}

/**
 * @tc.name: FormatTest002
 * @tc.desc: 测试 Format 方法传入有效参数，无系统服务时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, FormatTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Format(TEST_VOLUME_ID, TEST_FS_TYPE);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "FormatTest002 End";
}

/**
 * @tc.name: FormatTest003
 * @tc.desc: 测试 Format 方法传入空 fsType，无系统服务时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, FormatTest003, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatTest003 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Format(TEST_VOLUME_ID, "");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "FormatTest003 End";
}

/**
 * @tc.name: SetVolumeDescriptionTest001
 * @tc.desc: 测试 SetVolumeDescription 方法传入空 uuid，预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, SetVolumeDescriptionTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "SetVolumeDescriptionTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.SetVolumeDescription("", TEST_DESCRIPTION);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "SetVolumeDescriptionTest001 End";
}

/**
 * @tc.name: SetVolumeDescriptionTest002
 * @tc.desc: 测试 SetVolumeDescription 方法传入有效参数，无系统服务时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, SetVolumeDescriptionTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "SetVolumeDescriptionTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.SetVolumeDescription(TEST_FS_UUID, TEST_DESCRIPTION);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "SetVolumeDescriptionTest002 End";
}

/**
 * @tc.name: GetAllVolumesTest001
 * @tc.desc: 测试 GetAllVolumes 方法
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetAllVolumesTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetAllVolumesTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<VolumeExternal> volumes;
    int32_t ret = client.GetAllVolumes(volumes);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(volumes.empty());

    GTEST_LOG_(INFO) << "GetAllVolumesTest001 End";
}

/**
 * @tc.name: GetVolumeByUuidTest001
 * @tc.desc: 测试 GetVolumeByUuid 方法传入空 uuid，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetVolumeByUuidTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetVolumeByUuidTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    VolumeExternal vol;
    int32_t ret = client.GetVolumeByUuid("", vol);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetVolumeByUuidTest001 End";
}

/**
 * @tc.name: GetVolumeByUuidTest002
 * @tc.desc: 测试 GetVolumeByUuid 方法传入有效 uuid，SA 未运行时预期返回 E_NON_EXIST（13600008）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetVolumeByUuidTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetVolumeByUuidTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    VolumeExternal vol;
    int32_t ret = client.GetVolumeByUuid(TEST_FS_UUID, vol);
    EXPECT_EQ(ret, E_NON_EXIST);

    GTEST_LOG_(INFO) << "GetVolumeByUuidTest002 End";
}

/**
 * @tc.name: GetVolumeByIdTest001
 * @tc.desc: 测试 GetVolumeById 方法传入空 volumeId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetVolumeByIdTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetVolumeByIdTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    VolumeExternal vol;
    int32_t ret = client.GetVolumeById("", vol);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetVolumeByIdTest001 End";
}

/**
 * @tc.name: GetVolumeByIdTest002
 * @tc.desc: 测试 GetVolumeById 方法传入有效 volumeId，SA 未运行时预期返回 E_NON_EXIST（13600008）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetVolumeByIdTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetVolumeByIdTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    VolumeExternal vol;
    int32_t ret = client.GetVolumeById(TEST_VOLUME_ID, vol);
    EXPECT_EQ(ret, E_NON_EXIST);

    GTEST_LOG_(INFO) << "GetVolumeByIdTest002 End";
}

/**
 * @tc.name: PartitionTest001
 * @tc.desc: 测试 Partition 方法传入空 diskId，预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, PartitionTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PartitionTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Partition("", TEST_PARTITION_TYPE);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "PartitionTest001 End";
}

/**
 * @tc.name: PartitionTest002
 * @tc.desc: 测试 Partition 方法传入有效 diskId，无系统服务时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, PartitionTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PartitionTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Partition(TEST_DISK_ID, TEST_PARTITION_TYPE);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "PartitionTest002 End";
}

/**
 * @tc.name: PartitionTest003
 * @tc.desc: 测试 Partition 方法传入不同分区类型参数。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, PartitionTest003, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PartitionTest003 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();

    int32_t types[] = {0, 1, 2};
    for (int32_t type : types) {
        int32_t ret = client.Partition(TEST_DISK_ID, type);
        EXPECT_NE(ret, E_OK);
    }

    GTEST_LOG_(INFO) << "PartitionTest003 End";
}

/**
 * @tc.name: OnBlockDiskUeventTest001
 * @tc.desc: 测试 OnBlockDiskUevent 方法传入空消息，预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, OnBlockDiskUeventTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "OnBlockDiskUeventTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.OnBlockDiskUevent("");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "OnBlockDiskUeventTest001 End";
}

/**
 * @tc.name: OnBlockDiskUeventTest002
 * @tc.desc: 测试 OnBlockDiskUevent 方法传入有效 uevent 消息，无系统服务时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, OnBlockDiskUeventTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "OnBlockDiskUeventTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::string ueventMsg = "ACTION=add\nDEVTYPE=disk\nDISK=test-disk\n";
    int32_t ret = client.OnBlockDiskUevent(ueventMsg);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "OnBlockDiskUeventTest002 End";
}

/**
 * @tc.name: OnBlockDiskUeventTest003
 * @tc.desc: 测试 OnBlockDiskUevent 方法传入不同格式消息。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, OnBlockDiskUeventTest003, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "OnBlockDiskUeventTest003 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();

    std::vector<std::string> messages = {
        "ACTION=add",
        "ACTION=remove\nDEVTYPE=disk",
        "INVALID_MESSAGE",
    };
    for (const auto &msg : messages) {
        int32_t ret = client.OnBlockDiskUevent(msg);
        EXPECT_NE(ret, E_OK);
    }

    GTEST_LOG_(INFO) << "OnBlockDiskUeventTest003 End";
}

/**
 * @tc.name: GetFreeSizeOfVolumeTest001
 * @tc.desc: 测试 GetFreeSizeOfVolume 传入有效 volumeId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetFreeSizeOfVolumeTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolumeTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int64_t freeSize = 0;
    int32_t ret = client.GetFreeSizeOfVolume(TEST_VOLUME_ID, freeSize);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetFreeSizeOfVolumeTest001 End";
}

/**
 * @tc.name: GetTotalSizeOfVolumeTest001
 * @tc.desc: 测试 GetTotalSizeOfVolume 传入有效 volumeId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetTotalSizeOfVolumeTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolumeTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int64_t totalSize = 0;
    int32_t ret = client.GetTotalSizeOfVolume(TEST_VOLUME_ID, totalSize);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetTotalSizeOfVolumeTest001 End";
}

/**
 * @tc.name: GetAllDisksTest001
 * @tc.desc: 测试 GetAllDisks 在 ResetProxy 后 SA 未运行，预期返回空列表。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetAllDisksTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetAllDisksTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<Disk> disks;
    int32_t ret = client.GetAllDisks(disks);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(disks.empty());

    GTEST_LOG_(INFO) << "GetAllDisksTest001 End";
}

/**
 * @tc.name: GetDiskByIdTest001
 * @tc.desc: 测试 GetDiskById 传入有效 diskId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetDiskByIdTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetDiskByIdTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    Disk disk;
    int32_t ret = client.GetDiskById(TEST_DISK_ID, disk);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetDiskByIdTest001 End";
}

/**
 * @tc.name: EraseTest001
 * @tc.desc: 测试 Erase 传入有效 volumeId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, EraseTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "EraseTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Erase(TEST_VOLUME_ID);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "EraseTest001 End";
}

/**
 * @tc.name: EjectTest001
 * @tc.desc: 测试 Eject 传入有效 diskId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, EjectTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "EjectTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Eject(TEST_DISK_ID);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "EjectTest001 End";
}

/**
 * @tc.name: CreateIsoImageTest001
 * @tc.desc: 测试 CreateIsoImage 传入有效参数，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, CreateIsoImageTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "CreateIsoImageTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.CreateIsoImage(TEST_VOLUME_ID, "/tmp/test.iso");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "CreateIsoImageTest001 End";
}

/**
 * @tc.name: BurnTest001
 * @tc.desc: 测试 Burn 传入有效 volumeId 与刻录选项，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, BurnTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "BurnTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.Burn(TEST_VOLUME_ID, "burnOptions");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "BurnTest001 End";
}

/**
 * @tc.name: GetVolumeOpProcessTest001
 * @tc.desc: 测试 GetVolumeOpProcess 传入有效 volumeId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetVolumeOpProcessTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcessTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t progressPct = 0;
    int32_t ret = client.GetVolumeOpProcess(TEST_VOLUME_ID, progressPct);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetVolumeOpProcessTest001 End";
}

/**
 * @tc.name: TryToFixTest001
 * @tc.desc: 测试 TryToFix 传入有效 volumeId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, TryToFixTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "TryToFixTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.TryToFix(TEST_VOLUME_ID);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "TryToFixTest001 End";
}

/**
 * @tc.name: NotifyMtpMountedTest001
 * @tc.desc: 测试 NotifyMtpMounted 在设备 SA 可用时 Connect 成功，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, NotifyMtpMountedTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "NotifyMtpMountedTest001 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, NotifyMtpMounted(_, _, _, _, _)).WillOnce(Return(E_OK));

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.NotifyMtpMounted("mtp-1", "/mnt/mtp", "desc", "uuid", "vfat");
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "NotifyMtpMountedTest001 End";
}

/**
 * @tc.name: NotifyMtpUnmountedTest001
 * @tc.desc: 测试 NotifyMtpUnmounted 在设备 SA 可用时 Connect 成功，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, NotifyMtpUnmountedTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmountedTest001 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, NotifyMtpUnmounted(_, _)).WillOnce(Return(E_OK));

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.NotifyMtpUnmounted("mtp-1", false);
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "NotifyMtpUnmountedTest001 End";
}

/**
 * @tc.name: NotifyMtpMountedTest002
 * @tc.desc: 测试 NotifyMtpMounted 透传服务侧非 E_OK 返回值。
 * @tc.type: FUNC
 * @tc.require: RR-30093408
 */
HWTEST_F(DiskManagerClientTest, NotifyMtpMountedTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "NotifyMtpMountedTest002 Start";
    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, NotifyMtpMounted(_, _, _, _, _)).WillOnce(Return(E_VOLUME_NOT_FOUND));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_EQ(client.NotifyMtpMounted("mtp-2", "/mnt/mtp", "desc", "uuid", "mtpfs"), E_VOLUME_NOT_FOUND);
    GTEST_LOG_(INFO) << "NotifyMtpMountedTest002 End";
}

/**
 * @tc.name: NotifyMtpUnmountedTest002
 * @tc.desc: 测试 NotifyMtpUnmounted 在设备 SA 不可用时 Connect 失败返回错误。
 * @tc.type: FUNC
 * @tc.require: RR-30093408
 */
HWTEST_F(DiskManagerClientTest, NotifyMtpUnmountedTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmountedTest002 Start";
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.NotifyMtpUnmounted("mtp-3", false), E_OK);
    GTEST_LOG_(INFO) << "NotifyMtpUnmountedTest002 End";
}

/**
 * @tc.name: GetPartitionTableTest001
 * @tc.desc: 测试 GetPartitionTable 传入有效 diskId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetPartitionTableTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetPartitionTableTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    PartitionTableInfo info;
    int32_t ret = client.GetPartitionTable(TEST_DISK_ID, info);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetPartitionTableTest001 End";
}

/**
 * @tc.name: CreatePartitionTest001
 * @tc.desc: 测试 CreatePartition 传入有效 diskId 与分区参数，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, CreatePartitionTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "CreatePartitionTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    PartitionParams params;
    int32_t ret = client.CreatePartition(TEST_DISK_ID, params);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "CreatePartitionTest001 End";
}

/**
 * @tc.name: DeletePartitionTest001
 * @tc.desc: 测试 DeletePartition 传入有效 diskId 与分区号，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, DeletePartitionTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "DeletePartitionTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.DeletePartition(TEST_DISK_ID, 1);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "DeletePartitionTest001 End";
}

/**
 * @tc.name: FormatPartitionTest001
 * @tc.desc: 测试 FormatPartition 传入有效 diskId 与格式化参数，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, FormatPartitionTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatPartitionTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    FormatParams params;
    int32_t ret = client.FormatPartition(TEST_DISK_ID, 1, params);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "FormatPartitionTest001 End";
}

/**
 * @tc.name: QueryUsbIsInUseTest001
 * @tc.desc: 测试 QueryUsbIsInUse 传入空 diskPath，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, QueryUsbIsInUseTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUseTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    bool isInUse = true;
    int32_t ret = client.QueryUsbIsInUse("", isInUse);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "QueryUsbIsInUseTest001 End";
}

/**
 * @tc.name: QueryUsbIsInUseTest002
 * @tc.desc: 测试 QueryUsbIsInUse 传入有效块设备路径，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, QueryUsbIsInUseTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUseTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    bool isInUse = false;
    int32_t ret = client.QueryUsbIsInUse("/dev/block/sda", isInUse);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "QueryUsbIsInUseTest002 End";
}

/**
 * @tc.name: GetFreeSizeOfVolumeTest002
 * @tc.desc: 测试 GetFreeSizeOfVolume 传入空 volumeId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetFreeSizeOfVolumeTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolumeTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int64_t freeSize = 123;
    int32_t ret = client.GetFreeSizeOfVolume("", freeSize);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetFreeSizeOfVolumeTest002 End";
}

/**
 * @tc.name: GetTotalSizeOfVolumeTest002
 * @tc.desc: 测试 GetTotalSizeOfVolume 传入空 volumeId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetTotalSizeOfVolumeTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolumeTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int64_t totalSize = 456;
    int32_t ret = client.GetTotalSizeOfVolume("", totalSize);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetTotalSizeOfVolumeTest002 End";
}

/**
 * @tc.name: GetDiskByIdTest002
 * @tc.desc: 测试 GetDiskById 传入空 diskId，SA 未运行时预期返回错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetDiskByIdTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetDiskByIdTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    Disk disk;
    int32_t ret = client.GetDiskById("", disk);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "GetDiskByIdTest002 End";
}

/**
 * @tc.name: TryToFixTest002
 * @tc.desc: 测试 TryToFix 传入空 volumeId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, TryToFixTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "TryToFixTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.TryToFix(""), E_OK);

    GTEST_LOG_(INFO) << "TryToFixTest002 End";
}

/**
 * @tc.name: BurnTest002
 * @tc.desc: 测试 Burn 传入空 volumeId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, BurnTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "BurnTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.Burn("", "{}"), E_OK);

    GTEST_LOG_(INFO) << "BurnTest002 End";
}

HWTEST_F(DiskManagerClientTest, BurnForNdkTest001, TestSize.Level1)
{
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.BurnForNdk("", "{}"), E_OK);
}

/**
 * @tc.name: CreateIsoImageTest002
 * @tc.desc: 测试 CreateIsoImage 传入空 volumeId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, CreateIsoImageTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "CreateIsoImageTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.CreateIsoImage("", "/tmp/test.iso"), E_OK);

    GTEST_LOG_(INFO) << "CreateIsoImageTest002 End";
}

/**
 * @tc.name: EraseTest002
 * @tc.desc: 测试 Erase 传入空 volumeId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, EraseTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "EraseTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.Erase(""), E_OK);

    GTEST_LOG_(INFO) << "EraseTest002 End";
}

/**
 * @tc.name: EjectTest002
 * @tc.desc: 测试 Eject 传入空 diskId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, EjectTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "EjectTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.Eject(""), E_OK);

    GTEST_LOG_(INFO) << "EjectTest002 End";
}

/**
 * @tc.name: GetVolumeOpProcessTest002
 * @tc.desc: 测试 GetVolumeOpProcess 传入空 volumeId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetVolumeOpProcessTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcessTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t progress = 99;
    EXPECT_NE(client.GetVolumeOpProcess("", progress), E_OK);

    GTEST_LOG_(INFO) << "GetVolumeOpProcessTest002 End";
}

/**
 * @tc.name: GetPartitionTableTest002
 * @tc.desc: 测试 GetPartitionTable 传入空 diskId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetPartitionTableTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetPartitionTableTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    PartitionTableInfo info;
    EXPECT_NE(client.GetPartitionTable("", info), E_OK);

    GTEST_LOG_(INFO) << "GetPartitionTableTest002 End";
}

/**
 * @tc.name: DeletePartitionTest002
 * @tc.desc: 测试 DeletePartition 传入无效分区号 0，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, DeletePartitionTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "DeletePartitionTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.DeletePartition(TEST_DISK_ID, 0), E_OK);

    GTEST_LOG_(INFO) << "DeletePartitionTest002 End";
}

/**
 * @tc.name: FormatPartitionTest002
 * @tc.desc: 测试 FormatPartition 传入空 diskId，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, FormatPartitionTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatPartitionTest002 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    FormatParams params("vfat", true, "vol");
    EXPECT_NE(client.FormatPartition("", 1, params), E_OK);

    GTEST_LOG_(INFO) << "FormatPartitionTest002 End";
}

/**
 * @tc.name: GetInstanceTest001
 * @tc.desc: 测试 GetInstance 单例模式，多次调用应返回同一实例地址。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetInstanceTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetInstanceTest001 Start";

    DiskManagerClient &client1 = DiskManagerClient::GetInstance();
    DiskManagerClient &client2 = DiskManagerClient::GetInstance();
    EXPECT_EQ(&client1, &client2);

    GTEST_LOG_(INFO) << "GetInstanceTest001 End";
}

/**
 * @tc.name: ReportVolumeOpDiagTest001
 * @tc.desc: ReportVolumeOpDiag when SA is unavailable returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, ReportVolumeOpDiagTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ReportVolumeOpDiagTest001 Start";
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_NE(client.ReportVolumeOpDiag(R"({"ret":-1,"funcName":"x"})"), E_OK);
    GTEST_LOG_(INFO) << "ReportVolumeOpDiagTest001 End";
}

/**
 * @tc.name: ReportVolumeOpDiagTest002
 * @tc.desc: ReportVolumeOpDiag Connect success forwards to stub.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, ReportVolumeOpDiagTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ReportVolumeOpDiagTest002 Start";
    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, ReportVolumeOpDiag(_)).WillOnce(Return(E_OK));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_EQ(client.ReportVolumeOpDiag(
        R"({"ret":-1,"funcName":"StorageDaemonProvider::Check","bizStage":41,"opType":4})"), E_OK);
    GTEST_LOG_(INFO) << "ReportVolumeOpDiagTest002 End";
}

/**
 * @tc.name: BindBlockLoopDevTest001
 * @tc.desc: 测试 BindBlockLoopDev 传入有效 sysPath 与 offset/sizeLimit，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, BindBlockLoopDevTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDevTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::string loopPath;
    int32_t ret = client.BindBlockLoopDev("/dev/block/sda1", 2048, 1048576, loopPath);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "BindBlockLoopDevTest001 End";
}

/**
 * @tc.name: BindBlockLoopDevTest002
 * @tc.desc: BindBlockLoopDev Connect 成功后转发到 stub，预期返回 E_OK 且 loopPath 被回填。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, BindBlockLoopDevTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDevTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, BindBlockLoopDev(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<3>("/dev/loop0"), Return(E_OK)));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::string loopPath;
    EXPECT_EQ(client.BindBlockLoopDev("/dev/block/sda1", 2048, 1048576, loopPath), E_OK);
    EXPECT_EQ(loopPath, "/dev/loop0");

    GTEST_LOG_(INFO) << "BindBlockLoopDevTest002 End";
}

/**
 * @tc.name: CreateDmCryptVolumeTest001
 * @tc.desc: 测试 CreateDmCryptVolume 传入有效 CryptParam 与路径，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, CreateDmCryptVolumeTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolumeTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    CryptParam param("luks", "aes", 256, "sha256");
    std::string mapperName = "mapper0";
    int32_t ret = client.CreateDmCryptVolume(param, "/dev/block/loop0", mapperName);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "CreateDmCryptVolumeTest001 End";
}

/**
 * @tc.name: CreateDmCryptVolumeTest002
 * @tc.desc: CreateDmCryptVolume Connect 成功后转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, CreateDmCryptVolumeTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolumeTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, CreateDmCryptVolume(_, _, _)).WillOnce(Return(E_OK));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    CryptParam param("luks", "aes", 256, "sha256");
    std::string mapperName = "mapper0";
    EXPECT_EQ(client.CreateDmCryptVolume(param, "/dev/block/loop0", mapperName), E_OK);

    GTEST_LOG_(INFO) << "CreateDmCryptVolumeTest002 End";
}

/**
 * @tc.name: DestroyDmCryptVolumeTest001
 * @tc.desc: 测试 DestroyDmCryptVolume 传入有效 mapperName，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, DestroyDmCryptVolumeTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolumeTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.DestroyDmCryptVolume("mapper0");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "DestroyDmCryptVolumeTest001 End";
}

/**
 * @tc.name: DestroyDmCryptVolumeTest002
 * @tc.desc: DestroyDmCryptVolume Connect 成功后转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, DestroyDmCryptVolumeTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolumeTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, DestroyDmCryptVolume(_)).WillOnce(Return(E_OK));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_EQ(client.DestroyDmCryptVolume("mapper0"), E_OK);

    GTEST_LOG_(INFO) << "DestroyDmCryptVolumeTest002 End";
}

/**
 * @tc.name: UnbindBlockLoopDevTest001
 * @tc.desc: 测试 UnbindBlockLoopDev 传入有效 loopPath，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, UnbindBlockLoopDevTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDevTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.UnbindBlockLoopDev("/dev/loop0");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "UnbindBlockLoopDevTest001 End";
}

/**
 * @tc.name: UnbindBlockLoopDevTest002
 * @tc.desc: UnbindBlockLoopDev Connect 成功后转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, UnbindBlockLoopDevTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDevTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, UnbindBlockLoopDev(_)).WillOnce(Return(E_OK));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_EQ(client.UnbindBlockLoopDev("/dev/loop0"), E_OK);

    GTEST_LOG_(INFO) << "UnbindBlockLoopDevTest002 End";
}

/**
 * @tc.name: MountVolumeByPathTest001
 * @tc.desc: 测试 MountVolumeByPath 传入有效参数，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, MountVolumeByPathTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "MountVolumeByPathTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    MountParam param;
    int32_t ret = client.MountVolumeByPath("disk-8-1", "/dev/mapper/mvp1", param);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "MountVolumeByPathTest001 End";
}

/**
 * @tc.name: MountVolumeByPathTest002
 * @tc.desc: MountVolumeByPath Connect 成功后转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, MountVolumeByPathTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "MountVolumeByPathTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, MountVolumeByPath(_, _, _)).WillOnce(Return(E_OK));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    MountParam param;
    EXPECT_EQ(client.MountVolumeByPath("disk-8-1", "/dev/mapper/mvp1", param), E_OK);

    GTEST_LOG_(INFO) << "MountVolumeByPathTest002 End";
}

/**
 * @tc.name: UmountVolumeByPathTest001
 * @tc.desc: 测试 UmountVolumeByPath 传入有效参数，ResetProxy 后 IPC 失败预期返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, UmountVolumeByPathTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPathTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.UmountVolumeByPath("disk-8-1", "/dev/mapper/uvp1");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "UmountVolumeByPathTest001 End";
}

/**
 * @tc.name: UmountVolumeByPathTest002
 * @tc.desc: UmountVolumeByPath Connect 成功后转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, UmountVolumeByPathTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPathTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, UmountVolumeByPath(_, _)).WillOnce(Return(E_OK));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_EQ(client.UmountVolumeByPath("disk-8-1", "/dev/mapper/uvp1"), E_OK);

    GTEST_LOG_(INFO) << "UmountVolumeByPathTest002 End";
}

/**
 * @tc.name: GetExternalDiskInfosTest001
 * @tc.desc: 测试 GetExternalDiskInfos 在 ResetProxy 后 SA 未运行，预期返回空列表 + E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetExternalDiskInfosTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetExternalDiskInfosTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<ExternalDiskInfo> diskInfos;
    int32_t ret = client.GetExternalDiskInfos(diskInfos);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(diskInfos.empty());

    GTEST_LOG_(INFO) << "GetExternalDiskInfosTest001 End";
}

/**
 * @tc.name: GetExternalDiskInfosTest002
 * @tc.desc: 测试 GetExternalDiskInfos 在 SA 可用时转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetExternalDiskInfosTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetExternalDiskInfosTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, GetExternalDiskInfos(_)).WillOnce(Return(E_OK));

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<ExternalDiskInfo> diskInfos;
    int32_t ret = client.GetExternalDiskInfos(diskInfos);
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "GetExternalDiskInfosTest002 End";
}

/**
 * @tc.name: GetExternalVolumeInfosTest001
 * @tc.desc: 测试 GetExternalVolumeInfos 在 ResetProxy 后 SA 未运行，预期返回空列表 + E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetExternalVolumeInfosTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetExternalVolumeInfosTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<ExternalVolumeInfo> volInfos;
    int32_t ret = client.GetExternalVolumeInfos(volInfos);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(volInfos.empty());

    GTEST_LOG_(INFO) << "GetExternalVolumeInfosTest001 End";
}

/**
 * @tc.name: GetExternalVolumeInfosTest002
 * @tc.desc: 测试 GetExternalVolumeInfos 在 SA 可用时转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetExternalVolumeInfosTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetExternalVolumeInfosTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, GetExternalVolumeInfos(_)).WillOnce(Return(E_OK));

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<ExternalVolumeInfo> volInfos;
    int32_t ret = client.GetExternalVolumeInfos(volInfos);
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "GetExternalVolumeInfosTest002 End";
}

/**
 * @tc.name: GetLocalDiskInfosTest001
 * @tc.desc: 测试 GetLocalDiskInfos 在 SA 未运行时返回空列表 + E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetLocalDiskInfosTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetLocalDiskInfosTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<LocalDiskInfo> infos;
    int32_t ret = client.GetLocalDiskInfos(infos);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(infos.empty());

    GTEST_LOG_(INFO) << "GetLocalDiskInfosTest001 End";
}

/**
 * @tc.name: GetLocalDiskInfosTest002
 * @tc.desc: 测试 GetLocalDiskInfos 在 SA 可用时转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetLocalDiskInfosTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetLocalDiskInfosTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, GetLocalDiskInfos(_)).WillOnce(Return(E_OK));

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<LocalDiskInfo> infos;
    int32_t ret = client.GetLocalDiskInfos(infos);
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "GetLocalDiskInfosTest002 End";
}

/**
 * @tc.name: GetDiskPowerCycleCountTest001
 * @tc.desc: 测试 GetDiskPowerCycleCount 在 SA 未运行时返回 E_NON_EXIST。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetDiskPowerCycleCountTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCountTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t count = 0;
    int32_t ret = client.GetDiskPowerCycleCount("/sys/block/nvme0n1", count);
    EXPECT_EQ(ret, E_NON_EXIST);

    GTEST_LOG_(INFO) << "GetDiskPowerCycleCountTest001 End";
}

/**
 * @tc.name: GetDiskPowerCycleCountTest002
 * @tc.desc: 测试 GetDiskPowerCycleCount 在 SA 可用时转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetDiskPowerCycleCountTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCountTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, GetDiskPowerCycleCount(_, _)).WillOnce(Return(E_OK));

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t count = 0;
    int32_t ret = client.GetDiskPowerCycleCount("/sys/block/nvme0n1", count);
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "GetDiskPowerCycleCountTest002 End";
}

/**
 * @tc.name: GetDiskPowerOnHoursTest001
 * @tc.desc: 测试 GetDiskPowerOnHours 在 SA 未运行时返回 E_NON_EXIST。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetDiskPowerOnHoursTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetDiskPowerOnHoursTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t hours = 0;
    int32_t ret = client.GetDiskPowerOnHours("/sys/block/nvme0n1", hours);
    EXPECT_EQ(ret, E_NON_EXIST);

    GTEST_LOG_(INFO) << "GetDiskPowerOnHoursTest001 End";
}

/**
 * @tc.name: GetDiskPowerOnHoursTest002
 * @tc.desc: 测试 GetDiskPowerOnHours 在 SA 可用时转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetDiskPowerOnHoursTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetDiskPowerOnHoursTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, GetDiskPowerOnHours(_, _)).WillOnce(Return(E_OK));

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t hours = 0;
    int32_t ret = client.GetDiskPowerOnHours("/sys/block/nvme0n1", hours);
    EXPECT_EQ(ret, E_OK);

    GTEST_LOG_(INFO) << "GetDiskPowerOnHoursTest002 End";
}

/**
 * @tc.name: GetLocalDiskInfosTest003
 * @tc.desc: 测试 GetLocalDiskInfos 在 samgr不可用时返回 OHOS::E_SA_IS_NULLPTR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetLocalDiskInfosTest003, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetLocalDiskInfosTest003 Start";

    EXPECT_CALL(*saMock_, GetSystemAbilityManager()).WillOnce(Return(nullptr));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    std::vector<LocalDiskInfo> infos;
    int32_t ret = client.GetLocalDiskInfos(infos);
    // samgr 不可用时 ConnectIfPresent 返回 E_SA_IS_NULLPTR，GetLocalDiskInfos 直接透传该错误码
    EXPECT_EQ(ret, OHOS::E_SA_IS_NULLPTR);

    GTEST_LOG_(INFO) << "GetLocalDiskInfosTest003 End";
}

/**
 * @tc.name: GetDiskPowerCycleCountTest003
 * @tc.desc: 测试 GetDiskPowerCycleCount 在 samgr不可用时返回 OHOS::E_SA_IS_NULLPTR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetDiskPowerCycleCountTest003, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCountTest003 Start";

    EXPECT_CALL(*saMock_, GetSystemAbilityManager()).WillOnce(Return(nullptr));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t count = 0;
    int32_t ret = client.GetDiskPowerCycleCount("/sys/block/nvme0n1", count);
    EXPECT_EQ(ret, OHOS::E_SA_IS_NULLPTR);

    GTEST_LOG_(INFO) << "GetDiskPowerCycleCountTest003 End";
}

/**
 * @tc.name: GetDiskPowerOnHoursTest003
 * @tc.desc: 测试 GetDiskPowerOnHours 在 samgr不可用时返回 OHOS::E_SA_IS_NULLPTR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, GetDiskPowerOnHoursTest003, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "GetDiskPowerOnHoursTest003 Start";

    EXPECT_CALL(*saMock_, GetSystemAbilityManager()).WillOnce(Return(nullptr));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t hours = 0;
    int32_t ret = client.GetDiskPowerOnHours("/sys/block/nvme0n1", hours);
    EXPECT_EQ(ret, OHOS::E_SA_IS_NULLPTR);

    GTEST_LOG_(INFO) << "GetDiskPowerOnHoursTest003 End";
}

/**
 * @tc.name: MountDmDeviceTest001
 * @tc.desc: 测试 MountDmDevice 在 SA 不可用时返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, MountDmDeviceTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "MountDmDeviceTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    MountParam param;
    int32_t ret = client.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param);
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "MountDmDeviceTest001 End";
}

/**
 * @tc.name: MountDmDeviceTest002
 * @tc.desc: MountDmDevice Connect 成功后转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, MountDmDeviceTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "MountDmDeviceTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, MountDmDevice(_, _, _, _, _)).WillOnce(Return(E_OK));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    MountParam param;
    EXPECT_EQ(client.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param), E_OK);

    GTEST_LOG_(INFO) << "MountDmDeviceTest002 End";
}

/**
 * @tc.name: FormatDmDeviceTest001
 * @tc.desc: 测试 FormatDmDevice 在 SA 不可用时返回非 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, FormatDmDeviceTest001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatDmDeviceTest001 Start";

    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    int32_t ret = client.FormatDmDevice("disk-1-1", "/dev/block/dm-0", "ext4");
    EXPECT_NE(ret, E_OK);

    GTEST_LOG_(INFO) << "FormatDmDeviceTest001 End";
}

/**
 * @tc.name: FormatDmDeviceTest002
 * @tc.desc: FormatDmDevice Connect 成功后转发到 stub，预期返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerClientTest, FormatDmDeviceTest002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatDmDeviceTest002 Start";

    EXPECT_CALL(*samMock_, CheckSystemAbility(An<int32_t>())).WillOnce(Return(dmStubMock_));
    EXPECT_CALL(*dmStubMock_, FormatDmDevice(_, _, _)).WillOnce(Return(E_OK));
    DiskManagerClient &client = DiskManagerClient::GetInstance();
    client.ResetProxy();
    EXPECT_EQ(client.FormatDmDevice("disk-1-1", "/dev/block/dm-0", "ext4"), E_OK);

    GTEST_LOG_(INFO) << "FormatDmDeviceTest002 End";
}

} // namespace DiskManager
} // namespace OHOS