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
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <fstream>
#include <sstream>
#include <ipc_object_stub.h>

#include "disk_manager_errno.h"
#include "mock_system_ability_manager.h"
#include "storage_daemon_adapter.h"
#include "storage_daemon_mock.h"

namespace OHOS {
namespace DiskManager {

using namespace testing;
using namespace testing::ext;

namespace {
constexpr const char *DFX_AUDIT_FILE = "/data/log/hiaudit/disk_manager/disk_manager_audit.csv";
constexpr const char16_t *UNRELATED_DESCRIPTOR = u"OHOS.Unrelated.ForTest";

void EnsureDfxAuditDir()
{
    if (access("/data/log", F_OK) != 0) {
        mkdir("/data/log", S_IRWXU | S_IRWXG | S_IXOTH);
    }
    if (access("/data/log/hiaudit", F_OK) != 0) {
        mkdir("/data/log/hiaudit", S_IRWXU | S_IRWXG | S_IXOTH);
    }
    if (access("/data/log/hiaudit/disk_manager/", F_OK) != 0) {
        mkdir("/data/log/hiaudit/disk_manager/", S_IRWXU | S_IRWXG | S_IXOTH);
    }
}

int64_t GetAuditFileSize()
{
    std::ifstream ifs(DFX_AUDIT_FILE, std::ios::ate);
    if (!ifs.is_open()) {
        return 0;
    }
    return static_cast<int64_t>(ifs.tellg());
}

std::string ReadAuditSince(int64_t offset)
{
    std::ifstream ifs(DFX_AUDIT_FILE);
    if (!ifs.is_open()) {
        return "";
    }
    ifs.seekg(offset, std::ios::beg);
    std::stringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}
} // namespace

/*
 * samgr mock 注入 fixture：SetUp 注入 ISystemAbilityBase::sab（链接期符号替换，
 * 机制见 testing-guide.md Mock 层说明），TearDown 还原为空。
 * error-path 冒烟用例默认命中 GetSystemAbility 空返回；需要其他失败成因的
 * 用例按需覆盖 ON_CALL（如 Connect_SamNull_001 覆盖 samgr 空场景）。
 */
class StorageDaemonAdapterTest : public testing::Test {
public:
    void SetUp() override
    {
        auto &adapter = StorageDaemonAdapter::GetInstance();
        adapter.ResetSdProxy();
        adapter.deathRecipient_ = nullptr;
        saMock_ = std::make_shared<SystemAbilityMock>();
        ISystemAbilityBase::sab = saMock_;
        samMock_ = sptr(new SystemAbilityManagerMock());
        mockRemote_ = new StorageDaemonMock();
        testing::Mock::AllowLeak(mockRemote_.GetRefPtr());
        // 本地 stub 的 AddDeathRecipient 恒 false（IPCObjectStub 不支持死亡监听），
        // 成功路径用例默认放行为 true，失败路径用例按需覆盖。
        ON_CALL(*mockRemote_, AddDeathRecipient(An<const sptr<IRemoteObject::DeathRecipient> &>()))
            .WillByDefault(Return(true));
        ON_CALL(*saMock_, GetSystemAbilityManager()).WillByDefault(Return(samMock_));
    }

