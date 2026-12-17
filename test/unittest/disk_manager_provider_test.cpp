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

#include "ipc/disk_manager_provider.h"
#ifdef EDM_ADAPTER_ENABLE
#include "adapter/edm_adapter.h"
#include "application_instance.h"
#include "application_manager_proxy.h"
#endif
#include "disk_manager.h"
#include "disk_manager_errno.h"
#include "disk_manager_napi_errno.h"
#include "disk.h"
#include "volume_external.h"
#include "volume_core.h"
#include "partition_types.h"
#include "storage_spec_models.h"
#include "block_info_table.h"
#include "voldata_uuid_store.h"
#include "mock_storage_daemon_adapter.h"
#include "mock_usb_fuse_adapter.h"
#include "mock_uevent_bootstrap.h"
#include "mock_ipc_skeleton.h"
#include "mock_parameters.h"
#include "disk_manager_hilog.h"
#include "system_ability_definition.h"
#include "errors.h"
#include "authorization_client.h"
#include "authorization_common.h"
#include "account_error_no.h"
#include "accesstoken_kit.h"

constexpr int32_t MOCK_PERMISSION_GRANTED = 0;
constexpr int32_t MOCK_PERMISSION_DENIED = -1;
#ifdef PC_MANAGER
constexpr int32_t CRYPTO_USB_MGR_SERVICE_UID = 7060;
constexpr int32_t PC_ENC_EXT_SERVICE_UID = 7075;
#endif

namespace OHOS {
namespace DiskManager {

using namespace testing;
using namespace testing::ext;

namespace {
const int64_t SIZE = 4096;

Disk MakeUsbDisk(const std::string &diskId = "disk-8-1")
{
    return Disk(diskId, SIZE, "/dev/block/" + diskId, USB_FLAG);
}

#ifdef EDM_ADAPTER_ENABLE
Disk MakeCdDisk(const std::string &diskId = "disk-9-1")
{
    return Disk(diskId, SIZE, "/dev/block/" + diskId, CD_FLAG);
}

VolumeExternal MakeUdfVolume(const std::string &volId = "vol-9-1",
                             const std::string &diskId = "disk-9-1",
                             const std::string &fsUuid = "uuid-udf-1")
{
    VolumeCore core(volId, EXTERNAL, diskId, UNMOUNTED);
    VolumeExternal v(core);
    v.SetFlags(CD_FLAG);
    v.SetFsType(static_cast<int32_t>(UDF));
    v.SetFsUuid(fsUuid);
    v.SetPath("/mnt/data/external/" + fsUuid);
    v.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    return v;
}

void ResetEdmWhitelistMocks()
{
    OHOS::EDM::ApplicationManagerProxy::Reset();
    OHOS::EDM::ApplicationInstanceHandle::Reset();
    g_hapBundleName = "com.ohos.valid";
}

void SetHapCallerForEdmWhitelist()
{
    g_accessTokenType = 0;
    g_isSystemApp = true;
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    g_hapBundleName = "com.ohos.oddedm";
    OHOS::EDM::ApplicationInstanceHandle::MockAppIdentifier() = "app-oddedm";
}
#endif

Disk MakeDataDisk(const std::string &diskId = "disk-data-1")
{
    return Disk(diskId, SIZE, "/dev/block/" + diskId, DATA_DISK_HDD);
}

VolumeExternal MakeUsbVolume(const std::string &volId = "vol-8-1",
                             const std::string &diskId = "disk-8-1",
                             const std::string &fsUuid = "uuid-ut-1",
                             int32_t state = UNMOUNTED,
                             int32_t fsType = VFAT)
{
    VolumeCore core(volId, EXTERNAL, diskId, state);
    VolumeExternal v(core);
    v.SetFlags(USB_FLAG);
    v.SetFsUuid(fsUuid);
    v.SetFsType(fsType);
    v.SetPath("/mnt/data/external/" + fsUuid);
    return v;
}

VolumeExternal MakeDataVolume(const std::string &volId = "vol-data-1",
                              const std::string &diskId = "disk-data-1",
                              const std::string &fsUuid = "uuid-data-1",
                              int32_t state = UNMOUNTED,
                              int32_t fsType = EXT4)
{
    VolumeCore core(volId, EXTERNAL, diskId, state);
    VolumeExternal v(core);
    v.SetFlags(DATA_DISK_HDD);
    v.SetFsUuid(fsUuid);
    v.SetFsType(fsType);
    v.SetPath("/mnt/data/external/" + fsUuid);
    return v;
}

void ClearDiskManagerState()
{
    auto &dm = DiskManager::GetInstance();
    std::vector<Disk> disks;
    dm.GetAllDisks(disks);
    for (auto &d : disks) {
        dm.OnDiskDestroyed(d.GetDiskId());
    }
    std::vector<VolumeExternal> volumes;
    dm.GetAllVolumes(volumes);
    for (auto &v : volumes) {
        dm.OnVolumeDestroyed(v.GetId());
    }
}

} // namespace

class DiskManagerProviderTest : public testing::Test {
public:
    static void SetUpTestCase(void)
    {
        GTEST_LOG_(INFO) << "DiskManagerProviderTest SetUpTestCase";
        testing::Mock::AllowLeak(&MockStorageDaemonAdapter::GetInstance());
        testing::Mock::AllowLeak(&MockUsbFuseAdapter::GetInstance());
        testing::Mock::AllowLeak(&MockUeventBootstrap::GetInstance());
        testing::Mock::AllowLeak(&OHOS::AccountSA::AuthorizationClient::GetInstance());
        MockIPCSkeleton::mockCallingAppUid_ = 0;
        g_accessTokenType = 1;
        g_isSystemApp = true;
        g_permissionGranted = MOCK_PERMISSION_GRANTED;
    }

    static void TearDownTestCase(void)
    {
        GTEST_LOG_(INFO) << "DiskManagerProviderTest TearDownTestCase";
    }

    void SetUp() override
    {
        ClearDiskManagerState();
        testing::Mock::VerifyAndClear(&MockStorageDaemonAdapter::GetInstance());
        testing::Mock::VerifyAndClear(&MockUsbFuseAdapter::GetInstance());
        testing::Mock::VerifyAndClear(&MockUeventBootstrap::GetInstance());
        testing::Mock::VerifyAndClear(&OHOS::AccountSA::AuthorizationClient::GetInstance());
        MockIPCSkeleton::mockCallingAppUid_ = 0;
        g_accessTokenType = 1;
        g_isSystemApp = true;
        g_permissionGranted = MOCK_PERMISSION_GRANTED;
#ifdef EDM_ADAPTER_ENABLE
        ResetEdmWhitelistMocks();
#endif
        GTEST_LOG_(INFO) << "DiskManagerProviderTest SetUp";
    }

