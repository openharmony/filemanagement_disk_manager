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

/**
 * @file storage_daemon_proxy_test.cpp
 * @brief 单元测试：StorageDaemonProxy（与 StorageDaemon IPC 的序列化、SendRequest、应答解析）。
 *
 * 通过 MessageParcelMock / StorageDaemonMock 覆盖各 API 的失败分支与成功路径。
 */

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <sys/sysmacros.h>

#include "errors.h"
#include "message_parcel_mock.h"
#include "storage_daemon_mock.h"
#include "storage_daemon_proxy.h"

namespace OHOS {
namespace DiskManager {
using namespace testing;
using namespace testing::ext;
using ::testing::_;
using ::testing::NiceMock;

namespace {
constexpr int32_t IPC_FAILED = -1001;
constexpr int32_t REMOTE_FAILED = -2002;
constexpr int64_t TOTAL_SIZE = 1024LL * 1024LL;
constexpr int64_t FREE_SIZE = 128LL * 1024LL;
} // namespace

class StorageDaemonProxyTest : public testing::Test {
public:
    static void SetUpTestCase(void)
    {
        GTEST_LOG_(INFO) << "StorageDaemonProxyTest SetUpTestCase";
    }

    static void TearDownTestCase(void)
    {
        GTEST_LOG_(INFO) << "StorageDaemonProxyTest TearDownTestCase";
    }

    void SetUp() override
    {
        GTEST_LOG_(INFO) << "StorageDaemonProxyTest SetUp";
        // NiceMock：未写 EXPECT_CALL 的成员调用不触发 GMOCK「未期望调用」告警，仅返回类型缺省。
        messageParcelMock_ = std::make_shared<NiceMock<MessageParcelMock>>();
        MockMessageParcel::messageParcel = messageParcelMock_;
        remote_ = new StorageDaemonMock();
        proxy_ = std::make_unique<StorageDaemon::StorageDaemonProxy>(remote_->AsObject());
    }

