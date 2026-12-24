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

#include <string>

#include "cdc/usb_hub_ctl.h"
#include "disk.h"
#include "disk_manager_errno.h"
#include "storage_daemon_adapter.h"
#include "storage_daemon_mock.h"

namespace OHOS {
namespace DiskManager {

using namespace testing;
using namespace testing::ext;

namespace {
constexpr const char *DISK_ID = "disk-8-0";
constexpr const char *DISK_DEV_PATH = "/dev/block/disk-8-0";
constexpr const char *PART_DEV_PATH = "/dev/block/vol-8-1";
constexpr const char *OUT_OF_RANGE_PART_DEV_PATH = "/dev/block/vol-8-17";
constexpr const char *MAPPER_DEV_PATH = "/dev/mapper/ut-cdc-crypt";
constexpr const char *MOUNT_PATH = "/mnt/data/external/ut-cdc";
constexpr const char *BLOCK_INFO_TYPE = "sda";
constexpr const char *STALE_BLOCK_INFOS = "stale";
constexpr const char *PARTITION_DUMP = "DISK gpt\n";
constexpr uint32_t NODE_MODE = 0600;
constexpr int32_t DISK_MAJOR = 8;
constexpr int32_t DISK_MINOR = 0;
} // namespace

/*
 * 车机超时处理 fixture：daemon 代理直接注入本地 StorageDaemonMock（同 StorageDaemonAdapterProxyTest），
 * 以 UsbHubCtl 各端口复位窗口的计数判断是否复位；samgr 未注入，usbd_cdc 调用快速失败但配额照样消耗。
 */
class StorageDaemonAdapterCdcTest : public testing::Test {
public:
    void SetUp() override
    {
        auto &adapter = StorageDaemonAdapter::GetInstance();
        adapter.ResetSdProxy();
        adapter.deathRecipient_ = nullptr;
        mockRemote_ = new StorageDaemonMock();
        testing::Mock::AllowLeak(mockRemote_.GetRefPtr());
        adapter.storageDaemon_ = mockRemote_;
        adapter.deathRecipient_ = new SdDeathRecipient();
        mockRemote_->AsObject()->AddDeathRecipient(adapter.deathRecipient_);
        ClearResetWindows();
    }