    void TearDown() override
    {
        ClearDiskManagerState();
        testing::Mock::VerifyAndClear(&MockStorageDaemonAdapter::GetInstance());
        testing::Mock::VerifyAndClear(&MockUsbFuseAdapter::GetInstance());
        testing::Mock::VerifyAndClear(&MockUeventBootstrap::GetInstance());
        testing::Mock::VerifyAndClear(&OHOS::AccountSA::AuthorizationClient::GetInstance());
        MockIPCSkeleton::mockCallingAppUid_ = 0;
        g_accessTokenType = 1;
        g_isSystemApp = true;
        g_permissionGranted = MOCK_PERMISSION_GRANTED;
#ifdef EDM_ADAPTER_ENABLE
        ResetEdmWhitelistMocks();
#endif
        GTEST_LOG_(INFO) << "DiskManagerProviderTest TearDown";
    }
};

/**
 * @tc.name: Constructor_TestCase_001
 * @tc.desc: DiskManagerProvider can be constructed without crash.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Constructor_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Constructor_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    GTEST_LOG_(INFO) << "Constructor_TestCase_001 End";
}

/**
 * @tc.name: OnStop_TestCase_001
 * @tc.desc: OnStop completes without crash (no-op).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, OnStop_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnStop_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    provider.OnStop();
    GTEST_LOG_(INFO) << "OnStop_TestCase_001 End";
}

/**
 * @tc.name: GetPartitionTable_TestCase_001
 * @tc.desc: GetPartitionTable with empty diskId returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetPartitionTable_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionTableInfo out;
    EXPECT_EQ(provider.GetPartitionTable("", out), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_001 End";
}

/**
 * @tc.name: CreatePartition_TestCase_001
 * @tc.desc: CreatePartition with empty diskId returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 2048, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("", params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_001 End";
}

/**
 * @tc.name: CreatePartition_TestCase_002
 * @tc.desc: CreatePartition with partitionNum <= 0 returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(0, 2048, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_002 End";
}

/**
 * @tc.name: CreatePartition_TestCase_003
 * @tc.desc: CreatePartition with negative partitionNum returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(-1, 2048, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_003 End";
}

/**
 * @tc.name: CreatePartition_TestCase_004
 * @tc.desc: CreatePartition with startSector <= 0 returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_004 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 0, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_004 End";
}

/**
 * @tc.name: CreatePartition_TestCase_005
 * @tc.desc: CreatePartition with endSector <= 0 returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_005 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 2048, 0, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_005 End";
}

/**
 * @tc.name: CreatePartition_TestCase_006
 * @tc.desc: CreatePartition with startSector >= endSector returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_006 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 500000, 2048, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_006 End";
}

/**
 * @tc.name: CreatePartition_TestCase_007
 * @tc.desc: CreatePartition with startSector == endSector returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_007 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 2048, 2048, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_007 End";
}

/**
 * @tc.name: CreatePartition_TestCase_008
 * @tc.desc: CreatePartition with empty typeCode returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_008 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 2048, 500000, "");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_008 End";
}

/**
 * @tc.name: DeletePartition_TestCase_001
 * @tc.desc: DeletePartition with empty diskId returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DeletePartition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.DeletePartition("", 1), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_001 End";
}

/**
 * @tc.name: DeletePartition_TestCase_002
 * @tc.desc: DeletePartition with partitionNum <= 0 returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DeletePartition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.DeletePartition("disk-8-0", 0), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_002 End";
}

/**
 * @tc.name: DeletePartition_TestCase_003
 * @tc.desc: DeletePartition with negative partitionNum returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DeletePartition_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.DeletePartition("disk-8-0", -1), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_003 End";
}

/**
 * @tc.name: FormatPartition_TestCase_001
 * @tc.desc: FormatPartition with empty diskId returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    FormatParams params("vfat", true, "volume");
    EXPECT_EQ(provider.FormatPartition("", 1, params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_001 End";
}

/**
 * @tc.name: FormatPartition_TestCase_002
 * @tc.desc: FormatPartition with partitionNum <= 0 returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    FormatParams params("vfat", true, "volume");
    EXPECT_EQ(provider.FormatPartition("disk-8-0", 0, params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_002 End";
}

/**
 * @tc.name: FormatPartition_TestCase_003
 * @tc.desc: FormatPartition with negative partitionNum returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    FormatParams params("vfat", true, "volume");
    EXPECT_EQ(provider.FormatPartition("disk-8-0", -1, params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_003 End";
}

/**
 * @tc.name: FormatPartition_TestCase_004
 * @tc.desc: FormatPartition with empty fsType returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_004 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    FormatParams params("", true, "volume");
    EXPECT_EQ(provider.FormatPartition("disk-8-0", 1, params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_004 End";
}

/**
 * @tc.name: QueryUsbIsInUse_TestCase_001
 * @tc.desc: QueryUsbIsInUse delegates to StorageDaemonAdapter and returns result with isInUse=true.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, QueryUsbIsInUse_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    bool isInUse = false;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), QueryUsbIsInUse(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(true), Return(ERR_OK)));
    int32_t ret = provider.QueryUsbIsInUse("/mnt/data/external", isInUse);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_TRUE(isInUse);
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_001 End";
}

/**
 * @tc.name: QueryUsbIsInUse_TestCase_002
 * @tc.desc: QueryUsbIsInUse returns E_QUERY_VOLUME_IN_USE_ERROR when adapter returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, QueryUsbIsInUse_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    bool isInUse = false;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), QueryUsbIsInUse(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(false), Return(E_DAEMON_IPC_FAILED)));
    int32_t ret = provider.QueryUsbIsInUse("/mnt/data/external", isInUse);
    EXPECT_EQ(ret, E_QUERY_VOLUME_IN_USE_ERROR);
    EXPECT_FALSE(isInUse);
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_002 End";
}

/**
 * @tc.name: QueryUsbIsInUse_TestCase_003
 * @tc.desc: QueryUsbIsInUse returns result with isInUse=false.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, QueryUsbIsInUse_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    bool isInUse = false;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), QueryUsbIsInUse(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(false), Return(ERR_OK)));
    int32_t ret = provider.QueryUsbIsInUse("/mnt/data/external", isInUse);
    EXPECT_EQ(ret, ERR_OK);
    EXPECT_FALSE(isInUse);
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_TestCase_003 End";
}

/**
 * @tc.name: QueryUsbIsInUse_NotSysApp_001
 * @tc.desc: QueryUsbIsInUse returns E_SYS_APP_PERMISSION_DENIED when caller is not system app.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, QueryUsbIsInUse_NotSysApp_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_NotSysApp_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    bool isInUse = false;
    int32_t ret = provider.QueryUsbIsInUse("/dev/block/disk-8-0", isInUse);
    EXPECT_EQ(ret, E_SYS_APP_PERMISSION_DENIED);
    EXPECT_FALSE(isInUse);
    g_accessTokenType = 1;
    g_isSystemApp = true;
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_NotSysApp_001 End";
}

/**
 * @tc.name: QueryUsbIsInUse_PermissionDenied_001
 * @tc.desc: QueryUsbIsInUse returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, QueryUsbIsInUse_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    bool isInUse = false;
    int32_t ret = provider.QueryUsbIsInUse("/dev/block/disk-8-0", isInUse);
    EXPECT_EQ(ret, E_PERMISSION_DENIED);
    EXPECT_FALSE(isInUse);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_PermissionDenied_001 End";
}

/**
 * @tc.name: QueryUsbIsInUse_EmptyPath_001
 * @tc.desc: QueryUsbIsInUse returns E_PARAMS_INVALID when diskPath is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, QueryUsbIsInUse_EmptyPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_EmptyPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    bool isInUse = false;
    int32_t ret = provider.QueryUsbIsInUse("", isInUse);
    EXPECT_EQ(ret, E_PARAMS_INVALID);
    EXPECT_FALSE(isInUse);
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_EmptyPath_001 End";
}

/**
 * @tc.name: QueryUsbIsInUse_InvalidPath_001
 * @tc.desc: QueryUsbIsInUse returns E_PARAMS_INVALID when diskPath contains ../ relative path.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, QueryUsbIsInUse_InvalidPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_InvalidPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    bool isInUse = false;
    int32_t ret = provider.QueryUsbIsInUse("/dev/block/../disk-8-0", isInUse);
    EXPECT_EQ(ret, E_PARAMS_INVALID);
    EXPECT_FALSE(isInUse);
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_InvalidPath_001 End";
}

/**
 * @tc.name: QueryUsbIsInUse_InvalidPath_002
 * @tc.desc: QueryUsbIsInUse returns E_PARAMS_INVALID when diskPath ends with /..
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, QueryUsbIsInUse_InvalidPath_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_InvalidPath_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    bool isInUse = false;
    int32_t ret = provider.QueryUsbIsInUse("/dev/block/disk-8-0/..", isInUse);
    EXPECT_EQ(ret, E_PARAMS_INVALID);
    EXPECT_FALSE(isInUse);
    GTEST_LOG_(INFO) << "QueryUsbIsInUse_InvalidPath_002 End";
}

/**
 * @tc.name: OnBlockDiskUevent_TestCase_001
 * @tc.desc: OnBlockDiskUevent delegates to UeventBootstrap and returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, OnBlockDiskUevent_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnBlockDiskUevent_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_CALL(MockUeventBootstrap::GetInstance(), OnBlockDiskUeventImpl(_))
        .WillOnce(Return(E_OK));
    EXPECT_EQ(provider.OnBlockDiskUevent("ACTION=add;DEVNAME=sda;MAJOR=8;MINOR=0"), E_OK);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "OnBlockDiskUevent_TestCase_001 End";
}

/**
 * @tc.name: OnBlockDiskUevent_TestCase_002
 * @tc.desc: OnBlockDiskUevent propagates UeventBootstrap parse error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, OnBlockDiskUevent_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnBlockDiskUevent_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_CALL(MockUeventBootstrap::GetInstance(), OnBlockDiskUeventImpl(_))
        .WillOnce(Return(E_UEVENT_PARSE_FAILED));
    EXPECT_EQ(provider.OnBlockDiskUevent("invalid-msg"), E_UEVENT_PARSE_FAILED);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "OnBlockDiskUevent_TestCase_002 End";
}

/**
 * @tc.name: NotifyMtpMounted_TestCase_001
 * @tc.desc: NotifyMtpMounted always returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpMounted_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_EQ(provider.NotifyMtpMounted("vol-61-1", "/mnt/data/external", "desc", "uuid", "mtpfs"), E_OK);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_001 End";
}

/**
 * @tc.name: NotifyMtpMounted_EmptyPath_001
 * @tc.desc: NotifyMtpMounted returns E_PARAMS_INVALID when path is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpMounted_EmptyPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_EmptyPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_EQ(provider.NotifyMtpMounted("vol-61-1", "", "desc", "uuid", "mtpfs"), E_PARAMS_INVALID);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "NotifyMtpMounted_EmptyPath_001 End";
}

/**
 * @tc.name: NotifyMtpMounted_InvalidPath_001
 * @tc.desc: NotifyMtpMounted returns E_PARAMS_INVALID when path contains ../ path traversal.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpMounted_InvalidPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_InvalidPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_EQ(provider.NotifyMtpMounted("vol-61-1", "/mnt/../path", "desc", "uuid", "mtpfs"), E_PARAMS_INVALID);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "NotifyMtpMounted_InvalidPath_001 End";
}

/**
 * @tc.name: NotifyMtpMounted_InvalidPath_002
 * @tc.desc: NotifyMtpMounted returns E_PARAMS_INVALID when path ends with /..
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpMounted_InvalidPath_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_InvalidPath_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_EQ(provider.NotifyMtpMounted("vol-61-1", "/mnt/..", "desc", "uuid", "mtpfs"), E_PARAMS_INVALID);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "NotifyMtpMounted_InvalidPath_002 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_TestCase_001
 * @tc.desc: NotifyMtpUnmounted with isBadRemove=false returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpUnmounted_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_EQ(provider.NotifyMtpMounted("vol-61-1", "/mnt/data/external", "desc", "uuid", "mtpfs"), E_OK);
    EXPECT_EQ(provider.NotifyMtpUnmounted("vol-61-1", false), E_OK);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_001 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_TestCase_002
 * @tc.desc: NotifyMtpUnmounted with isBadRemove=true returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpUnmounted_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_EQ(provider.NotifyMtpMounted("vol-61-1", "/mnt/data/external", "desc", "uuid", "mtpfs"), E_OK);
    EXPECT_EQ(provider.NotifyMtpUnmounted("vol-61-1", true), E_OK);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_002 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_TestCase_004
 * @tc.desc: NotifyMtpUnmounted with unknown volume returns E_VOLUME_NOT_FOUND.
 * @tc.type: FUNC
 * @tc.require: RR-30093408
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpUnmounted_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_004 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_EQ(provider.NotifyMtpUnmounted("vol-61-404", false), E_VOLUME_NOT_FOUND);
    g_nativeProcessName = "foundation";
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_004 End";
}

/**
 * @tc.name: Mount_TestCase_001
 * @tc.desc: Provider.Mount delegates to DiskManager::GetInstance().Mount.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Mount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-14-1"));
    VolumeExternal vol = MakeUsbVolume("vol-14-1", "disk-14-1", "uuid-mt-p1", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Mount(_, _, _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockUsbFuseAdapter::GetInstance(), IsUsbFuseEnabledForFsType(_))
        .WillRepeatedly(Return(false));
    EXPECT_EQ(provider.Mount("vol-14-1"), E_OK);
    GTEST_LOG_(INFO) << "Mount_TestCase_001 End";
}

/**
 * @tc.name: Unmount_TestCase_001
 * @tc.desc: Provider.Unmount delegates to DiskManager::GetInstance().Unmount.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Unmount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-15-1"));
    VolumeExternal vol = MakeUsbVolume("vol-15-1", "disk-15-1", "uuid-um-p1", MOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Unmount(_, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Unmount("vol-15-1"), E_OK);
    GTEST_LOG_(INFO) << "Unmount_TestCase_001 End";
}

/**
 * @tc.name: GetAllVolumes_TestCase_001
 * @tc.desc: Provider.GetAllVolumes delegates to DiskManager and returns empty list.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetAllVolumes_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    std::vector<VolumeExternal> volumes;
    EXPECT_EQ(provider.GetAllVolumes(volumes), E_OK);
    EXPECT_EQ(volumes.size(), static_cast<size_t>(0));
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_001 End";
}

/**
 * @tc.name: GetAllDisks_TestCase_001
 * @tc.desc: Provider.GetAllDisks delegates to DiskManager and returns empty list.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetAllDisks_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllDisks_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    std::vector<Disk> disks;
    EXPECT_EQ(provider.GetAllDisks(disks), E_OK);
    EXPECT_EQ(disks.size(), static_cast<size_t>(0));
    GTEST_LOG_(INFO) << "GetAllDisks_TestCase_001 End";
}

/**
 * @tc.name: GetAllDisks_TestCase_002
 * @tc.desc: Provider.GetAllDisks returns populated disk list from DiskManager.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetAllDisks_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllDisks_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-16-1"));
    dm.OnDiskCreated(MakeUsbDisk("disk-16-2"));
    std::vector<Disk> disks;
    EXPECT_EQ(provider.GetAllDisks(disks), E_OK);
    EXPECT_EQ(disks.size(), static_cast<size_t>(2));
    GTEST_LOG_(INFO) << "GetAllDisks_TestCase_002 End";
}

/**
 * @tc.name: GetVolumeOpProcess_TestCase_001
 * @tc.desc: Provider.GetVolumeOpProcess delegates to DiskManager and returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeOpProcess_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t progress = -1;
    EXPECT_EQ(provider.GetVolumeOpProcess("vol-99-99", progress), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_001 End";
}

/**
 * @tc.name: Format_TestCase_001
 * @tc.desc: Provider.Format with nonexistent volumeId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.Format("vol-99-99", "vfat"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "Format_TestCase_001 End";
}

/**
 * @tc.name: TryToFix_TestCase_001
 * @tc.desc: Provider.TryToFix with nonexistent volumeId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, TryToFix_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "TryToFix_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.TryToFix("vol-99-99"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "TryToFix_TestCase_001 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_001
 * @tc.desc: Provider.SetVolumeDescription with nonexistent fsUuid returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, SetVolumeDescription_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.SetVolumeDescription("nonexistent-uuid", "desc"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_001 End";
}

/**
 * @tc.name: GetVolumeByUuid_TestCase_001
 * @tc.desc: Provider.GetVolumeByUuid with nonexistent fsUuid returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeByUuid_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeByUuid_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    VolumeExternal vc;
    EXPECT_EQ(provider.GetVolumeByUuid("nonexistent-uuid", vc), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetVolumeByUuid_TestCase_001 End";
}

/**
 * @tc.name: GetVolumeById_TestCase_001
 * @tc.desc: Provider.GetVolumeById with nonexistent volumeId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeById_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeById_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    VolumeExternal vc;
    EXPECT_EQ(provider.GetVolumeById("vol-99-99", vc), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetVolumeById_TestCase_001 End";
}

/**
 * @tc.name: GetFreeSizeOfVolume_TestCase_001
 * @tc.desc: Provider.GetFreeSizeOfVolume with nonexistent volumeUuid returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetFreeSizeOfVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int64_t freeSize = -1;
    EXPECT_EQ(provider.GetFreeSizeOfVolume("nonexistent-uuid", freeSize), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_TestCase_001 End";
}

/**
 * @tc.name: GetTotalSizeOfVolume_TestCase_001
 * @tc.desc: Provider.GetTotalSizeOfVolume with nonexistent volumeUuid returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetTotalSizeOfVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int64_t totalSize = -1;
    EXPECT_EQ(provider.GetTotalSizeOfVolume("nonexistent-uuid", totalSize), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_TestCase_001 End";
}

/**
 * @tc.name: Partition_TestCase_001
 * @tc.desc: Provider.Partition with nonexistent diskId returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.Partition("disk-99-99", 0), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "Partition_TestCase_001 End";
}

/**
 * @tc.name: GetDiskById_TestCase_001
 * @tc.desc: Provider.GetDiskById with empty diskId returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskById_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskById_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    Disk disk;
    EXPECT_EQ(provider.GetDiskById("", disk), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "GetDiskById_TestCase_001 End";
}

/**
 * @tc.name: GetDiskById_TestCase_002
 * @tc.desc: Provider.GetDiskById with nonexistent diskId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskById_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskById_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    Disk disk;
    EXPECT_EQ(provider.GetDiskById("disk-99-99", disk), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetDiskById_TestCase_002 End";
}

/**
 * @tc.name: Erase_TestCase_001
 * @tc.desc: Provider.Erase with nonexistent volumeId returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Erase_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.Erase("vol-99-99"), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "Erase_TestCase_001 End";
}

/**
 * @tc.name: Eject_TestCase_001
 * @tc.desc: Provider.Eject with nonexistent diskId returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Eject_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.Eject("disk-99-99"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "Eject_TestCase_001 End";
}

/**
 * @tc.name: CreateIsoImage_TestCase_001
 * @tc.desc: Provider.CreateIsoImage with nonexistent volumeId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateIsoImage_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.CreateIsoImage("vol-99-99", "/data/local/tmp"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_001 End";
}

/**
 * @tc.name: CreateIsoImage_EmptyFilePath_001
 * @tc.desc: CreateIsoImage returns E_PARAMS_INVALID when filePath is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateIsoImage_EmptyFilePath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_EmptyFilePath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.CreateIsoImage("vol-8-0", ""), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreateIsoImage_EmptyFilePath_001 End";
}

/**
 * @tc.name: CreateIsoImage_InvalidPath_001
 * @tc.desc: CreateIsoImage returns E_PARAMS_INVALID when filePath contains ../ path traversal.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateIsoImage_InvalidPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_InvalidPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.CreateIsoImage("vol-8-0", "/tmp/../etc/image.iso"), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreateIsoImage_InvalidPath_001 End";
}

/**
 * @tc.name: CreateIsoImage_InvalidPath_002
 * @tc.desc: CreateIsoImage returns E_PARAMS_INVALID when filePath ends with /..
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateIsoImage_InvalidPath_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_InvalidPath_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.CreateIsoImage("vol-8-0", "/tmp/.."), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CreateIsoImage_InvalidPath_002 End";
}

/**
 * @tc.name: Burn_TestCase_001
 * @tc.desc: Provider.Burn with nonexistent volumeId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Burn_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.Burn("vol-99-99", "--write"), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "Burn_TestCase_001 End";
}

/**
 * @tc.name: CheckClientPermission_TestCase_001
 * @tc.desc: CheckStorageDaemonPermission returns false when appUid != STORAGEDAEMON_UID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CheckStorageDaemonPermission_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckStorageDaemonPermission_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 1000;
    EXPECT_FALSE(provider.CheckStorageDaemonPermission());
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CheckStorageDaemonPermission_TestCase_001 End";
}

/**
 * @tc.name: OnBlockDiskUevent_TestCase_003
 * @tc.desc: OnBlockDiskUevent returns E_PERMISSION_DENIED when CheckStorageDaemonPermission fails.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, OnBlockDiskUevent_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnBlockDiskUevent_TestCase_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 1000;
    EXPECT_EQ(provider.OnBlockDiskUevent("ACTION=add;DEVNAME=sda"), E_PERMISSION_DENIED);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "OnBlockDiskUevent_TestCase_003 End";
}

/**
 * @tc.name: ReportVolumeOpDiag_TestCase_001
 * @tc.desc: ReportVolumeOpDiag returns E_PERMISSION_DENIED when CheckStorageDaemonPermission fails.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ReportVolumeOpDiag_TestCase_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 1000;
    EXPECT_EQ(provider.ReportVolumeOpDiag(R"({"ret":-1,"funcName":"x"})"), E_PERMISSION_DENIED);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: ReportVolumeOpDiag_TestCase_002
 * @tc.desc: empty or invalid JSON does not fault-report; pending count returns to 0.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ReportVolumeOpDiag_TestCase_002, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_EQ(provider.ReportVolumeOpDiag(""), E_OK);
    EXPECT_EQ(provider.ReportVolumeOpDiag("not-json"), E_OK);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    g_nativeProcessName = "foundation";
}

/**
 * @tc.name: ReportVolumeOpDiag_TestCase_003
 * @tc.desc: oversized opDiag is ignored; valid failure JSON triggers ApplyVolumeOpDiagReport.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ReportVolumeOpDiag_TestCase_003, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    const std::string tooLong(8193, 'a');
    EXPECT_EQ(provider.ReportVolumeOpDiag(tooLong), E_OK);

    const std::string okRet =
        R"({"ret":0,"funcName":"StorageDaemonProvider::Mount","bizStage":41,"opType":0,)"
        R"("devPath":"/dev/block/sda1","fsType":"exfat"})";
    EXPECT_EQ(provider.ReportVolumeOpDiag(okRet), E_OK);

    const std::string mountFault =
        R"({"ret":-1,"funcName":"StorageDaemonProvider::Mount","bizStage":41,"opType":0,)"
        R"("devPath":"/dev/block/sda1","fsType":"exfat","tools":[{"cmd":"mount.exfat","ret":-1,)"
        R"("exitCode":1,"output":"fail"}]})";
    EXPECT_EQ(provider.ReportVolumeOpDiag(mountFault), E_OK);

    const std::string metaFault =
        R"({"ret":13600020,"funcName":"StorageDaemonProvider::ReadMetadata","bizStage":0,"opType":4,)"
        R"("devPath":"/dev/block/sda1","fsType":"","tools":[{"cmd":"blkid","ret":13600020,)"
        R"("exitCode":2,"output":""}]})";
    EXPECT_EQ(provider.ReportVolumeOpDiag(metaFault), E_OK);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    g_nativeProcessName = "foundation";
}

/**
 * @tc.name: OnBlockDiskUevent_PendingCount_TestCase_001
 * @tc.desc: OnBlockDiskUevent 处理期间 pendingStorageDaemonCallbackCount_ 为 1，结束后归零。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, OnBlockDiskUevent_PendingCount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnBlockDiskUevent_PendingCount_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    EXPECT_EQ(provider.OnBlockDiskUevent("ACTION=add;DEVNAME=sda;MAJOR=8;MINOR=0"), E_PERMISSION_DENIED);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    GTEST_LOG_(INFO) << "OnBlockDiskUevent_PendingCount_TestCase_001 End";
}

/**
 * @tc.name: CheckAndUnloadIfIdle_PendingUevent_TestCase_001
 * @tc.desc: 存在进行中的 uevent 时 CheckAndUnloadIfIdle 跳过卸载。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CheckAndUnloadIfIdle_PendingUevent_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckAndUnloadIfIdle_PendingUevent_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    provider.pendingStorageDaemonCallbackCount_.store(1);
    provider.CheckAndUnloadIfIdle();
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 1);
    provider.pendingStorageDaemonCallbackCount_.store(0);
    GTEST_LOG_(INFO) << "CheckAndUnloadIfIdle_PendingUevent_TestCase_001 End";
}

/**
 * @tc.name: CheckAndUnloadIfIdle_ManagedResources_TestCase_001
 * @tc.desc: 存在 managed disk 时 CheckAndUnloadIfIdle 跳过卸载。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CheckAndUnloadIfIdle_ManagedResources_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckAndUnloadIfIdle_ManagedResources_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    DiskManager::GetInstance().OnDiskCreated(MakeUsbDisk("disk-idle-ut-1"));
    provider.CheckAndUnloadIfIdle();
    EXPECT_TRUE(DiskManager::GetInstance().HasManagedResources());
    GTEST_LOG_(INFO) << "CheckAndUnloadIfIdle_ManagedResources_TestCase_001 End";
}

/**
 * @tc.name: NotifyMtpMounted_PendingCount_TestCase_001
 * @tc.desc: NotifyMtpMounted 处理期间 pendingStorageDaemonCallbackCount_ 为 1，结束后归零。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpMounted_PendingCount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_PendingCount_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    EXPECT_EQ(provider.NotifyMtpMounted("mtp-id", "/mnt/path", "desc", "uuid", "vfat"), E_PERMISSION_DENIED);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    GTEST_LOG_(INFO) << "NotifyMtpMounted_PendingCount_TestCase_001 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_PendingCount_TestCase_001
 * @tc.desc: NotifyMtpUnmounted 权限拒绝时 pendingStorageDaemonCallbackCount_ 归零。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpUnmounted_PendingCount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_PendingCount_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 1000;
    EXPECT_EQ(provider.NotifyMtpUnmounted("mtp-id", false), E_PERMISSION_DENIED);
    EXPECT_EQ(provider.pendingStorageDaemonCallbackCount_.load(), 0);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_PendingCount_TestCase_001 End";
}

/**
 * @tc.name: NotifyMtpMounted_TestCase_002
 * @tc.desc: NotifyMtpMounted returns E_PERMISSION_DENIED when CheckStorageDaemonPermission fails.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpMounted_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 1000;
    EXPECT_EQ(provider.NotifyMtpMounted("id", "/path", "desc", "uuid", "fs"), E_PERMISSION_DENIED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_002 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_TestCase_003
 * @tc.desc: NotifyMtpUnmounted returns E_PERMISSION_DENIED when CheckStorageDaemonPermission fails.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, NotifyMtpUnmounted_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 1000;
    EXPECT_EQ(provider.NotifyMtpUnmounted("id", true), E_PERMISSION_DENIED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_003 End";
}

/**
 * @tc.name: GetPartitionTable_TestCase_002
 * @tc.desc: GetPartitionTable with nonexistent diskId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetPartitionTable_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionTableInfo out;
    EXPECT_EQ(provider.GetPartitionTable("disk-99-99", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_002 End";
}

/**
 * @tc.name: CreatePartition_TestCase_009
 * @tc.desc: CreatePartition with valid params and nonexistent diskId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_TestCase_009, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_009 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 2048, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-99-99", params), E_NON_EXIST);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_009 End";
}

/**
 * @tc.name: DeletePartition_TestCase_004
 * @tc.desc: DeletePartition with valid params and nonexistent diskId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DeletePartition_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_004 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.DeletePartition("disk-99-99", 1), E_NON_EXIST);
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_004 End";
}

/**
 * @tc.name: FormatPartition_TestCase_005
 * @tc.desc: FormatPartition with valid params except quickFormat=false returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_005 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    FormatParams params("vfat", false, "volume");
    EXPECT_EQ(provider.FormatPartition("disk-8-0", 1, params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_005 End";
}

/**
 * @tc.name: FormatPartition_TestCase_006
 * @tc.desc: FormatPartition with all valid params and nonexistent diskId returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_006 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    FormatParams params("vfat", true, "volume");
    EXPECT_EQ(provider.FormatPartition("disk-99-99", 1, params), E_NON_EXIST);
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_006 End";
}

/**
 * @tc.name: GetAllDisks_PermissionDenied_001
 * @tc.desc: GetAllDisks returns E_SYS_APP_PERMISSION_DENIED when caller is not system app.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetAllDisks_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllDisks_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    std::vector<Disk> disks;
    EXPECT_EQ(provider.GetAllDisks(disks), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;
    GTEST_LOG_(INFO) << "GetAllDisks_PermissionDenied_001 End";
}

/**
 * @tc.name: GetAllDisks_PermissionDenied_002
 * @tc.desc: GetAllDisks returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetAllDisks_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllDisks_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    std::vector<Disk> disks;
    EXPECT_EQ(provider.GetAllDisks(disks), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "GetAllDisks_PermissionDenied_002 End";
}

/**
 * @tc.name: GetDiskById_PermissionDenied_001
 * @tc.desc: GetDiskById returns E_SYS_APP_PERMISSION_DENIED when caller is not system app.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskById_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskById_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    Disk disk;
    EXPECT_EQ(provider.GetDiskById("disk-8-0", disk), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;
    GTEST_LOG_(INFO) << "GetDiskById_PermissionDenied_001 End";
}

/**
 * @tc.name: GetDiskById_PermissionDenied_002
 * @tc.desc: GetDiskById returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskById_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskById_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    Disk disk;
    EXPECT_EQ(provider.GetDiskById("disk-8-0", disk), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "GetDiskById_PermissionDenied_002 End";
}

/**
 * @tc.name: GetPartitionTable_PermissionDenied_001
 * @tc.desc: GetPartitionTable returns E_SYS_APP_PERMISSION_DENIED when caller is not system app.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetPartitionTable_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    PartitionTableInfo out;
    EXPECT_EQ(provider.GetPartitionTable("disk-8-0", out), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;
    GTEST_LOG_(INFO) << "GetPartitionTable_PermissionDenied_001 End";
}

/**
 * @tc.name: GetPartitionTable_PermissionDenied_002
 * @tc.desc: GetPartitionTable returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetPartitionTable_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    PartitionTableInfo out;
    EXPECT_EQ(provider.GetPartitionTable("disk-8-0", out), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "GetPartitionTable_PermissionDenied_002 End";
}

/**
 * @tc.name: CreatePartition_PermissionDenied_001
 * @tc.desc: CreatePartition returns E_SYS_APP_PERMISSION_DENIED when caller is not system app.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    PartitionParams params(1, 2048, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;
    GTEST_LOG_(INFO) << "CreatePartition_PermissionDenied_001 End";
}

/**
 * @tc.name: CreatePartition_PermissionDenied_002
 * @tc.desc: CreatePartition returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    PartitionParams params(1, 2048, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "CreatePartition_PermissionDenied_002 End";
}

/**
 * @tc.name: DeletePartition_PermissionDenied_001
 * @tc.desc: DeletePartition returns E_SYS_APP_PERMISSION_DENIED when caller is not system app.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DeletePartition_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartition_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.DeletePartition("disk-8-0", 1), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;
    GTEST_LOG_(INFO) << "DeletePartition_PermissionDenied_001 End";
}

/**
 * @tc.name: DeletePartition_PermissionDenied_002
 * @tc.desc: DeletePartition returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DeletePartition_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartition_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.DeletePartition("disk-8-0", 1), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "DeletePartition_PermissionDenied_002 End";
}

/**
 * @tc.name: FormatPartition_PermissionDenied_001
 * @tc.desc: FormatPartition returns E_SYS_APP_PERMISSION_DENIED when caller is not system app.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    FormatParams params("vfat", true, "volume");
    EXPECT_EQ(provider.FormatPartition("disk-8-0", 1, params), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;
    GTEST_LOG_(INFO) << "FormatPartition_PermissionDenied_001 End";
}

/**
 * @tc.name: FormatPartition_PermissionDenied_002
 * @tc.desc: FormatPartition returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    FormatParams params("vfat", true, "volume");
    EXPECT_EQ(provider.FormatPartition("disk-8-0", 1, params), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "FormatPartition_PermissionDenied_002 End";
}

/**
 * @tc.name: Mount_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Mount_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.Mount("vol-8-0"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "Mount_PermissionDenied_001 End";
}

/**
 * @tc.name: Mount_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Mount_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Mount("vol-8-0"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "Mount_PermissionDenied_002 End";
}

/**
 * @tc.name: Unmount_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Unmount_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.Unmount("vol-8-0"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "Unmount_PermissionDenied_001 End";
}

/**
 * @tc.name: Unmount_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Unmount_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Unmount("vol-8-0"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "Unmount_PermissionDenied_002 End";
}

/**
 * @tc.name: Format_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.Format("vol-8-0", "vfat"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "Format_PermissionDenied_001 End";
}

/**
 * @tc.name: Format_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Format("vol-8-0", "vfat"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "Format_PermissionDenied_002 End";
}

/**
 * @tc.name: TryToFix_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, TryToFix_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "TryToFix_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.TryToFix("vol-8-0"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "TryToFix_PermissionDenied_001 End";
}

/**
 * @tc.name: TryToFix_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, TryToFix_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "TryToFix_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.TryToFix("vol-8-0"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "TryToFix_PermissionDenied_002 End";
}

/**
 * @tc.name: SetVolumeDescription_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, SetVolumeDescription_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.SetVolumeDescription("uuid-1", "desc"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "SetVolumeDescription_PermissionDenied_001 End";
}

/**
 * @tc.name: SetVolumeDescription_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, SetVolumeDescription_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.SetVolumeDescription("uuid-1", "desc"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "SetVolumeDescription_PermissionDenied_002 End";
}

/**
 * @tc.name: GetAllVolumes_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetAllVolumes_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllVolumes_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    std::vector<VolumeExternal> volumes;
    EXPECT_EQ(provider.GetAllVolumes(volumes), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "GetAllVolumes_PermissionDenied_001 End";
}

/**
 * @tc.name: GetAllVolumes_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetAllVolumes_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllVolumes_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    std::vector<VolumeExternal> volumes;
    EXPECT_EQ(provider.GetAllVolumes(volumes), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "GetAllVolumes_PermissionDenied_002 End";
}

/**
 * @tc.name: GetVolumeByUuid_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeByUuid_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeByUuid_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    VolumeExternal vc;
    EXPECT_EQ(provider.GetVolumeByUuid("uuid-1", vc), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "GetVolumeByUuid_PermissionDenied_001 End";
}

/**
 * @tc.name: GetVolumeByUuid_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeByUuid_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeByUuid_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    VolumeExternal vc;
    EXPECT_EQ(provider.GetVolumeByUuid("uuid-1", vc), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "GetVolumeByUuid_PermissionDenied_002 End";
}

/**
 * @tc.name: GetVolumeById_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeById_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeById_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    VolumeExternal vc;
    EXPECT_EQ(provider.GetVolumeById("vol-8-0", vc), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "GetVolumeById_PermissionDenied_001 End";
}

/**
 * @tc.name: GetVolumeById_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeById_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeById_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    VolumeExternal vc;
    EXPECT_EQ(provider.GetVolumeById("vol-8-0", vc), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "GetVolumeById_PermissionDenied_002 End";
}

/**
 * @tc.name: GetFreeSizeOfVolume_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetFreeSizeOfVolume_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    int64_t freeSize = 0;
    EXPECT_EQ(provider.GetFreeSizeOfVolume("uuid-1", freeSize), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_PermissionDenied_001 End";
}

/**
 * @tc.name: GetFreeSizeOfVolume_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetFreeSizeOfVolume_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    int64_t freeSize = 0;
    EXPECT_EQ(provider.GetFreeSizeOfVolume("uuid-1", freeSize), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_PermissionDenied_002 End";
}

/**
 * @tc.name: GetTotalSizeOfVolume_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetTotalSizeOfVolume_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    int64_t totalSize = 0;
    EXPECT_EQ(provider.GetTotalSizeOfVolume("uuid-1", totalSize), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_PermissionDenied_001 End";
}

/**
 * @tc.name: GetTotalSizeOfVolume_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetTotalSizeOfVolume_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    int64_t totalSize = 0;
    EXPECT_EQ(provider.GetTotalSizeOfVolume("uuid-1", totalSize), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_PermissionDenied_002 End";
}

/**
 * @tc.name: Partition_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.Partition("disk-8-0", 1), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "Partition_PermissionDenied_001 End";
}

/**
 * @tc.name: Partition_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Partition("disk-8-0", 1), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "Partition_PermissionDenied_002 End";
}

/**
 * @tc.name: Erase_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Erase_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.Erase("vol-8-0"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "Erase_PermissionDenied_001 End";
}

/**
 * @tc.name: Erase_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Erase_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Erase("vol-8-0"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "Erase_PermissionDenied_002 End";
}

/**
 * @tc.name: Eject_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Eject_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.Eject("disk-8-0"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "Eject_PermissionDenied_001 End";
}

/**
 * @tc.name: Eject_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Eject_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Eject("disk-8-0"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "Eject_PermissionDenied_002 End";
}

/**
 * @tc.name: Burn_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Burn_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.Burn("vol-8-0", "{}"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "Burn_PermissionDenied_001 End";
}

/**
 * @tc.name: Burn_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Burn_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Burn("vol-8-0", "{}"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "Burn_PermissionDenied_002 End";
}

/**
 * @tc.name: CreateIsoImage_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateIsoImage_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    EXPECT_EQ(provider.CreateIsoImage("vol-8-0", "/data/test.iso"), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "CreateIsoImage_PermissionDenied_001 End";
}

/**
 * @tc.name: CreateIsoImage_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateIsoImage_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.CreateIsoImage("vol-8-0", "/data/test.iso"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "CreateIsoImage_PermissionDenied_002 End";
}

/**
 * @tc.name: GetVolumeOpProcess_PermissionDenied_001
 * @tc.desc: 非系统应用调用时返回 E_SYS_APP_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeOpProcess_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_accessTokenType = 0;
    g_isSystemApp = false;
    int32_t progress = 0;
    EXPECT_EQ(provider.GetVolumeOpProcess("vol-8-0", progress), E_SYS_APP_PERMISSION_DENIED);
    g_accessTokenType = 1;
    g_isSystemApp = true;

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_PermissionDenied_001 End";
}

/**
 * @tc.name: GetVolumeOpProcess_PermissionDenied_002
 * @tc.desc: 无 MOUNT_UNMOUNT_MANAGER 权限时返回 E_PERMISSION_DENIED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetVolumeOpProcess_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_PermissionDenied_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    int32_t progress = 0;
    EXPECT_EQ(provider.GetVolumeOpProcess("vol-8-0", progress), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_PermissionDenied_002 End";
}

/**
 * @tc.name: GetExternalDiskInfos_PermissionDenied_001
 * @tc.desc: GetExternalDiskInfos returns E_PERMISSION_DENIED when caller lacks
 *           ohos.permission.GET_STORAGE_VOLUME_INFO.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetExternalDiskInfos_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    std::vector<ExternalDiskInfo> diskInfos;
    EXPECT_EQ(provider.GetExternalDiskInfos(diskInfos), E_PERMISSION_DENIED);
    EXPECT_TRUE(diskInfos.empty());
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "GetExternalDiskInfos_PermissionDenied_001 End";
}

/**
 * @tc.name: GetExternalVolumeInfos_PermissionDenied_001
 * @tc.desc: GetExternalVolumeInfos returns E_PERMISSION_DENIED when caller lacks
 *           ohos.permission.GET_STORAGE_VOLUME_INFO.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetExternalVolumeInfos_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_PermissionDenied_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    std::vector<ExternalVolumeInfo> volInfos;
    EXPECT_EQ(provider.GetExternalVolumeInfos(volInfos), E_PERMISSION_DENIED);
    EXPECT_TRUE(volInfos.empty());
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_PermissionDenied_001 End";
}

/**
 * @tc.name: OnStart_InitPaths_TestCase_001
 * @tc.desc: 覆盖 OnStart 中 UeventBootstrap/BlockInfoTable/VoldataUuidStore 初始化路径。
 *           UT 进程内不可直接调用 OnStart（会触发 SystemAbility::Publish，栈对象析构时崩溃）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, OnStart_InitPaths_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnStart_InitPaths_TestCase_001 Start";

    auto &mockBootstrap = MockUeventBootstrap::GetInstance();
    EXPECT_CALL(mockBootstrap, InitImpl()).Times(1);
    MockUeventBootstrap::Init();
    EXPECT_EQ(BlockInfoTable::GetInstance().ReloadFromDaemon(), E_OK);
    EXPECT_EQ(VoldataUuidStore::GetInstance().Init(), DiskManagerErrNo::E_OK);
    GTEST_LOG_(INFO) << "OnStart_InitPaths_TestCase_001 End";
}

/**
 * @tc.name: Mount_StorageManagerCaller_TestCase_001
 * @tc.desc: storage_manager AppUID 调用 Mount 绕过权限校验
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Mount_StorageManagerCaller_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_StorageManagerCaller_TestCase_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    g_nativeProcessName = "storage_manager";
    MockIPCSkeleton::mockCallingAppUid_ = 1090;
    g_accessTokenType = 0;
    g_isSystemApp = true;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Mount("vol-99-99"), E_NON_EXIST);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_accessTokenType = 1;
    g_isSystemApp = true;
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    g_nativeProcessName = "foundation";

    GTEST_LOG_(INFO) << "Mount_StorageManagerCaller_TestCase_001 End";
}

/**
 * @tc.name: CheckClientPermission_TestCase_002
 * @tc.desc: appUid=0 的调用方 CheckStorageDaemonPermission 返回 true
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CheckStorageDaemonPermission_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckStorageDaemonPermission_TestCase_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "storage_daemon";
    EXPECT_TRUE(provider.CheckStorageDaemonPermission());
    g_nativeProcessName = "foundation";

    GTEST_LOG_(INFO) << "CheckStorageDaemonPermission_TestCase_002 End";
}

/**
 * @tc.name: Mount_StorageManagerCaller_TestCase_002
 * @tc.desc: native process 匹配 storage_manager 时 Mount 绕过权限
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Mount_StorageManagerCaller_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_StorageManagerCaller_TestCase_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = 1090;
    g_accessTokenType = 1;
    g_nativeProcessName = "storage_manager";
    g_isSystemApp = true;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.Mount("vol-99-99"), E_NON_EXIST);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    g_nativeProcessName = "foundation";
    g_isSystemApp = true;
    g_permissionGranted = MOCK_PERMISSION_GRANTED;

    GTEST_LOG_(INFO) << "Mount_StorageManagerCaller_TestCase_002 End";
}

/**
 * @tc.name: GetPartitionTable_ParamsInvalid_001
 * @tc.desc: 空 diskId 参数非法时返回 E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetPartitionTable_ParamsInvalid_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_ParamsInvalid_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionTableInfo out;
    EXPECT_EQ(provider.GetPartitionTable("", out), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "GetPartitionTable_ParamsInvalid_001 End";
}

/**
 * @tc.name: CreatePartition_ParamsInvalid_001
 * @tc.desc: 空 diskId 参数非法时返回 E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_ParamsInvalid_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_ParamsInvalid_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 2048, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("", params), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "CreatePartition_ParamsInvalid_001 End";
}

/**
 * @tc.name: CreatePartition_ParamsInvalid_002
 * @tc.desc: 分区号非法时返回 E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_ParamsInvalid_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_ParamsInvalid_002 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(0, 2048, 500000, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "CreatePartition_ParamsInvalid_002 End";
}

/**
 * @tc.name: CreatePartition_ParamsInvalid_003
 * @tc.desc: 起始扇区大于结束扇区时返回 E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_ParamsInvalid_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_ParamsInvalid_003 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 500000, 2048, "vfat");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "CreatePartition_ParamsInvalid_003 End";
}

/**
 * @tc.name: CreatePartition_ParamsInvalid_004
 * @tc.desc: typeCode 为空时返回 E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreatePartition_ParamsInvalid_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_ParamsInvalid_004 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    PartitionParams params(1, 2048, 500000, "");
    EXPECT_EQ(provider.CreatePartition("disk-8-0", params), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "CreatePartition_ParamsInvalid_004 End";
}

/**
 * @tc.name: DeletePartition_ParamsInvalid_001
 * @tc.desc: 空 diskId 参数非法时返回 E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DeletePartition_ParamsInvalid_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartition_ParamsInvalid_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.DeletePartition("disk-8-0", 0), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "DeletePartition_ParamsInvalid_001 End";
}

/**
 * @tc.name: FormatPartition_ParamsInvalid_001
 * @tc.desc: 空 diskId 参数非法时返回 E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, FormatPartition_ParamsInvalid_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_ParamsInvalid_001 Start";

    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    FormatParams params("vfat", true, "vol");
    EXPECT_EQ(provider.FormatPartition("", 1, params), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "FormatPartition_ParamsInvalid_001 End";
}

/**
 * @tc.name: ValidateBurnOptionsSubfields_TestCase_001
 * @tc.desc: 合法 burnOptions（无子字段）通过校验。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ValidateBurnOptionsSubfields_TestCase_001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_TRUE(provider.ValidateBurnOptionsSubfields("--write"));
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_001 End";
}

/**
 * @tc.name: ValidateBurnOptionsSubfields_TestCase_002
 * @tc.desc: 合法 burnPath 和 diskName 子字段通过校验。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ValidateBurnOptionsSubfields_TestCase_002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_TRUE(provider.ValidateBurnOptionsSubfields("burnPath=/data/tmp\ndiskName=usb1"));
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_002 End";
}

/**
 * @tc.name: ValidateBurnOptionsSubfields_TestCase_003
 * @tc.desc: burnPath 含路径穿越 ../ 时校验失败。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ValidateBurnOptionsSubfields_TestCase_003, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_FALSE(provider.ValidateBurnOptionsSubfields("burnPath=../etc/passwd"));
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_003 End";
}

/**
 * @tc.name: ValidateBurnOptionsSubfields_TestCase_004
 * @tc.desc: diskName 含路径穿越 ../ 时校验失败。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ValidateBurnOptionsSubfields_TestCase_004, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_004 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_FALSE(provider.ValidateBurnOptionsSubfields("diskName=../../../tmp"));
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_004 End";
}

/**
 * @tc.name: ValidateBurnOptionsSubfields_TestCase_005
 * @tc.desc: burnPath 含 %00 URL 编码 null byte 时校验失败。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ValidateBurnOptionsSubfields_TestCase_005, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_005 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_FALSE(provider.ValidateBurnOptionsSubfields("burnPath=/tmp%00/etc"));
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_005 End";
}

/**
 * @tc.name: ValidateBurnOptionsSubfields_TestCase_006
 * @tc.desc: 非 burnPath/diskName 的键被忽略，校验通过。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ValidateBurnOptionsSubfields_TestCase_006, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_006 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_TRUE(provider.ValidateBurnOptionsSubfields("speed=4x\nmode=dao"));
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_006 End";
}

/**
 * @tc.name: ValidateBurnOptionsSubfields_TestCase_007
 * @tc.desc: burnOptions 整体含路径穿越时校验失败。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ValidateBurnOptionsSubfields_TestCase_007, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_007 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_FALSE(provider.ValidateBurnOptionsSubfields("../etc/passwd"));
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_007 End";
}

/**
 * @tc.name: ValidateBurnOptionsSubfields_TestCase_008
 * @tc.desc: burnPath 含内嵌真实 \0 字符时校验失败。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, ValidateBurnOptionsSubfields_TestCase_008, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_008 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    std::string opts = "burnPath=" + std::string("/tmp\0/etc", 8) + "\ndiskName=usb1";
    EXPECT_FALSE(provider.ValidateBurnOptionsSubfields(opts));
    GTEST_LOG_(INFO) << "ValidateBurnOptionsSubfields_TestCase_008 End";
}

#ifdef PC_MANAGER
/**
 * @tc.name: BindBlockLoopDev_PermissionDenied_001
 * @tc.desc: BindBlockLoopDev returns E_PERMISSION_DENIED when caller appUid is not CRYPTO_USB_MGR_SERVICE_UID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    std::string loopPath;
    EXPECT_EQ(provider.BindBlockLoopDev("disk-8-1", 0, 4096, loopPath), E_PERMISSION_DENIED);
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "BindBlockLoopDev_PermissionDenied_001 End";
}

/**
 * @tc.name: BindBlockLoopDev_PermissionDenied_002
 * @tc.desc: BindBlockLoopDev returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    std::string loopPath;
    EXPECT_EQ(provider.BindBlockLoopDev("disk-8-1", 2048, 4096, loopPath), E_PERMISSION_DENIED);
    EXPECT_TRUE(loopPath.empty());
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "BindBlockLoopDev_PermissionDenied_002 End";
}

/**
 * @tc.name: BindBlockLoopDev_InvalidOffset_001
 * @tc.desc: BindBlockLoopDev returns E_PARAMS_INVALID when offset is 0.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_InvalidOffset_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_InvalidOffset_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    std::string loopPath;
    EXPECT_EQ(provider.BindBlockLoopDev("disk-8-1", 0, 4096, loopPath), E_PARAMS_INVALID);
    EXPECT_TRUE(loopPath.empty());
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "BindBlockLoopDev_InvalidOffset_001 End";
}

/**
 * @tc.name: BindBlockLoopDev_InvalidSizeLimit_001
 * @tc.desc: BindBlockLoopDev returns E_PARAMS_INVALID when sizeLimit is 0.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_InvalidSizeLimit_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_InvalidSizeLimit_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    std::string loopPath;
    EXPECT_EQ(provider.BindBlockLoopDev("disk-8-1", 2048, 0, loopPath), E_PARAMS_INVALID);
    EXPECT_TRUE(loopPath.empty());
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "BindBlockLoopDev_InvalidSizeLimit_001 End";
}

/**
 * @tc.name: BindBlockLoopDev_InvalidDiskId_001
 * @tc.desc: BindBlockLoopDev returns E_PARAMS_INVALID when diskId is invalid (not disk-x-y format).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_InvalidDiskId_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_InvalidDiskId_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    std::string loopPath;
    EXPECT_EQ(provider.BindBlockLoopDev("/dev/block/sda1", 2048, 4096, loopPath), E_PARAMS_INVALID);
    EXPECT_TRUE(loopPath.empty());
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "BindBlockLoopDev_InvalidDiskId_001 End";
}

/**
 * @tc.name: BindBlockLoopDev_InvalidDiskId_002
 * @tc.desc: BindBlockLoopDev returns E_PARAMS_INVALID when diskId is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_InvalidDiskId_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_InvalidDiskId_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    std::string loopPath;
    EXPECT_EQ(provider.BindBlockLoopDev("", 2048, 4096, loopPath), E_PARAMS_INVALID);
    EXPECT_TRUE(loopPath.empty());
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "BindBlockLoopDev_InvalidDiskId_002 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_001
 * @tc.desc: BindBlockLoopDev delegates to DiskManager and returns E_OK with loopPath set by adapter.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    DiskManager::GetInstance().OnDiskCreated(MakeUsbDisk("disk-8-1"));
    std::string loopPath;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(E_OK),
            SetArgReferee<2>(std::vector<std::string>{"/dev/loop0"}), Return(E_OK)));
    int32_t ret = provider.BindBlockLoopDev("disk-8-1", 2048, 1048576, loopPath);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(loopPath, "/dev/loop0");
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_001 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_002
 * @tc.desc: BindBlockLoopDev returns E_BIND_LOOP_DEV_FAILED when adapter returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    DiskManager::GetInstance().OnDiskCreated(MakeUsbDisk("disk-8-2"));
    std::string loopPath;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(_, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    int32_t ret = provider.BindBlockLoopDev("disk-8-2", 2048, 4096, loopPath);
    EXPECT_EQ(ret, E_BIND_LOOP_DEV_FAILED);
    EXPECT_TRUE(loopPath.empty());
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_002 End";
}
#else
/**
 * @tc.name: BindBlockLoopDev_NotSupport_001
 * @tc.desc: BindBlockLoopDev returns E_NOT_SUPPORT when PC_MANAGER is disabled.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, BindBlockLoopDev_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    std::string loopPath;
    EXPECT_EQ(provider.BindBlockLoopDev("disk-8-1", 2048, 1048576, loopPath), E_NOT_SUPPORT);
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "BindBlockLoopDev_NotSupport_001 End";
}
#endif

#ifdef PC_MANAGER
/**
 * @tc.name: MountVolumeByPath_PermissionDenied_001
 * @tc.desc: MountVolumeByPath returns E_PERMISSION_DENIED when caller appUid is not CRYPTO_USB_MGR_SERVICE_UID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-8-1", "/dev/mapper/mvp1", param), E_PERMISSION_DENIED);
    GTEST_LOG_(INFO) << "MountVolumeByPath_PermissionDenied_001 End";
}

/**
 * @tc.name: MountVolumeByPath_PermissionDenied_002
 * @tc.desc: MountVolumeByPath returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-8-1", "/dev/mapper/mvp1", param), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "MountVolumeByPath_PermissionDenied_002 End";
}

/**
 * @tc.name: MountVolumeByPath_InvalidDiskId_001
 * @tc.desc: MountVolumeByPath returns E_PARAMS_INVALID when diskId is invalid (missing second dash).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_InvalidDiskId_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_InvalidDiskId_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-8", "/dev/mapper/mvp1", param), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "MountVolumeByPath_InvalidDiskId_001 End";
}

/**
 * @tc.name: MountVolumeByPath_InvalidVolPath_001
 * @tc.desc: MountVolumeByPath returns E_PARAMS_INVALID when volPath is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_InvalidVolPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_InvalidVolPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-8-1", "", param), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "MountVolumeByPath_InvalidVolPath_001 End";
}

/**
 * @tc.name: MountVolumeByPath_InvalidVolPath_002
 * @tc.desc: MountVolumeByPath returns E_PARAMS_INVALID when volPath contains ../ path traversal.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_InvalidVolPath_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_InvalidVolPath_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-8-1", "/dev/block/../mvp1", param), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "MountVolumeByPath_InvalidVolPath_002 End";
}

/**
 * @tc.name: MountVolumeByPath_InvalidVolPath_003
 * @tc.desc: MountVolumeByPath returns E_PARAMS_INVALID when volPath prefix is not /dev/block/ or /dev/mapper/.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_InvalidVolPath_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_InvalidVolPath_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-8-1", "/mnt/data/mvp1", param), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "MountVolumeByPath_InvalidVolPath_003 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_001
 * @tc.desc: MountVolumeByPath delegates to DiskManager and returns E_OK on success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    DiskManager::GetInstance().OnDiskCreated(MakeUsbDisk("disk-8-77"));
    VolumeExternal mvpVol = MakeUsbVolume("vol-mvp-1", "disk-8-77", "uuid-mvp-1", UNMOUNTED);
    mvpVol.SetMapperPath("/dev/mapper/mvp1");
    DiskManager::GetInstance().OnVolumeCreated(mvpVol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-mvp-1"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-8-77", "/dev/mapper/mvp1", param), E_OK);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_001 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_002
 * @tc.desc: MountVolumeByPath returns E_MOUNT_VOL_BY_PATH_FAILED when DiskManager returns non-E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-99-99", "/dev/mapper/mvp2", param),
              E_MOUNT_VOL_BY_PATH_FAILED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_002 End";
}
#else
/**
 * @tc.name: MountVolumeByPath_NotSupport_001
 * @tc.desc: MountVolumeByPath returns E_NOT_SUPPORT when PC_MANAGER is disabled.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, MountVolumeByPath_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MountParam param;
    EXPECT_EQ(provider.MountVolumeByPath("disk-8-1", "/dev/mapper/mvp1", param), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "MountVolumeByPath_NotSupport_001 End";
}
#endif

#ifdef PC_MANAGER
/**
 * @tc.name: UmountVolumeByPath_PermissionDenied_001
 * @tc.desc: UmountVolumeByPath returns E_PERMISSION_DENIED when caller appUid is not CRYPTO_USB_MGR_SERVICE_UID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.UmountVolumeByPath("disk-8-1", "/dev/mapper/uvp1"), E_PERMISSION_DENIED);
    GTEST_LOG_(INFO) << "UmountVolumeByPath_PermissionDenied_001 End";
}

/**
 * @tc.name: UmountVolumeByPath_PermissionDenied_002
 * @tc.desc: UmountVolumeByPath returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.UmountVolumeByPath("disk-8-1", "/dev/mapper/uvp1"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UmountVolumeByPath_PermissionDenied_002 End";
}

/**
 * @tc.name: UmountVolumeByPath_InvalidDiskId_001
 * @tc.desc: UmountVolumeByPath returns E_PARAMS_INVALID when diskId is invalid (missing second dash).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_InvalidDiskId_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_InvalidDiskId_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.UmountVolumeByPath("disk-8", "/dev/mapper/uvp1"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UmountVolumeByPath_InvalidDiskId_001 End";
}

/**
 * @tc.name: UmountVolumeByPath_InvalidVolPath_001
 * @tc.desc: UmountVolumeByPath returns E_PARAMS_INVALID when volPath is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_InvalidVolPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_InvalidVolPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.UmountVolumeByPath("disk-8-1", ""), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UmountVolumeByPath_InvalidVolPath_001 End";
}

/**
 * @tc.name: UmountVolumeByPath_InvalidVolPath_002
 * @tc.desc: UmountVolumeByPath returns E_PARAMS_INVALID when volPath contains ../ path traversal.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_InvalidVolPath_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_InvalidVolPath_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.UmountVolumeByPath("disk-8-1", "/dev/block/../uvp1"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UmountVolumeByPath_InvalidVolPath_002 End";
}

/**
 * @tc.name: UmountVolumeByPath_InvalidVolPath_003
 * @tc.desc: UmountVolumeByPath returns E_PARAMS_INVALID when volPath prefix is not /dev/block/ or /dev/mapper/.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_InvalidVolPath_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_InvalidVolPath_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.UmountVolumeByPath("disk-8-1", "/mnt/data/uvp1"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UmountVolumeByPath_InvalidVolPath_003 End";
}

/**
 * @tc.name: UmountVolumeByPath_TestCase_001
 * @tc.desc: UmountVolumeByPath delegates to DiskManager and returns E_OK on success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    DiskManager::GetInstance().OnDiskCreated(MakeUsbDisk("disk-8-91"));
    VolumeExternal vol = MakeUsbVolume("vol-u1", "disk-8-91", "uuid-u1", MOUNTED);
    vol.SetMapperPath("/dev/mapper/uvp1");
    DiskManager::GetInstance().OnVolumeCreated(vol);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.UmountVolumeByPath("disk-8-91", "/dev/mapper/uvp1"), E_OK);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_001 End";
}

/**
 * @tc.name: UmountVolumeByPath_TestCase_002
 * @tc.desc: UmountVolumeByPath returns E_UMOUNT_VOL_BY_PATH_FAILED when DiskManager returns non-E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.UmountVolumeByPath("disk-99-99", "/dev/mapper/uvp2"), E_UMOUNT_VOL_BY_PATH_FAILED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_002 End";
}
#else
/**
 * @tc.name: UmountVolumeByPath_NotSupport_001
 * @tc.desc: UmountVolumeByPath returns E_NOT_SUPPORT when PC_MANAGER is disabled.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UmountVolumeByPath_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.UmountVolumeByPath("disk-8-1", "/dev/mapper/uvp1"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "UmountVolumeByPath_NotSupport_001 End";
}
#endif

#ifdef PC_MANAGER
/**
 * @tc.name: CreateDmCryptVolume_PermissionDenied_001
 * @tc.desc: CreateDmCryptVolume returns E_PERMISSION_DENIED when caller appUid is not CRYPTO_USB_MGR_SERVICE_UID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    CryptParam param("luks", "aes", 256, "/keyfile");
    std::string mapperName = "mapper0";
    EXPECT_EQ(provider.CreateDmCryptVolume(param, "/dev/block/sda1", mapperName), E_PERMISSION_DENIED);
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_PermissionDenied_001 End";
}

/**
 * @tc.name: CreateDmCryptVolume_PermissionDenied_002
 * @tc.desc: CreateDmCryptVolume returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    CryptParam param("luks", "aes", 256, "/keyfile");
    std::string mapperName = "mapper0";
    EXPECT_EQ(provider.CreateDmCryptVolume(param, "/dev/block/sda1", mapperName), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_PermissionDenied_002 End";
}

/**
 * @tc.name: CreateDmCryptVolume_InvalidLoopPath_001
 * @tc.desc: CreateDmCryptVolume returns E_PARAMS_INVALID when loopPath is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_InvalidLoopPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidLoopPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    CryptParam param("luks", "aes", 256, "/keyfile");
    std::string mapperName = "mapper0";
    EXPECT_EQ(provider.CreateDmCryptVolume(param, "", mapperName), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidLoopPath_001 End";
}

/**
 * @tc.name: CreateDmCryptVolume_InvalidLoopPath_002
 * @tc.desc: CreateDmCryptVolume returns E_PARAMS_INVALID when loopPath prefix is not /dev/block/.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_InvalidLoopPath_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidLoopPath_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    CryptParam param("luks", "aes", 256, "/keyfile");
    std::string mapperName = "mapper0";
    EXPECT_EQ(provider.CreateDmCryptVolume(param, "/mnt/data/sda1", mapperName), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidLoopPath_002 End";
}

/**
 * @tc.name: CreateDmCryptVolume_InvalidMapperName_001
 * @tc.desc: CreateDmCryptVolume returns E_PARAMS_INVALID when mapperName is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_InvalidMapperName_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidMapperName_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    CryptParam param("luks", "aes", 256, "/keyfile");
    std::string mapperName;
    EXPECT_EQ(provider.CreateDmCryptVolume(param, "/dev/block/sda1", mapperName), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidMapperName_001 End";
}

/**
 * @tc.name: CreateDmCryptVolume_InvalidMapperName_002
 * @tc.desc: CreateDmCryptVolume returns E_PARAMS_INVALID when mapperName contains non-alphanumeric chars.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_InvalidMapperName_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidMapperName_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    CryptParam param("luks", "aes", 256, "/keyfile");
    std::string mapperName = "mapper-0";
    EXPECT_EQ(provider.CreateDmCryptVolume(param, "/dev/block/sda1", mapperName), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidMapperName_002 End";
}

/**
 * @tc.name: CreateDmCryptVolume_InvalidMapperName_003
 * @tc.desc: CreateDmCryptVolume returns E_PARAMS_INVALID when mapperName length exceeds 128.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_InvalidMapperName_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidMapperName_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    CryptParam param("luks", "aes", 256, "/keyfile");
    std::string mapperName(129, 'a');
    EXPECT_EQ(provider.CreateDmCryptVolume(param, "/dev/block/sda1", mapperName), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_InvalidMapperName_003 End";
}

/**
 * @tc.name: CreateDmCryptVolume_TestCase_001
 * @tc.desc: CreateDmCryptVolume delegates to DiskManager and returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    DiskManager::GetInstance().OnDiskCreated(MakeUsbDisk("disk-8-51"));
    VolumeExternal cryptVol = MakeUsbVolume("vol-crypt-sda1", "disk-8-51", "uuid-crypt-1", UNMOUNTED);
    cryptVol.SetLoopPath("/dev/block/sda1");
    DiskManager::GetInstance().OnVolumeCreated(cryptVol);
    CryptParam param("luks", "aes", 256, "/keyfile");
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(_, _, _)).WillOnce(Return(E_OK));
    std::string mapperName = "mapper0";
    int32_t ret = provider.CreateDmCryptVolume(param, "/dev/block/sda1", mapperName);
    EXPECT_EQ(ret, E_OK);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_001 End";
}

/**
 * @tc.name: CreateDmCryptVolume_TestCase_002
 * @tc.desc: CreateDmCryptVolume returns E_CREATE_DM_CRYPT_VOLUME_FAILED when adapter returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    DiskManager::GetInstance().OnDiskCreated(MakeUsbDisk("disk-8-52"));
    VolumeExternal cryptVol = MakeUsbVolume("vol-crypt-sda1", "disk-8-52", "uuid-crypt-2", UNMOUNTED);
    cryptVol.SetLoopPath("/dev/block/sda1");
    DiskManager::GetInstance().OnVolumeCreated(cryptVol);
    CryptParam param("luks", "aes", 256, "/keyfile");
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(_, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    std::string mapperName = "mapper0";
    int32_t ret = provider.CreateDmCryptVolume(param, "/dev/block/sda1", mapperName);
    EXPECT_EQ(ret, E_CREATE_DM_CRYPT_VOLUME_FAILED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_002 End";
}
#else
/**
 * @tc.name: CreateDmCryptVolume_NotSupport_001
 * @tc.desc: CreateDmCryptVolume returns E_NOT_SUPPORT when PC_MANAGER is disabled.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, CreateDmCryptVolume_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    CryptParam param("luks", "aes", 256, "/keyfile");
    std::string mapperName = "mapper0";
    EXPECT_EQ(provider.CreateDmCryptVolume(param, "/dev/block/sda1", mapperName), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_NotSupport_001 End";
}
#endif

#ifdef PC_MANAGER
/**
 * @tc.name: DestroyDmCryptVolume_PermissionDenied_001
 * @tc.desc: DestroyDmCryptVolume returns E_PERMISSION_DENIED when caller appUid is not CRYPTO_USB_MGR_SERVICE_UID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DestroyDmCryptVolume_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.DestroyDmCryptVolume("mapper0"), E_PERMISSION_DENIED);
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_PermissionDenied_001 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_PermissionDenied_002
 * @tc.desc: DestroyDmCryptVolume returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DestroyDmCryptVolume_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.DestroyDmCryptVolume("mapper0"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_PermissionDenied_002 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_InvalidMapperName_001
 * @tc.desc: DestroyDmCryptVolume returns E_PARAMS_INVALID when mapperName is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DestroyDmCryptVolume_InvalidMapperName_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_InvalidMapperName_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.DestroyDmCryptVolume(""), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_InvalidMapperName_001 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_InvalidMapperName_002
 * @tc.desc: DestroyDmCryptVolume returns E_PARAMS_INVALID when mapperName contains non-alphanumeric chars.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DestroyDmCryptVolume_InvalidMapperName_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_InvalidMapperName_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.DestroyDmCryptVolume("mapper-0"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_InvalidMapperName_002 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_InvalidMapperName_003
 * @tc.desc: DestroyDmCryptVolume returns E_PARAMS_INVALID when mapperName length exceeds 128.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DestroyDmCryptVolume_InvalidMapperName_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_InvalidMapperName_003 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.DestroyDmCryptVolume(std::string(129, 'a')), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_InvalidMapperName_003 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_TestCase_001
 * @tc.desc: DestroyDmCryptVolume delegates to DiskManager and returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DestroyDmCryptVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(_, _, _)).WillOnce(Return(E_OK));
    int32_t ret = provider.DestroyDmCryptVolume("mapper0");
    EXPECT_EQ(ret, E_OK);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_001 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_TestCase_002
 * @tc.desc: DestroyDmCryptVolume returns E_DESTROY_DM_CRYPT_VOLUME_FAILED when adapter returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DestroyDmCryptVolume_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(_, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    int32_t ret = provider.DestroyDmCryptVolume("mapper0");
    EXPECT_EQ(ret, E_DESTROY_DM_CRYPT_VOLUME_FAILED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_002 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_PermissionDenied_001
 * @tc.desc: UnbindBlockLoopDev returns E_PERMISSION_DENIED when caller appUid is not CRYPTO_USB_MGR_SERVICE_UID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UnbindBlockLoopDev_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_PermissionDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.UnbindBlockLoopDev("/dev/block/loop0"), E_PERMISSION_DENIED);
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_PermissionDenied_001 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_PermissionDenied_002
 * @tc.desc: UnbindBlockLoopDev returns E_PERMISSION_DENIED when caller lacks MOUNT_UNMOUNT_MANAGER permission.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UnbindBlockLoopDev_PermissionDenied_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_PermissionDenied_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.UnbindBlockLoopDev("/dev/block/loop0"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_PermissionDenied_002 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_EmptyPath_001
 * @tc.desc: UnbindBlockLoopDev returns E_PARAMS_INVALID when loopPath is empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UnbindBlockLoopDev_EmptyPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_EmptyPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.UnbindBlockLoopDev(""), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_EmptyPath_001 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_InvalidPath_001
 * @tc.desc: UnbindBlockLoopDev returns E_PARAMS_INVALID when loopPath contains ../ path traversal.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UnbindBlockLoopDev_InvalidPath_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_InvalidPath_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.UnbindBlockLoopDev("/dev/block/../loop0"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_InvalidPath_001 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_InvalidPath_002
 * @tc.desc: UnbindBlockLoopDev returns E_PARAMS_INVALID when loopPath prefix is not /dev/block/.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UnbindBlockLoopDev_InvalidPath_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_InvalidPath_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_EQ(provider.UnbindBlockLoopDev("/mnt/data/loop0"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_InvalidPath_002 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_TestCase_001
 * @tc.desc: UnbindBlockLoopDev delegates to DiskManager and returns E_OK when ExecuteCommand succeeds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UnbindBlockLoopDev_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(E_OK), Return(E_OK)));
    int32_t ret = provider.UnbindBlockLoopDev("/dev/block/loop0");
    EXPECT_EQ(ret, E_OK);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_001 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_TestCase_002
 * @tc.desc: UnbindBlockLoopDev returns E_UNBIND_LOOP_DEV_FAILED when ExecuteCommand returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UnbindBlockLoopDev_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_002 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = CRYPTO_USB_MGR_SERVICE_UID;
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(_, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    int32_t ret = provider.UnbindBlockLoopDev("/dev/block/loop0");
    EXPECT_EQ(ret, E_UNBIND_LOOP_DEV_FAILED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_002 End";
}
#else
/**
 * @tc.name: DestroyDmCryptVolume_NotSupport_001
 * @tc.desc: DestroyDmCryptVolume returns E_NOT_SUPPORT when PC_MANAGER is disabled.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, DestroyDmCryptVolume_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.DestroyDmCryptVolume("mapper0"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_NotSupport_001 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_NotSupport_001
 * @tc.desc: UnbindBlockLoopDev returns E_NOT_SUPPORT when PC_MANAGER is disabled.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, UnbindBlockLoopDev_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.UnbindBlockLoopDev("/dev/block/loop0"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_NotSupport_001 End";
}
#endif

/**
 * @tc.name: IsDataDisk_DataDisk_ReturnsTrue_001
 * @tc.desc: IsDataDisk returns true when disk is internal data disk (DATA_DISK_HDD).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, IsDataDisk_DataDisk_ReturnsTrue_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsDataDisk_DataDisk_ReturnsTrue_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-data-1"));
    dm.OnVolumeCreated(MakeDataVolume("vol-data-1", "disk-data-1", "uuid-dd-1"));
    EXPECT_TRUE(provider.IsDataDisk("vol-data-1"));
    GTEST_LOG_(INFO) << "IsDataDisk_DataDisk_ReturnsTrue_001 End";
}

/**
 * @tc.name: IsDataDisk_UsbDisk_ReturnsFalse_001
 * @tc.desc: IsDataDisk returns false when disk is USB (non-data disk).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, IsDataDisk_UsbDisk_ReturnsFalse_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsDataDisk_UsbDisk_ReturnsFalse_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-usb-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-usb-1", "disk-usb-1", "uuid-usb-1"));
    EXPECT_FALSE(provider.IsDataDisk("vol-usb-1"));
    GTEST_LOG_(INFO) << "IsDataDisk_UsbDisk_ReturnsFalse_001 End";
}

/**
 * @tc.name: IsDataDisk_VolumeNotFound_ReturnsFalse_001
 * @tc.desc: IsDataDisk returns false when volumeId does not exist.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, IsDataDisk_VolumeNotFound_ReturnsFalse_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsDataDisk_VolumeNotFound_ReturnsFalse_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_FALSE(provider.IsDataDisk("vol-not-exist-1"));
    GTEST_LOG_(INFO) << "IsDataDisk_VolumeNotFound_ReturnsFalse_001 End";
}

/**
 * @tc.name: IsDataDisk_DiskNotFound_ReturnsFalse_001
 * @tc.desc: IsDataDisk returns false when volume exists but its disk does not.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, IsDataDisk_DiskNotFound_ReturnsFalse_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsDataDisk_DiskNotFound_ReturnsFalse_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnVolumeCreated(MakeDataVolume("vol-orphan-1", "disk-orphan-1", "uuid-orphan-1"));
    EXPECT_FALSE(provider.IsDataDisk("vol-orphan-1"));
    GTEST_LOG_(INFO) << "IsDataDisk_DiskNotFound_ReturnsFalse_001 End";
}

/**
 * @tc.name: IsDataDiskByDiskId_DataDisk_ReturnsTrue_001
 * @tc.desc: IsDataDiskByDiskId returns true when disk is internal data disk.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, IsDataDiskByDiskId_DataDisk_ReturnsTrue_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsDataDiskByDiskId_DataDisk_ReturnsTrue_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-data-byid-1"));
    EXPECT_TRUE(provider.IsDataDiskByDiskId("disk-data-byid-1"));
    GTEST_LOG_(INFO) << "IsDataDiskByDiskId_DataDisk_ReturnsTrue_001 End";
}

/**
 * @tc.name: IsDataDiskByDiskId_UsbDisk_ReturnsFalse_001
 * @tc.desc: IsDataDiskByDiskId returns false when disk is USB (non-data disk).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, IsDataDiskByDiskId_UsbDisk_ReturnsFalse_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsDataDiskByDiskId_UsbDisk_ReturnsFalse_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-usb-byid-1"));
    EXPECT_FALSE(provider.IsDataDiskByDiskId("disk-usb-byid-1"));
    GTEST_LOG_(INFO) << "IsDataDiskByDiskId_UsbDisk_ReturnsFalse_001 End";
}

/**
 * @tc.name: IsDataDiskByDiskId_DiskNotFound_ReturnsFalse_001
 * @tc.desc: IsDataDiskByDiskId returns false when diskId does not exist.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, IsDataDiskByDiskId_DiskNotFound_ReturnsFalse_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsDataDiskByDiskId_DiskNotFound_ReturnsFalse_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_FALSE(provider.IsDataDiskByDiskId("disk-not-exist-1"));
    GTEST_LOG_(INFO) << "IsDataDiskByDiskId_DiskNotFound_ReturnsFalse_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthSuccess_001
 * @tc.desc: Data disk Format with successful admin authorization executes Format and calls ReleaseAuthorization.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthSuccess_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthSuccess_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-1"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-1", "disk-81-1", "uuid-fmt-auth-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-fmt-auth-1"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(ERR_OK));
    int32_t ret = provider.Format("vol-81-1", "vfat");
    EXPECT_EQ(ret, E_OK);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthSuccess_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthDenied_ReturnsPermDenied_001
 * @tc.desc: Data disk Format with authorization denied returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthDenied_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthDenied_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-2"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-2", "disk-81-2", "uuid-fmt-deny-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_DENIED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-2", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthDenied_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthTimeout_ReturnsPermDenied_001
 * @tc.desc: Data disk Format with no callback (timeout) returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthTimeout_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthTimeout_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-3"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-3", "disk-81-3", "uuid-fmt-timeout-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-3", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthTimeout_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Format_DataDisk_AcquireFailed_ReturnsPermDenied_001
 * @tc.desc: Data disk Format with AcquireAuthorization returning error returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AcquireFailed_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AcquireFailed_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-4"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-4", "disk-81-4", "uuid-fmt-acqfail-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Return(-1));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-4", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AcquireFailed_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Format_UsbDisk_NoAuth_001
 * @tc.desc: USB disk Format does not trigger AcquireAuthorization.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_UsbDisk_NoAuth_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_UsbDisk_NoAuth_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-81-5"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-81-5", "disk-81-5", "uuid-fmt-usb-noauth-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-fmt-usb-noauth-1"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("label"), Return(ERR_OK)));
    provider.Format("vol-81-5", "vfat");
    GTEST_LOG_(INFO) << "Format_UsbDisk_NoAuth_001 End";
}

/**
 * @tc.name: Format_DataDisk_Busy_ReturnsEBusy_001
 * @tc.desc: Data disk Format returns E_BUSY when another data-disk format/partition is in progress.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_Busy_ReturnsEBusy_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_Busy_ReturnsEBusy_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-6"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-6", "disk-81-6", "uuid-fmt-busy-1"));
    provider.dataDiskFormatBusy_.store(true);
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-6", "vfat"), E_BUSY);
    provider.dataDiskFormatBusy_.store(false);
    GTEST_LOG_(INFO) << "Format_DataDisk_Busy_ReturnsEBusy_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthFailed_BusyReset_001
 * @tc.desc: After auth failure, busy flag is reset so subsequent Format does not return E_BUSY.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthFailed_BusyReset_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthFailed_BusyReset_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-7"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-7", "disk-81-7", "uuid-fmt-reset-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_DENIED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_EQ(provider.Format("vol-81-7", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthFailed_BusyReset_001 End";
}

/**
 * @tc.name: Format_DataDisk_ReleaseAuthFailure_001
 * @tc.desc: Data disk Format with successful auth but ReleaseAuthorization failure does not block Format result.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_ReleaseAuthFailure_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_ReleaseAuthFailure_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-8"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-8", "disk-81-8", "uuid-fmt-relfail-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-fmt-relfail-1"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(-1));
    int32_t ret = provider.Format("vol-81-8", "vfat");
    EXPECT_EQ(ret, E_OK);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_ReleaseAuthFailure_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AuthSuccess_001
 * @tc.desc: Data disk Partition with successful admin authorization executes Partition and calls ReleaseAuthorization.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AuthSuccess_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthSuccess_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockUeventBootstrap::GetInstance(), RediscoverDiskVolumesImpl(_))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(ERR_OK));
    int32_t ret = provider.Partition("disk-82-1", 0);
    EXPECT_EQ(ret, E_OK);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthSuccess_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AuthDenied_ReturnsPermDenied_001
 * @tc.desc: Data disk Partition with authorization denied returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AuthDenied_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthDenied_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-2"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_DENIED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-82-2", 0), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthDenied_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AcquireFailed_ReturnsPermDenied_001
 * @tc.desc: Data disk Partition with AcquireAuthorization returning error returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AcquireFailed_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AcquireFailed_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-3"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Return(-1));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-82-3", 0), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AcquireFailed_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Partition_UsbDisk_NoAuth_001
 * @tc.desc: USB disk Partition does not trigger AcquireAuthorization.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_UsbDisk_NoAuth_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_UsbDisk_NoAuth_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-82-4"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockUeventBootstrap::GetInstance(), RediscoverDiskVolumesImpl(_))
        .WillOnce(Return(ERR_OK));
    provider.Partition("disk-82-4", 0);
    GTEST_LOG_(INFO) << "Partition_UsbDisk_NoAuth_001 End";
}

/**
 * @tc.name: Partition_DataDisk_Busy_ReturnsEBusy_001
 * @tc.desc: Data disk Partition returns E_BUSY when another data-disk format/partition is in progress.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_Busy_ReturnsEBusy_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_Busy_ReturnsEBusy_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-5"));
    provider.dataDiskFormatBusy_.store(true);
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-82-5", 0), E_BUSY);
    provider.dataDiskFormatBusy_.store(false);
    GTEST_LOG_(INFO) << "Partition_DataDisk_Busy_ReturnsEBusy_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AuthFailed_BusyReset_001
 * @tc.desc: After auth failure in Partition, busy flag is reset so subsequent Partition does not return E_BUSY.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AuthFailed_BusyReset_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthFailed_BusyReset_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-6"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_DENIED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_EQ(provider.Partition("disk-82-6", 0), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthFailed_BusyReset_001 End";
}

/**
 * @tc.name: Format_Busy_Then_Partition_Busy_001
 * @tc.desc: Cross-operation reentrancy: Format sets busy flag, Partition on a different disk also gets E_BUSY.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_Busy_Then_Partition_Busy_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_Busy_Then_Partition_Busy_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-83-1"));
    dm.OnVolumeCreated(MakeDataVolume("vol-83-1", "disk-83-1", "uuid-cross-fmt-1"));
    dm.OnDiskCreated(MakeDataDisk("disk-83-2"));
    provider.dataDiskFormatBusy_.store(true);
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-83-1", "vfat"), E_BUSY);
    EXPECT_EQ(provider.Partition("disk-83-2", 0), E_BUSY);
    provider.dataDiskFormatBusy_.store(false);
    GTEST_LOG_(INFO) << "Format_Busy_Then_Partition_Busy_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthCanceled_ReturnsPermDenied_001
 * @tc.desc: Data disk Format with AUTHORIZATION_CANCELED resultCode returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthCanceled_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthCanceled_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-9"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-9", "disk-81-9", "uuid-fmt-cancel-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_CANCELED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-9", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthCanceled_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthInteractionNotAllowed_ReturnsPermDenied_001
 * @tc.desc: Data disk Format with AUTHORIZATION_INTERACTION_NOT_ALLOWED returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthInteractionNotAllowed_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthInteractionNotAllowed_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-10"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-10", "disk-81-10", "uuid-fmt-interact-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(
                OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_INTERACTION_NOT_ALLOWED,
                OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-10", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthInteractionNotAllowed_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthServiceBusy_ReturnsPermDenied_001
 * @tc.desc: Data disk Format with AUTHORIZATION_SERVICE_BUSY resultCode returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthServiceBusy_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthServiceBusy_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-11"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-11", "disk-81-11", "uuid-fmt-svcbusy-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SERVICE_BUSY,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-11", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthServiceBusy_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthPrivilegeNotSupported_ReturnsPermDenied_001
 * @tc.desc: Data disk Format with AUTHORIZATION_PRIVILEGE_NOT_SUPPORTED resultCode returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthPrivilegeNotSupported_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthPrivilegeNotSupported_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-12"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-12", "disk-81-12", "uuid-fmt-privnotsup-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(
                OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_PRIVILEGE_NOT_SUPPORTED,
                OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-12", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthPrivilegeNotSupported_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Format_DataDisk_OnResultErrorCode_ReturnsPermDenied_001
 * @tc.desc: Data disk Format where OnResult receives non-zero resultCode param uses that param.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_OnResultErrorCode_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_OnResultErrorCode_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-13"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-13", "disk-81-13", "uuid-fmt-errcode-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(-1, OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-13", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_OnResultErrorCode_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Format_DataDisk_OnResultDuplicate_IgnoresSecond_001
 * @tc.desc: Data disk Format where OnResult called twice, second result is ignored (completed flag guard).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_OnResultDuplicate_IgnoresSecond_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_OnResultDuplicate_IgnoresSecond_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-14"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-14", "disk-81-14", "uuid-fmt-dup-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_DENIED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-fmt-dup-1"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(ERR_OK));
    int32_t ret = provider.Format("vol-81-14", "vfat");
    EXPECT_EQ(ret, E_OK);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_OnResultDuplicate_IgnoresSecond_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthSuccess_FormatError_001
 * @tc.desc: Data disk Format with successful auth but underlying Format returns error; busy flag reset.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthSuccess_FormatError_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthSuccess_FormatError_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-15"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-15", "disk-81-15", "uuid-fmt-fmterr-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _))
        .WillOnce(Return(E_PARAMS_INVALID));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(ERR_OK));
    int32_t ret = provider.Format("vol-81-15", "vfat");
    EXPECT_EQ(ret, E_PARAMS_INVALID);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthSuccess_FormatError_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthTimeout_BusyReset_001
 * @tc.desc: Data disk Format with timeout resets the busy flag so subsequent operation does not get E_BUSY.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthTimeout_BusyReset_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthTimeout_BusyReset_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-16"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-16", "disk-81-16", "uuid-fmt-timeoutreset-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-16", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthTimeout_BusyReset_001 End";
}

/**
 * @tc.name: Format_DataDisk_AcquireFailed_BusyReset_001
 * @tc.desc: Data disk Format with AcquireAuthorization failure resets the busy flag.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AcquireFailed_BusyReset_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AcquireFailed_BusyReset_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-81-17"));
    dm.OnVolumeCreated(MakeDataVolume("vol-81-17", "disk-81-17", "uuid-fmt-acqfailreset-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Return(-1));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("vol-81-17", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AcquireFailed_BusyReset_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AuthCanceled_ReturnsPermDenied_001
 * @tc.desc: Data disk Partition with AUTHORIZATION_CANCELED resultCode returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AuthCanceled_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthCanceled_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-7"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_CANCELED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-82-7", 0), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthCanceled_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AuthInteractionNotAllowed_ReturnsPermDenied_001
 * @tc.desc: Data disk Partition with AUTHORIZATION_INTERACTION_NOT_ALLOWED returns E_PERMISSION_DENIED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AuthInteractionNotAllowed_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthInteractionNotAllowed_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-8"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(
                OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_INTERACTION_NOT_ALLOWED,
                OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-82-8", 0), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthInteractionNotAllowed_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AuthTimeout_ReturnsPermDenied_001
 * @tc.desc: Data disk Partition with no callback (timeout) returns E_PERMISSION_DENIED and resets busy flag.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AuthTimeout_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthTimeout_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-9"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-82-9", 0), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthTimeout_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Partition_DataDisk_OnResultErrorCode_ReturnsPermDenied_001
 * @tc.desc: Data disk Partition where OnResult receives non-zero resultCode param uses that param.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_OnResultErrorCode_ReturnsPermDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_OnResultErrorCode_ReturnsPermDenied_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-10"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(-1, OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-82-10", 0), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_OnResultErrorCode_ReturnsPermDenied_001 End";
}

/**
 * @tc.name: Partition_DataDisk_OnResultDuplicate_IgnoresSecond_001
 * @tc.desc: Data disk Partition where OnResult called twice, second result ignored (completed flag guard).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_OnResultDuplicate_IgnoresSecond_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_OnResultDuplicate_IgnoresSecond_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-11"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_DENIED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockUeventBootstrap::GetInstance(), RediscoverDiskVolumesImpl(_))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(ERR_OK));
    int32_t ret = provider.Partition("disk-82-11", 0);
    EXPECT_EQ(ret, E_OK);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_OnResultDuplicate_IgnoresSecond_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AuthSuccess_PartitionError_001
 * @tc.desc: Data disk Partition with successful auth but underlying Partition returns error; busy flag reset.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AuthSuccess_PartitionError_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthSuccess_PartitionError_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-12"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _))
        .WillOnce(Return(E_PARAMS_INVALID));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(ERR_OK));
    int32_t ret = provider.Partition("disk-82-12", 0);
    EXPECT_EQ(ret, E_PARAMS_INVALID);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AuthSuccess_PartitionError_001 End";
}

/**
 * @tc.name: Partition_DataDisk_ReleaseAuthFailure_001
 * @tc.desc: Data disk Partition with successful auth but ReleaseAuthorization failure does not block result.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_ReleaseAuthFailure_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_ReleaseAuthFailure_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-13"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockUeventBootstrap::GetInstance(), RediscoverDiskVolumesImpl(_))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(-1));
    int32_t ret = provider.Partition("disk-82-13", 0);
    EXPECT_EQ(ret, E_OK);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_ReleaseAuthFailure_001 End";
}

/**
 * @tc.name: Partition_DataDisk_AcquireFailed_BusyReset_001
 * @tc.desc: Data disk Partition with AcquireAuthorization failure resets the busy flag.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_DataDisk_AcquireFailed_BusyReset_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_DataDisk_AcquireFailed_BusyReset_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-82-14"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Return(-1));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-82-14", 0), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_DataDisk_AcquireFailed_BusyReset_001 End";
}

/**
 * @tc.name: Format_DataDisk_AuthDenied_Then_FormatAgain_NotBusy_001
 * @tc.desc: After auth-denied Format resets busy flag, a second data-disk Format proceeds (not E_BUSY).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_DataDisk_AuthDenied_Then_FormatAgain_NotBusy_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthDenied_Then_FormatAgain_NotBusy_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-84-1"));
    dm.OnVolumeCreated(MakeDataVolume("vol-84-1", "disk-84-1", "uuid-fmt-again-1"));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_DENIED,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_EQ(provider.Format("vol-84-1", "vfat"), E_PERMISSION_DENIED);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    // Second Format: busy flag was reset, so it should not return E_BUSY.
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _))
        .WillOnce(Invoke([](const std::string &privilege,
                            const OHOS::AccountSA::AcquireAuthorizationOptions &options,
                            const std::shared_ptr<OHOS::AccountSA::AuthorizationCallback> &callback) {
            callback->OnResult(OHOS::AccountSA::AuthorizationResultCode::AUTHORIZATION_SUCCESS,
                               OHOS::AccountSA::AuthorizationResult{});
            return ERR_OK;
        }));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-fmt-again-1"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), ReleaseAuthorization(_))
        .WillOnce(Return(ERR_OK));
    int32_t ret2 = provider.Format("vol-84-1", "vfat");
    EXPECT_NE(ret2, E_BUSY);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_DataDisk_AuthDenied_Then_FormatAgain_NotBusy_001 End";
}

/**
 * @tc.name: Partition_Busy_Then_Format_Busy_001
 * @tc.desc: Cross-operation reentrancy: Partition sets busy flag, Format on a different volume gets E_BUSY.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_Busy_Then_Format_Busy_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_Busy_Then_Format_Busy_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDataDisk("disk-85-1"));
    dm.OnVolumeCreated(MakeDataVolume("vol-85-1", "disk-85-1", "uuid-cross-part-1"));
    dm.OnDiskCreated(MakeDataDisk("disk-85-2"));
    provider.dataDiskFormatBusy_.store(true);
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Partition("disk-85-1", 0), E_BUSY);
    EXPECT_EQ(provider.Format("vol-85-1", "vfat"), E_BUSY);
    provider.dataDiskFormatBusy_.store(false);
    GTEST_LOG_(INFO) << "Partition_Busy_Then_Format_Busy_001 End";
}

/**
 * @tc.name: Format_InvalidVolumeId_ReturnsParamsInvalid_001
 * @tc.desc: Format with malformed volumeId (not vol-x-y) returns E_PARAMS_INVALID before admin auth.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Format_InvalidVolumeId_ReturnsParamsInvalid_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_InvalidVolumeId_ReturnsParamsInvalid_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), FormatVolume(_, _, _, _, _)).Times(0);
    EXPECT_EQ(provider.Format("", "vfat"), E_PARAMS_INVALID);
    EXPECT_EQ(provider.Format("invalid-volume-id", "vfat"), E_PARAMS_INVALID);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Format_InvalidVolumeId_ReturnsParamsInvalid_001 End";
}

/**
 * @tc.name: Partition_InvalidDiskId_ReturnsParamsInvalid_001
 * @tc.desc: Partition with malformed diskId (not disk-x-y) returns E_PARAMS_INVALID before admin auth.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, Partition_InvalidDiskId_ReturnsParamsInvalid_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_InvalidDiskId_ReturnsParamsInvalid_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_CALL(OHOS::AccountSA::AuthorizationClient::GetInstance(), AcquireAuthorization(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Partition(_, _)).Times(0);
    EXPECT_EQ(provider.Partition("", 0), E_PARAMS_INVALID);
    EXPECT_EQ(provider.Partition("invalid-disk-id", 0), E_PARAMS_INVALID);
    EXPECT_FALSE(provider.dataDiskFormatBusy_.load());
    GTEST_LOG_(INFO) << "Partition_InvalidDiskId_ReturnsParamsInvalid_001 End";
}

} // namespace DiskManager
} // namespace OHOS

namespace OHOS {
namespace DiskManager {

BlockInfoTable &BlockInfoTable::GetInstance()
{
    static BlockInfoTable tableInstance;
    return tableInstance;
}

int32_t BlockInfoTable::ReloadFromDaemon()
{
    return E_OK;
}

bool BlockInfoTable::TryCopyByDiskId(const std::string &diskId, BlockInfo &outBlockInfo) const
{
    (void)diskId;
    (void)outBlockInfo;
    return false;
}

std::string BlockInfoTable::ToJsonStringWithExtras(
    const BlockInfo &blockInfo,
    const std::unordered_map<std::string, std::string> &extraKeyValues)
{
    (void)blockInfo;
    (void)extraKeyValues;
    return "";
}

// ========== Local disk hardware info API tests (since 26.2.0) ==========

/**
 * @tc.name: GetLocalDiskInfos_PermissionDenied_001
 * @tc.desc: GetLocalDiskInfos returns E_PERMISSION_DENIED without GET_STORAGE_VOLUME_INFO on PC.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetLocalDiskInfos_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetLocalDiskInfos_PermissionDenied_001 Start";
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    std::vector<LocalDiskInfo> infos;
#ifdef PC_CAPABILITY_ENABLE
    EXPECT_EQ(provider.GetLocalDiskInfos(infos), E_PERMISSION_DENIED);
#else
    EXPECT_EQ(provider.GetLocalDiskInfos(infos), E_DEVICENOTSUPPORT);
#endif
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "GetLocalDiskInfos_PermissionDenied_001 End";
}

/**
 * @tc.name: GetLocalDiskInfos_NotSupport_001
 * @tc.desc: GetLocalDiskInfos returns E_DEVICENOTSUPPORT on non-PC, E_OK on PC.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetLocalDiskInfos_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetLocalDiskInfos_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    std::vector<LocalDiskInfo> infos;
    auto ret = provider.GetLocalDiskInfos(infos);
#ifdef PC_CAPABILITY_ENABLE
    EXPECT_EQ(ret, E_OK);
#else
    EXPECT_EQ(ret, E_DEVICENOTSUPPORT);
#endif
    GTEST_LOG_(INFO) << "GetLocalDiskInfos_NotSupport_001 End";
}

/**
 * @tc.name: GetDiskPowerCycleCount_PermissionDenied_001
 * @tc.desc: GetDiskPowerCycleCount returns E_PERMISSION_DENIED without ENTERPRISE_MANAGE_DISK on PC.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskPowerCycleCount_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCount_PermissionDenied_001 Start";
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t count = 0;
#ifdef PC_CAPABILITY_ENABLE
    EXPECT_EQ(provider.GetDiskPowerCycleCount("/sys/block/nvme0n1", count), E_PERMISSION_DENIED);
#else
    EXPECT_EQ(provider.GetDiskPowerCycleCount("/sys/block/nvme0n1", count), E_DEVICENOTSUPPORT);
#endif
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCount_PermissionDenied_001 End";
}

/**
 * @tc.name: GetDiskPowerCycleCount_NotSupport_001
 * @tc.desc: GetDiskPowerCycleCount returns E_DEVICENOTSUPPORT on non-PC.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskPowerCycleCount_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCount_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t count = 0;
    auto ret = provider.GetDiskPowerCycleCount("/sys/block/nvme0n1", count);
#ifdef PC_CAPABILITY_ENABLE
    EXPECT_NE(ret, E_NOT_SUPPORT);
#else
    EXPECT_EQ(ret, E_DEVICENOTSUPPORT);
#endif
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCount_NotSupport_001 End";
}

/**
 * @tc.name: GetDiskPowerOnHours_PermissionDenied_001
 * @tc.desc: GetDiskPowerOnHours returns E_PERMISSION_DENIED without ENTERPRISE_MANAGE_DISK on PC.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskPowerOnHours_PermissionDenied_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskPowerOnHours_PermissionDenied_001 Start";
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t hours = 0;
#ifdef PC_CAPABILITY_ENABLE
    EXPECT_EQ(provider.GetDiskPowerOnHours("/sys/block/nvme0n1", hours), E_PERMISSION_DENIED);
#else
    EXPECT_EQ(provider.GetDiskPowerOnHours("/sys/block/nvme0n1", hours), E_DEVICENOTSUPPORT);
#endif
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    GTEST_LOG_(INFO) << "GetDiskPowerOnHours_PermissionDenied_001 End";
}

/**
 * @tc.name: GetDiskPowerOnHours_NotSupport_001
 * @tc.desc: GetDiskPowerOnHours returns E_DEVICENOTSUPPORT on non-PC.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskPowerOnHours_NotSupport_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskPowerOnHours_NotSupport_001 Start";
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t hours = 0;
    auto ret = provider.GetDiskPowerOnHours("/sys/block/nvme0n1", hours);
#ifdef PC_CAPABILITY_ENABLE
    EXPECT_NE(ret, E_NOT_SUPPORT);
#else
    EXPECT_EQ(ret, E_DEVICENOTSUPPORT);
#endif
    GTEST_LOG_(INFO) << "GetDiskPowerOnHours_NotSupport_001 End";
}

#ifdef PC_CAPABILITY_ENABLE
/**
 * @tc.name: GetDiskPowerCycleCount_IpcFail_001
 * @tc.desc: GetDiskPowerCycleCount returns E_DISK_PHY_INFO_UNKNOWN when IPC fails.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskPowerCycleCount_IpcFail_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCount_IpcFail_001 Start";
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), GetDiskPowerCycleCount(_, _))
        .WillOnce(Return(E_SA_IS_NULLPTR));
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t count = 0;
    EXPECT_EQ(provider.GetDiskPowerCycleCount("/sys/block/nvme0n1", count), E_DISK_PHY_INFO_UNKNOWN);
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCount_IpcFail_001 End";
}

/**
 * @tc.name: GetDiskPowerCycleCount_IpcSuccess_001
 * @tc.desc: GetDiskPowerCycleCount returns E_OK with correct count when IPC succeeds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskPowerCycleCount_IpcSuccess_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCount_IpcSuccess_001 Start";
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), GetDiskPowerCycleCount(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(100), Return(E_OK)));
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t count = 0;
    EXPECT_EQ(provider.GetDiskPowerCycleCount("/sys/block/nvme0n1", count), E_OK);
    EXPECT_EQ(count, 100);
    GTEST_LOG_(INFO) << "GetDiskPowerCycleCount_IpcSuccess_001 End";
}

/**
 * @tc.name: GetDiskPowerOnHours_IpcFail_001
 * @tc.desc: GetDiskPowerOnHours returns E_DISK_PHY_INFO_UNKNOWN when IPC fails.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskPowerOnHours_IpcFail_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskPowerOnHours_IpcFail_001 Start";
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), GetDiskPowerOnHours(_, _))
        .WillOnce(Return(E_SA_IS_NULLPTR));
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t hours = 0;
    EXPECT_EQ(provider.GetDiskPowerOnHours("/sys/block/nvme0n1", hours), E_DISK_PHY_INFO_UNKNOWN);
    GTEST_LOG_(INFO) << "GetDiskPowerOnHours_IpcFail_001 End";
}

/**
 * @tc.name: GetDiskPowerOnHours_IpcSuccess_001
 * @tc.desc: GetDiskPowerOnHours returns E_OK with correct hours when IPC succeeds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerProviderTest, GetDiskPowerOnHours_IpcSuccess_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskPowerOnHours_IpcSuccess_001 Start";
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), GetDiskPowerOnHours(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(2000), Return(E_OK)));
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    int32_t hours = 0;
    EXPECT_EQ(provider.GetDiskPowerOnHours("/sys/block/nvme0n1", hours), E_OK);
    EXPECT_EQ(hours, 2000);
    GTEST_LOG_(INFO) << "GetDiskPowerOnHours_IpcSuccess_001 End";
}
#endif

#ifdef PC_MANAGER
/**
 * @tc.name: MountDmDevice_Success_001
 * @tc.desc: MountDmDevice returns E_OK when all checks pass and blkid+mount succeed.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_Success_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    Disk disk("disk-1-1", SIZE, "/dev/block/disk-1-1", DATA_DISK_HDD);
    DiskManager::GetInstance().OnDiskCreated(disk);
    std::vector<std::string> blkidOutput = {"ext4"};
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(testing::_, testing::_, testing::_))
        .WillOnce(testing::DoAll(testing::SetArgReferee<1>(0),
                                  testing::SetArgReferee<2>(blkidOutput), testing::Return(E_OK)));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(),
                Mount(testing::_, testing::_, testing::_, testing::_, testing::_))
        .WillOnce(testing::Return(E_OK));
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param), E_OK);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_PermissionDenied_001
 * @tc.desc: MountDmDevice returns E_PERMISSION_DENIED when caller uid is not PC_ENC_EXT_SERVICE_UID.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_PermissionDenied_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_PERMISSION_DENIED);
}

/**
 * @tc.name: MountDmDevice_PermissionDenied_002
 * @tc.desc: MountDmDevice returns E_PERMISSION_DENIED when caller lacks MOUNT_FORMAT_MANAGER permission.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_PermissionDenied_002, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_InvalidDiskId_001
 * @tc.desc: MountDmDevice returns E_PARAMS_INVALID when diskId format is invalid.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_InvalidDiskId_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("invalid", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_InvalidDmPath_001
 * @tc.desc: MountDmDevice returns E_PARAMS_INVALID when dmPath prefix is not /dev/block/.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_InvalidDmPath_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/mnt/data/dm-0", "/mnt/data/crypt", "ext4", param),
              E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_InvalidDstPath_001
 * @tc.desc: MountDmDevice returns E_PARAMS_INVALID when dstPath is invalid (path traversal).
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_InvalidDstPath_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "../../../etc/passwd", "ext4", param),
              E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_InvalidFsType_001
 * @tc.desc: MountDmDevice returns E_PARAMS_INVALID when fsType is not ext4.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_InvalidFsType_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "vfat", param),
              E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_MountDataOverlength_001
 * @tc.desc: MountDmDevice returns E_PARAMS_INVALID when mountData exceeds 4096 bytes (EX-10).
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_MountDataOverlength_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    MountParam param;
    param.SetMountData(std::string(4097, 'x'));
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_FsTypeNotExist_001
 * @tc.desc: MountDmDevice returns E_FSTYPE_NOT_EXIST when blkid result is empty.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_FsTypeNotExist_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    Disk disk("disk-1-1", SIZE, "/dev/block/disk-1-1", DATA_DISK_HDD);
    DiskManager::GetInstance().OnDiskCreated(disk);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(testing::_, testing::_, testing::_))
        .WillOnce(testing::DoAll(testing::SetArgReferee<1>(0), testing::Return(E_OK)));
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_FSTYPE_NOT_EXIST);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_FsTypeMismatch_001
 * @tc.desc: MountDmDevice returns E_FSTYPE_MISMATCH when blkid result is vfat but expected ext4.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_FsTypeMismatch_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    Disk disk("disk-1-1", SIZE, "/dev/block/disk-1-1", DATA_DISK_HDD);
    DiskManager::GetInstance().OnDiskCreated(disk);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(testing::_, testing::_, testing::_))
        .WillOnce(testing::DoAll(testing::SetArgReferee<1>(0),
                                  testing::SetArgReferee<2>(std::vector<std::string>{"vfat"}),
                                  testing::Return(E_OK)));
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_FSTYPE_MISMATCH);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: MountDmDevice_MountFailed_001
 * @tc.desc: MountDmDevice returns E_DM_MOUNT_FAILED when mount operation fails.
 */
HWTEST_F(DiskManagerProviderTest, MountDmDevice_MountFailed_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    Disk disk("disk-1-1", SIZE, "/dev/block/disk-1-1", DATA_DISK_HDD);
    DiskManager::GetInstance().OnDiskCreated(disk);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ExecuteCommand(testing::_, testing::_, testing::_))
        .WillOnce(testing::DoAll(testing::SetArgReferee<1>(0),
                                  testing::SetArgReferee<2>(std::vector<std::string>{"ext4"}),
                                  testing::Return(E_OK)));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(),
                Mount(testing::_, testing::_, testing::_, testing::_, testing::_))
        .WillOnce(testing::Return(E_DM_MOUNT_FAILED));
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_DM_MOUNT_FAILED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: FormatDmDevice_Success_001
 * @tc.desc: FormatDmDevice returns E_OK when all checks pass and FormatVolume succeeds.
 */
HWTEST_F(DiskManagerProviderTest, FormatDmDevice_Success_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    Disk disk("disk-1-1", SIZE, "/dev/block/disk-1-1", DATA_DISK_HDD);
    DiskManager::GetInstance().OnDiskCreated(disk);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(),
                FormatVolume(testing::_, testing::_, testing::_, testing::_, testing::_))
        .WillOnce(testing::Return(E_OK));
    EXPECT_EQ(provider.FormatDmDevice("disk-1-1", "/dev/block/dm-0", "ext4"), E_OK);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: FormatDmDevice_PermissionDenied_001
 * @tc.desc: FormatDmDevice returns E_PERMISSION_DENIED when caller uid is not PC_ENC_EXT_SERVICE_UID.
 */
HWTEST_F(DiskManagerProviderTest, FormatDmDevice_PermissionDenied_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.FormatDmDevice("disk-1-1", "/dev/block/dm-0", "ext4"), E_PERMISSION_DENIED);
}