    void TearDown() override
    {
        auto &adapter = StorageDaemonAdapter::GetInstance();
        adapter.ResetSdProxy();
        adapter.deathRecipient_ = nullptr;
        ISystemAbilityBase::sab = nullptr;
    }

protected:
    std::shared_ptr<SystemAbilityMock> saMock_;
    sptr<SystemAbilityManagerMock> samMock_;
    sptr<StorageDaemonMock> mockRemote_;
};

/**
 * @tc.name: Connect_ErrorPath_001
 * @tc.desc: samgr 查询返回空对象时 Connect 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Connect_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Connect(), E_OK);
}

/**
 * @tc.name: Connect_ErrorPath_002
 * @tc.desc: 连续两次 Connect 失败均返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Connect_ErrorPath_002, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Connect(), E_OK);
    EXPECT_NE(adapter.Connect(), E_OK);
}

/**
 * @tc.name: Connect_SamNull_001
 * @tc.desc: samgr 代理为空时 Connect 返回 E_SA_IS_NULLPTR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Connect_SamNull_001, TestSize.Level0)
{
    ON_CALL(*saMock_, GetSystemAbilityManager()).WillByDefault(Return(nullptr));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.Connect(), E_SA_IS_NULLPTR);
    EXPECT_EQ(adapter.storageDaemon_, nullptr);
}

/**
 * @tc.name: Connect_RemoteObjectNull_002
 * @tc.desc: GetSystemAbility 返回空对象时 Connect 返回 E_REMOTE_IS_NULLPTR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Connect_RemoteObjectNull_002, TestSize.Level0)
{
    ON_CALL(*samMock_, GetSystemAbility(An<int32_t>())).WillByDefault(Return(nullptr));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.Connect(), E_REMOTE_IS_NULLPTR);
    EXPECT_EQ(adapter.storageDaemon_, nullptr);
}

/**
 * @tc.name: Connect_PublishSuccess_003
 * @tc.desc: GetSystemAbility 返回本地 IStorageDaemon stub 时 Connect 发布代理与死亡监听。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Connect_PublishSuccess_003, TestSize.Level0)
{
    ON_CALL(*samMock_, GetSystemAbility(An<int32_t>())).WillByDefault(Return(mockRemote_->AsObject()));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.Connect(), E_OK);
    EXPECT_NE(adapter.storageDaemon_, nullptr);
    EXPECT_NE(adapter.deathRecipient_, nullptr);
}

/**
 * @tc.name: Connect_RaceLoserCleanup_004
 * @tc.desc: 锁外建连期间其他线程已发布代理时，败者不覆盖已发布状态并清理自身 recipient。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Connect_RaceLoserCleanup_004, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    sptr<StorageDaemonMock> winnerRemote(new StorageDaemonMock());
    sptr<StorageDaemonMock> loserRemote = mockRemote_;
    sptr<IRemoteObject::DeathRecipient> winnerRecipient = new SdDeathRecipient();
    ON_CALL(*samMock_, GetSystemAbility(An<int32_t>()))
        .WillByDefault(InvokeWithoutArgs([&adapter, winnerRemote, winnerRecipient, loserRemote]() {
            // 模拟并发窗口：败者锁外建连期间，胜者用另一代理对象完成发布
            adapter.storageDaemon_ = winnerRemote;
            adapter.deathRecipient_ = winnerRecipient;
            return loserRemote->AsObject();
        }));
    EXPECT_EQ(adapter.Connect(), E_OK);
    EXPECT_EQ(adapter.storageDaemon_.GetRefPtr(), winnerRemote.GetRefPtr());
    EXPECT_EQ(adapter.deathRecipient_.GetRefPtr(), winnerRecipient.GetRefPtr());
}

/**
 * @tc.name: Connect_IfaceCastMismatch_005
 * @tc.desc: GetSystemAbility 返回 descriptor 不匹配的本地对象时 Connect 返回 E_SERVICE_IS_NULLPTR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Connect_IfaceCastMismatch_005, TestSize.Level0)
{
    ON_CALL(*samMock_, GetSystemAbility(An<int32_t>()))
        .WillByDefault(Return(sptr<IRemoteObject>(new IPCObjectStub(UNRELATED_DESCRIPTOR))));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.Connect(), E_SERVICE_IS_NULLPTR);
    EXPECT_EQ(adapter.storageDaemon_, nullptr);
}

/**
 * @tc.name: Connect_AddRecipientFailed_006
 * @tc.desc: AddDeathRecipient 失败（如远端恰已死亡）时 Connect 不发布死代理，返回失败待重连。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Connect_AddRecipientFailed_006, TestSize.Level0)
{
    ON_CALL(*samMock_, GetSystemAbility(An<int32_t>())).WillByDefault(Return(mockRemote_->AsObject()));
    ON_CALL(*mockRemote_, AddDeathRecipient(An<const sptr<IRemoteObject::DeathRecipient> &>()))
        .WillByDefault(Return(false));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.Connect(), E_ADD_DEATH_RECIPIENT_FAILED);
    EXPECT_EQ(adapter.storageDaemon_, nullptr);
    EXPECT_EQ(adapter.deathRecipient_, nullptr);
}

/**
 * @tc.name: EnsureProxyReady_ErrorPath_001
 * @tc.desc: 建连失败时 EnsureProxyReady 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, EnsureProxyReady_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    sptr<StorageDaemon::IStorageDaemon> proxy;
    EXPECT_NE(adapter.EnsureProxyReady(proxy), E_OK);
}

/**
 * @tc.name: EnsureProxyReady_ErrorPath_002
 * @tc.desc: storageDaemon 置空时 EnsureProxyReady 重建连失败返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, EnsureProxyReady_ErrorPath_002, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.storageDaemon_ = nullptr;
    sptr<StorageDaemon::IStorageDaemon> proxy;
    EXPECT_NE(adapter.EnsureProxyReady(proxy), E_OK);
}

/**
 * @tc.name: ResetSdProxy_Success_001
 * @tc.desc: 空代理状态下 ResetSdProxy 返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, ResetSdProxy_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.ResetSdProxy(), E_OK);
}

/**
 * @tc.name: ResetSdProxy_Nullptr_002
 * @tc.desc: 连续 ResetSdProxy 幂等返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, ResetSdProxy_Nullptr_002, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.ResetSdProxy(), E_OK);
    EXPECT_EQ(adapter.ResetSdProxy(), E_OK);
}

/**
 * @tc.name: QueryUsbIsInUse_ErrorPath_001
 * @tc.desc: 代理未就绪时 QueryUsbIsInUse 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, QueryUsbIsInUse_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    bool isInUse = false;
    EXPECT_NE(adapter.QueryUsbIsInUse("/dev/block/sda", isInUse), E_OK);
}

/**
 * @tc.name: CreateBlockDeviceNode_ErrorPath_001
 * @tc.desc: 代理未就绪时 CreateBlockDeviceNode 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, CreateBlockDeviceNode_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.CreateBlockDeviceNode("/dev/block/sda", 0600, 8, 1), E_OK);
}

/**
 * @tc.name: DestroyBlockDeviceNode_ErrorPath_001
 * @tc.desc: 代理未就绪时 DestroyBlockDeviceNode 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, DestroyBlockDeviceNode_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.DestroyBlockDeviceNode("/dev/block/sda"), E_OK);
}

/**
 * @tc.name: ReadPartitionTable_ErrorPath_001
 * @tc.desc: 代理未就绪时 ReadPartitionTable 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, ReadPartitionTable_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string output;
    int32_t maxVolume = 0;
    EXPECT_NE(adapter.ReadPartitionTable("/dev/block/sda", output, maxVolume), E_OK);
}

/**
 * @tc.name: QueryCDStatus_ErrorPath_001
 * @tc.desc: 代理未就绪时 QueryCDStatus 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, QueryCDStatus_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t status = 0;
    EXPECT_NE(adapter.QueryCDStatus("/dev/sr0", status), E_OK);
}

/**
 * @tc.name: Mount_ErrorPath_001
 * @tc.desc: 代理未就绪时 Mount 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Mount_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Mount("/dev/block/sda1", "/mnt/data", "ext4", 0, ""), E_OK);
}

/**
 * @tc.name: Unmount_ErrorPath_001
 * @tc.desc: 代理未就绪时 Unmount 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Unmount_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Unmount("/mnt/data", "ext4", false), E_OK);
}

/**
 * @tc.name: FormatVolume_ErrorPath_001
 * @tc.desc: 代理未就绪时 FormatVolume 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, FormatVolume_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.FormatVolume("/dev/block/sda1", "ext4", "/dev/disk", "gpt", 1), E_OK);
}

/**
 * @tc.name: Check_ErrorPath_001
 * @tc.desc: 代理未就绪时 Check 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Check_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Check("/dev/block/sda1", "ext4", false), E_OK);
}

/**
 * @tc.name: Repair_ErrorPath_001
 * @tc.desc: 代理未就绪时 Repair 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Repair_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Repair("/dev/block/sda1", "ext4"), E_OK);
}

/**
 * @tc.name: SetLabel_ErrorPath_001
 * @tc.desc: 代理未就绪时 SetLabel 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, SetLabel_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.SetLabel("/dev/block/sda1", "ext4", "mylabel"), E_OK);
}

/**
 * @tc.name: ReadMetadata_ErrorPath_001
 * @tc.desc: 代理未就绪时 ReadMetadata 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, ReadMetadata_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string uuid, type, label;
    EXPECT_NE(adapter.ReadMetadata("/dev/block/sda1", uuid, type, label), E_OK);
}

/**
 * @tc.name: GetCapacity_ErrorPath_001
 * @tc.desc: 代理未就绪时 GetCapacity 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, GetCapacity_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int64_t totalSize = 0;
    int64_t freeSize = 0;
    EXPECT_NE(adapter.GetCapacity("/mnt/data", totalSize, freeSize), E_OK);
}

/**
 * @tc.name: MountFuseDevice_ErrorPath_001
 * @tc.desc: 代理未就绪时 MountFuseDevice 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, MountFuseDevice_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t fuseFd = -1;
    EXPECT_NE(adapter.MountFuseDevice("/mnt/fuse", fuseFd), E_OK);
}

/**
 * @tc.name: Partition_ErrorPath_001
 * @tc.desc: 代理未就绪时 Partition 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Partition_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Partition("/dev/block/sda", "gpt"), E_OK);
}

/**
 * @tc.name: GetBlockInfoByType2Param_ErrorPath_001
 * @tc.desc: 代理未就绪时 GetBlockInfoByType（两参）返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, GetBlockInfoByType2Param_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string blockInfos;
    EXPECT_NE(adapter.GetBlockInfoByType("usb", blockInfos, ""), E_OK);
}

/**
 * @tc.name: GetBlockInfoByType3Param_ErrorPath_001
 * @tc.desc: 代理未就绪时 GetBlockInfoByType（三参）返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, GetBlockInfoByType3Param_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string blockInfos;
    EXPECT_NE(adapter.GetBlockInfoByType("usb", blockInfos, "disk-1"), E_OK);
}

/**
 * @tc.name: GetPartitionTableInfo_ErrorPath_001
 * @tc.desc: 代理未就绪时 GetPartitionTableInfo 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, GetPartitionTableInfo_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string execRet;
    EXPECT_NE(adapter.GetPartitionTableInfo("/dev/block/sda", execRet), E_OK);
}

/**
 * @tc.name: CreatePartition_ErrorPath_001
 * @tc.desc: 代理未就绪时 CreatePartition 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, CreatePartition_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.CreatePartition("/dev/block/sda", 1, 2048, 500000, "0700"), E_OK);
}

/**
 * @tc.name: DeletePartition_ErrorPath_001
 * @tc.desc: 代理未就绪时 DeletePartition 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, DeletePartition_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.DeletePartition("/dev/block/sda", "sda", 1), E_OK);
}

/**
 * @tc.name: FormatPartition_ErrorPath_001
 * @tc.desc: 代理未就绪时 FormatPartition 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, FormatPartition_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::vector<std::string> cmd{};
    EXPECT_NE(adapter.FormatPartition("/dev/block/sda1", "ext4", "volume1", cmd, false), E_OK);
}

/**
 * @tc.name: Erase_ErrorPath_001
 * @tc.desc: 代理未就绪时 Erase 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Erase_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Erase("/dev/block/sda"), E_OK);
}

/**
 * @tc.name: Eject_ErrorPath_001
 * @tc.desc: 代理未就绪时 Eject 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Eject_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Eject("disk-1"), E_OK);
}

/**
 * @tc.name: CreateIsoImage_ErrorPath_001
 * @tc.desc: 代理未就绪时 CreateIsoImage 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, CreateIsoImage_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.CreateIsoImage("/dev/sr0", "/tmp/image.iso", "udf", "/mnt/cdrom"), E_OK);
}

/**
 * @tc.name: Burn_ErrorPath_001
 * @tc.desc: 代理未就绪时 Burn 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Burn_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.Burn("/dev/sr0", "-speed=4", "udf"), E_OK);
}

/**
 * @tc.name: GetVolumeOpProcess_ErrorPath_001
 * @tc.desc: 代理未就绪时 GetVolumeOpProcess 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, GetVolumeOpProcess_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t progressPct = 0;
    EXPECT_NE(adapter.GetVolumeOpProcess("vol-1", progressPct), E_OK);
}

/**
 * @tc.name: GetDiskSize_ErrorPath_001
 * @tc.desc: 代理未就绪时 GetDiskSize 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, GetDiskSize_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    uint64_t size = 0;
    EXPECT_NE(adapter.GetDiskSize("sda", size), E_OK);
}

/**
 * @tc.name: ExecuteCommand_ErrorPath_001
 * @tc.desc: 代理未就绪时 ExecuteCommand 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, ExecuteCommand_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_NE(adapter.ExecuteCommand({"cryptsetup", "open", "/dev/block/sda1", "mapper0"}, execRet, output), E_OK);
}

class StorageDaemonAdapterProxyTest : public testing::Test {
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
    }

    void TearDown() override
    {
        auto &adapter = StorageDaemonAdapter::GetInstance();
        adapter.ResetSdProxy();
        adapter.deathRecipient_ = nullptr;
    }

    sptr<StorageDaemonMock> mockRemote_;
};

/**
 * @tc.name: EnsureProxyReady_Success_001
 * @tc.desc: 代理已就绪时 EnsureProxyReady 返回缓存代理副本。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, EnsureProxyReady_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    sptr<StorageDaemon::IStorageDaemon> proxy;
    EXPECT_EQ(adapter.EnsureProxyReady(proxy), E_OK);
    EXPECT_NE(proxy, nullptr);
}

/**
 * @tc.name: Connect_AlreadyConnected_001
 * @tc.desc: 代理已就绪时 Connect 命中缓存返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Connect_AlreadyConnected_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.Connect(), E_OK);
}

/**
 * @tc.name: ResetSdProxy_WithMock_001
 * @tc.desc: 持有代理与死亡监听时 ResetSdProxy 移除监听并清空代理。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, ResetSdProxy_WithMock_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.ResetSdProxy(), E_OK);
    EXPECT_EQ(adapter.storageDaemon_, nullptr);
}

/**
 * @tc.name: ResetSdProxy_NullRecipient_002
 * @tc.desc: recipient 为空时 ResetSdProxy 跳过移除直接清空。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, ResetSdProxy_NullRecipient_002, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.deathRecipient_ = nullptr;
    EXPECT_EQ(adapter.ResetSdProxy(), E_OK);
    EXPECT_EQ(adapter.storageDaemon_, nullptr);
    EXPECT_EQ(adapter.deathRecipient_, nullptr);
}

/**
 * @tc.name: EnsureProxyReady_NullAfterReset_001
 * @tc.desc: Reset 后代理为空时 EnsureProxyReady 走重建连。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, EnsureProxyReady_NullAfterReset_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.ResetSdProxy();
    adapter.storageDaemon_ = nullptr;
    sptr<StorageDaemon::IStorageDaemon> proxy;
    EXPECT_NE(adapter.EnsureProxyReady(proxy), E_OK);
}

/**
 * @tc.name: QueryUsbIsInUse_Success_001
 * @tc.desc: 代理就绪时 QueryUsbIsInUse 转发并回填占用状态。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, QueryUsbIsInUse_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    bool isInUse = false;
    EXPECT_CALL(*mockRemote_, QueryUsbIsInUse(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(true), Return(E_OK)));
    EXPECT_EQ(adapter.QueryUsbIsInUse("/dev/block/sda", isInUse), E_OK);
    EXPECT_TRUE(isInUse);
}

/**
 * @tc.name: CreateBlockDeviceNode_Success_001
 * @tc.desc: 代理就绪时 CreateBlockDeviceNode 转发建节点请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, CreateBlockDeviceNode_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, CreateBlockDeviceNode(_, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.CreateBlockDeviceNode("/dev/block/sda", 0600, 8, 1), E_OK);
}

/**
 * @tc.name: DestroyBlockDeviceNode_Success_001
 * @tc.desc: 代理就绪时 DestroyBlockDeviceNode 转发销毁节点请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, DestroyBlockDeviceNode_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, DestroyBlockDeviceNode(_)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.DestroyBlockDeviceNode("/dev/block/sda"), E_OK);
}

/**
 * @tc.name: ReadPartitionTable_Success_001
 * @tc.desc: 代理就绪时 ReadPartitionTable 转发并回填分区表信息。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, ReadPartitionTable_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string output;
    int32_t maxVolume = 0;
    EXPECT_CALL(*mockRemote_, ReadPartitionTable(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("partition-data"), SetArgReferee<2>(4), Return(E_OK)));
    EXPECT_EQ(adapter.ReadPartitionTable("/dev/block/sda", output, maxVolume), E_OK);
    EXPECT_EQ(output, "partition-data");
    EXPECT_EQ(maxVolume, 4);
}

/**
 * @tc.name: QueryCDStatus_Success_001
 * @tc.desc: 代理就绪时 QueryCDStatus 转发并回填光驱状态。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, QueryCDStatus_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t status = 0;
    EXPECT_CALL(*mockRemote_, QueryCDStatus(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(1), Return(E_OK)));
    EXPECT_EQ(adapter.QueryCDStatus("/dev/sr0", status), E_OK);
    EXPECT_EQ(status, 1);
}

/**
 * @tc.name: Mount_Success_001
 * @tc.desc: 代理就绪时 Mount 转发挂载请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Mount_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, Mount(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.Mount("/dev/block/sda1", "/mnt/data", "ext4", 0, ""), E_OK);
}

/**
 * @tc.name: Unmount_Success_001
 * @tc.desc: 代理就绪时 Unmount 转发卸载请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Unmount_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, Unmount(_, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.Unmount("/mnt/data", "ext4", false), E_OK);
}

/**
 * @tc.name: FormatVolume_Success_001
 * @tc.desc: 代理就绪时 FormatVolume 转发格式化请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, FormatVolume_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, FormatVolume(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.FormatVolume("/dev/block/sda1", "ext4", "/dev/disk", "gpt", 1), E_OK);
}

/**
 * @tc.name: Check_Success_001
 * @tc.desc: 代理就绪时 Check 转发文件系统检查请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Check_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, Check(_, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.Check("/dev/block/sda1", "ext4", false), E_OK);
}

/**
 * @tc.name: Repair_Success_001
 * @tc.desc: 代理就绪时 Repair 转发修复请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Repair_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, Repair(_, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.Repair("/dev/block/sda1", "ext4"), E_OK);
}

/**
 * @tc.name: SetLabel_Success_001
 * @tc.desc: 代理就绪时 SetLabel 转发卷标签设置请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, SetLabel_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, SetLabel(_, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.SetLabel("/dev/block/sda1", "ext4", "mylabel"), E_OK);
}

/**
 * @tc.name: ReadMetadata_Success_001
 * @tc.desc: 代理就绪时 ReadMetadata 转发并回填元数据。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, ReadMetadata_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string uuid, type, label;
    EXPECT_CALL(*mockRemote_, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-1234"), SetArgReferee<2>("ext4"), SetArgReferee<3>("mylabel"),
                        Return(E_OK)));
    EXPECT_EQ(adapter.ReadMetadata("/dev/block/sda1", uuid, type, label), E_OK);
    EXPECT_EQ(uuid, "uuid-1234");
    EXPECT_EQ(type, "ext4");
    EXPECT_EQ(label, "mylabel");
}

/**
 * @tc.name: GetCapacity_Success_001
 * @tc.desc: 代理就绪时 GetCapacity 转发并回填容量信息。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, GetCapacity_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int64_t totalSize = 0;
    int64_t freeSize = 0;
    EXPECT_CALL(*mockRemote_, GetCapacity(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(1024 * 1024), SetArgReferee<2>(128 * 1024), Return(E_OK)));
    EXPECT_EQ(adapter.GetCapacity("/mnt/data", totalSize, freeSize), E_OK);
    EXPECT_EQ(totalSize, 1024 * 1024);
    EXPECT_EQ(freeSize, 128 * 1024);
}

/**
 * @tc.name: MountFuseDevice_Success_001
 * @tc.desc: 代理就绪时 MountFuseDevice 转发并回填 FUSE fd。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, MountFuseDevice_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t fuseFd = -1;
    EXPECT_CALL(*mockRemote_, MountFuseDevice(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(42), Return(E_OK)));
    EXPECT_EQ(adapter.MountFuseDevice("/mnt/fuse", fuseFd), E_OK);
    EXPECT_EQ(fuseFd, 42);
}

/**
 * @tc.name: Partition_Success_001
 * @tc.desc: 代理就绪时 Partition 转发分区请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Partition_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, Partition(_, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.Partition("/dev/block/sda", "gpt"), E_OK);
}

/**
 * @tc.name: GetBlockInfoByType2Param_Success_001
 * @tc.desc: 代理就绪时 GetBlockInfoByType（两参）转发。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, GetBlockInfoByType2Param_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string blockInfos;
    EXPECT_CALL(*mockRemote_, GetBlockInfoByType(_, _, _))
        .WillOnce(DoAll(SetArgReferee<2>("block-info-data"), Return(E_OK)));
    EXPECT_EQ(adapter.GetBlockInfoByType("usb", blockInfos, ""), E_OK);
    EXPECT_EQ(blockInfos, "block-info-data");
}

/**
 * @tc.name: GetBlockInfoByType3Param_Success_001
 * @tc.desc: 代理就绪时 GetBlockInfoByType（三参）转发。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, GetBlockInfoByType3Param_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string blockInfos;
    EXPECT_CALL(*mockRemote_, GetBlockInfoByType(_, _, _))
        .WillOnce(DoAll(SetArgReferee<2>("block-info-data2"), Return(E_OK)));
    EXPECT_EQ(adapter.GetBlockInfoByType("usb", blockInfos, "disk-1"), E_OK);
    EXPECT_EQ(blockInfos, "block-info-data2");
}

/**
 * @tc.name: GetPartitionTableInfo_Success_001
 * @tc.desc: 代理就绪时 GetPartitionTableInfo 转发并返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, GetPartitionTableInfo_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::string execRet;
    EXPECT_CALL(*mockRemote_, GetPartitionTableInfo(_, _))
        .WillOnce(DoAll(SetArgReferee<1>("table-data"), Return(E_OK)));
    EXPECT_EQ(adapter.GetPartitionTableInfo("/dev/block/sda", execRet), E_OK);
    EXPECT_EQ(execRet, "table-data");
}

/**
 * @tc.name: CreatePartition_Success_001
 * @tc.desc: 代理就绪时 CreatePartition 转发建分区请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, CreatePartition_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, CreatePartition(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.CreatePartition("/dev/block/sda", 1, 2048, 500000, "0700"), E_OK);
}

/**
 * @tc.name: DeletePartition_Success_001
 * @tc.desc: 代理就绪时 DeletePartition 转发删分区请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, DeletePartition_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, DeletePartitionInfo(_, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.DeletePartition("/dev/block/sda", "sda", 1), E_OK);
}

/**
 * @tc.name: FormatPartition_Success_001
 * @tc.desc: 代理就绪时 FormatPartition 转发格式化分区请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, FormatPartition_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::vector<std::string> cmd{};
    EXPECT_CALL(*mockRemote_, FormatPartition(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.FormatPartition("/dev/block/sda1", "ext4", "volume1", cmd, false), E_OK);
}

/**
 * @tc.name: Erase_Success_001
 * @tc.desc: 代理就绪时 Erase 转发擦除请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Erase_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, Erase(_)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.Erase("/dev/block/sda"), E_OK);
}

/**
 * @tc.name: Eject_Success_001
 * @tc.desc: 代理就绪时 Eject 转发弹出请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Eject_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, Eject(_)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.Eject("disk-1"), E_OK);
}

/**
 * @tc.name: CreateIsoImage_Success_001
 * @tc.desc: 代理就绪时 CreateIsoImage 转发创建镜像请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, CreateIsoImage_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, CreateIsoImage(_, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.CreateIsoImage("/dev/sr0", "/tmp/image.iso", "udf", "/mnt/cdrom"), E_OK);
}

/**
 * @tc.name: Burn_Success_001
 * @tc.desc: 代理就绪时 Burn 转发刻录请求。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, Burn_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, Burn(_, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(adapter.Burn("/dev/sr0", "-speed=4", "udf"), E_OK);
}

/**
 * @tc.name: GetVolumeOpProcess_Success_001
 * @tc.desc: 代理就绪时 GetVolumeOpProcess 转发并回填进度。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, GetVolumeOpProcess_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t progressPct = 0;
    EXPECT_CALL(*mockRemote_, GetVolumeOpProcess(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(50), Return(E_OK)));
    EXPECT_EQ(adapter.GetVolumeOpProcess("vol-1", progressPct), E_OK);
    EXPECT_EQ(progressPct, 50);
}

/**
 * @tc.name: SdDeathRecipient_OnRemoteDied_001
 * @tc.desc: storage_daemon 死亡回调触发 ResetSdProxy 清空代理。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, SdDeathRecipient_OnRemoteDied_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    SdDeathRecipient recipient;
    wptr<IRemoteObject> weakObj(mockRemote_->AsObject());
    recipient.OnRemoteDied(weakObj);
    EXPECT_EQ(adapter.storageDaemon_, nullptr);
}

/**
 * @tc.name: GetDiskSize_Success_001
 * @tc.desc: 代理就绪时 GetDiskSize 转发并回填磁盘容量。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, GetDiskSize_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    uint64_t size = 0;
    EXPECT_CALL(*mockRemote_, GetDiskSize(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(10ULL * 1024 * 1024), Return(E_OK)));
    EXPECT_EQ(adapter.GetDiskSize("sda", size), E_OK);
    EXPECT_EQ(size, 10ULL * 1024 * 1024);
}

/**
 * @tc.name: ExecuteCommand_Success_001
 * @tc.desc: 代理就绪时 ExecuteCommand 透传命令并返回 E_OK。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, ExecuteCommand_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::vector<std::string> inputCmd = {"cryptsetup", "open", "--type", "luks", "/dev/block/sda1", "mapper0"};
    std::vector<std::string> capturedCmd;
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_CALL(*mockRemote_, ExecuteCommand(_, _, _)).WillOnce(DoAll(SaveArg<0>(&capturedCmd), Return(E_OK)));
    EXPECT_EQ(adapter.ExecuteCommand(inputCmd, execRet, output), E_OK);
    EXPECT_EQ(capturedCmd, inputCmd);
}

/**
 * @tc.name: ExecuteCommand_ErrorReturn_001
 * @tc.desc: daemon IPC 返回失败时 ExecuteCommand 返回 DISK_MGR_ERR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, ExecuteCommand_ErrorReturn_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_CALL(*mockRemote_, ExecuteCommand(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(adapter.ExecuteCommand({"cryptsetup", "open", "/dev/block/sda1", "mapper0"}, execRet, output),
              DISK_MGR_ERR);
}

/**
 * @tc.name: ExecuteCommand_ExecRetFailed_002
 * @tc.desc: daemon IPC 成功但命令执行失败（execRet 非 E_OK）时返回 DISK_MGR_ERR。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, ExecuteCommand_ExecRetFailed_002, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    int32_t execRet = 0;
    std::vector<std::string> output;
    EXPECT_CALL(*mockRemote_, ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(E_NON_EXIST), Return(E_OK)));
    EXPECT_EQ(adapter.ExecuteCommand({"cryptsetup", "open", "/dev/block/sda1", "mapper0"}, execRet, output),
              DISK_MGR_ERR);
    EXPECT_EQ(execRet, E_NON_EXIST);
}

/**
 * @tc.name: CreateDmLinear_Success_001
 * @tc.desc: 代理就绪时 CreateDmLinear 转发并回填 dm 设备号。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, CreateDmLinear_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    uint64_t dmDev = 0;
    EXPECT_CALL(*mockRemote_, CreateDmLinear(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<3>(makedev(253, 13)), Return(E_OK)));
    EXPECT_EQ(adapter.CreateDmLinear("/dev/block/test", 0, 1000, dmDev), E_OK);
    EXPECT_EQ(dmDev, static_cast<uint64_t>(makedev(253, 13)));
}

/**
 * @tc.name: CreateDmLinear_ErrorPath_001
 * @tc.desc: 代理未就绪时 CreateDmLinear 返回连接错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, CreateDmLinear_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    uint64_t dmDev = 0;
    EXPECT_NE(adapter.CreateDmLinear("/dev/block/sda1", 0, 1000, dmDev), E_OK);
}

/**
 * @tc.name: Erase_ProxyNotReadyDfx_001
 * @tc.desc: 代理未就绪时 Erase 失败并写入 DFX 审计日志。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Erase_ProxyNotReadyDfx_001, TestSize.Level0)
{
    EnsureDfxAuditDir();
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.storageDaemon_ = nullptr;
    const int64_t offset = GetAuditFileSize();
    EXPECT_NE(adapter.Erase("/dev/block/disk-11-0"), E_OK);
    const std::string tail = ReadAuditSince(offset);
    EXPECT_NE(tail.find("StorageDaemonAdapter::Erase"), std::string::npos);
}

/**
 * @tc.name: Eject_ProxyNotReadyDfx_001
 * @tc.desc: 代理未就绪时 Eject 失败并写入 DFX 审计日志。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Eject_ProxyNotReadyDfx_001, TestSize.Level0)
{
    EnsureDfxAuditDir();
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.storageDaemon_ = nullptr;
    const int64_t offset = GetAuditFileSize();
    EXPECT_NE(adapter.Eject("sr0"), E_OK);
    const std::string tail = ReadAuditSince(offset);
    EXPECT_NE(tail.find("StorageDaemonAdapter::Eject"), std::string::npos);
}

/**
 * @tc.name: CreateIsoImage_ProxyNotReadyDfx_001
 * @tc.desc: 代理未就绪时 CreateIsoImage 失败并写入 DFX 审计日志。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, CreateIsoImage_ProxyNotReadyDfx_001, TestSize.Level0)
{
    EnsureDfxAuditDir();
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.storageDaemon_ = nullptr;
    const int64_t offset = GetAuditFileSize();
    EXPECT_NE(adapter.CreateIsoImage("/dev/block/disk-11-0", "/data/iso.img", "udf", "/mnt/udf"), E_OK);
    const std::string tail = ReadAuditSince(offset);
    EXPECT_NE(tail.find("StorageDaemonAdapter::CreateIsoImage"), std::string::npos);
}

/**
 * @tc.name: Burn_ProxyNotReadyDfx_001
 * @tc.desc: 代理未就绪时 Burn 失败并写入 DFX 审计日志。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterTest, Burn_ProxyNotReadyDfx_001, TestSize.Level0)
{
    EnsureDfxAuditDir();
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.storageDaemon_ = nullptr;
    const int64_t offset = GetAuditFileSize();
    EXPECT_NE(adapter.Burn("/dev/block/disk-11-0", "{}", "udf"), E_OK);
    const std::string tail = ReadAuditSince(offset);
    EXPECT_NE(tail.find("StorageDaemonAdapter::Burn"), std::string::npos);
    EXPECT_NE(adapter.Burn("/dev/block/disk-9-0", "dao", "udf"), E_OK);
    const std::string tail2 = ReadAuditSince(offset);
    EXPECT_NE(tail2.find("StorageDaemonAdapter::Burn"), std::string::npos);
}

// ===== GetBurnFileList adapter tests =====

/**
 * @tc.name: GetBurnFileList_Success_001
 * @tc.desc: 代理就绪时 GetBurnFileList 转发并回填文件列表。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, GetBurnFileList_Success_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    std::vector<std::string> files = {"/data/burn/a.txt", "/data/burn/b.txt"};
    EXPECT_CALL(*mockRemote_, GetBurnFileList(_, _, _, _, _))
        .WillOnce(DoAll(SetArgReferee<3>(files), SetArgReferee<4>(false), Return(E_OK)));
    std::vector<std::string> out;
    bool hasMore = true;
    EXPECT_EQ(adapter.GetBurnFileList("/data/burn", 0, 2000, out, hasMore), E_OK);
    EXPECT_EQ(out.size(), 2u);
    EXPECT_FALSE(hasMore);
}

/**
 * @tc.name: GetBurnFileList_ErrorReturn_001
 * @tc.desc: daemon IPC 返回失败时 GetBurnFileList 透传错误码。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(StorageDaemonAdapterProxyTest, GetBurnFileList_ErrorReturn_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_CALL(*mockRemote_, GetBurnFileList(_, _, _, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    std::vector<std::string> out;
    bool hasMore = true;
    EXPECT_NE(adapter.GetBurnFileList("/data/burn", 0, 2000, out, hasMore), E_OK);
    EXPECT_FALSE(hasMore);
}

// ===== GetDiskPowerCycleCount adapter tests =====

HWTEST_F(StorageDaemonAdapterTest, GetDiskPowerCycleCount_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.ResetSdProxy();
    uint64_t count = 0;
    EXPECT_NE(adapter.GetDiskPowerCycleCount("nvme0n1", count), E_OK);
}

HWTEST_F(StorageDaemonAdapterProxyTest, GetDiskPowerCycleCount_Success_001, TestSize.Level0)
{
    uint64_t count = 0;
    EXPECT_CALL(*mockRemote_, GetDiskPowerCycleCount(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(123ULL), Return(E_OK)));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.GetDiskPowerCycleCount("nvme0n1", count), E_OK);
    EXPECT_EQ(count, 123ULL);
}

HWTEST_F(StorageDaemonAdapterProxyTest, GetDiskPowerCycleCount_ErrorReturn_001, TestSize.Level0)
{
    uint64_t count = 0;
    EXPECT_CALL(*mockRemote_, GetDiskPowerCycleCount(_, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.GetDiskPowerCycleCount("nvme0n1", count), E_OK);
}

// ===== GetDiskPowerOnHours adapter tests =====

HWTEST_F(StorageDaemonAdapterTest, GetDiskPowerOnHours_ErrorPath_001, TestSize.Level0)
{
    auto &adapter = StorageDaemonAdapter::GetInstance();
    adapter.ResetSdProxy();
    uint64_t hours = 0;
    EXPECT_NE(adapter.GetDiskPowerOnHours("nvme0n1", hours), E_OK);
}

HWTEST_F(StorageDaemonAdapterProxyTest, GetDiskPowerOnHours_Success_001, TestSize.Level0)
{
    uint64_t hours = 0;
    EXPECT_CALL(*mockRemote_, GetDiskPowerOnHours(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(456ULL), Return(E_OK)));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_EQ(adapter.GetDiskPowerOnHours("nvme0n1", hours), E_OK);
    EXPECT_EQ(hours, 456ULL);
}

HWTEST_F(StorageDaemonAdapterProxyTest, GetDiskPowerOnHours_ErrorReturn_001, TestSize.Level0)
{
    uint64_t hours = 0;
    EXPECT_CALL(*mockRemote_, GetDiskPowerOnHours(_, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    auto &adapter = StorageDaemonAdapter::GetInstance();
    EXPECT_NE(adapter.GetDiskPowerOnHours("nvme0n1", hours), E_OK);
}
} // namespace DiskManager
} // namespace OHOS