    void TearDown() override
    {
        auto &adapter = StorageDaemonAdapter::GetInstance();
        adapter.ForgetDiskType(DISK_ID);
        adapter.ResetSdProxy();
        adapter.deathRecipient_ = nullptr;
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

    sptr<StorageDaemonMock> mockRemote_;
};

/**
 * @tc.name: ReadPartitionTable_CdcTimeoutResetDvr_001
 * @tc.desc: 车机：DVR 盘读分区表超时，透传 E_TIMEOUT_MOUNT 并只复位 DVR 口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, ReadPartitionTable_CdcTimeoutResetDvr_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB);
    EXPECT_CALL(*mockRemote_, ReadPartitionTable(_, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    std::string output;
    int32_t maxVolume = 0;
    EXPECT_EQ(adapter.ReadPartitionTable(DISK_DEV_PATH, output, maxVolume), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 1u);
    EXPECT_EQ(MediaResets(), 0u);
}

/**
 * @tc.name: ReadPartitionTable_CdcLegacyTimeoutCode_001
 * @tc.desc: 车机：daemon 返回分区表专用超时码 E_GET_PARTITION_TIMEOUT 时同样复位所属端口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, ReadPartitionTable_CdcLegacyTimeoutCode_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, USB_FLAG);
    EXPECT_CALL(*mockRemote_, ReadPartitionTable(_, _, _)).WillOnce(Return(E_GET_PARTITION_TIMEOUT));
    std::string output;
    int32_t maxVolume = 0;
    EXPECT_EQ(adapter.ReadPartitionTable(DISK_DEV_PATH, output, maxVolume), E_GET_PARTITION_TIMEOUT);
    EXPECT_EQ(MediaResets(), 1u);
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: ReadPartitionTable_CdcOtherErrorNoReset_001
 * @tc.desc: 车机：非超时的失败与成功结果原样透传，不复位。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, ReadPartitionTable_CdcOtherErrorNoReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB);
    EXPECT_CALL(*mockRemote_, ReadPartitionTable(_, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED))
        .WillOnce(DoAll(SetArgReferee<1>(std::string(PARTITION_DUMP)), Return(E_OK)));
    std::string output;
    int32_t maxVolume = 0;
    EXPECT_EQ(adapter.ReadPartitionTable(DISK_DEV_PATH, output, maxVolume), E_DAEMON_IPC_FAILED);
    EXPECT_EQ(adapter.ReadPartitionTable(DISK_DEV_PATH, output, maxVolume), E_OK);
    EXPECT_EQ(output, PARTITION_DUMP);
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: ReadPartitionTable_CdcNonHubDiskNoReset_001
 * @tc.desc: 车机：不在 hub 上的盘（SD_FLAG）超时只返回超时码，不复位任何端口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, ReadPartitionTable_CdcNonHubDiskNoReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, SD_FLAG);
    EXPECT_CALL(*mockRemote_, ReadPartitionTable(_, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    std::string output;
    int32_t maxVolume = 0;
    EXPECT_EQ(adapter.ReadPartitionTable(DISK_DEV_PATH, output, maxVolume), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 0u);
    EXPECT_EQ(MediaResets(), 0u);
}

/**
 * @tc.name: ReadMetadata_CdcPartitionRangeMatch_001
 * @tc.desc: 车机：分区节点读元数据超时，按设备号区间归属到所属磁盘并复位，透传 E_TIMEOUT_MOUNT。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, ReadMetadata_CdcPartitionRangeMatch_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, USB_FLAG);
    EXPECT_CALL(*mockRemote_, ReadMetadata(_, _, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    std::string uuid;
    std::string type;
    std::string label;
    EXPECT_EQ(adapter.ReadMetadata(PART_DEV_PATH, uuid, type, label), E_TIMEOUT_MOUNT);
    EXPECT_EQ(MediaResets(), 1u);
}

/**
 * @tc.name: ReadMetadata_CdcOutOfRangeNoReset_001
 * @tc.desc: 车机：分区 minor 超出磁盘起始号后 15 个号的区间时不归属该盘，不复位。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, ReadMetadata_CdcOutOfRangeNoReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB);
    EXPECT_CALL(*mockRemote_, ReadMetadata(_, _, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    std::string uuid;
    std::string type;
    std::string label;
    EXPECT_EQ(adapter.ReadMetadata(OUT_OF_RANGE_PART_DEV_PATH, uuid, type, label), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: ReadMetadata_CdcAliasTimeoutReset_001
 * @tc.desc: 车机：dm 映射路径登记为别名后，超时按别名找到所属盘的类型并复位 DVR 口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, ReadMetadata_CdcAliasTimeoutReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB, MAPPER_DEV_PATH);
    EXPECT_CALL(*mockRemote_, ReadMetadata(_, _, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    std::string uuid;
    std::string type;
    std::string label;
    EXPECT_EQ(adapter.ReadMetadata(MAPPER_DEV_PATH, uuid, type, label), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 1u);
}

/**
 * @tc.name: ForgetDiskType_CdcDropTypeAndAlias_001
 * @tc.desc: 车机：ForgetDiskType 同时删除类型与名下别名，之后磁盘节点和别名路径超时都不再复位。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, ForgetDiskType_CdcDropTypeAndAlias_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB, MAPPER_DEV_PATH);
    adapter.ForgetDiskType(DISK_ID);
    EXPECT_CALL(*mockRemote_, ReadMetadata(_, _, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    EXPECT_CALL(*mockRemote_, ReadPartitionTable(_, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    std::string uuid;
    std::string type;
    std::string label;
    EXPECT_EQ(adapter.ReadMetadata(MAPPER_DEV_PATH, uuid, type, label), E_TIMEOUT_MOUNT);
    std::string output;
    int32_t maxVolume = 0;
    EXPECT_EQ(adapter.ReadPartitionTable(DISK_DEV_PATH, output, maxVolume), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: NoteDiskType_CdcEmptyDiskIdIgnored_001
 * @tc.desc: 车机：diskId 为空的登记（含别名）被忽略，超时不复位。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, NoteDiskType_CdcEmptyDiskIdIgnored_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType("", DVR_USB, DISK_DEV_PATH);
    EXPECT_CALL(*mockRemote_, ReadPartitionTable(_, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    std::string output;
    int32_t maxVolume = 0;
    EXPECT_EQ(adapter.ReadPartitionTable(DISK_DEV_PATH, output, maxVolume), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: CreateBlockDeviceNode_CdcTimeoutReset_001
 * @tc.desc: 车机：建节点超时透传 E_TIMEOUT_MOUNT 并复位所属端口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, CreateBlockDeviceNode_CdcTimeoutReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB);
    EXPECT_CALL(*mockRemote_, CreateBlockDeviceNode(_, _, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    EXPECT_EQ(adapter.CreateBlockDeviceNode(DISK_DEV_PATH, NODE_MODE, DISK_MAJOR, DISK_MINOR), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 1u);
}

/**
 * @tc.name: DestroyBlockDeviceNode_CdcTimeoutNoReset_001
 * @tc.desc: 车机：销毁节点超时只透传 E_TIMEOUT_MOUNT，不复位端口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, DestroyBlockDeviceNode_CdcTimeoutNoReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB);
    EXPECT_CALL(*mockRemote_, DestroyBlockDeviceNode(_)).WillOnce(Return(E_TIMEOUT_MOUNT));
    EXPECT_EQ(adapter.DestroyBlockDeviceNode(DISK_DEV_PATH), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 0u);
}

/**
 * @tc.name: Unmount_CdcTimeoutNoReset_001
 * @tc.desc: 车机：卸载超时透传 E_TIMEOUT_MOUNT，不复位端口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, Unmount_CdcTimeoutNoReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB);
    EXPECT_CALL(*mockRemote_, Unmount(_, _, _)).WillOnce(Return(E_TIMEOUT_MOUNT));
    EXPECT_EQ(adapter.Unmount(MOUNT_PATH, "exfat", true), E_TIMEOUT_MOUNT);
    EXPECT_EQ(DvrResets(), 0u);
    EXPECT_EQ(MediaResets(), 0u);
}

/**
 * @tc.name: GetBlockInfoByType_CdcTimeoutClearAndReset_001
 * @tc.desc: 车机：查询块设备信息超时清空出参，并按 diskId 复位所属端口。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterCdcTest, GetBlockInfoByType_CdcTimeoutClearAndReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.NoteDiskType(DISK_ID, DVR_USB);
    EXPECT_CALL(*mockRemote_, GetBlockInfoByType(_, _, _))
        .WillOnce(DoAll(SetArgReferee<2>(std::string(STALE_BLOCK_INFOS)), Return(E_TIMEOUT_MOUNT)));
    std::string blockInfos;
    EXPECT_EQ(adapter.GetBlockInfoByType(BLOCK_INFO_TYPE, blockInfos, DISK_ID), E_TIMEOUT_MOUNT);
    EXPECT_TRUE(blockInfos.empty());
    EXPECT_EQ(DvrResets(), 1u);
}
} // namespace DiskManager
} // namespace OHOS