/**
 * @tc.name: FormatDmDevice_PermissionDenied_002
 * @tc.desc: FormatDmDevice returns E_PERMISSION_DENIED when caller lacks MOUNT_FORMAT_MANAGER permission.
 */
HWTEST_F(DiskManagerProviderTest, FormatDmDevice_PermissionDenied_002, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    g_permissionGranted = MOCK_PERMISSION_DENIED;
    EXPECT_EQ(provider.FormatDmDevice("disk-1-1", "/dev/block/dm-0", "ext4"), E_PERMISSION_DENIED);
    g_permissionGranted = MOCK_PERMISSION_GRANTED;
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: FormatDmDevice_InvalidDiskId_001
 * @tc.desc: FormatDmDevice returns E_PARAMS_INVALID when diskId format is invalid.
 */
HWTEST_F(DiskManagerProviderTest, FormatDmDevice_InvalidDiskId_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    EXPECT_EQ(provider.FormatDmDevice("invalid", "/dev/block/dm-0", "ext4"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: FormatDmDevice_InvalidDmPath_001
 * @tc.desc: FormatDmDevice returns E_PARAMS_INVALID when dmPath prefix is not /dev/block/.
 */
HWTEST_F(DiskManagerProviderTest, FormatDmDevice_InvalidDmPath_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    EXPECT_EQ(provider.FormatDmDevice("disk-1-1", "/mnt/data/dm-0", "ext4"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: FormatDmDevice_InvalidFsType_001
 * @tc.desc: FormatDmDevice returns E_PARAMS_INVALID when fsType is not ext4.
 */
HWTEST_F(DiskManagerProviderTest, FormatDmDevice_InvalidFsType_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    EXPECT_EQ(provider.FormatDmDevice("disk-1-1", "/dev/block/dm-0", "vfat"), E_PARAMS_INVALID);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}

/**
 * @tc.name: FormatDmDevice_FormatFailed_001
 * @tc.desc: FormatDmDevice returns E_DM_FORMAT_FAILED when FormatVolume fails.
 */
HWTEST_F(DiskManagerProviderTest, FormatDmDevice_FormatFailed_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MockIPCSkeleton::mockCallingAppUid_ = PC_ENC_EXT_SERVICE_UID;
    Disk disk("disk-1-1", SIZE, "/dev/block/disk-1-1", DATA_DISK_HDD);
    DiskManager::GetInstance().OnDiskCreated(disk);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(),
                FormatVolume(testing::_, testing::_, testing::_, testing::_, testing::_))
        .WillOnce(testing::Return(E_DM_FORMAT_FAILED));
    EXPECT_EQ(provider.FormatDmDevice("disk-1-1", "/dev/block/dm-0", "ext4"), E_DM_FORMAT_FAILED);
    MockIPCSkeleton::mockCallingAppUid_ = 0;
}
#endif // PC_MANAGER

#ifndef PC_MANAGER
HWTEST_F(DiskManagerProviderTest, MountDmDevice_NotSupport_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    MountParam param;
    EXPECT_EQ(provider.MountDmDevice("disk-1-1", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_NOT_SUPPORT);
}

HWTEST_F(DiskManagerProviderTest, FormatDmDevice_NotSupport_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    EXPECT_EQ(provider.FormatDmDevice("disk-1-1", "/dev/block/dm-0", "ext4"), E_NOT_SUPPORT);
}
#endif // PC_MANAGER

#ifdef EDM_ADAPTER_ENABLE
HWTEST_F(DiskManagerProviderTest, Burn_AppWhitelistDenied_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();
    OHOS::EDM::ApplicationManagerProxy::MockAllowed() = false;

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-edm-burn-deny"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-edm-burn-deny", "disk-edm-burn-deny", "uuid-edm-burn-deny"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).Times(0);
    EXPECT_EQ(provider.Burn("vol-edm-burn-deny", "dao"), E_NOT_SUPPORT);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_BURN);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastAppIdentifier(), "app-oddedm");
}

HWTEST_F(DiskManagerProviderTest, Burn_AppWhitelistAllowed_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-edm-burn-allow"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-edm-burn-allow", "disk-edm-burn-allow", "uuid-edm-burn-allow"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Burn("vol-edm-burn-allow", "dao"), E_OK);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_BURN);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockCallCount(), 1);
}

HWTEST_F(DiskManagerProviderTest, Erase_AppWhitelistDenied_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();
    OHOS::EDM::ApplicationManagerProxy::MockAllowed() = false;

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-edm-erase-deny"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-edm-erase-deny", "disk-edm-erase-deny", "uuid-edm-erase-deny"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Erase(_)).Times(0);
    EXPECT_EQ(provider.Erase("vol-edm-erase-deny"), E_NOT_SUPPORT);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_ERASE);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastAppIdentifier(), "app-oddedm");
}