    void TearDown() override
    {
        GTEST_LOG_(INFO) << "StorageDaemonProxyTest TearDown";
        proxy_.reset();
        remote_ = nullptr;
        MockMessageParcel::messageParcel = nullptr;
        messageParcelMock_ = nullptr;
    }

protected:
    std::shared_ptr<MessageParcelMock> messageParcelMock_;
    sptr<StorageDaemonMock> remote_;
    std::unique_ptr<StorageDaemon::StorageDaemonProxy> proxy_;
};

/**
 * @tc.name: QueryUsbIsInUse_TestCase_001
 * @tc.desc: QueryUsbIsInUse: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryUsbIsInUse_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    bool isInUse = false;
    int32_t ret = proxy_->QueryUsbIsInUse("/dev/block/sda", isInUse);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_001 End";
}

/**
 * @tc.name: QueryUsbIsInUse_TestCase_002
 * @tc.desc: QueryUsbIsInUse: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryUsbIsInUse_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    bool isInUse = false;
    int32_t ret = proxy_->QueryUsbIsInUse("/dev/block/sda", isInUse);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_002 End";
}

/**
 * @tc.name: QueryUsbIsInUse_TestCase_003
 * @tc.desc: QueryUsbIsInUse: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryUsbIsInUse_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(
        *remote_,
        SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::COMMAND_QUERY_USB_IS_IN_USE), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    bool isInUse = false;
    int32_t ret = proxy_->QueryUsbIsInUse("/dev/block/sda", isInUse);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_003 End";
}

/**
 * @tc.name: QueryUsbIsInUse_TestCase_004
 * @tc.desc: QueryUsbIsInUse: reply ReadInt32 is not ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryUsbIsInUse_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    bool isInUse = false;
    int32_t ret = proxy_->QueryUsbIsInUse("/dev/block/sda", isInUse);
    EXPECT_EQ(ret, REMOTE_FAILED);
    EXPECT_FALSE(isInUse);

    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_004 End";
}

/**
 * @tc.name: QueryUsbIsInUse_TestCase_005
 * @tc.desc: QueryUsbIsInUse: success path reads bool payload.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryUsbIsInUse_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadBool()).WillOnce(Return(true));
    bool isInUse = false;
    int32_t ret = proxy_->QueryUsbIsInUse("/dev/block/sda", isInUse);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_TRUE(isInUse);

    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_005 End";
}

/**
 * @tc.name: CreateBlockDeviceNode_TestCase_001
 * @tc.desc: CreateBlockDeviceNode: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateBlockDeviceNode_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreateBlockDeviceNode("/dev/block/x", 0600, 1, 2);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_001 End";
}

/**
 * @tc.name: CreateBlockDeviceNode_TestCase_002
 * @tc.desc: CreateBlockDeviceNode: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateBlockDeviceNode_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreateBlockDeviceNode("/dev/block/x", 0600, 1, 2);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_002 End";
}

/**
 * @tc.name: CreateBlockDeviceNode_TestCase_003
 * @tc.desc: CreateBlockDeviceNode: WriteUint32 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateBlockDeviceNode_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint32(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreateBlockDeviceNode("/dev/block/x", 0600, 1, 2);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_003 End";
}

/**
 * @tc.name: CreateBlockDeviceNode_TestCase_004
 * @tc.desc: CreateBlockDeviceNode: first WriteInt32 (major) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateBlockDeviceNode_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreateBlockDeviceNode("/dev/block/x", 0600, 1, 2);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_004 End";
}

/**
 * @tc.name: CreateBlockDeviceNode_TestCase_005
 * @tc.desc: CreateBlockDeviceNode: second WriteInt32 (minor) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateBlockDeviceNode_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->CreateBlockDeviceNode("/dev/block/x", 0600, 1, 2);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_005 End";
}

/**
 * @tc.name: CreateBlockDeviceNode_TestCase_006
 * @tc.desc: CreateBlockDeviceNode: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateBlockDeviceNode_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CREATE_BLOCK_DEVICE_NODE),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->CreateBlockDeviceNode("/dev/block/x", 0600, 1, 2);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_006 End";
}

/**
 * @tc.name: CreateBlockDeviceNode_TestCase_007
 * @tc.desc: CreateBlockDeviceNode: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateBlockDeviceNode_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_007 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CREATE_BLOCK_DEVICE_NODE),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->CreateBlockDeviceNode("/dev/block/x", 0600, 1, 2);
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "CreateBlockDeviceNode_TestCase_007 End";
}

/**
 * @tc.name: DestroyBlockDeviceNode_TestCase_001
 * @tc.desc: DestroyBlockDeviceNode: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, DestroyBlockDeviceNode_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyBlockDeviceNode_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->DestroyBlockDeviceNode("/dev/block/x");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "DestroyBlockDeviceNode_TestCase_001 End";
}

/**
 * @tc.name: DestroyBlockDeviceNode_TestCase_002
 * @tc.desc: DestroyBlockDeviceNode: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, DestroyBlockDeviceNode_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyBlockDeviceNode_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->DestroyBlockDeviceNode("/dev/block/x");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "DestroyBlockDeviceNode_TestCase_002 End";
}

/**
 * @tc.name: DestroyBlockDeviceNode_TestCase_003
 * @tc.desc: DestroyBlockDeviceNode: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, DestroyBlockDeviceNode_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyBlockDeviceNode_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(static_cast<uint32_t>(
                                          StorageDaemon::IStorageDaemonIpcCode::ADDON_DESTROY_BLOCK_DEVICE_NODE),
                                      _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->DestroyBlockDeviceNode("/dev/block/x");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "DestroyBlockDeviceNode_TestCase_003 End";
}

/**
 * @tc.name: DestroyBlockDeviceNode_TestCase_004
 * @tc.desc: DestroyBlockDeviceNode: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, DestroyBlockDeviceNode_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyBlockDeviceNode_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(static_cast<uint32_t>(
                                          StorageDaemon::IStorageDaemonIpcCode::ADDON_DESTROY_BLOCK_DEVICE_NODE),
                                      _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->DestroyBlockDeviceNode("/dev/block/x");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "DestroyBlockDeviceNode_TestCase_004 End";
}

/**
 * @tc.name: ReadPartitionTable_TestCase_001
 * @tc.desc: ReadPartitionTable: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadPartitionTable_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    std::string output = "x";
    int32_t maxVolume = -1;
    int32_t ret = proxy_->ReadPartitionTable("/dev/block/sda", output, maxVolume);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_TRUE(output.empty());
    EXPECT_EQ(maxVolume, 0);

    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_001 End";
}

/**
 * @tc.name: ReadPartitionTable_TestCase_002
 * @tc.desc: ReadPartitionTable: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadPartitionTable_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    std::string output;
    int32_t maxVolume = -1;
    int32_t ret = proxy_->ReadPartitionTable("/dev/block/sda", output, maxVolume);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_002 End";
}

/**
 * @tc.name: ReadPartitionTable_TestCase_003
 * @tc.desc: ReadPartitionTable: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadPartitionTable_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(
        *remote_,
        SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_READ_PARTITION_TABLE), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    std::string output;
    int32_t maxVolume = -1;
    int32_t ret = proxy_->ReadPartitionTable("/dev/block/sda", output, maxVolume);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_003 End";
}

/**
 * @tc.name: ReadPartitionTable_TestCase_004
 * @tc.desc: ReadPartitionTable: first ReadInt32 is not ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadPartitionTable_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    std::string output;
    int32_t maxVolume = -1;
    int32_t ret = proxy_->ReadPartitionTable("/dev/block/sda", output, maxVolume);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_004 End";
}

/**
 * @tc.name: ReadPartitionTable_TestCase_005
 * @tc.desc: ReadPartitionTable: success reads string and max volume.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadPartitionTable_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(
        *remote_,
        SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_READ_PARTITION_TABLE), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK)).WillOnce(Return(7));
    EXPECT_CALL(*messageParcelMock_, ReadString16()).WillOnce(Return(u"ptable"));
    std::string output;
    int32_t maxVolume = -1;
    int32_t ret = proxy_->ReadPartitionTable("/dev/block/sda", output, maxVolume);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(output, "ptable");
    EXPECT_EQ(maxVolume, 7);

    GTEST_LOG_(INFO) << "ReadPartitionTable_TestCase_005 End";
}

/**
 * @tc.name: Eject_TestCase_001
 * @tc.desc: Eject: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Eject_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Eject("sr0");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "Eject_TestCase_001 End";
}

/**
 * @tc.name: Eject_TestCase_002
 * @tc.desc: Eject: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Eject_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Eject("sr0");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Eject_TestCase_002 End";
}

/**
 * @tc.name: Eject_TestCase_003
 * @tc.desc: Eject: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Eject_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_EJECT), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->Eject("sr0");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "Eject_TestCase_003 End";
}

/**
 * @tc.name: Eject_TestCase_004
 * @tc.desc: Eject: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Eject_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_EJECT), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->Eject("sr0");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "Eject_TestCase_004 End";
}

/**
 * @tc.name: QueryCDStatus_TestCase_001
 * @tc.desc: QueryCDStatus: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryCDStatus_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t status = -1;
    int32_t ret = proxy_->QueryCDStatus("/dev/cdrom", status);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_EQ(status, 0);

    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_001 End";
}

/**
 * @tc.name: QueryCDStatus_TestCase_002
 * @tc.desc: QueryCDStatus: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryCDStatus_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t status = -1;
    int32_t ret = proxy_->QueryCDStatus("/dev/cdrom", status);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_002 End";
}

/**
 * @tc.name: QueryCDStatus_TestCase_003
 * @tc.desc: QueryCDStatus: SendRequest returns value other than ERR_NONE.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryCDStatus_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_CD_STATUS), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t status = -1;
    int32_t ret = proxy_->QueryCDStatus("/dev/cdrom", status);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_003 End";
}

/**
 * @tc.name: QueryCDStatus_TestCase_004
 * @tc.desc: QueryCDStatus: first ReadInt32 is not ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryCDStatus_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_NONE));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    int32_t status = -1;
    int32_t ret = proxy_->QueryCDStatus("/dev/cdrom", status);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_004 End";
}

/**
 * @tc.name: QueryCDStatus_TestCase_005
 * @tc.desc: QueryCDStatus: success reads status after remote ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, QueryCDStatus_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_CD_STATUS), _, _, _))
        .WillOnce(Return(ERR_NONE));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK)).WillOnce(Return(3));
    int32_t status = -1;
    int32_t ret = proxy_->QueryCDStatus("/dev/cdrom", status);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(status, 3);

    GTEST_LOG_(INFO) << "QueryCDStatus_TestCase_005 End";
}

/**
 * @tc.name: Mount_TestCase_001
 * @tc.desc: Mount: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "Mount_TestCase_001 End";
}

/**
 * @tc.name: Mount_TestCase_002
 * @tc.desc: Mount: first WriteString16 (devPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Mount_TestCase_002 End";
}

/**
 * @tc.name: Mount_TestCase_003
 * @tc.desc: Mount: second WriteString16 (mountPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Mount_TestCase_003 End";
}

/**
 * @tc.name: Mount_TestCase_004
 * @tc.desc: Mount: third WriteString16 (fsType) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Mount_TestCase_004 End";
}

/**
 * @tc.name: Mount_TestCase_005
 * @tc.desc: Mount: WriteUint64 (mountFlag) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Mount_TestCase_005 End";
}

/**
 * @tc.name: Mount_TestCase_006
 * @tc.desc: Mount: fourth WriteString16 (mountData) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).WillOnce(Return(true));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Mount_TestCase_006 End";
}

/**
 * @tc.name: Mount_TestCase_007
 * @tc.desc: Mount: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_007 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(4).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_MOUNT), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "Mount_TestCase_007 End";
}

/**
 * @tc.name: Mount_TestCase_008
 * @tc.desc: Mount: returns reply ReadInt32 value (remote code propagated).
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_008 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(4).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_MOUNT), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "Mount_TestCase_008 End";
}

/**
 * @tc.name: Mount_TestCase_009
 * @tc.desc: Mount: success returns ERR_OK from reply.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Mount_TestCase_009, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_009 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(4).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_MOUNT), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->Mount("/dev/block/sda1", "/mnt/usb", "vfat", 0, "");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "Mount_TestCase_009 End";
}

/**
 * @tc.name: Unmount_TestCase_001
 * @tc.desc: Unmount: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Unmount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Unmount("/mnt/usb", "hmfs", true);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "Unmount_TestCase_001 End";
}

/**
 * @tc.name: Unmount_TestCase_002
 * @tc.desc: Unmount: WriteString16 (mountPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Unmount_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Unmount("/mnt/usb", "hmfs", true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Unmount_TestCase_002 End";
}

/**
 * @tc.name: Unmount_TestCase_003
 * @tc.desc: Unmount: WriteString16 (fstype) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Unmount_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->Unmount("/mnt/usb", "hmfs", true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Unmount_TestCase_003 End";
}

/**
 * @tc.name: Unmount_TestCase_004
 * @tc.desc: Unmount: WriteBool returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Unmount_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteBool(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Unmount("/mnt/usb", "hmfs", true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Unmount_TestCase_004 End";
}

/**
 * @tc.name: Unmount_TestCase_005
 * @tc.desc: Unmount: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Unmount_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteBool(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_UNMOUNT), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->Unmount("/mnt/usb", "hmfs", true);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "Unmount_TestCase_005 End";
}

/**
 * @tc.name: Unmount_TestCase_006
 * @tc.desc: Unmount: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Unmount_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteBool(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_UNMOUNT), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->Unmount("/mnt/usb", "hmfs", true);
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "Unmount_TestCase_006 End";
}

/**
 * @tc.name: FormatVolume_TestCase_001
 * @tc.desc: FormatVolume: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, FormatVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatVolume_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->FormatVolume("/dev/block/sda1", "ext4", "/dev/disk", "gpt", 1);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "FormatVolume_TestCase_001 End";
}

/**
 * @tc.name: FormatVolume_TestCase_002
 * @tc.desc: FormatVolume: first WriteString16 (devPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, FormatVolume_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatVolume_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->FormatVolume("/dev/block/sda1", "ext4", "/dev/disk", "gpt", 1);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "FormatVolume_TestCase_002 End";
}

/**
 * @tc.name: FormatVolume_TestCase_003
 * @tc.desc: FormatVolume: second WriteString16 (fsType) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, FormatVolume_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatVolume_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    int32_t ret = proxy_->FormatVolume("/dev/block/sda1", "ext4", "/dev/disk", "gpt", 1);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "FormatVolume_TestCase_003 End";
}

/**
 * @tc.name: FormatVolume_TestCase_004
 * @tc.desc: FormatVolume: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, FormatVolume_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatVolume_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(4).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_FORMAT_VOLUME), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->FormatVolume("/dev/block/sda1", "ext4", "/dev/disk", "gpt", 1);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "FormatVolume_TestCase_004 End";
}

/**
 * @tc.name: FormatVolume_TestCase_005
 * @tc.desc: FormatVolume: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, FormatVolume_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatVolume_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(4).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_FORMAT_VOLUME), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->FormatVolume("/dev/block/sda1", "ext4", "/dev/disk", "gpt", 1);
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "FormatVolume_TestCase_005 End";
}

/**
 * @tc.name: Check_TestCase_001
 * @tc.desc: Check: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Check_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Check_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Check("/dev/block/sda1", "ext4", true);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "Check_TestCase_001 End";
}

/**
 * @tc.name: Check_TestCase_002
 * @tc.desc: Check: first WriteString16 (devPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Check_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Check_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Check("/dev/block/sda1", "ext4", true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Check_TestCase_002 End";
}

/**
 * @tc.name: Check_TestCase_003
 * @tc.desc: Check: second WriteString16 (fsType) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Check_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Check_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->Check("/dev/block/sda1", "ext4", true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Check_TestCase_003 End";
}

/**
 * @tc.name: Check_TestCase_005
 * @tc.desc: Check: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Check_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Check_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteBool(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CHECK), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->Check("/dev/block/sda1", "ext4", true);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "Check_TestCase_005 End";
}

/**
 * @tc.name: Check_TestCase_006
 * @tc.desc: Check: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Check_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Check_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteBool(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CHECK), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->Check("/dev/block/sda1", "ext4", true);
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "Check_TestCase_006 End";
}

/**
 * @tc.name: Repair_TestCase_001
 * @tc.desc: Repair: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Repair_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Repair_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Repair("/dev/block/sda1", "ext4");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "Repair_TestCase_001 End";
}

/**
 * @tc.name: Repair_TestCase_002
 * @tc.desc: Repair: first WriteString16 (devPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Repair_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Repair_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Repair("/dev/block/sda1", "ext4");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Repair_TestCase_002 End";
}

/**
 * @tc.name: Repair_TestCase_003
 * @tc.desc: Repair: second WriteString16 (fsType) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Repair_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Repair_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->Repair("/dev/block/sda1", "ext4");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Repair_TestCase_003 End";
}

/**
 * @tc.name: Repair_TestCase_004
 * @tc.desc: Repair: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Repair_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Repair_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_REPAIR), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->Repair("/dev/block/sda1", "ext4");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "Repair_TestCase_004 End";
}

/**
 * @tc.name: Repair_TestCase_005
 * @tc.desc: Repair: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Repair_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Repair_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_REPAIR), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->Repair("/dev/block/sda1", "ext4");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "Repair_TestCase_005 End";
}

/**
 * @tc.name: SetLabel_TestCase_001
 * @tc.desc: SetLabel: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SetLabel_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetLabel_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->SetLabel("/dev/block/sda1", "ext4", "DATA");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "SetLabel_TestCase_001 End";
}

/**
 * @tc.name: SetLabel_TestCase_002
 * @tc.desc: SetLabel: first WriteString16 (devPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SetLabel_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetLabel_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->SetLabel("/dev/block/sda1", "ext4", "DATA");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "SetLabel_TestCase_002 End";
}

/**
 * @tc.name: SetLabel_TestCase_003
 * @tc.desc: SetLabel: second WriteString16 (fsType) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SetLabel_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetLabel_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->SetLabel("/dev/block/sda1", "ext4", "DATA");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "SetLabel_TestCase_003 End";
}

/**
 * @tc.name: SetLabel_TestCase_004
 * @tc.desc: SetLabel: third WriteString16 (label) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SetLabel_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetLabel_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    int32_t ret = proxy_->SetLabel("/dev/block/sda1", "ext4", "DATA");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "SetLabel_TestCase_004 End";
}

/**
 * @tc.name: SetLabel_TestCase_005
 * @tc.desc: SetLabel: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SetLabel_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetLabel_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(3).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_SET_LABEL), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->SetLabel("/dev/block/sda1", "ext4", "DATA");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "SetLabel_TestCase_005 End";
}

/**
 * @tc.name: SetLabel_TestCase_006
 * @tc.desc: SetLabel: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SetLabel_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetLabel_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(3).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_SET_LABEL), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->SetLabel("/dev/block/sda1", "ext4", "DATA");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "SetLabel_TestCase_006 End";
}

/**
 * @tc.name: ReadMetadata_TestCase_001
 * @tc.desc: ReadMetadata: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadMetadata_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    std::string uuid = "x";
    std::string type = "x";
    std::string label = "x";
    int32_t ret = proxy_->ReadMetadata("/dev/block/sda1", uuid, type, label);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_TRUE(uuid.empty());
    EXPECT_TRUE(type.empty());
    EXPECT_TRUE(label.empty());

    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_001 End";
}

/**
 * @tc.name: ReadMetadata_TestCase_002
 * @tc.desc: ReadMetadata: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadMetadata_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    std::string uuid;
    std::string type;
    std::string label;
    int32_t ret = proxy_->ReadMetadata("/dev/block/sda1", uuid, type, label);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_002 End";
}

/**
 * @tc.name: ReadMetadata_TestCase_003
 * @tc.desc: ReadMetadata: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadMetadata_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_READ_METADATA), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    std::string uuid;
    std::string type;
    std::string label;
    int32_t ret = proxy_->ReadMetadata("/dev/block/sda1", uuid, type, label);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_003 End";
}

/**
 * @tc.name: ReadMetadata_TestCase_004
 * @tc.desc: ReadMetadata: first ReadInt32 is not ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadMetadata_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    std::string uuid;
    std::string type;
    std::string label;
    int32_t ret = proxy_->ReadMetadata("/dev/block/sda1", uuid, type, label);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_004 End";
}

/**
 * @tc.name: ReadMetadata_TestCase_005
 * @tc.desc: ReadMetadata: success reads uuid, type and label.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ReadMetadata_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_READ_METADATA), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadString16())
        .WillOnce(Return(u"uuid-ut"))
        .WillOnce(Return(u"ext4"))
        .WillOnce(Return(u"label-ut"));
    std::string uuid;
    std::string type;
    std::string label;
    int32_t ret = proxy_->ReadMetadata("/dev/block/sda1", uuid, type, label);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(uuid, "uuid-ut");
    EXPECT_EQ(type, "ext4");
    EXPECT_EQ(label, "label-ut");

    GTEST_LOG_(INFO) << "ReadMetadata_TestCase_005 End";
}

/**
 * @tc.name: GetCapacity_TestCase_001
 * @tc.desc: GetCapacity: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetCapacity_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetCapacity_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int64_t totalSize = -1;
    int64_t freeSize = -1;
    int32_t ret = proxy_->GetCapacity("/mnt/usb", totalSize, freeSize);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "GetCapacity_TestCase_001 End";
}

/**
 * @tc.name: GetCapacity_TestCase_002
 * @tc.desc: GetCapacity: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetCapacity_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetCapacity_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int64_t totalSize = -1;
    int64_t freeSize = -1;
    int32_t ret = proxy_->GetCapacity("/mnt/usb", totalSize, freeSize);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetCapacity_TestCase_002 End";
}

/**
 * @tc.name: GetCapacity_TestCase_003
 * @tc.desc: GetCapacity: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetCapacity_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetCapacity_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_CAPACITY), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int64_t totalSize = -1;
    int64_t freeSize = -1;
    int32_t ret = proxy_->GetCapacity("/mnt/usb", totalSize, freeSize);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "GetCapacity_TestCase_003 End";
}

/**
 * @tc.name: GetCapacity_TestCase_004
 * @tc.desc: GetCapacity: first ReadInt32 is not ERR_OK (sizes reset to 0).
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetCapacity_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetCapacity_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    int64_t totalSize = -1;
    int64_t freeSize = -1;
    int32_t ret = proxy_->GetCapacity("/mnt/usb", totalSize, freeSize);
    EXPECT_EQ(ret, REMOTE_FAILED);
    EXPECT_EQ(totalSize, 0);
    EXPECT_EQ(freeSize, 0);

    GTEST_LOG_(INFO) << "GetCapacity_TestCase_004 End";
}

/**
 * @tc.name: GetCapacity_TestCase_005
 * @tc.desc: GetCapacity: first ReadInt64 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetCapacity_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetCapacity_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt64(_)).WillOnce(Return(false));
    int64_t totalSize = 0;
    int64_t freeSize = 0;
    int32_t ret = proxy_->GetCapacity("/mnt/usb", totalSize, freeSize);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetCapacity_TestCase_005 End";
}

/**
 * @tc.name: GetCapacity_TestCase_006
 * @tc.desc: GetCapacity: second ReadInt64 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetCapacity_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetCapacity_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt64(_))
        .WillOnce(DoAll(SetArgReferee<0>(TOTAL_SIZE), Return(true)))
        .WillOnce(Return(false));
    int64_t totalSize = 0;
    int64_t freeSize = 0;
    int32_t ret = proxy_->GetCapacity("/mnt/usb", totalSize, freeSize);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetCapacity_TestCase_006 End";
}

/**
 * @tc.name: GetCapacity_TestCase_007
 * @tc.desc: GetCapacity: success reads total and free sizes.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetCapacity_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetCapacity_TestCase_007 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_CAPACITY), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt64(_))
        .WillOnce(DoAll(SetArgReferee<0>(TOTAL_SIZE), Return(true)))
        .WillOnce(DoAll(SetArgReferee<0>(FREE_SIZE), Return(true)));
    int64_t totalSize = 0;
    int64_t freeSize = 0;
    int32_t ret = proxy_->GetCapacity("/mnt/usb", totalSize, freeSize);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(totalSize, TOTAL_SIZE);
    EXPECT_EQ(freeSize, FREE_SIZE);

    GTEST_LOG_(INFO) << "GetCapacity_TestCase_007 End";
}

/**
 * @tc.name: MountFuseDevice_TestCase_001
 * @tc.desc: MountFuseDevice: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, MountFuseDevice_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t fuseFd = 42;
    int32_t ret = proxy_->MountFuseDevice("/mnt/fuse", fuseFd);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_EQ(fuseFd, -1);

    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_001 End";
}

/**
 * @tc.name: MountFuseDevice_TestCase_002
 * @tc.desc: MountFuseDevice: WriteString16 (mountPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, MountFuseDevice_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t fuseFd = -1;
    int32_t ret = proxy_->MountFuseDevice("/mnt/fuse", fuseFd);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_EQ(fuseFd, -1);

    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_002 End";
}

/**
 * @tc.name: MountFuseDevice_TestCase_003
 * @tc.desc: MountFuseDevice: first ReadInt32 is not ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, MountFuseDevice_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    int32_t fuseFd = -1;
    int32_t ret = proxy_->MountFuseDevice("/mnt/fuse", fuseFd);
    EXPECT_EQ(ret, REMOTE_FAILED);
    EXPECT_EQ(fuseFd, -1);

    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_003 End";
}

/**
 * @tc.name: MountFuseDevice_TestCase_004
 * @tc.desc: MountFuseDevice: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, MountFuseDevice_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(
        *remote_,
        SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_MOUNT_FUSE_DEVICE), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t fuseFd = -1;
    int32_t ret = proxy_->MountFuseDevice("/mnt/fuse", fuseFd);
    EXPECT_EQ(ret, IPC_FAILED);
    EXPECT_EQ(fuseFd, -1);

    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_004 End";
}

/**
 * @tc.name: MountFuseDevice_TestCase_005
 * @tc.desc: MountFuseDevice: success reads result and fuse file descriptor.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, MountFuseDevice_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(
        *remote_,
        SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_MOUNT_FUSE_DEVICE), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadFileDescriptor()).WillOnce(Return(88));
    int32_t fuseFd = -1;
    int32_t ret = proxy_->MountFuseDevice("/mnt/fuse", fuseFd);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(fuseFd, 88);

    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_005 End";
}

/**
 * @tc.name: MountFuseDevice_TestCase_006
 * @tc.desc: MountFuseDevice: ReadFileDescriptor returns negative FD, returns ERR_INVALID_DATA.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, MountFuseDevice_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(
        *remote_,
        SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_MOUNT_FUSE_DEVICE), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadFileDescriptor()).WillOnce(Return(-1));
    int32_t fuseFd = -1;
    int32_t ret = proxy_->MountFuseDevice("/mnt/fuse", fuseFd);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "MountFuseDevice_TestCase_006 End";
}

/**
 * @tc.name: Partition_TestCase_001
 * @tc.desc: Partition: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Partition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Partition("/dev/block/sda", "gpt");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "Partition_TestCase_001 End";
}

/**
 * @tc.name: Partition_TestCase_002
 * @tc.desc: Partition: WriteString16 (diskPath) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Partition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Partition("/dev/block/sda", "gpt");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Partition_TestCase_002 End";
}

/**
 * @tc.name: Partition_TestCase_003
 * @tc.desc: Partition: WriteString16 (partitionType) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Partition_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->Partition("/dev/block/sda", "gpt");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Partition_TestCase_003 End";
}

/**
 * @tc.name: Partition_TestCase_004
 * @tc.desc: Partition: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Partition_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_PARTITION), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->Partition("/dev/block/sda", "gpt");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "Partition_TestCase_004 End";
}

/**
 * @tc.name: Partition_TestCase_005
 * @tc.desc: Partition: success returns reply ReadInt32.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, Partition_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_PARTITION), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->Partition("/dev/block/sda", "gpt");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "Partition_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, GetBlockInfoByType_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    std::string blockInfos = "x";
    int32_t ret = proxy_->GetBlockInfoByType("public", "disk-123", blockInfos);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_TRUE(blockInfos.empty());

    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, GetBlockInfoByType_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    std::string blockInfos;
    int32_t ret = proxy_->GetBlockInfoByType("public", "disk-123", blockInfos);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, GetBlockInfoByType_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    std::string blockInfos;
    int32_t ret = proxy_->GetBlockInfoByType("public", "disk-123", blockInfos);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, GetBlockInfoByType_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_BLOCK_INFO_BY_TYPE),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    std::string blockInfos;
    int32_t ret = proxy_->GetBlockInfoByType("public", "disk-123", blockInfos);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, GetBlockInfoByType_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    std::string blockInfos;
    int32_t ret = proxy_->GetBlockInfoByType("public", "disk-123", blockInfos);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, GetBlockInfoByType_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_BLOCK_INFO_BY_TYPE),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadString16()).WillOnce(Return(u"block-info-json"));
    std::string blockInfos;
    int32_t ret = proxy_->GetBlockInfoByType("public", "disk-123", blockInfos);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(blockInfos, "block-info-json");

    GTEST_LOG_(INFO) << "GetBlockInfoByType_TestCase_006 End";
}

HWTEST_F(StorageDaemonProxyTest, GetPartitionTableInfo_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    std::string execRet = "x";
    int32_t ret = proxy_->GetPartitionTableInfo("/dev/sda", execRet);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, GetPartitionTableInfo_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    std::string execRet;
    int32_t ret = proxy_->GetPartitionTableInfo("/dev/sda", execRet);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, GetPartitionTableInfo_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_PARTITION_TABLE_INFO),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    std::string execRet;
    int32_t ret = proxy_->GetPartitionTableInfo("/dev/sda", execRet);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, GetPartitionTableInfo_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    std::string execRet;
    int32_t ret = proxy_->GetPartitionTableInfo("/dev/sda", execRet);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, GetPartitionTableInfo_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_PARTITION_TABLE_INFO),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadString16()).WillOnce(Return(u"pt-info"));
    std::string execRet;
    int32_t ret = proxy_->GetPartitionTableInfo("/dev/sda", execRet);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(execRet, "pt-info");

    GTEST_LOG_(INFO) << "GetPartitionTableInfo_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, CreatePartition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreatePartition("/dev/sda", 1, 0, 1024, "0700");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "CreatePartition_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, CreatePartition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreatePartition("/dev/sda", 1, 0, 1024, "0700");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreatePartition_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, CreatePartition_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreatePartition("/dev/sda", 1, 0, 1024, "0700");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreatePartition_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, CreatePartition_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt64(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreatePartition("/dev/sda", 1, 0, 1024, "0700");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreatePartition_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, CreatePartition_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt64(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->CreatePartition("/dev/sda", 1, 0, 1024, "0700");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreatePartition_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, CreatePartition_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt64(_)).Times(2).WillRepeatedly(Return(true));
    int32_t ret = proxy_->CreatePartition("/dev/sda", 1, 0, 1024, "0700");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreatePartition_TestCase_006 End";
}

HWTEST_F(StorageDaemonProxyTest, CreatePartition_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_007 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt64(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CREATE_PARTITION),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->CreatePartition("/dev/sda", 1, 0, 1024, "0700");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "CreatePartition_TestCase_007 End";
}

HWTEST_F(StorageDaemonProxyTest, CreatePartition_TestCase_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_008 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt64(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CREATE_PARTITION),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->CreatePartition("/dev/sda", 1, 0, 1024, "0700");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "CreatePartition_TestCase_008 End";
}

HWTEST_F(StorageDaemonProxyTest, DeletePartitionInfo_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->DeletePartitionInfo("/dev/sda", "disk-1", 2);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, DeletePartitionInfo_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->DeletePartitionInfo("/dev/sda", "disk-1", 2);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, DeletePartitionInfo_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->DeletePartitionInfo("/dev/sda", "disk-1", 2);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, DeletePartitionInfo_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(false));
    int32_t ret = proxy_->DeletePartitionInfo("/dev/sda", "disk-1", 2);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, DeletePartitionInfo_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_DELETE_PARTITION),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->DeletePartitionInfo("/dev/sda", "disk-1", 2);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, DeletePartitionInfo_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_DELETE_PARTITION),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->DeletePartitionInfo("/dev/sda", "disk-1", 2);
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "DeletePartitionInfo_TestCase_006 End";
}

HWTEST_F(StorageDaemonProxyTest, FormatPartition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->FormatPartition("/dev/sda1", "ext4", "DATA", std::vector<std::string>{}, true);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "FormatPartition_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, FormatPartition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->FormatPartition("/dev/sda1", "ext4", "DATA", std::vector<std::string>{}, true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "FormatPartition_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, FormatPartition_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->FormatPartition("/dev/sda1", "ext4", "DATA", std::vector<std::string>{}, true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "FormatPartition_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, FormatPartition_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    int32_t ret = proxy_->FormatPartition("/dev/sda1", "ext4", "DATA", std::vector<std::string>{}, true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "FormatPartition_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, FormatPartition_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(3).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteBool(_)).WillOnce(Return(false));
    int32_t ret = proxy_->FormatPartition("/dev/sda1", "ext4", "DATA", std::vector<std::string>{}, true);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "FormatPartition_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, FormatPartition_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(3).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteBool(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_FORMAT_PARTITION),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->FormatPartition("/dev/sda1", "ext4", "DATA", std::vector<std::string>{}, true);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "FormatPartition_TestCase_006 End";
}

HWTEST_F(StorageDaemonProxyTest, FormatPartition_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_007 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(3).WillRepeatedly(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteBool(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_FORMAT_PARTITION),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->FormatPartition("/dev/sda1", "ext4", "DATA", std::vector<std::string>{}, true);
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "FormatPartition_TestCase_007 End";
}

HWTEST_F(StorageDaemonProxyTest, Erase_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Erase("/dev/sda");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "Erase_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, Erase_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Erase("/dev/sda");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Erase_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, Erase_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_ERASE), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->Erase("/dev/sda");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "Erase_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, Erase_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_ERASE), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->Erase("/dev/sda");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "Erase_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateIsoImage_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreateIsoImage("/dev/sr0", "/tmp/iso.img", "iso9660", "/mnt/cdrom");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateIsoImage_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->CreateIsoImage("/dev/sr0", "/tmp/iso.img", "iso9660", "/mnt/cdrom");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateIsoImage_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->CreateIsoImage("/dev/sr0", "/tmp/iso.img", "iso9660", "/mnt/cdrom");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateIsoImage_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    int32_t ret = proxy_->CreateIsoImage("/dev/sr0", "/tmp/iso.img", "iso9660", "/mnt/cdrom");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateIsoImage_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    int32_t ret = proxy_->CreateIsoImage("/dev/sr0", "/tmp/iso.img", "iso9660", "/mnt/cdrom");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateIsoImage_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(4).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CREATE_ISO_IMAGE),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->CreateIsoImage("/dev/sr0", "/tmp/iso.img", "iso9660", "/mnt/cdrom");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_006 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateIsoImage_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_007 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(4).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CREATE_ISO_IMAGE),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->CreateIsoImage("/dev/sr0", "/tmp/iso.img", "iso9660", "/mnt/cdrom");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_007 End";
}

HWTEST_F(StorageDaemonProxyTest, Burn_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Burn("/dev/sr0", "dao", "iso9660");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "Burn_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, Burn_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t ret = proxy_->Burn("/dev/sr0", "dao", "iso9660");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Burn_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, Burn_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true)).WillOnce(Return(false));
    int32_t ret = proxy_->Burn("/dev/sr0", "dao", "iso9660");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Burn_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, Burn_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_))
        .WillOnce(Return(true))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    int32_t ret = proxy_->Burn("/dev/sr0", "dao", "iso9660");
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "Burn_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, Burn_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(3).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_BURN), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->Burn("/dev/sr0", "dao", "iso9660");
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "Burn_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, Burn_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(3).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_BURN), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    int32_t ret = proxy_->Burn("/dev/sr0", "dao", "iso9660");
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "Burn_TestCase_006 End";
}

HWTEST_F(StorageDaemonProxyTest, GetVolumeOpProcess_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t progressPct = -1;
    int32_t ret = proxy_->GetVolumeOpProcess("vol-123", progressPct);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_EQ(progressPct, 0);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, GetVolumeOpProcess_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    int32_t progressPct = -1;
    int32_t ret = proxy_->GetVolumeOpProcess("vol-123", progressPct);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_002 End";
}

HWTEST_F(StorageDaemonProxyTest, GetVolumeOpProcess_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_VOLUME_OP_PROCESS),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t progressPct = 0;
    int32_t ret = proxy_->GetVolumeOpProcess("vol-123", progressPct);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_003 End";
}

HWTEST_F(StorageDaemonProxyTest, GetVolumeOpProcess_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    int32_t progressPct = 0;
    int32_t ret = proxy_->GetVolumeOpProcess("vol-123", progressPct);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_004 End";
}

HWTEST_F(StorageDaemonProxyTest, GetVolumeOpProcess_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32(_)).WillOnce(Return(false));
    int32_t progressPct = 0;
    int32_t ret = proxy_->GetVolumeOpProcess("vol-123", progressPct);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, GetVolumeOpProcess_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_VOLUME_OP_PROCESS),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32(_)).WillOnce(DoAll(SetArgReferee<0>(75), Return(true)));
    int32_t progressPct = 0;
    int32_t ret = proxy_->GetVolumeOpProcess("vol-123", progressPct);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(progressPct, 75);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_006 End";
}

/**
 * @tc.name: GetDiskSize_TestCase_001
 * @tc.desc: GetDiskSize: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetDiskSize_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    uint64_t size = 0;
    int32_t ret = proxy_->GetDiskSize("sda", size);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_EQ(size, 0);

    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_001 End";
}

/**
 * @tc.name: GetDiskSize_TestCase_002
 * @tc.desc: GetDiskSize: WriteString16 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetDiskSize_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    uint64_t size = 0;
    int32_t ret = proxy_->GetDiskSize("sda", size);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_002 End";
}

/**
 * @tc.name: GetDiskSize_TestCase_003
 * @tc.desc: GetDiskSize: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetDiskSize_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_DISK_SIZE), _, _, _))
        .WillOnce(Return(IPC_FAILED));
    uint64_t size = 0;
    int32_t ret = proxy_->GetDiskSize("sda", size);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_003 End";
}

/**
 * @tc.name: GetDiskSize_TestCase_004
 * @tc.desc: GetDiskSize: reply ReadInt32 is not ERR_OK (size reset to 0).
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetDiskSize_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    uint64_t size = 0;
    int32_t ret = proxy_->GetDiskSize("sda", size);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_004 End";
}

/**
 * @tc.name: GetDiskSize_TestCase_005
 * @tc.desc: GetDiskSize: ReadUint64 returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetDiskSize_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadUint64(_)).WillOnce(Return(false));
    uint64_t size = 0;
    int32_t ret = proxy_->GetDiskSize("sda", size);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_005 End";
}

/**
 * @tc.name: GetDiskSize_TestCase_006
 * @tc.desc: GetDiskSize: success reads size value.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, GetDiskSize_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_006 Start";

    const uint64_t DISK_SIZE = 10ULL * 1024 * 1024;
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_DISK_SIZE), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadUint64(_)).WillOnce(DoAll(SetArgReferee<0>(DISK_SIZE), Return(true)));
    uint64_t size = 0;
    int32_t ret = proxy_->GetDiskSize("sda", size);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(size, DISK_SIZE);

    GTEST_LOG_(INFO) << "GetDiskSize_TestCase_006 End";
}

/**
 * @tc.name: ExecuteCommand_TestCase_001
 * @tc.desc: ExecuteCommand: WriteInterfaceToken returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ExecuteCommand_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_001 Start";

    std::vector<std::string> cmd = {"cryptsetup", "open"};
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    int32_t ret = proxy_->ExecuteCommand(cmd, execRet, output);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);

    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_001 End";
}

/**
 * @tc.name: ExecuteCommand_TestCase_002
 * @tc.desc: ExecuteCommand: WriteInt32 (cmd size) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ExecuteCommand_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_002 Start";

    std::vector<std::string> cmd = {"cryptsetup", "open"};
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(false));
    int32_t ret = proxy_->ExecuteCommand(cmd, execRet, output);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_002 End";
}

/**
 * @tc.name: ExecuteCommand_TestCase_003
 * @tc.desc: ExecuteCommand: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ExecuteCommand_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_003 Start";

    std::vector<std::string> cmd = {"cryptsetup", "open"};
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_EXECUTE_COMMAND),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    int32_t ret = proxy_->ExecuteCommand(cmd, execRet, output);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_003 End";
}

/**
 * @tc.name: ExecuteCommand_TestCase_004
 * @tc.desc: ExecuteCommand: reply ReadInt32 (res) is not ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ExecuteCommand_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_004 Start";

    std::vector<std::string> cmd = {"cryptsetup", "open"};
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    int32_t ret = proxy_->ExecuteCommand(cmd, execRet, output);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_004 End";
}

/**
 * @tc.name: ExecuteCommand_TestCase_005
 * @tc.desc: ExecuteCommand: success path.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, ExecuteCommand_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_005 Start";

    std::vector<std::string> cmd = {"cryptsetup", "open"};
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_EXECUTE_COMMAND),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32())
        .Times(3)
        .WillOnce(Return(ERR_OK))
        .WillOnce(Return(0))
        .WillOnce(Return(0));
    int32_t ret = proxy_->ExecuteCommand(cmd, execRet, output);
    EXPECT_EQ(ret, ERR_OK);

    GTEST_LOG_(INFO) << "ExecuteCommand_TestCase_005 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateDmLinear_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_001 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    uint64_t dmDev = 0;
    int32_t ret = proxy_->CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_EQ(dmDev, 0);

    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_001 End";
}

HWTEST_F(StorageDaemonProxyTest, CreateDmLinear_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_002 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CREATE_DM_LINEAR),
                            _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadUint64(_))
        .WillOnce(DoAll(SetArgReferee<0>(makedev(253, 13)), Return(true)));
    uint64_t dmDev = 0;
    int32_t ret = proxy_->CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(dmDev, static_cast<uint64_t>(makedev(253, 13)));

    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_002 End";
}

/**
 * @tc.name: CreateDmLinear_TestCase_003
 * @tc.desc: CreateDmLinear: SendRequest returns non-ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateDmLinear_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_003 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_CREATE_DM_LINEAR),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    uint64_t dmDev = 0;
    int32_t ret = proxy_->CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev);
    EXPECT_EQ(ret, IPC_FAILED);

    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_003 End";
}

/**
 * @tc.name: CreateDmLinear_TestCase_004
 * @tc.desc: CreateDmLinear: reply ReadInt32 is not ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateDmLinear_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_004 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    uint64_t dmDev = 0;
    int32_t ret = proxy_->CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev);
    EXPECT_EQ(ret, REMOTE_FAILED);

    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_004 End";
}

/**
 * @tc.name: CreateDmLinear_TestCase_005
 * @tc.desc: CreateDmLinear: ReadUint64(dmDev) returns false.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateDmLinear_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_005 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadUint64(_)).WillOnce(Return(false));
    uint64_t dmDev = 0;
    int32_t ret = proxy_->CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev);
    EXPECT_EQ(ret, ERR_INVALID_DATA);

    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_005 End";
}

/**
 * @tc.name: CreateDmLinear_TestCase_006
 * @tc.desc: CreateDmLinear: WriteString16 returns false (short-circuit branch 1).
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateDmLinear_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_006 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    // WriteUint64 should NOT be called due to short-circuit
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).Times(0);
    uint64_t dmDev = 0;
    int32_t ret = proxy_->CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_EQ(dmDev, 0);

    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_006 End";
}

/**
 * @tc.name: CreateDmLinear_TestCase_007
 * @tc.desc: CreateDmLinear: WriteString16 succeeds, first WriteUint64 fails (short-circuit branch 2).
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateDmLinear_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_007 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    // First WriteUint64 (startSector) fails, second WriteUint64 should NOT be called
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_)).WillOnce(Return(false));
    uint64_t dmDev = 0;
    int32_t ret = proxy_->CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_EQ(dmDev, 0);

    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_007 End";
}

/**
 * @tc.name: CreateDmLinear_TestCase_008
 * @tc.desc: CreateDmLinear: WriteString16 and first WriteUint64 succeed, second WriteUint64 fails
 *           (short-circuit branch 3).
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, CreateDmLinear_TestCase_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_008 Start";

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    // First WriteUint64 (startSector) succeeds, second WriteUint64 (sectorCount) fails
    EXPECT_CALL(*messageParcelMock_, WriteUint64(_))
        .WillOnce(Return(true))
        .WillOnce(Return(false));
    uint64_t dmDev = 0;
    int32_t ret = proxy_->CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_EQ(dmDev, 0);

    GTEST_LOG_(INFO) << "CreateDmLinear_TestCase_008 End";
}

// ===== GetBurnFileList proxy tests =====

HWTEST_F(StorageDaemonProxyTest, GetBurnFileList_Success_001, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32())
        .WillOnce(Return(ERR_OK))    // errno
        .WillOnce(Return(2));         // count
    EXPECT_CALL(*messageParcelMock_, ReadString16())
        .WillOnce(Return(u"/data/burn/a.txt"))
        .WillOnce(Return(u"/data/burn/b.txt"));
    EXPECT_CALL(*messageParcelMock_, ReadBool()).WillOnce(Return(true));
    std::vector<std::string> fileList;
    bool hasMore = false;
    int32_t ret = proxy_->GetBurnFileList("/data/burn", 0, 2000, fileList, hasMore);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(fileList.size(), 2u);
    EXPECT_TRUE(hasMore);
}

HWTEST_F(StorageDaemonProxyTest, GetBurnFileList_RemoteError_002, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(IPC_FAILED));
    std::vector<std::string> fileList;
    bool hasMore = true;
    int32_t ret = proxy_->GetBurnFileList("/data/burn", 0, 2000, fileList, hasMore);
    EXPECT_EQ(ret, IPC_FAILED);
    EXPECT_FALSE(hasMore);
}

HWTEST_F(StorageDaemonProxyTest, GetBurnFileList_ErrnoNotOk_003, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    std::vector<std::string> fileList;
    bool hasMore = true;
    int32_t ret = proxy_->GetBurnFileList("/data/burn", 0, 2000, fileList, hasMore);
    EXPECT_EQ(ret, REMOTE_FAILED);
    EXPECT_FALSE(hasMore);
}

HWTEST_F(StorageDaemonProxyTest, GetBurnFileList_CountNegative_004, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32())
        .WillOnce(Return(ERR_OK))    // errno
        .WillOnce(Return(-1));        // count < 0
    std::vector<std::string> fileList;
    bool hasMore = true;
    int32_t ret = proxy_->GetBurnFileList("/data/burn", 0, 2000, fileList, hasMore);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_FALSE(hasMore);
}

HWTEST_F(StorageDaemonProxyTest, GetBurnFileList_CountTooLarge_005, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32())
        .WillOnce(Return(ERR_OK))     // errno
        .WillOnce(Return(5000));       // count > MAX_FILE_LIST_COUNT(3000)
    std::vector<std::string> fileList;
    bool hasMore = true;
    int32_t ret = proxy_->GetBurnFileList("/data/burn", 0, 2000, fileList, hasMore);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_FALSE(hasMore);
}

HWTEST_F(StorageDaemonProxyTest, GetBurnFileList_TokenFail_006, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    std::vector<std::string> fileList;
    bool hasMore = true;
    int32_t ret = proxy_->GetBurnFileList("/data/burn", 0, 2000, fileList, hasMore);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_FALSE(hasMore);
}

HWTEST_F(StorageDaemonProxyTest, GetBurnFileList_WriteFail_007, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    EXPECT_CALL(*messageParcelMock_, WriteInt32(_)).Times(0);
    std::vector<std::string> fileList;
    bool hasMore = true;
    int32_t ret = proxy_->GetBurnFileList("/data/burn", 0, 2000, fileList, hasMore);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_FALSE(hasMore);
}

// ===== GetDiskPowerCycleCount proxy tests =====

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerCycleCount_TokenFail_001, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    uint64_t count = 99;
    int32_t ret = proxy_->GetDiskPowerCycleCount("nvme0n1", count);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_EQ(count, 0ULL);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerCycleCount_WriteFail_002, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    uint64_t count = 99;
    int32_t ret = proxy_->GetDiskPowerCycleCount("nvme0n1", count);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_EQ(count, 0ULL);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerCycleCount_SendRequestFail_003, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(
                                StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_DISK_POWER_CYCLE_COUNT),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    uint64_t count = 99;
    int32_t ret = proxy_->GetDiskPowerCycleCount("nvme0n1", count);
    EXPECT_EQ(ret, IPC_FAILED);
    EXPECT_EQ(count, 0ULL);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerCycleCount_ReplyErr_004, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    uint64_t count = 99;
    int32_t ret = proxy_->GetDiskPowerCycleCount("nvme0n1", count);
    EXPECT_EQ(ret, REMOTE_FAILED);
    EXPECT_EQ(count, 0ULL);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerCycleCount_ReadUint64Fail_005, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadUint64(An<uint64_t &>())).WillOnce(Return(false));
    uint64_t count = 99;
    int32_t ret = proxy_->GetDiskPowerCycleCount("nvme0n1", count);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerCycleCount_Success_006, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadUint64(An<uint64_t &>()))
        .WillOnce(DoAll(SetArgReferee<0>(789ULL), Return(true)));
    uint64_t count = 0;
    int32_t ret = proxy_->GetDiskPowerCycleCount("nvme0n1", count);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(count, 789ULL);
}

// ===== GetDiskPowerOnHours proxy tests =====

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerOnHours_TokenFail_001, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(false));
    uint64_t hours = 99;
    int32_t ret = proxy_->GetDiskPowerOnHours("nvme0n1", hours);
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
    EXPECT_EQ(hours, 0ULL);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerOnHours_WriteFail_002, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(false));
    uint64_t hours = 99;
    int32_t ret = proxy_->GetDiskPowerOnHours("nvme0n1", hours);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
    EXPECT_EQ(hours, 0ULL);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerOnHours_SendRequestFail_003, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
                SendRequest(static_cast<uint32_t>(
                                StorageDaemon::IStorageDaemonIpcCode::ADDON_GET_DISK_POWER_ON_HOURS),
                            _, _, _))
        .WillOnce(Return(IPC_FAILED));
    uint64_t hours = 99;
    int32_t ret = proxy_->GetDiskPowerOnHours("nvme0n1", hours);
    EXPECT_EQ(ret, IPC_FAILED);
    EXPECT_EQ(hours, 0ULL);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerOnHours_ReplyErr_004, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(REMOTE_FAILED));
    uint64_t hours = 99;
    int32_t ret = proxy_->GetDiskPowerOnHours("nvme0n1", hours);
    EXPECT_EQ(ret, REMOTE_FAILED);
    EXPECT_EQ(hours, 0ULL);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerOnHours_ReadUint64Fail_005, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadUint64(An<uint64_t &>())).WillOnce(Return(false));
    uint64_t hours = 99;
    int32_t ret = proxy_->GetDiskPowerOnHours("nvme0n1", hours);
    EXPECT_EQ(ret, ERR_INVALID_DATA);
}

HWTEST_F(StorageDaemonProxyTest, GetDiskPowerOnHours_Success_006, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadUint64(An<uint64_t &>()))
        .WillOnce(DoAll(SetArgReferee<0>(999ULL), Return(true)));
    uint64_t hours = 0;
    int32_t ret = proxy_->GetDiskPowerOnHours("nvme0n1", hours);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_EQ(hours, 999ULL);
}

/**
 * @tc.name: SendRequestToDaemon_RemoteNull_001
 * @tc.desc: SendRequestToDaemon: Remote() returns nullptr, returns ERR_TRANSACTION_FAILED.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SendRequestToDaemon_RemoteNull_001, TestSize.Level0)
{
    sptr<IRemoteObject> nullRemote;
    auto nullProxy = std::make_unique<StorageDaemon::StorageDaemonProxy>(nullRemote);

    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));

    int32_t ret = nullProxy->Erase("/dev/block/sda");
    EXPECT_EQ(ret, ERR_TRANSACTION_FAILED);
}

/**
 * @tc.name: SendRequestToDaemon_SendRequestFail_002
 * @tc.desc: SendRequestToDaemon: remote is valid, SendRequest returns non-ERR_OK, error is propagated.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SendRequestToDaemon_SendRequestFail_002, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(IPC_FAILED));

    int32_t ret = proxy_->Erase("/dev/block/sda");
    EXPECT_EQ(ret, IPC_FAILED);
}

/**
 * @tc.name: SendRequestToDaemon_SendRequestSuccess_003
 * @tc.desc: SendRequestToDaemon: remote is valid, SendRequest returns ERR_OK, reply result is ERR_OK.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SendRequestToDaemon_SendRequestSuccess_003, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_, SendRequest(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));

    int32_t ret = proxy_->Erase("/dev/block/sda");
    EXPECT_EQ(ret, ERR_OK);
}

/**
 * @tc.name: SendRequestToDaemon_ForwardIpcCode_004
 * @tc.desc: SendRequestToDaemon: verifies the IPC code is forwarded to remote->SendRequest correctly.
 * @tc.type: FUNC
 */
HWTEST_F(StorageDaemonProxyTest, SendRequestToDaemon_ForwardIpcCode_004, TestSize.Level0)
{
    EXPECT_CALL(*messageParcelMock_, WriteInterfaceToken(_)).WillOnce(Return(true));
    EXPECT_CALL(*messageParcelMock_, WriteString16(_)).WillOnce(Return(true));
    EXPECT_CALL(*remote_,
        SendRequest(static_cast<uint32_t>(StorageDaemon::IStorageDaemonIpcCode::ADDON_ERASE), _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(*messageParcelMock_, ReadInt32()).WillOnce(Return(ERR_OK));

    int32_t ret = proxy_->Erase("/dev/block/sda");
    EXPECT_EQ(ret, ERR_OK);
}

} // namespace DiskManager
} // namespace OHOS