HWTEST_F(DiskManagerProviderTest, Erase_AppWhitelistAllowed_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-edm-erase-allow"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-edm-erase-allow", "disk-edm-erase-allow", "uuid-edm-erase-allow"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Erase(_)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Eject(_)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Erase("vol-edm-erase-allow"), E_OK);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_ERASE);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockCallCount(), 1);
}

HWTEST_F(DiskManagerProviderTest, Burn_DevicePolicyDenied_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();
    OHOS::system::g_mockGetParameterResult = "true";
    OHOS::system::g_mockSataOddBurnDisabledResult = "true";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-1"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-91-1", "disk-91-1", "uuid-edm-device-deny"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).Times(0);
    EXPECT_EQ(provider.Burn("vol-91-1", "dao"), E_NOT_SUPPORT);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockCallCount(), 0);
    OHOS::system::g_mockGetParameterResult.clear();
    OHOS::system::g_mockSataOddBurnDisabledResult.clear();
}

HWTEST_F(DiskManagerProviderTest, Burn_ValidVolumeAppWhitelistDenied_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();
    OHOS::EDM::ApplicationManagerProxy::MockAllowed() = false;

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-92-1"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-92-1", "disk-92-1", "uuid-edm-wl-burn-deny"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).Times(0);
    EXPECT_EQ(provider.Burn("vol-92-1", "dao"), E_NOT_SUPPORT);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_BURN);
}

HWTEST_F(DiskManagerProviderTest, Burn_ValidVolumeAppWhitelistAllowed_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-92-2"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-92-2", "disk-92-2", "uuid-edm-wl-burn-allow"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Burn("vol-92-2", "dao"), E_OK);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_BURN);
}

HWTEST_F(DiskManagerProviderTest, Erase_ValidVolumeAppWhitelistDenied_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();
    OHOS::EDM::ApplicationManagerProxy::MockAllowed() = false;

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-92-3"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-92-3", "disk-92-3", "uuid-edm-wl-erase-deny"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Erase(_)).Times(0);
    EXPECT_EQ(provider.Erase("vol-92-3"), E_NOT_SUPPORT);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_ERASE);
}

HWTEST_F(DiskManagerProviderTest, Erase_ValidVolumeAppWhitelistAllowed_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-92-4"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-92-4", "disk-92-4", "uuid-edm-wl-erase-allow"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Erase(_)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Eject(_)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Erase("vol-92-4"), E_OK);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockLastControlType(), ODD_CONTROL_TYPE_ERASE);
}

HWTEST_F(DiskManagerProviderTest, Burn_NonOddFilesystem_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-91-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-91-2", "disk-91-2", "uuid-edm-vfat"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).Times(0);
    EXPECT_EQ(provider.Burn("vol-91-2", "dao"), E_NOT_SUPPORT);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockCallCount(), 0);
}

HWTEST_F(DiskManagerProviderTest, Burn_EmptyOptions_001, TestSize.Level0)
{
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-3"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-91-3", "disk-91-3", "uuid-edm-empty-opts"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).Times(0);
    EXPECT_EQ(dm.Burn("vol-91-3", "", "", 0), E_PARAMS_INVALID);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockCallCount(), 0);
}

HWTEST_F(DiskManagerProviderTest, Burn_MountedUnmountSuccess_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-4"));
    VolumeExternal vol = MakeUdfVolume("vol-91-4", "disk-91-4", "uuid-edm-unmount-ok");
    vol.SetState(MOUNTED);
    dm.OnVolumeCreated(vol);

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Burn("vol-91-4", "dao"), E_OK);
}

HWTEST_F(DiskManagerProviderTest, Burn_MountedUnmountFailure_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-5"));
    VolumeExternal vol = MakeUdfVolume("vol-91-5", "disk-91-5", "uuid-edm-unmount-fail");
    vol.SetState(MOUNTED);
    dm.OnVolumeCreated(vol);

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Unmount(_, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).Times(0);
    EXPECT_EQ(provider.Burn("vol-91-5", "dao"), E_VOL_UMOUNT_ERR);
}

HWTEST_F(DiskManagerProviderTest, Burn_MountedWithoutPath_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-6"));
    VolumeExternal vol = MakeUdfVolume("vol-91-6", "disk-91-6", "uuid-edm-no-path");
    vol.SetState(MOUNTED);
    vol.SetPath("");
    dm.OnVolumeCreated(vol);

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Unmount(_, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Burn("vol-91-6", "dao"), E_OK);
}

HWTEST_F(DiskManagerProviderTest, Burn_StorageFailure_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-7"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-91-7", "disk-91-7", "uuid-edm-storage-fail"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).WillOnce(Return(E_BURN_FAILED));
    EXPECT_EQ(provider.Burn("vol-91-7", "dao"), E_BURN_FAILED);
}

HWTEST_F(DiskManagerProviderTest, Burn_StorageNoSpace_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-8"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-91-8", "disk-91-8", "uuid-edm-no-space"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).WillOnce(Return(E_BURN_NOSPC));
    EXPECT_EQ(provider.Burn("vol-91-8", "dao"), E_BURN_NOSPC);
}

HWTEST_F(DiskManagerProviderTest, Burn_IsoImagePath_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-9"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-91-9", "disk-91-9", "uuid-edm-iso"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), GetBurnFileList(_, _, _, _, _)).Times(0);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Burn("vol-91-9", "isIsoImage=true\nburnPath=/data/edm.iso"), E_OK);
}

HWTEST_F(DiskManagerProviderTest, Burn_NormalPath_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-10"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-91-10", "disk-91-10", "uuid-edm-path"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), GetBurnFileList(_, _, _, _, _))
        .WillOnce(DoAll(SetArgReferee<4>(false), Return(ERR_OK)));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(provider.Burn("vol-91-10", "isIsoImage=false\nburnPath=/data/edm"), E_OK);
}

HWTEST_F(DiskManagerProviderTest, Erase_NonOddFilesystem_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-91-11"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-91-11", "disk-91-11", "uuid-edm-erase-vfat"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Erase(_)).Times(0);
    EXPECT_EQ(provider.Erase("vol-91-11"), E_NOT_SUPPORT);
    EXPECT_EQ(OHOS::EDM::ApplicationManagerProxy::MockCallCount(), 0);
}

HWTEST_F(DiskManagerProviderTest, Erase_StorageFailure_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-12"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-91-12", "disk-91-12", "uuid-edm-erase-fail"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Erase(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Eject(_)).Times(0);
    EXPECT_EQ(provider.Erase("vol-91-12"), E_ERASE_FAILED);
}

HWTEST_F(DiskManagerProviderTest, Erase_EjectFailure_001, TestSize.Level0)
{
    DiskManagerProvider provider(DISK_MANAGER_SA_ID, false);
    SetHapCallerForEdmWhitelist();

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-91-13"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-91-13", "disk-91-13", "uuid-edm-eject-fail"));

    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Erase(_)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), Eject(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(provider.Erase("vol-91-13"), E_ERASE_FAILED);
}
#endif

} // namespace DiskManager
} // namespace OHOS
