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
#include <algorithm>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <securec.h>
#include <sstream>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <thread>
#include <unistd.h>
#include <nlohmann/json.hpp>

#define private public
#define protected public
#include "disk_manager.h"
#undef private
#undef protected

#include "disk.h"
#include "mount_param.h"
#include "volume_external.h"
#include "volume_core.h"
#include "disk_manager_client.h"
#include "disk_manager_utils.h"
#include "partition_types.h"
#include "storage_spec_models.h"
#include "disk_manager_errno.h"
#include "disk_manager_napi_errno.h"
#include "errors.h"
#include "mock_storage_daemon_adapter.h"
#include "mock_usb_fuse_adapter.h"
#include "mock_parameter_find.h"
#include "notification/common_event_publisher.h"
#include "disk_manager_hilog.h"

#ifdef EDM_ADAPTER_ENABLE
#include "adapter/edm_adapter.h"
#include "mock_parameters.h"
#endif

namespace OHOS {
namespace DiskManager {

using namespace testing;
using namespace testing::ext;

namespace {
const int64_t SIZE = 4096;
const uint32_t VALUESIZE = 5;

constexpr uint32_t FILLED_SEQ_MAX = 1000;

Disk MakeUsbDisk(const std::string &diskId = "disk-8-1")
{
    return Disk(diskId, SIZE, "/dev/block/" + diskId, USB_FLAG);
}

Disk MakeSdDisk(const std::string &diskId = "disk-77-1")
{
    return Disk(diskId, SIZE, "/dev/block/" + diskId, SD_FLAG);
}

Disk MakeCdDisk(const std::string &diskId = "disk-9-1")
{
    return Disk(diskId, SIZE, "/dev/block/" + diskId, CD_FLAG);
}

Disk MakeSsdDisk(const std::string &diskId = "disk-77-2")
{
    Disk d(diskId, SIZE, "/dev/block/" + diskId, DATA_DISK_SSD);
    d.SetDiskType(DATA_DISK_SSD);
    return d;
}

Disk MakeHddDisk(const std::string &diskId = "disk-77-3")
{
    Disk d(diskId, SIZE, "/dev/block/" + diskId, DATA_DISK_HDD);
    d.SetDiskType(DATA_DISK_HDD);
    return d;
}

Disk MakeDvrDisk(const std::string &diskId = "disk-77-4")
{
    Disk d(diskId, SIZE, "/dev/block/" + diskId, DVR_USB);
    d.SetDiskType(DVR_USB);
    return d;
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

VolumeExternal MakeMtpVolume(const std::string &volId = "vol-9-1",
                             const std::string &diskId = "disk-8-1",
                             const std::string &fsUuid = "uuid-vol-61-1")
{
    VolumeCore core(volId, EXTERNAL, diskId, UNMOUNTED);
    VolumeExternal v(core);
    v.SetFlags(USB_FLAG);
    v.SetFsType(static_cast<int32_t>(MTP));
    v.SetFsUuid(fsUuid);
    return v;
}

VolumeExternal MakeUdfVolume(const std::string &volId = "vol-77-1",
                             const std::string &diskId = "disk-9-1",
                             const std::string &fsUuid = "uuid-udf-1")
{
    VolumeCore core(volId, EXTERNAL, diskId, MOUNTED);
    VolumeExternal v(core);
    v.SetFlags(CD_FLAG);
    v.SetFsType(static_cast<int32_t>(UDF));
    v.SetFsUuid(fsUuid);
    v.SetPath("/mnt/data/external/" + fsUuid);
    return v;
}

void ClearDiskManagerState()
{
    g_mockFindParameterResult = 1;
    strcpy_s(g_mockParameterValue, sizeof(g_mockParameterValue), "false");
    g_mockGetParameterValueResult = VALUESIZE;
    auto &dm = DiskManager::GetInstance();
    dm.partitionTableMap_.clear();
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

class DiskManagerTest : public testing::Test {
public:
    static void SetUpTestCase(void)
    {
        testing::Mock::AllowLeak(&MockStorageDaemonAdapter::GetInstance());
        testing::Mock::AllowLeak(&MockUsbFuseAdapter::GetInstance());
        GTEST_LOG_(INFO) << "DiskManagerTest SetUpTestCase";
    }

    static void TearDownTestCase(void)
    {
        GTEST_LOG_(INFO) << "DiskManagerTest TearDownTestCase";
    }

    void SetUp() override
    {
        ClearDiskManagerState();
        testing::Mock::VerifyAndClearExpectations(&MockStorageDaemonAdapter::GetInstance());
        testing::Mock::VerifyAndClearExpectations(&MockUsbFuseAdapter::GetInstance());
        GTEST_LOG_(INFO) << "DiskManagerTest SetUp";
    }

    void TearDown() override
    {
        ClearDiskManagerState();
        GTEST_LOG_(INFO) << "DiskManagerTest TearDown";
    }
};

/**
 * @tc.name: OnDiskCreated_TestCase_001
 * @tc.desc: Normal disk creation returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnDiskCreated_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnDiskCreated_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk();
    EXPECT_EQ(dm.OnDiskCreated(disk), DiskManagerErrNo::E_OK);
    EXPECT_TRUE(dm.HasDisk(disk.GetDiskId()));
    GTEST_LOG_(INFO) << "OnDiskCreated_TestCase_001 End";
}

/**
 * @tc.name: OnDiskCreated_TestCase_002
 * @tc.desc: Duplicate disk creation returns E_DISK_HAS_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnDiskCreated_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnDiskCreated_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk();
    EXPECT_EQ(dm.OnDiskCreated(disk), DiskManagerErrNo::E_OK);
    EXPECT_EQ(dm.OnDiskCreated(disk), DiskManagerErrNo::E_DISK_HAS_EXIST);
    GTEST_LOG_(INFO) << "OnDiskCreated_TestCase_002 End";
}

/**
 * @tc.name: OnDiskCreated_TestCase_003
 * @tc.desc: Create different disk types (SD, CD, SSD, HDD).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnDiskCreated_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnDiskCreated_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.OnDiskCreated(MakeSdDisk("disk-10-2")), DiskManagerErrNo::E_OK);
    EXPECT_EQ(dm.OnDiskCreated(MakeCdDisk("disk-9-2")), DiskManagerErrNo::E_OK);
    EXPECT_EQ(dm.OnDiskCreated(MakeSsdDisk("disk-11-2")), DiskManagerErrNo::E_OK);
    EXPECT_EQ(dm.OnDiskCreated(MakeHddDisk("disk-12-2")), DiskManagerErrNo::E_OK);
    EXPECT_TRUE(dm.HasDisk("disk-10-2"));
    EXPECT_TRUE(dm.HasDisk("disk-9-2"));
    EXPECT_TRUE(dm.HasDisk("disk-11-2"));
    EXPECT_TRUE(dm.HasDisk("disk-12-2"));
    GTEST_LOG_(INFO) << "OnDiskCreated_TestCase_003 End";
}

/**
 * @tc.name: HasDisk_TestCase_001
 * @tc.desc: HasDisk returns true for existing disk.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, HasDisk_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "HasDisk_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk();
    dm.OnDiskCreated(disk);
    EXPECT_TRUE(dm.HasDisk(disk.GetDiskId()));
    GTEST_LOG_(INFO) << "HasDisk_TestCase_001 End";
}

/**
 * @tc.name: HasDisk_TestCase_002
 * @tc.desc: HasDisk returns false for non-existent disk.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, HasDisk_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "HasDisk_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_FALSE(dm.HasDisk("disk-99-99"));
    GTEST_LOG_(INFO) << "HasDisk_TestCase_002 End";
}

/**
 * @tc.name: HasManagedResources_TestCase_001
 * @tc.desc: HasManagedResources returns false when disk and volume maps are empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, HasManagedResources_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "HasManagedResources_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_FALSE(dm.HasManagedResources());
    GTEST_LOG_(INFO) << "HasManagedResources_TestCase_001 End";
}

/**
 * @tc.name: HasManagedResources_TestCase_002
 * @tc.desc: HasManagedResources returns true when a disk exists.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, HasManagedResources_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "HasManagedResources_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk("disk-mr-1");
    EXPECT_EQ(dm.OnDiskCreated(disk), DiskManagerErrNo::E_OK);
    EXPECT_TRUE(dm.HasManagedResources());
    GTEST_LOG_(INFO) << "HasManagedResources_TestCase_002 End";
}

/**
 * @tc.name: HasManagedResources_TestCase_003
 * @tc.desc: HasManagedResources returns true when a volume exists.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, HasManagedResources_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "HasManagedResources_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-mr-2"));
    VolumeExternal vol = MakeUsbVolume("vol-mr-2", "disk-mr-2", "uuid-mr-2", UNMOUNTED);
    EXPECT_EQ(dm.OnVolumeCreated(vol), DiskManagerErrNo::E_OK);
    EXPECT_TRUE(dm.HasManagedResources());
    GTEST_LOG_(INFO) << "HasManagedResources_TestCase_003 End";
}

/**
 * @tc.name: OnDiskDestroyed_TestCase_001
 * @tc.desc: Destroy existing disk returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnDiskDestroyed_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnDiskDestroyed_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk();
    dm.OnDiskCreated(disk);
    EXPECT_EQ(dm.OnDiskDestroyed(disk.GetDiskId()), DiskManagerErrNo::E_OK);
    EXPECT_FALSE(dm.HasDisk(disk.GetDiskId()));
    GTEST_LOG_(INFO) << "OnDiskDestroyed_TestCase_001 End";
}

/**
 * @tc.name: OnDiskDestroyed_TestCase_002
 * @tc.desc: Destroy non-existent disk returns E_DISK_NOT_FOUND.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnDiskDestroyed_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnDiskDestroyed_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.OnDiskDestroyed("disk-99-99"), E_DISK_NOT_FOUND);
    GTEST_LOG_(INFO) << "OnDiskDestroyed_TestCase_002 End";
}

/**
 * @tc.name: GetDiskById_TestCase_001
 * @tc.desc: Get existing disk by id returns E_OK with volumeIds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDiskById_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskById_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk("disk-21-1");
    dm.OnDiskCreated(disk);
    VolumeExternal vol = MakeUsbVolume("vol-21-1", "disk-21-1", "uuid-gbi-1");
    dm.OnVolumeCreated(vol);
    Disk out;
    EXPECT_EQ(dm.GetDiskById("disk-21-1", out), DiskManagerErrNo::E_OK);
    EXPECT_EQ(out.GetDiskId(), "disk-21-1");
    EXPECT_EQ(out.GetDiskType(), USB_FLAG);
    GTEST_LOG_(INFO) << "GetDiskById_TestCase_001 End";
}

/**
 * @tc.name: GetDiskById_TestCase_002
 * @tc.desc: Get non-existent disk returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDiskById_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiskById_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    Disk out;
    EXPECT_EQ(dm.GetDiskById("disk-99-99", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetDiskById_TestCase_002 End";
}

/**
 * @tc.name: GetAllDisks_TestCase_001
 * @tc.desc: GetAllDisks with empty map returns E_OK with empty vector.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetAllDisks_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllDisks_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    std::vector<Disk> out;
    EXPECT_EQ(dm.GetAllDisks(out), DiskManagerErrNo::E_OK);
    EXPECT_EQ(out.size(), static_cast<size_t>(0));
    GTEST_LOG_(INFO) << "GetAllDisks_TestCase_001 End";
}

/**
 * @tc.name: GetAllDisks_TestCase_002
 * @tc.desc: GetAllDisks with multiple disks returns all disks.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetAllDisks_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllDisks_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-16-1"));
    dm.OnDiskCreated(MakeSdDisk("disk-10-3"));
    std::vector<Disk> out;
    EXPECT_EQ(dm.GetAllDisks(out), DiskManagerErrNo::E_OK);
    EXPECT_EQ(out.size(), static_cast<size_t>(2));
    GTEST_LOG_(INFO) << "GetAllDisks_TestCase_002 End";
}

/**
 * @tc.name: OnVolumeCreated_TestCase_001
 * @tc.desc: Normal volume creation returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnVolumeCreated_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnVolumeCreated_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-20-1"));
    VolumeExternal vol = MakeUsbVolume("vol-20-1", "disk-20-1");
    EXPECT_EQ(dm.OnVolumeCreated(vol), DiskManagerErrNo::E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-20-1", out), E_OK);
    EXPECT_EQ(out.GetId(), "vol-20-1");
    EXPECT_EQ(out.GetFlags(), USB_FLAG);
    GTEST_LOG_(INFO) << "OnVolumeCreated_TestCase_001 End";
}

/**
 * @tc.name: OnVolumeCreated_TestCase_002
 * @tc.desc: Volume creation with various disk types sets correct flags.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnVolumeCreated_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnVolumeCreated_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSdDisk("disk-20-2"));
    dm.OnDiskCreated(MakeCdDisk("disk-20-3"));
    dm.OnDiskCreated(MakeSsdDisk("disk-20-4"));
    VolumeExternal volSd = MakeUsbVolume("vol-20-2", "disk-20-2");
    VolumeExternal volCd = MakeUsbVolume("vol-20-3", "disk-20-3");
    VolumeExternal volSsd = MakeUsbVolume("vol-20-4", "disk-20-4");
    EXPECT_EQ(dm.OnVolumeCreated(volSd), E_OK);
    EXPECT_EQ(dm.OnVolumeCreated(volCd), E_OK);
    EXPECT_EQ(dm.OnVolumeCreated(volSsd), E_OK);
    VolumeExternal outSd, outCd, outSsd;
    dm.GetVolumeById("vol-20-2", outSd);
    dm.GetVolumeById("vol-20-3", outCd);
    dm.GetVolumeById("vol-20-4", outSsd);
    EXPECT_EQ(outSd.GetFlags(), SD_FLAG);
    EXPECT_EQ(outCd.GetFlags(), CD_FLAG);
    EXPECT_EQ(outSsd.GetFlags(), DATA_DISK_SSD);
    GTEST_LOG_(INFO) << "OnVolumeCreated_TestCase_002 End";
}

/**
 * @tc.name: OnVolumeDestroyed_TestCase_001
 * @tc.desc: Destroy existing volume returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnVolumeDestroyed_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnVolumeDestroyed_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk());
    VolumeExternal vol = MakeUsbVolume();
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.OnVolumeDestroyed(vol.GetId()), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById(vol.GetId(), out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "OnVolumeDestroyed_TestCase_001 End";
}

/**
 * @tc.name: OnVolumeDestroyed_TestCase_002
 * @tc.desc: Destroy non-existent volume returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, OnVolumeDestroyed_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "OnVolumeDestroyed_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.OnVolumeDestroyed("vol-99-99"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "OnVolumeDestroyed_TestCase_002 End";
}

/**
 * @tc.name: GetVolumeById_TestCase_001
 * @tc.desc: Get existing volume returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetVolumeById_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeById_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-22-1"));
    VolumeExternal vol = MakeUsbVolume("vol-22-1", "disk-22-1", "uuid-vbi-1");
    dm.OnVolumeCreated(vol);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-22-1", out), E_OK);
    EXPECT_EQ(out.GetId(), "vol-22-1");
    EXPECT_EQ(out.GetUuid(), "uuid-vbi-1");
    GTEST_LOG_(INFO) << "GetVolumeById_TestCase_001 End";
}

/**
 * @tc.name: GetVolumeById_TestCase_002
 * @tc.desc: Get non-existent volume returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetVolumeById_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeById_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-99-99", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetVolumeById_TestCase_002 End";
}

/**
 * @tc.name: GetVolumeByUuid_TestCase_001
 * @tc.desc: Get volume by existing UUID returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetVolumeByUuid_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeByUuid_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-23-1"));
    VolumeExternal vol = MakeUsbVolume("vol-23-1", "disk-23-1", "uuid-vbu-1");
    dm.OnVolumeCreated(vol);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeByUuid("uuid-vbu-1", out), E_OK);
    EXPECT_EQ(out.GetId(), "vol-23-1");
    GTEST_LOG_(INFO) << "GetVolumeByUuid_TestCase_001 End";
}

/**
 * @tc.name: GetVolumeByUuid_TestCase_002
 * @tc.desc: Get volume by non-existent UUID returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetVolumeByUuid_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeByUuid_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeByUuid("nonexistent-uuid", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetVolumeByUuid_TestCase_002 End";
}

/**
 * @tc.name: GetAllVolumes_TestCase_001
 * @tc.desc: GetAllVolumes with empty map returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetAllVolumes_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    std::vector<VolumeExternal> out;
    EXPECT_EQ(dm.GetAllVolumes(out), E_OK);
    EXPECT_EQ(out.size(), static_cast<size_t>(0));
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_001 End";
}

/**
 * @tc.name: GetAllVolumes_TestCase_002
 * @tc.desc: GetAllVolumes with normal volumes returns all volumes.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetAllVolumes_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-24-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-24-1", "disk-24-1", "uuid-av-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-24-2", "disk-24-1", "uuid-av-2"));
    std::vector<VolumeExternal> out;
    EXPECT_EQ(dm.GetAllVolumes(out), E_OK);
    EXPECT_EQ(out.size(), static_cast<size_t>(2));
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_002 End";
}

/**
 * @tc.name: GetAllVolumes_TestCase_003
 * @tc.desc: GetAllVolumes with CD disk without UDF volume creates virtual DVD.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetAllVolumes_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-70"));
    std::vector<VolumeExternal> out;
    EXPECT_EQ(dm.GetAllVolumes(out), E_OK);
    EXPECT_GE(out.size(), static_cast<size_t>(1));
    bool foundDvd = false;
    for (auto &v : out) {
        if (v.GetDescription() == "DVD RW") {
            foundDvd = true;
        }
    }
    EXPECT_TRUE(foundDvd);
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_003 End";
}

/**
 * @tc.name: GetAllVolumes_TestCase_004
 * @tc.desc: GetAllVolumes with CD disk and existing UDF volume - no virtual DVD duplication.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetAllVolumes_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-702"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-10-2", "disk-9-702", "uuid-udf-av2"));
    std::vector<VolumeExternal> out;
    EXPECT_EQ(dm.GetAllVolumes(out), E_OK);
    EXPECT_GE(out.size(), static_cast<size_t>(1));
    GTEST_LOG_(INFO) << "GetAllVolumes_TestCase_004 End";
}

/**
 * @tc.name: UpdateVolumeMetadata_TestCase_001
 * @tc.desc: Update existing volume metadata returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UpdateVolumeMetadata_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UpdateVolumeMetadata_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-25-1"));
    VolumeExternal vol = MakeUsbVolume("vol-25-1", "disk-25-1", "uuid-old");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-25-1", "uuid-new", "ntfs", "NewDesc"), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-25-1", out);
    EXPECT_EQ(out.GetUuid(), "uuid-new");
    EXPECT_EQ(out.GetDescription(), "NewDesc");
    GTEST_LOG_(INFO) << "UpdateVolumeMetadata_TestCase_001 End";
}

/**
 * @tc.name: UpdateVolumeMetadata_TestCase_002
 * @tc.desc: Update non-existent volume metadata returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UpdateVolumeMetadata_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UpdateVolumeMetadata_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-99-99", "uuid", "vfat", "desc"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "UpdateVolumeMetadata_TestCase_002 End";
}

/**
 * @tc.name: ResolveDuplicateFsUuid_TestCase_001
 * @tc.desc: UpdateVolumeMetadata keeps original uuid when no duplicate exists.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ResolveDuplicateFsUuid_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-70-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-70-1", "disk-70-1", "", UNMOUNTED));
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-70-1", "same-uuid", "vfat", "label"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-70-1", out), E_OK);
    EXPECT_EQ(out.GetUuid(), "same-uuid");
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_001 End";
}

/**
 * @tc.name: ResolveDuplicateFsUuid_TestCase_002
 * @tc.desc: Two volumes with same uuid, second gets _1 suffix; both mount paths differ.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ResolveDuplicateFsUuid_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-71-1"));
    dm.OnDiskCreated(MakeUsbDisk("disk-71-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-71-1", "disk-71-1", "", UNMOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-71-2", "disk-71-2", "", UNMOUNTED));
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-71-1", "same-uuid", "vfat", "label"), E_OK);
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-71-2", "same-uuid", "vfat", "label"), E_OK);
    VolumeExternal outA;
    VolumeExternal outB;
    dm.GetVolumeById("vol-71-1", outA);
    dm.GetVolumeById("vol-71-2", outB);
    EXPECT_EQ(outA.GetUuid(), "same-uuid");
    EXPECT_EQ(outB.GetUuid(), "same-uuid_1");
    EXPECT_NE(outA.GetUuid(), outB.GetUuid());
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_002 End";
}

/**
 * @tc.name: ResolveDuplicateFsUuid_TestCase_003
 * @tc.desc: Three volumes with same uuid get _1 and _2 suffixes.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ResolveDuplicateFsUuid_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-72-1"));
    dm.OnDiskCreated(MakeUsbDisk("disk-72-2"));
    dm.OnDiskCreated(MakeUsbDisk("disk-72-3"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-72-1", "disk-72-1", "", UNMOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-72-2", "disk-72-2", "", UNMOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-72-3", "disk-72-3", "", UNMOUNTED));
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-72-1", "same-uuid", "vfat", "label"), E_OK);
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-72-2", "same-uuid", "vfat", "label"), E_OK);
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-72-3", "same-uuid", "vfat", "label"), E_OK);
    VolumeExternal outA;
    VolumeExternal outB;
    VolumeExternal outC;
    dm.GetVolumeById("vol-72-1", outA);
    dm.GetVolumeById("vol-72-2", outB);
    dm.GetVolumeById("vol-72-3", outC);
    EXPECT_EQ(outA.GetUuid(), "same-uuid");
    EXPECT_EQ(outB.GetUuid(), "same-uuid_1");
    EXPECT_EQ(outC.GetUuid(), "same-uuid_2");
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_003 End";
}

/**
 * @tc.name: ResolveDuplicateFsUuid_TestCase_004
 * @tc.desc: Removed middle volume's seq is reused by next same-uuid volume (fill hole).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ResolveDuplicateFsUuid_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-73-1"));
    dm.OnDiskCreated(MakeUsbDisk("disk-73-2"));
    dm.OnDiskCreated(MakeUsbDisk("disk-73-3"));
    dm.OnDiskCreated(MakeUsbDisk("disk-73-4"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-73-1", "disk-73-1", "", UNMOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-73-2", "disk-73-2", "", UNMOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-73-3", "disk-73-3", "", UNMOUNTED));
    dm.UpdateVolumeMetadata("vol-73-1", "same-uuid", "vfat", "label");
    dm.UpdateVolumeMetadata("vol-73-2", "same-uuid", "vfat", "label");
    dm.UpdateVolumeMetadata("vol-73-3", "same-uuid", "vfat", "label");
    dm.OnVolumeDestroyed("vol-73-2");
    dm.OnVolumeCreated(MakeUsbVolume("vol-73-4", "disk-73-4", "", UNMOUNTED));
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-73-4", "same-uuid", "vfat", "label"), E_OK);
    VolumeExternal outD;
    dm.GetVolumeById("vol-73-4", outD);
    EXPECT_EQ(outD.GetUuid(), "same-uuid_1");
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_004 End";
}

/**
 * @tc.name: ResolveDuplicateFsUuid_TestCase_005
 * @tc.desc: Re-UpdateVolumeMetadata on volume already holding _1 keeps _1 (self excluded).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ResolveDuplicateFsUuid_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-74-1"));
    dm.OnDiskCreated(MakeUsbDisk("disk-74-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-74-1", "disk-74-1", "", UNMOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-74-2", "disk-74-2", "", UNMOUNTED));
    dm.UpdateVolumeMetadata("vol-74-1", "same-uuid", "vfat", "label");
    dm.UpdateVolumeMetadata("vol-74-2", "same-uuid", "vfat", "label");
    VolumeExternal outB;
    dm.GetVolumeById("vol-74-2", outB);
    EXPECT_EQ(outB.GetUuid(), "same-uuid_1");
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-74-2", "same-uuid", "vfat", "label"), E_OK);
    dm.GetVolumeById("vol-74-2", outB);
    EXPECT_EQ(outB.GetUuid(), "same-uuid_1");
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_005 End";
}

/**
 * @tc.name: ResolveDuplicateFsUuid_TestCase_006
 * @tc.desc: EnsureFsUuidReady fallback re-query dedups raw uuid to _1 suffix.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ResolveDuplicateFsUuid_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-75-1"));
    dm.OnDiskCreated(MakeUsbDisk("disk-75-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-75-1", "disk-75-1", "same-uuid", MOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-75-2", "disk-75-2", "", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("same-uuid"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-75-2"), E_OK);
    VolumeExternal outB;
    dm.GetVolumeById("vol-75-2", outB);
    EXPECT_EQ(outB.GetUuid(), "same-uuid_1");
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_006 End";
}

/**
 * @tc.name: ResolveDuplicateFsUuid_TestCase_007
 * @tc.desc: Filling a large seq range, dedup resolves to the next free seq beyond it (no artificial cap).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ResolveDuplicateFsUuid_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_007 Start";
    auto &dm = DiskManager::GetInstance();
    {
        std::unique_lock<std::shared_mutex> lock(dm.volumeMapMutex_);
        VolumeExternal primary(VolumeCore("vol-exh-0", EXTERNAL, "disk-exh"));
        primary.SetFsUuid("same-uuid");
        dm.volumeMap_["vol-exh-0"] = primary;
        for (uint32_t i = 1; i <= FILLED_SEQ_MAX; ++i) {
            VolumeExternal v(VolumeCore("vol-exh-" + std::to_string(i), EXTERNAL, "disk-exh"));
            v.SetFsUuid("same-uuid_" + std::to_string(i));
            dm.volumeMap_["vol-exh-" + std::to_string(i)] = v;
        }
        VolumeExternal target(VolumeCore("vol-exh-new", EXTERNAL, "disk-exh"));
        dm.volumeMap_["vol-exh-new"] = target;
    }
    EXPECT_EQ(dm.UpdateVolumeMetadata("vol-exh-new", "same-uuid", "vfat", "label"), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-exh-new", out);
    EXPECT_EQ(out.GetUuid(), "same-uuid_1001");
    GTEST_LOG_(INFO) << "ResolveDuplicateFsUuid_TestCase_007 End";
}

/**
 * @tc.name: IsUuidValid_Resolved_TestCase_001
 * @tc.desc: IsUuidValid accepts physical uuid and dedup-resolved base_<digits>, rejects malformed/empty/overlong.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsUuidValid_Resolved_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsUuidValid_Resolved_TestCase_001 Start";
    EXPECT_TRUE(IsUuidValid("550e8400-e29b-41d4-a716-446655440000"));
    EXPECT_TRUE(IsUuidValid("same-uuid"));
    EXPECT_TRUE(IsUuidValid("same-uuid_1"));
    EXPECT_TRUE(IsUuidValid("same-uuid_1000"));
    EXPECT_TRUE(IsUuidValid(std::string(128, 'a') + "_1"));
    EXPECT_FALSE(IsUuidValid(""));
    EXPECT_FALSE(IsUuidValid("same-uuid_"));
    EXPECT_FALSE(IsUuidValid("same-uuid_abc"));
    EXPECT_FALSE(IsUuidValid("foo_bar"));
    EXPECT_FALSE(IsUuidValid("same-uuid_10000"));
    EXPECT_FALSE(IsUuidValid(std::string(129, 'a') + "_1"));
    GTEST_LOG_(INFO) << "IsUuidValid_Resolved_TestCase_001 End";
}

/**
 * @tc.name: SetVolumeDiscState_TestCase_001
 * @tc.desc: Set disc state for non-existent volume returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDiscState_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.SetVolumeDiscState("vol-99-99", CdromState::EMPTY_DISC), E_NON_EXIST);
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_001 End";
}

/**
 * @tc.name: SetVolumeDiscState_TestCase_002
 * @tc.desc: Set EMPTY_DISC on a volume with empty extraInfo writes DISC_STATE=1.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDiscState_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-2"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-30-2", "disk-30-2", "uuid-30-2"));
    EXPECT_EQ(dm.SetVolumeDiscState("vol-30-2", CdromState::EMPTY_DISC), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-30-2", out), E_OK);
    nlohmann::json root = nlohmann::json::parse(out.GetExtraInfo(), nullptr, false);
    EXPECT_TRUE(root.is_object());
    EXPECT_TRUE(root.contains("ODD_INFO") && root["ODD_INFO"].is_object());
    EXPECT_EQ(root["ODD_INFO"]["DISC_STATE"].get<int32_t>(), 1);
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_002 End";
}

/**
 * @tc.name: SetVolumeDiscState_TestCase_003
 * @tc.desc: Set NON_EMPTY_DISC writes DISC_STATE=2.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDiscState_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-3"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-30-3", "disk-30-3", "uuid-30-3"));
    EXPECT_EQ(dm.SetVolumeDiscState("vol-30-3", CdromState::NON_EMPTY_DISC), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-30-3", out);
    nlohmann::json root = nlohmann::json::parse(out.GetExtraInfo(), nullptr, false);
    EXPECT_EQ(root["ODD_INFO"]["DISC_STATE"].get<int32_t>(), 2);
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_003 End";
}

/**
 * @tc.name: SetVolumeDiscState_TestCase_004
 * @tc.desc: Existing valid extraInfo without ODD_INFO is merged, sibling fields preserved.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDiscState_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-4"));
    VolumeExternal vol = MakeUdfVolume("vol-30-4", "disk-30-4", "uuid-30-4");
    vol.SetExtraInfo(R"({"foo":"bar","num":7})");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDiscState("vol-30-4", CdromState::EMPTY_DISC), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-30-4", out);
    nlohmann::json root = nlohmann::json::parse(out.GetExtraInfo(), nullptr, false);
    EXPECT_EQ(root["foo"].get<std::string>(), "bar");
    EXPECT_EQ(root["num"].get<int>(), 7);
    EXPECT_EQ(root["ODD_INFO"]["DISC_STATE"].get<int32_t>(), 1);
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_004 End";
}

/**
 * @tc.name: SetVolumeDiscState_TestCase_005
 * @tc.desc: Existing ODD_INFO object with sibling keys is updated, siblings preserved.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDiscState_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-5"));
    VolumeExternal vol = MakeUdfVolume("vol-30-5", "disk-30-5", "uuid-30-5");
    vol.SetExtraInfo(R"({"ODD_INFO":{"MEDIA_TYPE":"cdrom"},"keep":true})");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDiscState("vol-30-5", CdromState::NON_EMPTY_DISC), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-30-5", out);
    nlohmann::json root = nlohmann::json::parse(out.GetExtraInfo(), nullptr, false);
    EXPECT_EQ(root["keep"].get<bool>(), true);
    EXPECT_EQ(root["ODD_INFO"]["MEDIA_TYPE"].get<std::string>(), "cdrom");
    EXPECT_EQ(root["ODD_INFO"]["DISC_STATE"].get<int32_t>(), 2);
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_005 End";
}

/**
 * @tc.name: SetVolumeDiscState_TestCase_006
 * @tc.desc: Malformed extraInfo is reset to an object before writing DISC_STATE.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDiscState_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-6"));
    VolumeExternal vol = MakeUdfVolume("vol-30-6", "disk-30-6", "uuid-30-6");
    vol.SetExtraInfo("not-a-json-object");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDiscState("vol-30-6", CdromState::EMPTY_DISC), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-30-6", out);
    nlohmann::json root = nlohmann::json::parse(out.GetExtraInfo(), nullptr, false);
    EXPECT_TRUE(root.is_object());
    EXPECT_EQ(root["ODD_INFO"]["DISC_STATE"].get<int32_t>(), 1);
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_006 End";
}

/**
 * @tc.name: SetVolumeDiscState_TestCase_007
 * @tc.desc: ODD_INFO present but not an object is reset to an object before writing DISC_STATE.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDiscState_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_007 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-7"));
    VolumeExternal vol = MakeUdfVolume("vol-30-7", "disk-30-7", "uuid-30-7");
    vol.SetExtraInfo(R"({"ODD_INFO":"bad-string"})");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDiscState("vol-30-7", CdromState::NON_EMPTY_DISC), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-30-7", out);
    nlohmann::json root = nlohmann::json::parse(out.GetExtraInfo(), nullptr, false);
    EXPECT_TRUE(root["ODD_INFO"].is_object());
    EXPECT_EQ(root["ODD_INFO"]["DISC_STATE"].get<int32_t>(), 2);
    GTEST_LOG_(INFO) << "SetVolumeDiscState_TestCase_007 End";
}

/**
 * @tc.name: Mount_TestCase_001
 * @tc.desc: Mount non-existent volume returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Mount("vol-99-99"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "Mount_TestCase_001 End";
}

/**
 * @tc.name: Mount_TestCase_002
 * @tc.desc: Mount volume in MOUNTED state returns E_VOL_MOUNT_ERR.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-1"));
    VolumeExternal vol = MakeUsbVolume("vol-26-1", "disk-26-1", "uuid-mt-2", MOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Mount("vol-26-1"), E_VOL_MOUNT_ERR);
    GTEST_LOG_(INFO) << "Mount_TestCase_002 End";
}

/**
 * @tc.name: Mount_TestCase_003
 * @tc.desc: Mount volume in UNMOUNTED state with Mount success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-2"));
    VolumeExternal vol = MakeUsbVolume("vol-26-2", "disk-26-2", "uuid-mt-3", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-26-2"), E_OK);
    GTEST_LOG_(INFO) << "Mount_TestCase_003 End";
}

/**
 * @tc.name: Mount_TestCase_005
 * @tc.desc: Mount fails when StorageDaemonAdapter::Mount returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-4"));
    VolumeExternal vol = MakeUsbVolume("vol-26-4", "disk-26-4", "uuid-mt-5", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.Mount("vol-26-4"), E_OK);
    GTEST_LOG_(INFO) << "Mount_TestCase_005 End";
}

/**
 * @tc.name: Mount_TestCase_006
 * @tc.desc: Mount with readOnly MountParam forces read-only mount and returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-5"));
    VolumeExternal vol = MakeUsbVolume("vol-26-5", "disk-26-5", "uuid-mt-6", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    MountParam param;
    param.SetReadOnly(true);
    EXPECT_EQ(dm.Mount("vol-26-5", param), E_OK);
    GTEST_LOG_(INFO) << "Mount_TestCase_006 End";
}

/**
 * @tc.name: Unmount_TestCase_001
 * @tc.desc: Unmount non-existent volume returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Unmount_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Unmount("vol-99-99"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "Unmount_TestCase_001 End";
}

/**
 * @tc.name: Unmount_TestCase_002
 * @tc.desc: Unmount volume in UNMOUNTED state returns E_VOL_UMOUNT_ERR.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Unmount_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-27-1"));
    VolumeExternal vol = MakeUsbVolume("vol-27-1", "disk-27-1", "uuid-um-2", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Unmount("vol-27-1"), E_VOL_UMOUNT_ERR);
    GTEST_LOG_(INFO) << "Unmount_TestCase_002 End";
}

/**
 * @tc.name: Unmount_TestCase_003
 * @tc.desc: Unmount volume in MOUNTED state with Unmount success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Unmount_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-27-2"));
    VolumeExternal vol = MakeUsbVolume("vol-27-2", "disk-27-2", "uuid-um-3", MOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Unmount("vol-27-2"), E_OK);
    GTEST_LOG_(INFO) << "Unmount_TestCase_003 End";
}

/**
 * @tc.name: Unmount_TestCase_004
 * @tc.desc: Unmount fails when StorageDaemonAdapter::Unmount returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Unmount_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Unmount_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-27-3"));
    VolumeExternal vol = MakeUsbVolume("vol-27-3", "disk-27-3", "uuid-um-4", MOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.Unmount("vol-27-3"), E_OK);
    GTEST_LOG_(INFO) << "Unmount_TestCase_004 End";
}

/**
 * @tc.name: Format_TestCase_001
 * @tc.desc: Format MTP volume returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-28-1"));
    VolumeExternal vol = MakeMtpVolume("vol-28-2", "disk-28-1");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Format("vol-28-2", "vfat"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "Format_TestCase_001 End";
}

/**
 * @tc.name: Format_TestCase_002
 * @tc.desc: Format volume on CD disk returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-5"));
    VolumeExternal vol = MakeUsbVolume("vol-28-3", "disk-9-5", "uuid-fmt-cd", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Format("vol-28-3", "vfat"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "Format_TestCase_002 End";
}

/**
 * @tc.name: Format_TestCase_003
 * @tc.desc: Format volume in MOUNTED state returns E_VOL_STATE.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-28-3"));
    VolumeExternal vol = MakeUsbVolume("vol-28-4", "disk-28-3", "uuid-fmt-3", MOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Format("vol-28-4", "vfat"), E_VOL_STATE);
    GTEST_LOG_(INFO) << "Format_TestCase_003 End";
}

/**
 * @tc.name: Format_TestCase_004
 * @tc.desc: Format non-existent volume returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Format("vol-99-99", "vfat"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "Format_TestCase_004 End";
}

/**
 * @tc.name: Format_TestCase_005
 * @tc.desc: Format volume in UNMOUNTED state with FormatVolume success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-28-4"));
    VolumeExternal vol = MakeUsbVolume("vol-28-5", "disk-28-4", "uuid-fmt-5", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("new-uuid"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_EQ(dm.Format("vol-28-5", "vfat"), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-28-5", out);
    EXPECT_EQ(out.GetUuid(), "new-uuid");
    EXPECT_EQ(out.GetDescription(), "label");
    GTEST_LOG_(INFO) << "Format_TestCase_005 End";
}

/**
 * @tc.name: Format_TestCase_006
 * @tc.desc: Format volume with FormatVolume failure returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-28-5"));
    VolumeExternal vol = MakeUsbVolume("vol-28-6", "disk-28-5", "uuid-fmt-6", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.Format("vol-28-6", "vfat"), E_OK);
    GTEST_LOG_(INFO) << "Format_TestCase_006 End";
}

/**
 * @tc.name: DedupFsUuid_Format_TestCase_001
 * @tc.desc: Format path dedups new uuid when it collides with another volume's uuid.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, DedupFsUuid_Format_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DedupFsUuid_Format_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-76-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-76-1", "disk-76-1", "same-uuid", MOUNTED));
    dm.OnDiskCreated(MakeUsbDisk("disk-76-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-76-2", "disk-76-2", "uuid-fmt-old", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("same-uuid"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_EQ(dm.Format("vol-76-2", "vfat"), E_OK);
    VolumeExternal outB;
    dm.GetVolumeById("vol-76-2", outB);
    EXPECT_EQ(outB.GetUuid(), "same-uuid_1");
    GTEST_LOG_(INFO) << "DedupFsUuid_Format_TestCase_001 End";
}

/**
 * @tc.name: TryToFix_TestCase_001
 * @tc.desc: TryToFix non-existent volume returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, TryToFix_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "TryToFix_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.TryToFix("vol-99-99"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "TryToFix_TestCase_001 End";
}

/**
 * @tc.name: TryToFix_TestCase_002
 * @tc.desc: TryToFix volume in UNMOUNTED state with Repair and Mount success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, TryToFix_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "TryToFix_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-30-1"));
    VolumeExternal vol = MakeUsbVolume("vol-30-1", "disk-30-1", "uuid-tf-2", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Repair(_, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.TryToFix("vol-30-1"), E_OK);
    GTEST_LOG_(INFO) << "TryToFix_TestCase_002 End";
}

/**
 * @tc.name: TryToFix_TestCase_003
 * @tc.desc: TryToFix volume in MOUNTED state - unmount then repair remount.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, TryToFix_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "TryToFix_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-30-2"));
    VolumeExternal vol = MakeUsbVolume("vol-30-2", "disk-30-2", "uuid-tf-3", MOUNTED);
    vol.SetPath("/mnt/data/external/uuid-tf-3");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Repair(_, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.TryToFix("vol-30-2"), E_OK);
    GTEST_LOG_(INFO) << "TryToFix_TestCase_003 End";
}

/**
 * @tc.name: TryToFix_TestCase_004
 * @tc.desc: TryToFix with Repair failure returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, TryToFix_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "TryToFix_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-30-3"));
    VolumeExternal vol = MakeUsbVolume("vol-30-3", "disk-30-3", "uuid-tf-4", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Repair(_, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.TryToFix("vol-30-3"), E_OK);
    GTEST_LOG_(INFO) << "TryToFix_TestCase_004 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_001
 * @tc.desc: SetVolumeDescription with non-existent UUID returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.SetVolumeDescription("nonexistent-uuid", "desc"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_001 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_002
 * @tc.desc: SetVolumeDescription with volume in MOUNTED state returns E_VOL_STATE.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-29-1"));
    VolumeExternal vol = MakeUsbVolume("vol-29-1", "disk-29-1", "uuid-svd-2", MOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-2", "desc"), E_VOL_STATE);
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_002 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_003
 * @tc.desc: SetVolumeDescription on CD disk returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-6"));
    VolumeExternal vol = MakeUsbVolume("vol-29-2", "disk-9-6", "uuid-svd-3", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-3", "desc"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_003 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_004
 * @tc.desc: SetVolumeDescription with unsupported fsType returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-29-2"));
    VolumeExternal vol = MakeUsbVolume("vol-29-3", "disk-29-2", "uuid-svd-4", UNMOUNTED);
    vol.SetFsType(static_cast<int32_t>(VFAT));
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-4", "desc"), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_004 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_005
 * @tc.desc: SetVolumeDescription with supported fsType (ntfs) and SetLabel success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-29-3"));
    VolumeExternal vol = MakeUsbVolume("vol-29-4", "disk-29-3", "uuid-svd-5", UNMOUNTED);
    vol.SetFsType(static_cast<int32_t>(NTFS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, SetLabel(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-5", "NewDesc"), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-29-4", out);
    EXPECT_EQ(out.GetDescription(), "NewDesc");
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_005 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_009
 * @tc.desc: SetVolumeDescription with empty description returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_009, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_009 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-29-4"));
    VolumeExternal vol = MakeUsbVolume("vol-29-5", "disk-29-4", "uuid-svd-6", UNMOUNTED);
    vol.SetFsType(static_cast<int32_t>(NTFS));
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-6", ""), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_009 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_010
 * @tc.desc: SetVolumeDescription with oversized description (513 bytes) returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_010, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_010 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-29-5"));
    VolumeExternal vol = MakeUsbVolume("vol-29-6", "disk-29-5", "uuid-svd-7", UNMOUNTED);
    vol.SetFsType(static_cast<int32_t>(NTFS));
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-7", std::string(513, 'x')), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_010 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_011
 * @tc.desc: SetVolumeDescription with 512-byte description passes validation.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_011, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_011 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-29-6"));
    VolumeExternal vol = MakeUsbVolume("vol-29-7", "disk-29-6", "uuid-svd-8", UNMOUNTED);
    vol.SetFsType(static_cast<int32_t>(NTFS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, SetLabel(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-8", std::string(512, 'y')), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-29-7", out);
    EXPECT_EQ(out.GetDescription().size(), static_cast<size_t>(512));
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_011 End";
}

/**
 * @tc.name: SetVolumeDescription_TestCase_012
 * @tc.desc: SetVolumeDescription on DAMAGED volume with supported fsType succeeds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_012, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_012 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-29-7"));
    VolumeExternal vol = MakeUsbVolume("vol-29-8", "disk-29-7", "uuid-svd-9", DAMAGED);
    vol.SetFsType(static_cast<int32_t>(NTFS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, SetLabel(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-9", "DamagedDesc"), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-29-8", out);
    EXPECT_EQ(out.GetDescription(), "DamagedDesc");
    GTEST_LOG_(INFO) << "SetVolumeDescription_TestCase_012 End";
}

/**
 * @tc.name: PurgeVolumesForDisk_TestCase_001
 * @tc.desc: PurgeVolumesForDisk non-existent disk returns E_DISK_NOT_FOUND.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, PurgeVolumesForDisk_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PurgeVolumesForDisk_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.PurgeVolumesForDisk("disk-99-99"), E_DISK_NOT_FOUND);
    GTEST_LOG_(INFO) << "PurgeVolumesForDisk_TestCase_001 End";
}

/**
 * @tc.name: PurgeVolumesForDisk_TestCase_002
 * @tc.desc: PurgeVolumesForDisk removes all volumes for disk.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, PurgeVolumesForDisk_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PurgeVolumesForDisk_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk("disk-31-1");
    dm.OnDiskCreated(disk);
    dm.OnVolumeCreated(MakeUsbVolume("vol-31-1", "disk-31-1", "uuid-pv-2a"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-31-2", "disk-31-1", "uuid-pv-2b"));
    EXPECT_EQ(dm.PurgeVolumesForDisk("disk-31-1"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-31-1", out), E_NON_EXIST);
    EXPECT_EQ(dm.GetVolumeById("vol-31-2", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "PurgeVolumesForDisk_TestCase_002 End";
}

/**
 * @tc.name: PurgeVolumesForDisk_DataDisk_NotifyFormatted_001
 * @tc.desc: PurgeVolumesForDisk on data disk triggers NotifyVolumeFormatted, no crash.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, PurgeVolumesForDisk_DataDisk_NotifyFormatted_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PurgeVolumesForDisk_DataDisk_NotifyFormatted_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-pv-dn"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-pv-dn", "disk-77-pv-dn", "uuid-pv-dn", UNMOUNTED));
    EXPECT_EQ(dm.PurgeVolumesForDisk("disk-77-pv-dn"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-pv-dn", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "PurgeVolumesForDisk_DataDisk_NotifyFormatted_001 End";
}

/**
 * @tc.name: Partition_TestCase_001
 * @tc.desc: Partition CD disk returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Partition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-7"));
    EXPECT_EQ(dm.Partition("disk-9-7", 0), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "Partition_TestCase_002 End";
}

/**
 * @tc.name: Partition_TestCase_002
 * @tc.desc: Partition disk with mounted volume returns E_VOL_STATE.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Partition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-32-1"));
    VolumeExternal vol = MakeUsbVolume("vol-32-1", "disk-32-1", "uuid-pt-2", MOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Partition("disk-32-1", 0), E_VOL_STATE);
    GTEST_LOG_(INFO) << "Partition_TestCase_002 End";
}

/**
 * @tc.name: Format_SkipNotifyFormatted_001
 * @tc.desc: Format with skipNotifyFormatted_=true skips NotifyVolumeFormatted, returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_SkipNotifyFormatted_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_SkipNotifyFormatted_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-snf-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-snf-1", "disk-77-snf-1", "uuid-snf-1", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-snf-1"), SetArgReferee<2>("ext4"),
        SetArgReferee<3>("label"), Return(E_OK)));
    dm.skipNotifyFormatted_.store(true);
    EXPECT_EQ(dm.Format("vol-snf-1", "ext4"), E_OK);
    dm.skipNotifyFormatted_.store(false);
    GTEST_LOG_(INFO) << "Format_SkipNotifyFormatted_001 End";
}

/**
 * @tc.name: Format_DataDisk_NotifyFormatted_001
 * @tc.desc: Format on data disk with skipNotifyFormatted_=false triggers NotifyVolumeFormatted.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_DataDisk_NotifyFormatted_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_DataDisk_NotifyFormatted_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-fdn-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-fdn-1", "disk-77-fdn-1", "uuid-fdn-1", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-fdn-1"), SetArgReferee<2>("ext4"),
        SetArgReferee<3>("label"), Return(E_OK)));
    EXPECT_EQ(dm.Format("vol-fdn-1", "ext4"), E_OK);
    GTEST_LOG_(INFO) << "Format_DataDisk_NotifyFormatted_001 End";
}

/**
 * @tc.name: Format_UsbDisk_SkipNotifyFormatted_001
 * @tc.desc: Format on USB disk with skipNotifyFormatted_=true, isInternalDataDisk=false, returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Format_UsbDisk_SkipNotifyFormatted_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_UsbDisk_SkipNotifyFormatted_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-77-usn-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-usn-1", "disk-77-usn-1", "uuid-usn-1", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-usn-1"), SetArgReferee<2>("ext4"),
        SetArgReferee<3>("label"), Return(E_OK)));
    dm.skipNotifyFormatted_.store(true);
    EXPECT_EQ(dm.Format("vol-usn-1", "ext4"), E_OK);
    dm.skipNotifyFormatted_.store(false);
    GTEST_LOG_(INFO) << "Format_UsbDisk_SkipNotifyFormatted_001 End";
}

/**
 * @tc.name: Partition_TestCase_003
 * @tc.desc: Partition disk with all volumes UNMOUNTED succeeds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Partition_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Partition_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-32-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-32-2", "disk-32-2", "uuid-pt-3", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Partition(_, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Partition("disk-32-2", 0), E_OK);
    GTEST_LOG_(INFO) << "Partition_TestCase_003 End";
}

/**
 * @tc.name: Erase_TestCase_005
 * @tc.desc: Erase volume with non-existent volumeId returns E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_TestCase_005 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Erase("vol-99-99", "com.ohos.test", 100), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "Erase_TestCase_005 End";
}

/**
 * @tc.name: Erase_TestCase_006
 * @tc.desc: Erase volume with non-ODD fsType (vfat) returns E_NOT_SUPPORT
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_TestCase_006 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-33-1"));
    VolumeExternal vol = MakeUsbVolume("vol-33-5", "disk-33-1", "uuid-er-6", UNMOUNTED, VFAT);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Erase("vol-33-5", "com.ohos.test", 100), E_NOT_SUPPORT);

    GTEST_LOG_(INFO) << "Erase_TestCase_006 End";
}

/**
 * @tc.name: Erase_TestCase_007
 * @tc.desc: Erase succeeds but Eject fails returns E_ERASE_FAILED
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_TestCase_007 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-11"));
    VolumeExternal vol = MakeUdfVolume("vol-33-6", "disk-9-11", "uuid-er-7");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Eject(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.Erase("vol-33-6", "com.ohos.test", 100), E_ERASE_FAILED);

    GTEST_LOG_(INFO) << "Erase_TestCase_007 End";
}

/**
 * @tc.name: Eject_TestCase_004
 * @tc.desc: Eject non-CD disk returns E_NOT_SUPPORT
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Eject_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_TestCase_004 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-34-1"));
    EXPECT_EQ(dm.Eject("disk-34-1"), E_NOT_SUPPORT);

    GTEST_LOG_(INFO) << "Eject_TestCase_004 End";
}

/**
 * @tc.name: CreateIsoImage_TestCase_001
 * @tc.desc: CreateIsoImage with non-existent volumeId returns E_NOT_SUPPORT
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateIsoImage_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.CreateIsoImage("vol-99-99", "/tmp/img.iso"), E_NOT_SUPPORT);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_001 End";
}

/**
 * @tc.name: CreateIsoImage_TestCase_004
 * @tc.desc: CreateIsoImage with unmounted volume returns E_VOL_STATE
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateIsoImage_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_004 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-16"));
    VolumeExternal vol = MakeUdfVolume("vol-35-3", "disk-9-16", "uuid-cii-4");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.CreateIsoImage("vol-35-3", "/tmp/img.iso"), E_VOL_STATE);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_004 End";
}

/**
 * @tc.name: CreateIsoImage_TestCase_005
 * @tc.desc: CreateIsoImage with non-ODD fsType returns E_NOT_SUPPORT
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateIsoImage_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_005 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-35-1"));
    VolumeExternal vol = MakeUsbVolume("vol-35-4", "disk-35-1", "uuid-cii-5", MOUNTED, VFAT);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.CreateIsoImage("vol-35-4", "/tmp/img.iso"), E_NOT_SUPPORT);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_005 End";
}

/**
 * @tc.name: CreateIsoImage_TestCase_006
 * @tc.desc: CreateIsoImage with empty filePath returns E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateIsoImage_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_006 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-17"));
    VolumeExternal vol = MakeUdfVolume("vol-35-5", "disk-9-17", "uuid-cii-6");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.CreateIsoImage("vol-35-5", ""), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_006 End";
}

/**
 * @tc.name: CreateIsoImage_TestCase_007
 * @tc.desc: CreateIsoImage with EMPTY_DISC cdrom state returns E_EMPTY_DISC
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateIsoImage_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_007 Start";

    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-9-18");
    disk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(disk);
    VolumeExternal vol = MakeUdfVolume("vol-35-6", "disk-9-18", "uuid-cii-7");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.CreateIsoImage("vol-35-6", "/tmp/img.iso"), E_EMPTY_DISC);

    GTEST_LOG_(INFO) << "CreateIsoImage_TestCase_007 End";
}

/**
 * @tc.name: Burn_TestCase_006
 * @tc.desc: Burn with non-existent volumeId returns E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_006 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Burn("vol-99-99", "dao", "", 0), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "Burn_TestCase_006 End";
}

/**
 * @tc.name: Burn_TestCase_007
 * @tc.desc: Burn with non-ODD fsType returns E_NOT_SUPPORT
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_007 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-36-1"));
    VolumeExternal vol = MakeUsbVolume("vol-36-5", "disk-36-1", "uuid-bn-7", UNMOUNTED, VFAT);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Burn("vol-36-5", "dao", "", 0), E_NOT_SUPPORT);

    GTEST_LOG_(INFO) << "Burn_TestCase_007 End";
}

/**
 * @tc.name: Burn_TestCase_008
 * @tc.desc: Burn with empty burnOptions returns E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_TestCase_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_008 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-23"));
    VolumeExternal vol = MakeUdfVolume("vol-36-6", "disk-9-23", "uuid-bn-8");
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Burn("vol-36-6", "", "", 0), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "Burn_TestCase_008 End";
}

/**
 * @tc.name: Burn_TestCase_009
 * @tc.desc: Burn with unmounted volume skips pre-burn unmount and proceeds to burn.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_TestCase_009, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_009 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-25"));
    VolumeExternal vol = MakeUdfVolume("vol-36-7", "disk-9-25", "uuid-bn-9");
    vol.SetState(UNMOUNTED);
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).Times(0);
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(ERR_OK));
    std::string opts = "fsType=iso9660\nburnPath=/data/burn\ndao";
    EXPECT_EQ(dm.Burn("vol-36-7", opts, "test.bundle", 0), DiskManagerErrNo::E_OK);

    GTEST_LOG_(INFO) << "Burn_TestCase_009 End";
}

/**
 * @tc.name: Burn_TestCase_010
 * @tc.desc: Burn with mounted volume whose pre-burn unmount fails returns E_VOL_UMOUNT_ERR.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_TestCase_010, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_010 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-26"));
    VolumeExternal vol = MakeUdfVolume("vol-36-8", "disk-9-26", "uuid-bn-10");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).Times(0);
    EXPECT_EQ(dm.Burn("vol-36-8", "dao", "test.bundle", 0), E_VOL_UMOUNT_ERR);

    GTEST_LOG_(INFO) << "Burn_TestCase_010 End";
}

/**
 * @tc.name: GetVolumeOpProcess_TestCase_001
 * @tc.desc: GetVolumeOpProcess with non-existent volumeId returns E_PARAMS_INVALID
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetVolumeOpProcess_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    int32_t progress = 0;
    EXPECT_EQ(dm.GetVolumeOpProcess("vol-99-99", progress), E_PARAMS_INVALID);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_001 End";
}

/**
 * @tc.name: GetVolumeOpProcess_TestCase_004
 * @tc.desc: GetVolumeOpProcess with non-ODD fsType returns E_NOT_SUPPORT
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetVolumeOpProcess_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_004 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-37-1"));
    VolumeExternal vol = MakeUsbVolume("vol-37-3", "disk-37-1", "uuid-gvo-4", UNMOUNTED, VFAT);
    dm.OnVolumeCreated(vol);
    int32_t progress = 0;
    EXPECT_EQ(dm.GetVolumeOpProcess("vol-37-3", progress), E_NOT_SUPPORT);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_004 End";
}

/**
 * @tc.name: GetVolumeOpProcess_TestCase_005
 * @tc.desc: GetVolumeOpProcess with StorageDaemon error returns error code
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetVolumeOpProcess_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_005 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-26"));
    VolumeExternal vol = MakeUdfVolume("vol-37-4", "disk-9-26", "uuid-gvo-5");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetVolumeOpProcess(_, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    int32_t progress = 0;
    EXPECT_NE(dm.GetVolumeOpProcess("vol-37-4", progress), E_OK);

    GTEST_LOG_(INFO) << "GetVolumeOpProcess_TestCase_005 End";
}

/**
 * @tc.name: ReplacePartitionsForDisk_TestCase_001
 * @tc.desc: ReplacePartitionsForDisk returns E_OK (stub).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ReplacePartitionsForDisk_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ReplacePartitionsForDisk_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    std::vector<PartitionRecord> records;
    EXPECT_EQ(dm.ReplacePartitionsForDisk("disk-99-95", records), E_OK);
    GTEST_LOG_(INFO) << "ReplacePartitionsForDisk_TestCase_001 End";
}

/**
 * @tc.name: NotifyMtpMounted_TestCase_001
 * @tc.desc: NotifyMtpMounted with mtpfs fsType sets MTP fs type.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyMtpMounted_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_NO_THROW(dm.NotifyMtpMounted("vol-61-1", "/mnt/data/external/mtp-uuid", "MTP Device",
                                         "mtp-uuid", "mtpfs"));
    VolumeExternal out;
    std::vector<VolumeExternal> volumes;
    dm.GetAllVolumes(volumes);
    bool found = false;
    for (auto &v : volumes) {
        if (v.GetId() == "vol-61-1") {
            found = true;
            EXPECT_EQ(v.GetFsType(), static_cast<int32_t>(MTP));
        }
    }
    EXPECT_TRUE(found);
    dm.OnVolumeDestroyed("vol-61-1");
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_001 End";
}

/**
 * @tc.name: NotifyMtpMounted_TestCase_002
 * @tc.desc: NotifyMtpMounted with gphotofs fsType sets PTP fs type.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyMtpMounted_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_NO_THROW(dm.NotifyMtpMounted("vol-61-5", "/mnt/data/external/ptp-uuid", "PTP Device",
                                         "ptp-uuid", "gphotofs"));
    std::vector<VolumeExternal> volumes;
    dm.GetAllVolumes(volumes);
    bool found = false;
    for (auto &v : volumes) {
        if (v.GetId() == "vol-61-5") {
            found = true;
            EXPECT_EQ(v.GetFsType(), static_cast<int32_t>(PTP));
        }
    }
    EXPECT_TRUE(found);
    dm.OnVolumeDestroyed("vol-61-5");
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_002 End";
}

/**
 * @tc.name: NotifyMtpMounted_TestCase_003
 * @tc.desc: NotifyMtpMounted with unknown fsType does not set fs type.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyMtpMounted_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_NO_THROW(dm.NotifyMtpMounted("vol-61-6", "/mnt/data/external/unk-uuid", "Unknown",
                                         "unk-uuid", "unknownfs"));
    dm.OnVolumeDestroyed("vol-61-6");
    GTEST_LOG_(INFO) << "NotifyMtpMounted_TestCase_003 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_TestCase_001
 * @tc.desc: NotifyMtpUnmounted with isBadRemove=false publishes REMOVED event.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyMtpUnmounted_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.NotifyMtpMounted("vol-61-2", "/mnt/data/external/vol-61-2", "MTP", "mtp-um-uuid", "mtpfs");
    EXPECT_NO_THROW(dm.NotifyMtpUnmounted("vol-61-2", false));
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-61-2", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_001 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_TestCase_002
 * @tc.desc: NotifyMtpUnmounted with isBadRemove=true publishes BAD_REMOVAL event.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyMtpUnmounted_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.NotifyMtpMounted("vol-61-3", "/mnt/data/external/vol-61-3", "MTP", "mtp-um-uuid2", "mtpfs");
    EXPECT_NO_THROW(dm.NotifyMtpUnmounted("vol-61-3", true));
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-61-3", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_002 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_TestCase_003
 * @tc.desc: NotifyMtpUnmounted with non-existent volumeId logs error but no crash.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyMtpUnmounted_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_NO_THROW(dm.NotifyMtpUnmounted("vol-99-97", false));
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_003 End";
}

/**
 * @tc.name: NotifyMtpUnmounted_TestCase_004
 * @tc.desc: After JS Unmount, MTP volume is erased and NotifyMtpUnmounted skips duplicate BAD_REMOVAL.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyMtpUnmounted_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.NotifyMtpMounted("vol-61-4", "/mnt/data/external/vol-61-4", "MTP", "mtp-dup-uuid", "mtpfs");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Unmount("vol-61-4"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-61-4", out), E_NON_EXIST);
    EXPECT_NO_THROW(dm.NotifyMtpUnmounted("vol-61-4", true));
    EXPECT_EQ(dm.GetVolumeById("vol-61-4", out), E_NON_EXIST);
    GTEST_LOG_(INFO) << "NotifyMtpUnmounted_TestCase_004 End";
}

/**
 * @tc.name: GetPartitionTable_TestCase_001
 * @tc.desc: GetPartitionTable with non-existent disk returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetPartitionTable_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    EXPECT_EQ(dm.GetPartitionTable("disk-99-99", info), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_001 End";
}

/**
 * @tc.name: GetPartitionTable_TestCase_002
 * @tc.desc: GetPartitionTable with IPC failure returns E_GET_PARTITION_ERROR.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetPartitionTable_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-57-1"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetPartitionTableInfo(_, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    PartitionTableInfo info;
    EXPECT_EQ(dm.GetPartitionTable("disk-57-1", info), E_GET_PARTITION_ERROR);
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_002 End";
}

/**
 * @tc.name: GetPartitionTable_TestCase_003
 * @tc.desc: GetPartitionTable with empty execRet returns E_GET_PARTITION_ERROR.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetPartitionTable_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-57-2"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetPartitionTableInfo(_, _)).WillOnce(DoAll(
        SetArgReferee<1>(""), Return(ERR_OK)));
    PartitionTableInfo info;
    EXPECT_EQ(dm.GetPartitionTable("disk-57-2", info), E_GET_PARTITION_ERROR);
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_003 End";
}

/**
 * @tc.name: GetPartitionTable_TestCase_008
 * @tc.desc: GetPartitionTable skips partition entries with abnormal sector count.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetPartitionTable_TestCase_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_008 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-57-6"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetPartitionTableInfo(_, _)).WillOnce(DoAll(
        SetArgReferee<1>("Sector size (logical/physical): 512/512 bytes\n"
                         "First usable sector is 34, last usable sector is 1000000\n"
                         "Partitions will be aligned on 2048-sector boundaries\n"
                         "Number  Start (sector)    End (sector)  Size       Code  Name\n"
                         "   1            0    4611686018427387904   fake       0700  forged\n"
                         "   2       999999            2048   fake       0700  reversed\n"
                         "   3         2048          999999   fake       0700  primary\n"),
        Return(ERR_OK)));
    PartitionTableInfo info;
    EXPECT_EQ(dm.GetPartitionTable("disk-57-6", info), E_OK);
    EXPECT_EQ(info.GetPartitionCount(), 1);
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_008 End";
}

/* Table-level sectorSize above the safe bound: the whole table is discarded. */
HWTEST_F(DiskManagerTest, GetPartitionTable_TestCase_010, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_010 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-57-8"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetPartitionTableInfo(_, _)).WillOnce(DoAll(
        SetArgReferee<1>("Sector size (logical/physical): 65537/512 bytes\n"
                         "First usable sector is 34, last usable sector is 1000000\n"
                         "Partitions will be aligned on 2048-sector boundaries\n"
                         "Number  Start (sector)    End (sector)  Size       Code  Name\n"
                         "   1         2048          999999   fake       0700  primary\n"),
        Return(ERR_OK)));
    PartitionTableInfo info;
    EXPECT_EQ(dm.GetPartitionTable("disk-57-8", info), E_OK);
    EXPECT_EQ(info.GetPartitionCount(), 0);
    GTEST_LOG_(INFO) << "GetPartitionTable_TestCase_010 End";
}

/**
 * @tc.name: CreatePartition_TestCase_001
 * @tc.desc: CreatePartition with non-existent disk returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreatePartition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    PartitionParams params(1, 2048, 500000, "vfat");
    EXPECT_EQ(dm.CreatePartition("disk-99-99", params), E_NON_EXIST);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_001 End";
}

/**
 * @tc.name: CreatePartition_TestCase_002
 * @tc.desc: CreatePartition with CD disk returns E_CREATE_PARTITION_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreatePartition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-29"));
    PartitionParams params(1, 2048, 500000, "vfat");
    EXPECT_EQ(dm.CreatePartition("disk-9-29", params), E_CREATE_PARTITION_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "CreatePartition_TestCase_002 End";
}

/**
 * @tc.name: DeletePartition_TestCase_001
 * @tc.desc: DeletePartition with non-existent disk returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, DeletePartition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.DeletePartition("disk-99-99", 1), E_NON_EXIST);
    GTEST_LOG_(INFO) << "DeletePartition_TestCase_001 End";
}

/**
 * @tc.name: FormatPartition_TestCase_001
 * @tc.desc: FormatPartition with non-existent disk returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    FormatParams params("vfat", true, "volume");
    EXPECT_EQ(dm.FormatPartition("disk-99-99", 1, params), E_NON_EXIST);
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_001 End";
}

/**
 * @tc.name: FormatPartition_TestCase_002
 * @tc.desc: FormatPartition with CD disk returns E_DELETE_PARTITION_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-28"));
    FormatParams params("vfat", true, "volume");
    EXPECT_EQ(dm.FormatPartition("disk-9-28", 1, params), E_FORMAT_PARTITION_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "FormatPartition_TestCase_002 End";
}

/**
 * @tc.name: GetFreeSizeOfVolume_TestCase_001
 * @tc.desc: GetFreeSizeOfVolume with non-existent UUID returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetFreeSizeOfVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    int64_t freeSize = 0;
    EXPECT_EQ(dm.GetFreeSizeOfVolume("nonexistent-uuid", freeSize), E_NON_EXIST);
    EXPECT_EQ(freeSize, 0);
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_TestCase_001 End";
}

/**
 * @tc.name: GetFreeSizeOfVolume_TestCase_002
 * @tc.desc: GetFreeSizeOfVolume with volume having empty path returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetFreeSizeOfVolume_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-38-1"));
    VolumeExternal vol = MakeUsbVolume("vol-38-1", "disk-38-1", "uuid-fs-2", UNMOUNTED);
    vol.SetPath("");
    dm.OnVolumeCreated(vol);
    int64_t freeSize = 0;
    EXPECT_EQ(dm.GetFreeSizeOfVolume("uuid-fs-2", freeSize), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetFreeSizeOfVolume_TestCase_002 End";
}

/**
 * @tc.name: GetTotalSizeOfVolume_TestCase_001
 * @tc.desc: GetTotalSizeOfVolume with non-existent UUID returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetTotalSizeOfVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    int64_t totalSize = 0;
    EXPECT_EQ(dm.GetTotalSizeOfVolume("nonexistent-uuid", totalSize), E_NON_EXIST);
    EXPECT_EQ(totalSize, 0);
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_TestCase_001 End";
}

/**
 * @tc.name: GetTotalSizeOfVolume_TestCase_002
 * @tc.desc: GetTotalSizeOfVolume with volume having empty path returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetTotalSizeOfVolume_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-39-1"));
    VolumeExternal vol = MakeUsbVolume("vol-39-1", "disk-39-1", "uuid-ts-2", UNMOUNTED);
    vol.SetPath("");
    dm.OnVolumeCreated(vol);
    int64_t totalSize = 0;
    EXPECT_EQ(dm.GetTotalSizeOfVolume("uuid-ts-2", totalSize), E_NON_EXIST);
    GTEST_LOG_(INFO) << "GetTotalSizeOfVolume_TestCase_002 End";
}

HWTEST_F(DiskManagerTest, IsOddFsType_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_TRUE(dm.IsOddFsType("udf"));
    EXPECT_TRUE(dm.IsOddFsType("iso9660"));
    EXPECT_FALSE(dm.IsOddFsType("vfat"));
    EXPECT_FALSE(dm.IsOddFsType("ext4"));
}

HWTEST_F(DiskManagerTest, IsPartitioning_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.AddPartitioningDisk("disk-32-3");
    EXPECT_TRUE(dm.IsPartitioning("disk-32-3"));
    EXPECT_FALSE(dm.IsPartitioning("disk-99-98"));
    dm.RemovePartitioningDisk("disk-32-3");
    EXPECT_FALSE(dm.IsPartitioning("disk-32-3"));
}

HWTEST_F(DiskManagerTest, LookupVolumeByUuidUnlocked_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-40-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-40-1", "disk-40-1", "uuid-lk-1"));
    VolumeExternal out;
    EXPECT_EQ(dm.LookupVolumeByUuidUnlocked("uuid-lk-1", out), DiskManagerErrNo::E_OK);
    EXPECT_EQ(dm.LookupVolumeByUuidUnlocked("nonexistent-uuid", out), E_NON_EXIST);
}

HWTEST_F(DiskManagerTest, GetOddCapacity_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    int64_t total = 0, free = 0;
    EXPECT_NE(dm.GetOddCapacity("", total, free), DiskManagerErrNo::E_OK);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetCapacity(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.GetOddCapacity("/dev/block/sr0", total, free), ERR_OK);
}

HWTEST_F(DiskManagerTest, IsPathMounted_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_TRUE(dm.IsPathMounted(""));
}

HWTEST_F(DiskManagerTest, EnsureFsUuidReady_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-42-1"));
    VolumeExternal vol = MakeUsbVolume("vol-42-1", "disk-42-1", "uuid-fsr-1", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-42-1", volOut);
    std::string outUuid;
    EXPECT_EQ(dm.EnsureFsUuidReady(volOut, outUuid), DiskManagerErrNo::E_OK);
    EXPECT_EQ(outUuid, "uuid-fsr-1");
}

HWTEST_F(DiskManagerTest, EnsureFsUuidReady_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-42-2"));
    VolumeExternal vol = MakeUsbVolume("vol-42-2", "disk-42-2", "", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-42-2", volOut);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("new-uuid"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("lbl"), Return(ERR_OK)));
    std::string outUuid;
    EXPECT_EQ(dm.EnsureFsUuidReady(volOut, outUuid), DiskManagerErrNo::E_OK);
    EXPECT_EQ(outUuid, "new-uuid");
}

HWTEST_F(DiskManagerTest, EnsureFsUuidReady_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-42-3"));
    VolumeExternal vol = MakeUsbVolume("vol-42-3", "disk-42-3", "", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-42-3", volOut);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    std::string outUuid;
    EXPECT_NE(dm.EnsureFsUuidReady(volOut, outUuid), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, ShouldUseVoldataMountPathForDiskUnlocked_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-3"));
    EXPECT_TRUE(dm.ShouldUseVoldataMountPathForDiskUnlocked("disk-11-3", "f2fs"));
    EXPECT_FALSE(dm.ShouldUseVoldataMountPathForDiskUnlocked("disk-11-3", "vfat"));
    EXPECT_FALSE(dm.ShouldUseVoldataMountPathForDiskUnlocked("disk-99-94", "f2fs"));
}

HWTEST_F(DiskManagerTest, ShouldUseVoldataMountPathForDiskUnlocked_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-3"));
    EXPECT_FALSE(dm.ShouldUseVoldataMountPathForDiskUnlocked("disk-8-3", "f2fs"));
}

HWTEST_F(DiskManagerTest, ComputeVolumeMountPolicy_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-4"));
    auto policy = dm.ComputeVolumeMountPolicy("disk-11-4", "f2fs");
    EXPECT_TRUE(policy.useVoldataPath);
    EXPECT_FALSE(policy.useFuseData);
    EXPECT_FALSE(policy.useDvrPath);
}

HWTEST_F(DiskManagerTest, ComputeVolumeMountPolicy_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-5"));
    auto policy = dm.ComputeVolumeMountPolicy("disk-11-5", "vfat");
    EXPECT_FALSE(policy.useVoldataPath);
    EXPECT_FALSE(policy.useFuseData);
}

HWTEST_F(DiskManagerTest, ComputeVolumeMountPolicy_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-4"));
    auto policy = dm.ComputeVolumeMountPolicy("disk-8-4", "vfat");
    EXPECT_FALSE(policy.useVoldataPath);
    EXPECT_FALSE(policy.useDvrPath);
}

HWTEST_F(DiskManagerTest, ComputeVolumeMountPolicy_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-5"));
    auto policy = dm.ComputeVolumeMountPolicy("disk-8-5", "vfat");
    EXPECT_FALSE(policy.useVoldataPath);
}

/**
 * @tc.name: ComputeVolumeMountPolicy_TestCase_005
 * @tc.desc: ext4 文件系统挂载策略不使用 voldata 路径
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ComputeVolumeMountPolicy_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ComputeVolumeMountPolicy_TestCase_005 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-6"));
    auto policy = dm.ComputeVolumeMountPolicy("disk-11-6", "ext4");
    EXPECT_FALSE(policy.useVoldataPath);
    EXPECT_FALSE(policy.useFuseData);
    GTEST_LOG_(INFO) << "ComputeVolumeMountPolicy_TestCase_005 End";
}

/**
 * @tc.name: ComputeVolumeMountPolicy_TestCase_006
 * @tc.desc: DVR USB 磁盘挂载策略使用 DVR 路径
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ComputeVolumeMountPolicy_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ComputeVolumeMountPolicy_TestCase_006 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDvrDisk("disk-13-2"));
    auto policy = dm.ComputeVolumeMountPolicy("disk-13-2", "vfat");
    EXPECT_TRUE(policy.useDvrPath);
    EXPECT_FALSE(policy.useFuseData);
    GTEST_LOG_(INFO) << "ComputeVolumeMountPolicy_TestCase_006 End";
}

HWTEST_F(DiskManagerTest, BuildMountDataPath_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-45-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-45-1", "disk-45-1", "uuid-bmd-1"));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-45-1", volOut);
    DiskManager::VolumeMountPolicy policy;
    policy.useVoldataPath = false;
    policy.useDvrPath = false;
    policy.useFuseData = false;
    DiskManager::MountDataPathParams params{volOut, "uuid-bmd-1", policy, nullptr};
    std::string path = dm.BuildMountDataPath(params);
    EXPECT_EQ(path, "/mnt/data/external/uuid-bmd-1");
}

HWTEST_F(DiskManagerTest, BuildMountDataPath_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-6"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-45-2", "disk-8-6", "uuid-bmd-2"));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-45-2", volOut);
    DiskManager::VolumeMountPolicy policy;
    policy.useVoldataPath = false;
    policy.useDvrPath = false;
    policy.useFuseData = true;
    DiskManager::MountDataPathParams params{volOut, "uuid-bmd-2", policy, nullptr};
    std::string path = dm.BuildMountDataPath(params);
    EXPECT_EQ(path, "/mnt/data/external_fuse/uuid-bmd-2");
}

HWTEST_F(DiskManagerTest, ResolveVolumeFlagsUnlocked_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-7"));
    EXPECT_EQ(dm.ResolveVolumeFlagsUnlocked("disk-8-7"), USB_FLAG);
    dm.OnDiskCreated(MakeSdDisk("disk-10-4"));
    EXPECT_EQ(dm.ResolveVolumeFlagsUnlocked("disk-10-4"), SD_FLAG);
    EXPECT_EQ(dm.ResolveVolumeFlagsUnlocked("disk-99-99"), USB_FLAG);
}

HWTEST_F(DiskManagerTest, SetVolumeStateLocked_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-47-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-47-1", "disk-47-1", "uuid-svs-1", UNMOUNTED));
    dm.SetVolumeStateLocked("vol-47-1", CHECKING);
    VolumeExternal out;
    dm.GetVolumeById("vol-47-1", out);
    EXPECT_EQ(out.GetState(), CHECKING);
}

HWTEST_F(DiskManagerTest, PublishFormatFailEvent_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-48-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-48-1", "disk-48-1", "uuid-pff-1", UNMOUNTED));
    dm.PublishFormatFailEvent("vol-48-1");
    VolumeExternal out;
    dm.GetVolumeById("vol-48-1", out);
    EXPECT_EQ(out.GetState(), FORMAT_FINISH_FAIL);
}

HWTEST_F(DiskManagerTest, UpdateVolumeAfterFormat_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-49-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-49-1", "disk-49-1", "uuid-old", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-new"), SetArgReferee<2>("ext4"),
                        SetArgReferee<3>("NewLabel"), Return(ERR_OK)));
    EXPECT_EQ(dm.UpdateVolumeAfterFormat("vol-49-1", "ext4", "disk-49-1", "uuid-old", "vol-49-1"), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-49-1", out);
    EXPECT_EQ(out.GetUuid(), "uuid-new");
    EXPECT_EQ(out.GetDescription(), "NewLabel");
}

HWTEST_F(DiskManagerTest, UpdateVolumeAfterFormat_TestCase_002, TestSize.Level0)
{
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(std::string("new-uuid")),
                        SetArgReferee<2>(std::string("vfat")),
                        SetArgReferee<3>(std::string("label")),
                        Return(ERR_OK)));
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.UpdateVolumeAfterFormat("vol-99-99", "vfat", "disk-99-96", "old-uuid", "vol-99-96"), E_NON_EXIST);
}

HWTEST_F(DiskManagerTest, FindVolumeForPartition_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-50-1"));
    VolumeExternal vol = MakeUsbVolume("vol-50-1", "disk-50-1", "uuid-fvp-1", UNMOUNTED);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    Disk diskOut;
    dm.GetDiskById("disk-50-1", diskOut);
    VolumeExternal found = dm.FindVolumeForPartition(diskOut, 1);
    EXPECT_EQ(found.GetId(), "vol-50-1");
    VolumeExternal notFound = dm.FindVolumeForPartition(diskOut, 99);
    EXPECT_TRUE(notFound.GetId().empty());
}

HWTEST_F(DiskManagerTest, IsDiskNotReady_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-51-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-51-1", "disk-51-1", "uuid-dnr-1", UNMOUNTED));
    EXPECT_FALSE(dm.IsDiskNotReady("disk-51-1"));
    EXPECT_TRUE(dm.IsDiskNotReady("disk-99-99"));
}

HWTEST_F(DiskManagerTest, IsDiskNotReady_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-51-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-51-2", "disk-51-2", "uuid-dnr-2", MOUNTED));
    EXPECT_TRUE(dm.IsDiskNotReady("disk-51-2"));
}

HWTEST_F(DiskManagerTest, IsDiskNotReady_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-51-3"));
    EXPECT_FALSE(dm.IsDiskNotReady("disk-51-3"));
}

/**
 * @tc.name: IsDiskNotReady_TestCase_004
 * @tc.desc: Disk with only DAMAGED volume is ready for partition operations (create/delete),
 *           damaged volume never blocks partition flow.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsDiskNotReady_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-51-4"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-51-4", "disk-51-4", "uuid-dnr-4", DAMAGED));
    EXPECT_FALSE(dm.IsDiskNotReady("disk-51-4"));
}

/**
 * @tc.name: IsDiskNotReady_TestCase_005
 * @tc.desc: Disk with both DAMAGED and MOUNTED volumes is still not ready:
 *           only DAMAGED is tolerated, a mounted volume keeps blocking partition ops.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsDiskNotReady_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-51-5"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-51-5", "disk-51-5", "uuid-dnr-5", DAMAGED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-51-6", "disk-51-5", "uuid-dnr-6", MOUNTED));
    EXPECT_TRUE(dm.IsDiskNotReady("disk-51-5"));
}

/**
 * @tc.name: IsDiskNotReady_TestCase_006
 * @tc.desc: Disk with only REPAIR_FINISH_FAIL volume is ready for partition operations:
 *           repair-failed volume (no valid mount point) must not block partition flow.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsDiskNotReady_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-51-6"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-51-7", "disk-51-6", "uuid-dnr-7", REPAIR_FINISH_FAIL));
    EXPECT_FALSE(dm.IsDiskNotReady("disk-51-6"));
}

/**
 * @tc.name: IsDiskNotReady_TestCase_007
 * @tc.desc: Disk with both REPAIR_FINISH_FAIL and MOUNTED volumes is still not ready:
 *           REPAIR_FINISH_FAIL is tolerated, but a mounted volume keeps blocking partition ops.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsDiskNotReady_TestCase_007, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-51-7"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-51-8", "disk-51-7", "uuid-dnr-8", REPAIR_FINISH_FAIL));
    dm.OnVolumeCreated(MakeUsbVolume("vol-51-9", "disk-51-7", "uuid-dnr-9", MOUNTED));
    EXPECT_TRUE(dm.IsDiskNotReady("disk-51-7"));
}

HWTEST_F(DiskManagerTest, IsVolumeMounted_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_TRUE(dm.IsVolumeMounted("disk-99-99", 1));
    dm.OnDiskCreated(MakeUsbDisk("disk-52-1"));
    VolumeExternal vol = MakeUsbVolume("vol-52-1", "disk-52-1", "uuid-ivm-1", MOUNTED);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    EXPECT_TRUE(dm.IsVolumeMounted("disk-52-1", 1));
}

HWTEST_F(DiskManagerTest, IsVolumeMounted_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-52-2"));
    EXPECT_TRUE(dm.IsVolumeMounted("disk-52-2", 1));
}

HWTEST_F(DiskManagerTest, IsVolumeMounted_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-52-3"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-52-3", "disk-52-3", "uuid-ivm-3", UNMOUNTED));
    EXPECT_FALSE(dm.IsVolumeMounted("disk-52-3", 999));
}

/**
 * @tc.name: IsVolumeMounted_TestCase_004
 * @tc.desc: Volume in DAMAGED state is not treated as mounted (new whitelist branch).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeMounted_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-52-4"));
    VolumeExternal vol = MakeUsbVolume("vol-52-4", "disk-52-4", "uuid-ivm-4", DAMAGED);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    EXPECT_FALSE(dm.IsVolumeMounted("disk-52-4", 1));
}

/**
 * @tc.name: IsVolumeMounted_TestCase_005
 * @tc.desc: Volume in REPAIR_FINISH_FAIL state is not treated as mounted (new whitelist branch).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeMounted_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-52-5"));
    VolumeExternal vol = MakeUsbVolume("vol-52-5", "disk-52-5", "uuid-ivm-5", REPAIR_FINISH_FAIL);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    EXPECT_FALSE(dm.IsVolumeMounted("disk-52-5", 1));
}

HWTEST_F(DiskManagerTest, MountUsbFuseIfNeeded_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.MountUsbFuseIfNeeded("vol-62-1", "vfat", "uuid-safe", false), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, MountUsbFuseIfNeeded_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillOnce(Return(true));
    EXPECT_EQ(dm.MountUsbFuseIfNeeded("vol-62-1", "vfat", "../unsafe", true), E_PARAMS_INVALID);
}

HWTEST_F(DiskManagerTest, MountUsbFuseIfNeeded_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.MountUsbFuseIfNeeded("vol-62-1", "vfat", "uuid-safe", true), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, Erase_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-8"));
    VolumeExternal vol = MakeUdfVolume("vol-33-1", "disk-9-8", "uuid-er-1");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Eject(_)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Erase("vol-33-1", "com.ohos.test", 100), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, Erase_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-33-2", "disk-8-2", "uuid-er-2"));
    EXPECT_EQ(dm.Erase("vol-99-99", "com.ohos.test", 100), E_PARAMS_INVALID);
}

HWTEST_F(DiskManagerTest, Eject_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-12"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Eject(_)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Eject("disk-9-12"), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, Eject_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-13"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Eject(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.Eject("disk-9-13"), ERR_OK);
}

HWTEST_F(DiskManagerTest, Eject_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Eject("disk-99-99"), E_NOT_SUPPORT);
}

HWTEST_F(DiskManagerTest, Burn_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-19"));
    VolumeExternal vol = MakeUdfVolume("vol-36-1", "disk-9-19", "uuid-bn-1");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(ERR_OK));
    std::string opts = "fsType=iso9660\nburnPath=/data/burn\ndao";
    EXPECT_EQ(dm.Burn("vol-36-1", opts, "test.bundle", 0), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, Burn_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-20"));
    VolumeExternal vol = MakeUdfVolume("vol-36-2", "disk-9-20", "uuid-bn-2");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    std::string opts = "fsType=iso9660\nburnPath=/data/burn\ndao";
    EXPECT_NE(dm.Burn("vol-36-2", opts, "test.bundle", 0), DiskManagerErrNo::E_OK);
}

/**
 * @tc.name: Burn_TestCase_011
 * @tc.desc: Verify Burn returns E_BURN_NOSPC when adapter.Burn returns E_BURN_NOSPC
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(DiskManagerTest, Burn_TestCase_011, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_011 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-21"));
    VolumeExternal vol = MakeUdfVolume("vol-36-3", "disk-9-21", "uuid-bn-3");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_BURN_NOSPC));
    std::string opts = "fsType=iso9660\nburnPath=/data/burn\ndao";
    EXPECT_EQ(dm.Burn("vol-36-3", opts, "test.bundle", 0), E_BURN_NOSPC);
    GTEST_LOG_(INFO) << "Burn_TestCase_011 End";
}

HWTEST_F(DiskManagerTest, CreateIsoImage_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-14"));
    VolumeExternal vol = MakeUdfVolume("vol-35-1", "disk-9-14", "uuid-cii-2");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, CreateIsoImage(_, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.CreateIsoImage("vol-35-1", "/tmp/img.iso"), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, CreateIsoImage_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-15"));
    VolumeExternal vol = MakeUdfVolume("vol-35-2", "disk-9-15", "uuid-cii-3");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, CreateIsoImage(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.CreateIsoImage("vol-35-2", "/tmp/img.iso"), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, GetVolumeOpProcess_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-24"));
    VolumeExternal vol = MakeUdfVolume("vol-37-1", "disk-9-24", "uuid-gvo-2");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetVolumeOpProcess(_, _)).WillOnce(DoAll(SetArgReferee<1>(50), Return(ERR_OK)));
    int32_t progress = 0;
    EXPECT_EQ(dm.GetVolumeOpProcess("vol-37-1", progress), DiskManagerErrNo::E_OK);
    EXPECT_EQ(progress, 50);
}

HWTEST_F(DiskManagerTest, RepairAndCheckVolume_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-53-1"));
    VolumeExternal vol = MakeUsbVolume("vol-53-1", "disk-53-1", "uuid-rcv-1", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-53-1", volOut);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Repair(_, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.RepairAndCheckVolume(volOut, "vol-53-1"), E_OK);
}

HWTEST_F(DiskManagerTest, RepairAndCheckVolume_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-53-2"));
    VolumeExternal vol = MakeUsbVolume("vol-53-2", "disk-53-2", "uuid-rcv-2", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-53-2", volOut);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Repair(_, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.RepairAndCheckVolume(volOut, "vol-53-2"), E_OK);
}

HWTEST_F(DiskManagerTest, ParsePartitionInfo_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionInfo info;
    EXPECT_TRUE(dm.ParsePartitionInfo("1 2048 500000", info));
    EXPECT_EQ(info.GetPartitionNum(), 1);
    EXPECT_EQ(info.GetStartSector(), 2048);
    EXPECT_EQ(info.GetEndSector(), 500000);
}

HWTEST_F(DiskManagerTest, ParsePartitionInfo_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionInfo info;
    EXPECT_FALSE(dm.ParsePartitionInfo("", info));
    EXPECT_FALSE(dm.ParsePartitionInfo("abc 2048 500000", info));
    EXPECT_FALSE(dm.ParsePartitionInfo("1 abc 500000", info));
    EXPECT_FALSE(dm.ParsePartitionInfo("1 2048 abc", info));
}

HWTEST_F(DiskManagerTest, SetSectorSize_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    std::vector<std::string> content = {"Sector size (logical/physical): 512 bytes"};
    EXPECT_TRUE(dm.SetSectorSize(content, info));
    EXPECT_EQ(info.GetSectorSize(), 512);
}

HWTEST_F(DiskManagerTest, SetSectorSize_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    std::vector<std::string> content = {"no sector size here"};
    EXPECT_FALSE(dm.SetSectorSize(content, info));
}

HWTEST_F(DiskManagerTest, SetAlignSector_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    std::vector<std::string> content = {"Partitions will be aligned on 2048-sector boundaries"};
    EXPECT_TRUE(dm.SetAlignSector(content, info));
    EXPECT_EQ(info.GetAlignSector(), 2048);
}

HWTEST_F(DiskManagerTest, SetAlignSector_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    std::vector<std::string> content = {"no align info"};
    EXPECT_FALSE(dm.SetAlignSector(content, info));
}

HWTEST_F(DiskManagerTest, SetUsableSector_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    std::vector<std::string> content = {"First usable sector is 34, last usable sector is 1000"};
    EXPECT_TRUE(dm.SetUsableSector(content, info));
    EXPECT_EQ(info.GetLastUsableSector(), 1000);
}

HWTEST_F(DiskManagerTest, SetUsableSector_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    std::vector<std::string> content = {"no usable sector"};
    EXPECT_FALSE(dm.SetUsableSector(content, info));
}

HWTEST_F(DiskManagerTest, SetTableType_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    std::vector<std::string> content = {"Found invalid GPT and valid MBR"};
    dm.SetTableType(content, info);
    EXPECT_EQ(info.GetTableType(), "MBR");
}

HWTEST_F(DiskManagerTest, SetTableType_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo info;
    std::vector<std::string> content = {"Disk /dev/sda: 100 GB"};
    dm.SetTableType(content, info);
    EXPECT_EQ(info.GetTableType(), "GPT");
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_001, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams validParams(1, 2048, 100000, "vfat");
    EXPECT_TRUE(DiskManager::GetInstance().IsParamsValid(validParams, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_002, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams startLow(1, 0, 100000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(startLow, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_003, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams notAligned(1, 1, 100000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(notAligned, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_004, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams endOutOfRange(1, 2048, 2000000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(endOutOfRange, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_005, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams smallVfat(1, 2048, 2049, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(smallVfat, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_006, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams smallF2fs(1, 2048, 4096, "f2fs");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(smallF2fs, info));
}

HWTEST_F(DiskManagerTest, GetFsTypeByDiskIdAndPartNum_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-54-1"));
    VolumeExternal vol = MakeUsbVolume("vol-54-1", "disk-54-1", "uuid-gft-1", UNMOUNTED);
    vol.SetPartitionNum(1);
    vol.SetFsType(static_cast<int32_t>(VFAT));
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.GetFsTypeByDiskIdAndPartNum("disk-54-1", 1), "vfat");
    EXPECT_EQ(dm.GetFsTypeByDiskIdAndPartNum("disk-99-99", 1), "");
}

HWTEST_F(DiskManagerTest, DeletePartition_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-27"));
    EXPECT_EQ(dm.DeletePartition("disk-9-27", 1), E_DELETE_PARTITION_NOT_SUPPORT);
}

HWTEST_F(DiskManagerTest, FormatPartition_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-56-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-1", "disk-56-1", "uuid-fp-3", MOUNTED));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-56-1", volOut);
    volOut.SetPartitionNum(1);
    FormatParams params("vfat", true, "volume");
    EXPECT_NE(dm.FormatPartition("disk-56-1", 1, params), E_OK);
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_007, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams params(1, 2048, 4096, "exfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_008, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams params(1, 2048, 4096, "ntfs");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_009, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams params(1, 2048, 500, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_010, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams params(1, 1000001, 2000000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_011, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(100000);
    PartitionParams params(1, 100001, 200000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_012, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    PartitionParams params(1, 100, 200, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

/* sectorSize non-positive: rejected by the overflow pre-check. */
HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_013, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(0);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams params(1, 2048, 100000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

/* sectorSize above MAX_SECTOR_SIZE: rejected by the overflow pre-check. */
HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_014, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(64 * 1024 + 1);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams params(1, 2048, 100000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

/* alignSector non-positive: rejected by the overflow pre-check. */
HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_015, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(0);
    info.SetLastUsableSector(1000000);
    PartitionParams params(1, 2048, 100000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(params, info));
}

/* start sector passes range checks but is not aligned. */
HWTEST_F(DiskManagerTest, IsParamsValid_TestCase_016, TestSize.Level0)
{
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    PartitionParams notAligned(1, 2049, 100000, "vfat");
    EXPECT_FALSE(DiskManager::GetInstance().IsParamsValid(notAligned, info));
}

HWTEST_F(DiskManagerTest, ParsePartitionInfo_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionInfo info;
    std::string item;
    EXPECT_FALSE(dm.ParsePartitionInfo("", info));
    std::stringstream ss(" ");
    ss >> item;
    EXPECT_TRUE(item.empty());
}

HWTEST_F(DiskManagerTest, SetUsableSector_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo tableInfo;
    std::vector<std::string> content = {"First usable sector is  2048invalid"};
    EXPECT_FALSE(dm.SetUsableSector(content, tableInfo));
}

HWTEST_F(DiskManagerTest, SetUsableSector_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo tableInfo;
    std::vector<std::string> content = {"First usable sector is  not_a_number"};
    EXPECT_FALSE(dm.SetUsableSector(content, tableInfo));
}

HWTEST_F(DiskManagerTest, SetSectorSize_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo tableInfo;
    std::vector<std::string> content = {"No sector size information available"};
    EXPECT_FALSE(dm.SetSectorSize(content, tableInfo));
}

HWTEST_F(DiskManagerTest, SetSectorSize_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo tableInfo;
    std::vector<std::string> content = {"Sector size (logical/physical):  abc"};
    EXPECT_FALSE(dm.SetSectorSize(content, tableInfo));
}

HWTEST_F(DiskManagerTest, SetAlignSector_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo tableInfo;
    std::vector<std::string> content = {"Alignment:  2048invalid"};
    EXPECT_FALSE(dm.SetAlignSector(content, tableInfo));
}

HWTEST_F(DiskManagerTest, SetAlignSector_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    PartitionTableInfo tableInfo;
    std::vector<std::string> content = {"Alignment:  xyz"};
    EXPECT_FALSE(dm.SetAlignSector(content, tableInfo));
}

HWTEST_F(DiskManagerTest, Burn_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Burn("vol-99-99", "options", "test.bundle", 0), E_PARAMS_INVALID);
}

/**
 * @tc.name: Burn_TestCase_004
 * @tc.desc: 刻录成功后正常弹出光盘
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_004 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-21"));
    VolumeExternal vol = MakeUdfVolume("vol-36-3", "disk-9-21", "uuid-bn-4");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(ERR_OK));
    std::string opts = "fsType=iso9660\nburnPath=/data/burn\ndao";
    EXPECT_EQ(dm.Burn("vol-36-3", opts, "test.bundle", 0), DiskManagerErrNo::E_OK);
    GTEST_LOG_(INFO) << "Burn_TestCase_004 End";
}

/**
 * @tc.name: Burn_TestCase_005
 * @tc.desc: 刻录成功返回 E_OK
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_TestCase_005 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-22"));
    VolumeExternal vol = MakeUdfVolume("vol-36-4", "disk-9-22", "uuid-bn-5");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"BD-R"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(ERR_OK));
    std::string opts = "fsType=iso9660\nburnPath=/data/burn\ndao";
    EXPECT_EQ(dm.Burn("vol-36-4", opts, "test.bundle", 0), DiskManagerErrNo::E_OK);
    GTEST_LOG_(INFO) << "Burn_TestCase_005 End";
}

HWTEST_F(DiskManagerTest, GetVolumeOpProcess_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-25"));
    VolumeExternal vol = MakeUdfVolume("vol-37-2", "disk-9-25", "uuid-gvo-3");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetVolumeOpProcess(_, _)).WillOnce(Return(ERR_OK));
    int32_t progress = 0;
    EXPECT_EQ(dm.GetVolumeOpProcess("vol-37-2", progress), ERR_OK);
}

HWTEST_F(DiskManagerTest, Erase_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-9"));
    VolumeExternal vol = MakeUdfVolume("vol-33-3", "disk-9-9", "uuid-er-3");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Erase("vol-33-3", "com.ohos.test", 100), ERR_OK);
}

HWTEST_F(DiskManagerTest, Erase_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-10"));
    VolumeExternal vol = MakeUdfVolume("vol-33-4", "disk-9-10", "uuid-er-4");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.Erase("vol-33-4", "com.ohos.test", 100), E_OK);
}

HWTEST_F(DiskManagerTest, SetVolumeDescription_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-29-4"));
    VolumeExternal vol = MakeUsbVolume("vol-29-5", "disk-29-4", "uuid-svd-6", UNMOUNTED, F2FS);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, SetLabel(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.SetVolumeDescription("uuid-svd-6", "myUSB"), E_OK);
}

HWTEST_F(DiskManagerTest, GetAllVolumes_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-30"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-35-7", "disk-9-30", "uuid-iso-gav5"));
    std::vector<VolumeExternal> volumes;
    EXPECT_EQ(dm.GetAllVolumes(volumes), E_OK);
    EXPECT_GE(volumes.size(), static_cast<size_t>(1));
}

HWTEST_F(DiskManagerTest, GetFsTypeByDiskIdAndPartNum_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-54-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-54-2", "disk-54-2", "uuid-gft-2", UNMOUNTED));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-54-2", volOut);
    volOut.SetPartitionNum(5);
    dm.volumeMap_["vol-54-2"] = volOut;
    EXPECT_EQ(dm.GetFsTypeByDiskIdAndPartNum("disk-54-2", 5), volOut.GetFsTypeString());
}

HWTEST_F(DiskManagerTest, PurgeVolumesForDisk_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-59-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-59-1", "disk-59-1", "../unsafe", UNMOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-59-2", "disk-59-1", "uuid-safe", UNMOUNTED));
    EXPECT_EQ(dm.PurgeVolumesForDisk("disk-59-1"), E_OK);
}

HWTEST_F(DiskManagerTest, TryToFix_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-60-2"));
    VolumeExternal vol = MakeUsbVolume("vol-60-2", "disk-60-2", "uuid-ttf-6", MOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Repair(_, _)).WillOnce(Return(E_OK));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.TryToFix("vol-60-2"), E_OK);
}

HWTEST_F(DiskManagerTest, IsPathMounted_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_FALSE(dm.IsPathMounted("/mnt/nonexistent_path_12345"));
}

HWTEST_F(DiskManagerTest, IsPathMounted_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_TRUE(dm.IsPathMounted("/mnt/data/"));
}

HWTEST_F(DiskManagerTest, MountUsbFuseIfNeeded_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillOnce(Return(true));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, MountFuseDevice(_, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(ufAdapter, NotifyUsbFuseMount(_, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(dm.MountUsbFuseIfNeeded("vol-76-1", "vfat", "uuid-safe", true), E_OK);
}

HWTEST_F(DiskManagerTest, MountUsbFuseIfNeeded_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillOnce(Return(true));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, MountFuseDevice(_, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.MountUsbFuseIfNeeded("vol-76-2", "vfat", "uuid-safe", true), E_OK);
}

HWTEST_F(DiskManagerTest, MountUsbFuseIfNeeded_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillOnce(Return(true));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, MountFuseDevice(_, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(ufAdapter, NotifyUsbFuseMount(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.MountUsbFuseIfNeeded("vol-76-3", "vfat", "uuid-safe", true), E_OK);
}

HWTEST_F(DiskManagerTest, Mount_TestCase_007, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-6"));
    VolumeExternal vol = MakeUsbVolume("vol-26-6", "disk-26-6", "uuid-mt-7", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillRepeatedly(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-26-6"), E_OK);
}

HWTEST_F(DiskManagerTest, Mount_TestCase_008, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-7"));
    VolumeExternal vol = MakeUsbVolume("vol-26-7", "disk-26-7", "", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.Mount("vol-26-7"), E_OK);
}

/**
 * @tc.name: Mount_TestCase_009
 * @tc.desc: Mount vol-crypt- volume with MapperPath routes to MountVolumeByPath with mapper path.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_009, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_009 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mc-1"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-mc-1", "disk-8-mc-1", "uuid-mc-1", UNMOUNTED);
    vol.SetMapperPath("/dev/mapper/mapper-mc-1");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata("/dev/mapper/mapper-mc-1", _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-mc-1"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount("/dev/mapper/mapper-mc-1", _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-crypt-mc-1"), E_OK);
    GTEST_LOG_(INFO) << "Mount_TestCase_009 End";
}

/**
 * @tc.name: Mount_TestCase_010
 * @tc.desc: Mount vol-crypt- volume with only LoopPath routes to MountVolumeByPath with loop path.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_010, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_010 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mc-2"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-mc-2", "disk-8-mc-2", "uuid-mc-2", UNMOUNTED);
    vol.SetLoopPath("/dev/block/loop-mc-2");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata("/dev/block/loop-mc-2", _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-mc-2"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount("/dev/block/loop-mc-2", _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-crypt-mc-2"), E_OK);
    GTEST_LOG_(INFO) << "Mount_TestCase_010 End";
}

/**
 * @tc.name: Mount_TestCase_011
 * @tc.desc: Mount DAMAGED volume succeeds and state becomes MOUNTED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_011, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_011 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-6"));
    VolumeExternal vol = MakeUsbVolume("vol-26-6", "disk-26-6", "uuid-mt-11", DAMAGED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-26-6"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-26-6", out), E_OK);
    EXPECT_EQ(out.GetState(), MOUNTED);
    GTEST_LOG_(INFO) << "Mount_TestCase_011 End";
}

/**
 * @tc.name: Mount_TestCase_012
 * @tc.desc: Mount DAMAGED volume fails and state stays DAMAGED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_012, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_012 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-7"));
    VolumeExternal vol = MakeUsbVolume("vol-26-7", "disk-26-7", "uuid-mt-12", DAMAGED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.Mount("vol-26-7"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-26-7", out), E_OK);
    EXPECT_EQ(out.GetState(), DAMAGED);
    GTEST_LOG_(INFO) << "Mount_TestCase_012 End";
}

/**
 * @tc.name: Mount_TestCase_013
 * @tc.desc: Mount FORMAT_FINISH_FAIL volume fails and state rolls back to state before mount.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_013, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_013 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-8"));
    VolumeExternal vol = MakeUsbVolume("vol-26-8", "disk-26-8", "uuid-mt-13", FORMAT_FINISH_FAIL);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.Mount("vol-26-8"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-26-8", out), E_OK);
    EXPECT_EQ(out.GetState(), FORMAT_FINISH_FAIL);
    GTEST_LOG_(INFO) << "Mount_TestCase_013 End";
}

/* Internal f2fs volume: check failure during mount sets REPAIR_FINISH_FAIL, the rollback keeps it. */
HWTEST_F(DiskManagerTest, Mount_TestCase_014, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_014 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-26-9"));
    VolumeExternal vol = MakeUsbVolume("vol-26-9", "disk-26-9", "uuid-mt-14", FORMAT_FINISH_FAIL);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Check(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    VolumeExternal out;
    EXPECT_NE(dm.Mount("vol-26-9"), E_OK);
    EXPECT_EQ(dm.GetVolumeById("vol-26-9", out), E_OK);
    EXPECT_EQ(out.GetState(), REPAIR_FINISH_FAIL);
    GTEST_LOG_(INFO) << "Mount_TestCase_014 End";
}

/**
 * @tc.name: Mount_TestCase_015
 * @tc.desc: Mount failure skips writeback when volumeMap_ is concurrently MOUNTED by another thread.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Mount_TestCase_015, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Mount_TestCase_015 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-26-cm"));
    VolumeExternal vol = MakeUsbVolume("vol-26-cm", "disk-26-cm", "uuid-cm-15", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    const std::string concurrentPath = "/mnt/data/external/concurrent-mount";
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _))
        .WillOnce(Invoke([&dm, &concurrentPath](const std::string &, const std::string &,
                                                const std::string &, uint64_t, const std::string &) {
            auto it = dm.volumeMap_.find("vol-26-cm");
            if (it != dm.volumeMap_.end()) {
                it->second.SetState(MOUNTED);
                it->second.SetPath(concurrentPath);
            }
            return E_DAEMON_IPC_FAILED;
        }));
    EXPECT_NE(dm.Mount("vol-26-cm"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-26-cm", out), E_OK);
    EXPECT_EQ(out.GetState(), MOUNTED);
    EXPECT_EQ(out.GetPath(), concurrentPath);
    GTEST_LOG_(INFO) << "Mount_TestCase_015 End";
}

HWTEST_F(DiskManagerTest, Partition_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-32-4"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-32-3", "disk-32-4", "uuid-pt-4", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Partition(_, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Partition("disk-32-4", 1), E_OK);
}

HWTEST_F(DiskManagerTest, Partition_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-32-5"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-32-4", "disk-32-5", "uuid-pt-5", MOUNTED));
    EXPECT_EQ(dm.Partition("disk-32-5", 1), E_VOL_STATE);
}

HWTEST_F(DiskManagerTest, CreatePartition_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-58-4"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-58-1", "disk-58-4", "uuid-cp-3", UNMOUNTED));
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    dm.partitionTableMap_["disk-58-4"] = info;
    PartitionParams params(1, 2048, 100000, "unknown_code");
    EXPECT_EQ(dm.CreatePartition("disk-58-4", params), E_CREATE_PARTITION_NOT_SUPPORT);
}

HWTEST_F(DiskManagerTest, CreatePartition_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-58-5"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-58-2", "disk-58-5", "uuid-cp-4", UNMOUNTED));
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    dm.partitionTableMap_["disk-58-5"] = info;
    PartitionParams params(1, 2048, 100000, "vfat");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, CreatePartition(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(dm.CreatePartition("disk-58-5", params), E_OK);
}

HWTEST_F(DiskManagerTest, CreatePartition_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-58-6"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-58-3", "disk-58-6", "uuid-cp-5", UNMOUNTED));
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    dm.partitionTableMap_["disk-58-6"] = info;
    PartitionParams params(1, 2048, 100000, "vfat");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, CreatePartition(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.CreatePartition("disk-58-6", params), E_CREATE_PARTITION_ERROR);
}

/**
 * @tc.name: CreatePartition_TestCase_006
 * @tc.desc: CreatePartition rejects overflow sector params without calling daemon.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreatePartition_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-58-7"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-58-4", "disk-58-7", "uuid-cp-6", UNMOUNTED));
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(32768);
    info.SetLastUsableSector(0x4000000000000FDELL);
    dm.partitionTableMap_["disk-58-7"] = info;
    PartitionParams params(0, 0x2000000000000000LL, 0x4000000000000000LL, "vfat");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, CreatePartition(_, _, _, _, _)).Times(0);
    EXPECT_EQ(dm.CreatePartition("disk-58-7", params), E_PARAMS_INVALID);
}

/**
 * @tc.name: CreatePartition_TestCase_008
 * @tc.desc: CreatePartition with negative sector is rejected by overflow pre-check.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreatePartition_TestCase_008, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-58-9"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-58-6", "disk-58-9", "uuid-cp-8", UNMOUNTED));
    PartitionTableInfo info;
    info.SetSectorSize(512);
    info.SetAlignSector(2048);
    info.SetLastUsableSector(1000000);
    dm.partitionTableMap_["disk-58-9"] = info;
    PartitionParams params(1, -1, 100000, "vfat");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, CreatePartition(_, _, _, _, _)).Times(0);
    EXPECT_EQ(dm.CreatePartition("disk-58-9", params), E_PARAMS_INVALID);
}

HWTEST_F(DiskManagerTest, DeletePartition_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-55-6"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-55-1", "disk-55-6", "uuid-dp-3", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    std::vector<PartitionInfo> partitions = {pinfo};
    info.SetPartitions(partitions);
    dm.partitionTableMap_["disk-55-6"] = info;
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, DeletePartition(_, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(dm.DeletePartition("disk-55-6", 1), E_OK);
}

HWTEST_F(DiskManagerTest, DeletePartition_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-55-7"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-55-2", "disk-55-7", "uuid-dp-4", UNMOUNTED));
    PartitionTableInfo info;
    dm.partitionTableMap_["disk-55-7"] = info;
    EXPECT_EQ(dm.DeletePartition("disk-55-7", 99), E_NON_EXIST);
}

HWTEST_F(DiskManagerTest, DeletePartition_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-55-8"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-55-3", "disk-55-8", "uuid-dp-5", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-55-8"] = info;
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, DeletePartition(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.DeletePartition("disk-55-8", 1), E_DELETE_PARTITION_ERROR);
}

HWTEST_F(DiskManagerTest, DeletePartition_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-55-9"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-55-4", "disk-55-9", "uuid-dp-6", MOUNTED));
    EXPECT_EQ(dm.DeletePartition("disk-55-9", 1), E_VOL_STATE);
}

HWTEST_F(DiskManagerTest, DeletePartition_TestCase_007, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-55-10"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-55-5", "disk-55-10", "uuid-dp-7", UNMOUNTED));
    EXPECT_EQ(dm.DeletePartition("disk-55-10", 1), E_NON_EXIST);
}

HWTEST_F(DiskManagerTest, FormatPartition_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-56-2"));
    VolumeExternal vol = MakeUsbVolume("vol-56-2", "disk-56-2", "uuid-fp-4", UNMOUNTED, EXFAT);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-2"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(StrEq("/dev/block/vol-56-2"), _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("new-uuid-fp-4"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("new-label-fp-4"), Return(ERR_OK)));
    EXPECT_EQ(dm.FormatPartition("disk-56-2", 1, params), E_OK);
    VolumeExternal volOut;
    EXPECT_EQ(dm.GetVolumeById("vol-56-2", volOut), E_OK);
    EXPECT_EQ(volOut.GetUuid(), "new-uuid-fp-4");
    EXPECT_EQ(volOut.GetFsType(), static_cast<int32_t>(VFAT));
    EXPECT_EQ(volOut.GetDescription(), "new-label-fp-4");
}

HWTEST_F(DiskManagerTest, FormatPartition_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-56-3"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-3", "disk-56-3", "uuid-fp-5", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-3"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.FormatPartition("disk-56-3", 1, params), E_FORMAT_PARTITION_ERROR);
}

HWTEST_F(DiskManagerTest, FormatPartition_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-56-4"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-4", "disk-56-4", "uuid-fp-6", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(2);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-4"] = info;
    FormatParams params("vfat", true, "volume");
    EXPECT_NE(dm.FormatPartition("disk-56-4", 1, params), E_OK);
}

HWTEST_F(DiskManagerTest, FormatPartition_TestCase_007, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-56-5"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-5", "disk-56-5", "uuid-fp-7", UNMOUNTED));
    PartitionTableInfo info;
    dm.partitionTableMap_["disk-56-5"] = info;
    FormatParams params("vfat", true, "volume");
    EXPECT_NE(dm.FormatPartition("disk-56-5", 1, params), E_OK);
}

HWTEST_F(DiskManagerTest, FormatPartition_TestCase_008, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-56-6"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-6", "disk-56-6", "uuid-fp-8", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-6"] = info;
    FormatParams params("nilfs2", true, "volume");
    EXPECT_EQ(dm.FormatPartition("disk-56-6", 1, params), E_PARAMS_INVALID);
}

/**
 * @tc.name: FormatPartition_TestCase_009
 * @tc.desc: FormatPartition returns E_OK even when metadata refresh fails after success.
 */
HWTEST_F(DiskManagerTest, FormatPartition_TestCase_009, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-56-7"));
    VolumeExternal vol = MakeUsbVolume("vol-56-7", "disk-56-7", "uuid-fp-9", UNMOUNTED);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-7"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.FormatPartition("disk-56-7", 1, params), E_OK);
}

/**
 * @tc.name: FormatPartition_TestCase_010
 * @tc.desc: FormatPartition returns E_OK when no volume matches the partitionNum in map.
 */
HWTEST_F(DiskManagerTest, FormatPartition_TestCase_010, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-56-8"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-8", "disk-56-8", "uuid-fp-10", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-8"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.FormatPartition("disk-56-8", 1, params), E_OK);
}

/**
 * @tc.name: FormatPartition_TestCase_011
 * @tc.desc: BuildPartitionDevPath with empty devName: A=false short-circuit, no "p" appended.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_TestCase_011, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    Disk disk("disk-56-9", SIZE, "", USB_FLAG);
    dm.OnDiskCreated(disk);
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-9", "disk-56-9", "uuid-fp-11", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-9"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(StrEq("/dev/block/1"), _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.FormatPartition("disk-56-9", 1, params), E_OK);
}

/**
 * @tc.name: FormatPartition_TestCase_012
 * @tc.desc: BuildPartitionDevPath with devName ending below '0': B=false short-circuit, no "p" appended.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_TestCase_012, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    Disk disk("disk-56-10", SIZE, "sda-", USB_FLAG);
    dm.OnDiskCreated(disk);
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-10", "disk-56-10", "uuid-fp-12", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-10"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(StrEq("/dev/block/sda-1"), _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.FormatPartition("disk-56-10", 1, params), E_OK);
}

/**
 * @tc.name: FormatPartition_TestCase_013
 * @tc.desc: BuildPartitionDevPath with devName ending above '9' but >= '0': C=false, no "p" appended.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_TestCase_013, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    Disk disk("disk-56-11", SIZE, "nvme0nX", USB_FLAG);
    dm.OnDiskCreated(disk);
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-11", "disk-56-11", "uuid-fp-13", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-11"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(StrEq("/dev/block/nvme0nX1"), _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.FormatPartition("disk-56-11", 1, params), E_OK);
}

/**
 * @tc.name: FormatPartition_TestCase_014
 * @tc.desc: BuildPartitionDevPath with devName ending in digit: A=B=C=true, "p" appended before partitionNum.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_TestCase_014, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    Disk disk("disk-56-12", SIZE, "mmcblk0", USB_FLAG);
    dm.OnDiskCreated(disk);
    dm.OnVolumeCreated(MakeUsbVolume("vol-56-12", "disk-56-12", "uuid-fp-14", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-56-12"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(StrEq("/dev/block/mmcblk0p1"), _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.FormatPartition("disk-56-12", 1, params), E_OK);
}

HWTEST_F(DiskManagerTest, DestroyVolumeByDiskIdAndPartNum_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_FALSE(dm.DestroyVolumeByDiskIdAndPartNum("disk-99-99", 1));
}

HWTEST_F(DiskManagerTest, DestroyVolumeByDiskIdAndPartNum_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-63-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-63-1", "disk-63-1", "uuid-dv-2", UNMOUNTED));
    EXPECT_FALSE(dm.DestroyVolumeByDiskIdAndPartNum("disk-63-1", 999));
}

HWTEST_F(DiskManagerTest, DestroyVolumeByDiskIdAndPartNum_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-63-2"));
    VolumeExternal vol = MakeUsbVolume("vol-63-2", "disk-63-2", "uuid-dv-3", UNMOUNTED);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, DestroyBlockDeviceNode(_)).WillOnce(Return(E_OK));
    EXPECT_TRUE(dm.DestroyVolumeByDiskIdAndPartNum("disk-63-2", 1));
}

HWTEST_F(DiskManagerTest, DestroyVolumeByDiskIdAndPartNum_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-63-3"));
    VolumeExternal vol = MakeUsbVolume("vol-63-3", "disk-63-3", "uuid-dv-4", MOUNTED);
    vol.SetPartitionNum(1);
    vol.SetPath("/mnt/data/external/uuid-dv-4");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, DestroyBlockDeviceNode(_)).WillOnce(Return(E_OK));
    EXPECT_TRUE(dm.DestroyVolumeByDiskIdAndPartNum("disk-63-3", 1));
}

HWTEST_F(DiskManagerTest, DestroyVolumeByDiskIdAndPartNum_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-63-4"));
    VolumeExternal vol = MakeUsbVolume("vol-63-4", "disk-63-4", "uuid-dv-5", UNMOUNTED);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, DestroyBlockDeviceNode(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_FALSE(dm.DestroyVolumeByDiskIdAndPartNum("disk-63-4", 1));
}

HWTEST_F(DiskManagerTest, DestroyVolumeByDiskIdAndPartNum_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-63-5"));
    VolumeExternal vol = MakeUsbVolume("vol-63-5", "disk-63-5", "uuid-dv-6", DAMAGED);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    // Never mounted (DAMAGED) volume: no daemon unmount, only destroy the device node.
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).Times(0);
    EXPECT_CALL(sdAdapter, DestroyBlockDeviceNode(_)).WillOnce(Return(E_OK));
    EXPECT_TRUE(dm.DestroyVolumeByDiskIdAndPartNum("disk-63-5", 1));
}

HWTEST_F(DiskManagerTest, MountVolumeFilesystem_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-64-1"));
    VolumeExternal vol = MakeUsbVolume("vol-64-1", "disk-64-1", "uuid-mvf-1", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillOnce(Return(false));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-64-1", volOut);
    EXPECT_EQ(dm.MountVolumeFilesystem(volOut, "vfat", "uuid-mvf-1"), E_OK);
}

HWTEST_F(DiskManagerTest, MountVolumeFilesystem_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-64-2"));
    VolumeExternal vol = MakeUsbVolume("vol-64-2", "disk-64-2", "uuid-mvf-2", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillOnce(Return(false));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-64-2", volOut);
    EXPECT_NE(dm.MountVolumeFilesystem(volOut, "vfat", "uuid-mvf-2"), E_OK);
}

HWTEST_F(DiskManagerTest, ReadPersistUsbReadonlyMount_TestCase_001, TestSize.Level0)
{
    g_mockFindParameterResult = 1;
    g_mockGetParameterValueResult = 5;
    strcpy_s(g_mockParameterValue, sizeof(g_mockParameterValue), "false");
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-65-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-65-1", "disk-65-1", "uuid-rprm-1", UNMOUNTED));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-65-1"), E_OK);
}

HWTEST_F(DiskManagerTest, ReadPersistUsbReadonlyMount_TestCase_002, TestSize.Level0)
{
    g_mockFindParameterResult = 1;
    g_mockGetParameterValueResult = 4;
    strcpy_s(g_mockParameterValue, sizeof(g_mockParameterValue), "true");
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-65-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-65-2", "disk-65-2", "uuid-rprm-2", UNMOUNTED));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-65-2"), E_OK);
}

HWTEST_F(DiskManagerTest, ReadPersistUsbReadonlyMount_TestCase_003, TestSize.Level0)
{
    g_mockFindParameterResult = -1;
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-65-3"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-65-3", "disk-65-3", "uuid-rprm-3", UNMOUNTED));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-65-3"), E_OK);
}

HWTEST_F(DiskManagerTest, NotifyMtpMounted_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.NotifyMtpMounted("vol-66-1", "/mnt/data/external/uuid-nm-4", "MtpDevice", "uuid-nm-4", "mtpfs");
    VolumeExternal volOut;
    dm.GetVolumeById("vol-66-1", volOut);
    EXPECT_EQ(volOut.GetState(), MOUNTED);
}

HWTEST_F(DiskManagerTest, ApplyDefaultDesc_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSdDisk("disk-10-3"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-16-2", "disk-10-3", "uuid-ad-2", UNMOUNTED));
    dm.OnVolumeCreated(MakeUsbVolume("vol-16-3", "disk-16-2", "uuid-ad-3", UNMOUNTED));
    dm.OnDiskCreated(MakeCdDisk("disk-16-3"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-16-4", "disk-16-3", "uuid-ad-4", UNMOUNTED));
}

HWTEST_F(DiskManagerTest, IsDiskSupported_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    Disk diskOut;
    EXPECT_EQ(dm.GetDiskById("nonexistent", diskOut), E_NON_EXIST);
}

HWTEST_F(DiskManagerTest, GetPartitionTable_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-57-3"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-57-1", "disk-57-3", "uuid-gpt-4", UNMOUNTED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    std::string validDump =
        "BYT;\ndisk-99-93 4096 2048\n"
        "Sector size (logical/physical): 512 bytes\n"
        "Partitions will be aligned on 2048-sector boundaries\n"
        "First usable sector is 2048, last usable sector is 1000000\n"
        "Partition table type: gpt\n"
        "Number  Start   End     File system  Name\n"
        "1 2048 1000000 vfat test-part";
    EXPECT_CALL(sdAdapter, GetPartitionTableInfo(_, _)).WillOnce(DoAll(SetArgReferee<1>(validDump), Return(E_OK)));
    PartitionTableInfo info;
    EXPECT_EQ(dm.GetPartitionTable("disk-57-3", info), E_OK);
    EXPECT_EQ(info.GetSectorSize(), 512);
    EXPECT_EQ(info.GetAlignSector(), 2048);
    EXPECT_EQ(info.GetLastUsableSector(), 1000000);
}

HWTEST_F(DiskManagerTest, UnmountVolumeMountPoints_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-67-1"));
    VolumeExternal vol = MakeUsbVolume("vol-67-1", "disk-67-1", "uuid-uvmp-1", MOUNTED);
    vol.SetPath("/mnt/data/external_fuse/uuid-uvmp-1");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK)).WillOnce(Return(ERR_OK));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, NotifyUsbFuseUmount(_)).WillOnce(Return(E_OK));
    EXPECT_EQ(dm.UnmountVolumeMountPoints(vol, true), E_OK);
}

HWTEST_F(DiskManagerTest, UnmountVolumeMountPoints_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-67-2"));
    VolumeExternal vol = MakeUsbVolume("vol-67-2", "disk-67-2", "uuid-uvmp-2", MOUNTED);
    vol.SetPath("/mnt/data/external_fuse/uuid-uvmp-2");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.UnmountVolumeMountPoints(vol, true), E_OK);
}

HWTEST_F(DiskManagerTest, UnmountVolumeMountPoints_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-67-3"));
    VolumeExternal vol = MakeUsbVolume("vol-67-3", "disk-67-3", "uuid-uvmp-3", MOUNTED);
    vol.SetPath("/mnt/data/external_fuse/uuid-uvmp-3");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_NE(dm.UnmountVolumeMountPoints(vol, false), E_OK);
}

HWTEST_F(DiskManagerTest, UnmountVolumeMountPoints_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-67-4"));
    VolumeExternal vol = MakeUsbVolume("vol-67-4", "disk-67-4", "uuid-uvmp-4", MOUNTED);
    vol.SetPath("/mnt/data/external/uuid-uvmp-4");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.UnmountVolumeMountPoints(vol, true), ERR_OK);
}

HWTEST_F(DiskManagerTest, UnmountVolumeMountPoints_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-67-5"));
    VolumeExternal vol = MakeMtpVolume("vol-67-5", "disk-67-5", "uuid-uvmp-5");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-67-5", volOut);
    EXPECT_EQ(dm.UnmountVolumeMountPoints(volOut, true), ERR_OK);
}

HWTEST_F(DiskManagerTest, UnmountVolumeMountPoints_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-67-6"));
    VolumeExternal vol = MakeUsbVolume("vol-67-6", "disk-67-6", "uuid-uvmp-6", UNMOUNTED);
    vol.SetPath("");
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-67-6", volOut);
    EXPECT_EQ(dm.UnmountVolumeMountPoints(volOut, true), ERR_OK);
}

HWTEST_F(DiskManagerTest, UnmountVolumeMountPoints_TestCase_007, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-uvmp-7"));
    VolumeExternal vol = MakeUsbVolume("vol-uvmp-7", "disk-uvmp-7", "", UNMOUNTED);
    vol.SetPath("");
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-uvmp-7", volOut);
    EXPECT_EQ(dm.UnmountVolumeMountPoints(volOut, true), ERR_OK);
}

HWTEST_F(DiskManagerTest, ResolveUnmountForceFlag_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-68-1"));
    VolumeExternal vol = MakeUsbVolume("vol-68-1", "disk-68-1", "uuid-ruf-1", MOUNTED);
    dm.OnVolumeCreated(vol);
    bool forceUnmount = false;
    EXPECT_EQ(dm.ResolveUnmountForceFlag(vol, forceUnmount), DiskManagerErrNo::E_OK);
    EXPECT_FALSE(forceUnmount);
}

HWTEST_F(DiskManagerTest, ResolveUnmountForceFlag_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-9"));
    VolumeExternal vol = MakeUsbVolume("vol-68-2", "disk-11-9", "uuid-ruf-2", MOUNTED);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    dm.OnVolumeCreated(vol);
    bool forceUnmount = true;
    EXPECT_EQ(dm.ResolveUnmountForceFlag(vol, forceUnmount), DiskManagerErrNo::E_OK);
    EXPECT_FALSE(forceUnmount);
}

HWTEST_F(DiskManagerTest, ResolveUnmountForceFlag_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-10"));
    VolumeExternal vol = MakeUsbVolume("vol-68-3", "disk-11-10", "../unsafe", MOUNTED);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    vol.SetPath("");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, QueryUsbIsInUse(_, _)).WillRepeatedly(DoAll(SetArgReferee<1>(false), Return(ERR_OK)));
    bool forceUnmount = true;
    EXPECT_EQ(dm.ResolveUnmountForceFlag(vol, forceUnmount), E_PARAMS_INVALID);
}

HWTEST_F(DiskManagerTest, ResolveUnmountForceFlag_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-11"));
    VolumeExternal vol = MakeUsbVolume("vol-68-4", "disk-11-11", "uuid-ruf-4", MOUNTED);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, QueryUsbIsInUse(_, _)).WillOnce(DoAll(SetArgReferee<1>(false), Return(ERR_OK)));
    bool forceUnmount = true;
    EXPECT_EQ(dm.ResolveUnmountForceFlag(vol, forceUnmount), DiskManagerErrNo::E_OK);
    EXPECT_FALSE(forceUnmount);
}

HWTEST_F(DiskManagerTest, ResolveUnmountForceFlag_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-12"));
    VolumeExternal vol = MakeUsbVolume("vol-68-5", "disk-11-12", "uuid-ruf-5", MOUNTED);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, QueryUsbIsInUse(_, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    bool forceUnmount = true;
    EXPECT_NE(dm.ResolveUnmountForceFlag(vol, forceUnmount), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, ResolveUnmountForceFlag_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-13"));
    VolumeExternal vol = MakeUsbVolume("vol-68-6", "disk-11-13", "uuid-ruf-6", MOUNTED);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, QueryUsbIsInUse(_, _)).WillOnce(DoAll(SetArgReferee<1>(true), Return(ERR_OK)));
    bool forceUnmount = true;
    EXPECT_EQ(dm.ResolveUnmountForceFlag(vol, forceUnmount), E_UMOUNT_BUSY);
}

HWTEST_F(DiskManagerTest, MountVolumeEntry_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-69-1"));
    VolumeExternal vol = MakeUsbVolume("vol-69-1", "disk-69-1", "", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-69-1", volOut);
    EXPECT_NE(dm.MountVolumeEntry(volOut, "vol-69-1"), DiskManagerErrNo::E_OK);
    EXPECT_EQ(volOut.GetState(), UNMOUNTED);
}

HWTEST_F(DiskManagerTest, MountVolumeEntry_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-69-2"));
    VolumeExternal vol = MakeUsbVolume("vol-69-2", "disk-69-2", "../unsafe", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-69-2", volOut);
    EXPECT_EQ(dm.MountVolumeEntry(volOut, "vol-69-2"), E_PARAMS_INVALID);
    EXPECT_EQ(volOut.GetState(), UNMOUNTED);
}

HWTEST_F(DiskManagerTest, MountVolumeEntry_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-14"));
    VolumeExternal vol = MakeUsbVolume("vol-69-3", "disk-11-14", "uuid-mve-3", UNMOUNTED);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Check(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-69-3", volOut);
    EXPECT_NE(dm.MountVolumeEntry(volOut, "vol-69-3"), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, MountVolumeEntry_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-15"));
    VolumeExternal vol = MakeUsbVolume("vol-69-4", "disk-11-15", "uuid-mve-4", UNMOUNTED);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Check(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-69-4", volOut);
    EXPECT_EQ(dm.MountVolumeEntry(volOut, "vol-69-4"), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, MountVolumeEntry_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-69-5"));
    VolumeExternal vol = MakeUsbVolume("vol-69-5", "disk-69-5", "uuid-mve-5", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-69-5", volOut);
    EXPECT_NE(dm.MountVolumeEntry(volOut, "vol-69-5"), DiskManagerErrNo::E_OK);
    EXPECT_EQ(volOut.GetState(), UNMOUNTED);
}

HWTEST_F(DiskManagerTest, MountVolumeEntry_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-69-6"));
    VolumeExternal vol = MakeUsbVolume("vol-69-6", "disk-69-6", "uuid-mve-6", UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-69-6", volOut);
    EXPECT_EQ(dm.MountVolumeEntry(volOut, "vol-69-6"), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, SaveVolumeFreeSize_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-47-1"));
    VolumeExternal vol = MakeUsbVolume("vol-47-1", "disk-47-1", "uuid-svs-1", MOUNTED);
    dm.OnVolumeCreated(vol);
    dm.SaveVolumeFreeSize(vol);
    EXPECT_EQ(vol.GetFreeSize(), 0);
}

HWTEST_F(DiskManagerTest, SaveVolumeFreeSize_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-47-2"));
    VolumeExternal vol = MakeUsbVolume("vol-47-2", "disk-47-2", "", MOUNTED);
    dm.OnVolumeCreated(vol);
    dm.SaveVolumeFreeSize(vol);
}

HWTEST_F(DiskManagerTest, SaveVolumeFreeSize_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    VolumeExternal vol;
    dm.SaveVolumeFreeSize(vol);
}

HWTEST_F(DiskManagerTest, UpdateVoldataMappingAfterFormat_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-70-1"));
    dm.UpdateVoldataMappingAfterFormat("disk-70-1", "old-uuid-uvmf-1", "new-uuid-uvmf-1", "vfat");
}

HWTEST_F(DiskManagerTest, UpdateVoldataMappingAfterFormat_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-70-2"));
    dm.UpdateVoldataMappingAfterFormat("disk-70-2", "", "new-uuid-uvmf-2", "vfat");
}

HWTEST_F(DiskManagerTest, UpdateVoldataMappingAfterFormat_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-16"));
    dm.UpdateVoldataMappingAfterFormat("disk-11-16", "old-uuid-uvmf-3", "new-uuid-uvmf-3", "f2fs");
}

HWTEST_F(DiskManagerTest, UpdateVoldataMappingAfterFormat_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-17"));
    dm.UpdateVoldataMappingAfterFormat("disk-11-17", "", "new-uuid-uvmf-4", "f2fs");
}

HWTEST_F(DiskManagerTest, UpdateVoldataMappingAfterFormat_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-18"));
    dm.UpdateVoldataMappingAfterFormat("disk-11-18", "../unsafe", "new-uuid-uvmf-5", "f2fs");
}

HWTEST_F(DiskManagerTest, UpdateVoldataMappingAfterFormat_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-70-3"));
    dm.UpdateVoldataMappingAfterFormat("disk-70-3", "../unsafe", "new-uuid-uvmf-6", "vfat");
}

HWTEST_F(DiskManagerTest, ApplyDefaultDesc_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSdDisk("disk-10-5"));
    VolumeExternal vol = MakeUsbVolume("vol-16-6", "disk-10-5", "uuid-ad-sd", UNMOUNTED);
    dm.OnVolumeCreated(vol);
}

HWTEST_F(DiskManagerTest, ApplyDefaultDesc_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-31"));
    VolumeExternal vol = MakeUsbVolume("vol-16-5", "disk-9-31", "uuid-ad-cd", UNMOUNTED);
    dm.OnVolumeCreated(vol);
}

HWTEST_F(DiskManagerTest, ApplyDefaultDesc_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-11-8"));
    VolumeExternal vol = MakeUsbVolume("vol-16-7", "disk-11-8", "uuid-ad-ssd", UNMOUNTED);
    dm.OnVolumeCreated(vol);
}

HWTEST_F(DiskManagerTest, ApplyDefaultDesc_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeHddDisk("disk-12-3"));
    VolumeExternal vol = MakeUsbVolume("vol-64-4", "disk-12-3", "uuid-ad-hdd", UNMOUNTED);
    dm.OnVolumeCreated(vol);
}

HWTEST_F(DiskManagerTest, MountVolumeFilesystem_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-11-7"));
    VolumeExternal vol = MakeUsbVolume("vol-64-3", "disk-11-7", "uuid-mvfs-hmfs", UNMOUNTED);
    vol.SetFsType(static_cast<int32_t>(HMFS));
    vol.SetUserData(true);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    auto &ufAdapter = MockUsbFuseAdapter::GetInstance();
    EXPECT_CALL(ufAdapter, IsUsbFuseEnabledForFsType(_)).WillRepeatedly(Return(false));
    VolumeExternal volOut;
    dm.GetVolumeById("vol-64-3", volOut);
    EXPECT_EQ(dm.MountVolumeFilesystem(volOut, "hmfs", "uuid-mvfs-hmfs"), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, PurgeVolumesForDisk_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-59-2"));
    VolumeExternal vol1 = MakeUsbVolume("vol-59-3", "disk-59-2", "../unsafe", UNMOUNTED);
    dm.OnVolumeCreated(vol1);
    VolumeExternal vol2 = MakeUsbVolume("vol-59-4", "disk-59-2", "uuid/slash", UNMOUNTED);
    dm.OnVolumeCreated(vol2);
    EXPECT_EQ(dm.PurgeVolumesForDisk("disk-59-2"), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, GetAllVolumes_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-30"));
    VolumeExternal vol = MakeUdfVolume("vol-35-8", "disk-9-30", "uuid-gav-5");
    dm.OnVolumeCreated(vol);
    std::vector<VolumeExternal> volumes;
    EXPECT_EQ(dm.GetAllVolumes(volumes), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, GetAllVolumes_BusyState_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-busy-1"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-busy-1", "disk-busy-1", "uuid-busy-1"));
    std::vector<VolumeExternal> volumes;
    {
        std::unique_lock<std::shared_mutex> lock(dm.oddMutex_);
        EXPECT_EQ(dm.GetAllVolumes(volumes), E_OK);
        bool found = false;
        for (const auto &v : volumes) {
            if (v.GetId() == "vol-busy-1") {
                found = true;
                EXPECT_TRUE(v.IsOddBusy());
                nlohmann::json root = nlohmann::json::parse(v.GetExtraInfo(), nullptr, false);
                ASSERT_TRUE(root.is_object());
                EXPECT_TRUE(root["isBusy"].get<bool>());
                EXPECT_EQ(v.GetState(), static_cast<int32_t>(MOUNTED));
            }
        }
        EXPECT_TRUE(found);
    }
    volumes.clear();
    EXPECT_EQ(dm.GetAllVolumes(volumes), E_OK);
    bool found = false;
    for (const auto &v : volumes) {
        if (v.GetId() == "vol-busy-1") {
            found = true;
            EXPECT_FALSE(v.IsOddBusy());
            nlohmann::json root = nlohmann::json::parse(v.GetExtraInfo(), nullptr, false);
            ASSERT_TRUE(root.is_object());
            EXPECT_FALSE(root["isBusy"].get<bool>());
            EXPECT_EQ(v.GetState(), static_cast<int32_t>(MOUNTED));
        }
    }
    EXPECT_TRUE(found);
}

HWTEST_F(DiskManagerTest, GetAllVolumes_BusyState_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-busy-2"));
    VolumeExternal vol = MakeUdfVolume("vol-busy-2", "disk-busy-2", "uuid-busy-2");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD-RW"},"keep":"value"})");
    dm.OnVolumeCreated(vol);
    dm.SetOddBusyCallerInfo("com.example.burn", 100);
    std::vector<VolumeExternal> volumes;
    {
        std::unique_lock<std::shared_mutex> lock(dm.oddMutex_);
        EXPECT_EQ(dm.GetAllVolumes(volumes), E_OK);
    }
    bool found = false;
    for (const auto &v : volumes) {
        if (v.GetId() != "vol-busy-2") {
            continue;
        }
        found = true;
        nlohmann::json root = nlohmann::json::parse(v.GetExtraInfo(), nullptr, false);
        ASSERT_TRUE(root.is_object());
        EXPECT_TRUE(v.IsOddBusy());
        EXPECT_TRUE(root["isBusy"].get<bool>());
        EXPECT_EQ(root["callerBundle"].get<std::string>(), "com.example.burn");
        EXPECT_EQ(root["callerUserId"].get<int32_t>(), 100);
        EXPECT_EQ(root["keep"].get<std::string>(), "value");
        EXPECT_EQ(root["ODD_INFO"]["DISC_TYPE"].get<std::string>(), "DVD-RW");
    }
    EXPECT_TRUE(found);
}

HWTEST_F(DiskManagerTest, GetAllVolumes_BusyCallerInfo_Erase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-busy-4"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-busy-4", "disk-busy-4", "uuid-busy-4"));
    dm.SetOddBusyCallerInfo("com.example.erase", 101);
    std::vector<VolumeExternal> volumes;
    {
        std::unique_lock<std::shared_mutex> lock(dm.oddMutex_);
        EXPECT_EQ(dm.GetAllVolumes(volumes), E_OK);
    }
    bool found = false;
    for (const auto &v : volumes) {
        if (v.GetId() != "vol-busy-4") {
            continue;
        }
        found = true;
        EXPECT_TRUE(v.IsOddBusy());
        nlohmann::json root = nlohmann::json::parse(v.GetExtraInfo(), nullptr, false);
        ASSERT_TRUE(root.is_object());
        EXPECT_TRUE(root["isBusy"].get<bool>());
        EXPECT_EQ(root["callerBundle"].get<std::string>(), "com.example.erase");
        EXPECT_EQ(root["callerUserId"].get<int32_t>(), 101);
    }
    EXPECT_TRUE(found);
}

HWTEST_F(DiskManagerTest, GetVolumeByIdAndUuid_BusyState_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-busy-3"));
    VolumeExternal vol = MakeUdfVolume("vol-busy-3", "disk-busy-3", "uuid-busy-3");
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD-RW"}})");
    dm.OnVolumeCreated(vol);
    VolumeExternal byId;
    VolumeExternal byUuid;
    {
        std::unique_lock<std::shared_mutex> lock(dm.oddMutex_);
        EXPECT_EQ(dm.GetVolumeById("vol-busy-3", byId), E_OK);
        EXPECT_EQ(dm.GetVolumeByUuid("uuid-busy-3", byUuid), E_OK);
    }
    std::vector<VolumeExternal> outputs = {byId, byUuid};
    for (const auto &out : outputs) {
        EXPECT_FALSE(out.IsOddBusy());
        nlohmann::json root = nlohmann::json::parse(out.GetExtraInfo(), nullptr, false);
        ASSERT_TRUE(root.is_object());
        EXPECT_FALSE(root.contains("isBusy"));
        EXPECT_EQ(root["ODD_INFO"]["DISC_TYPE"].get<std::string>(), "DVD-RW");
    }
}

HWTEST_F(DiskManagerTest, Unmount_TestCase_008, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-27-7"));
    VolumeExternal vol = MakeUsbVolume("vol-27-7", "disk-27-7", "uuid-um-8", MOUNTED);
    vol.SetFsType(static_cast<int32_t>(F2FS));
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, QueryUsbIsInUse(_, _)).WillOnce(DoAll(SetArgReferee<1>(true), Return(ERR_OK)));
    EXPECT_EQ(dm.Unmount("vol-27-7"), E_UMOUNT_BUSY);
}

/**
 * @tc.name: Unmount_TestCase_009
 * @tc.desc: Unmount volume in DAMAGED state returns E_OK directly (nothing mounted and
 *           storage_daemon not touched), so pre-partition "unmount all volumes" flow
 *           is not blocked by damaged volume.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Unmount_TestCase_009, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-27-8"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-27-8", "disk-27-8", "uuid-um-9", DAMAGED));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).Times(0);
    EXPECT_EQ(dm.Unmount("vol-27-8"), E_OK);
}

/**
 * @tc.name: GetDiscType_Empty_TestCase_001
 * @tc.desc: 空 extraInfo 返回空 disc 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDiscType_Empty_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiscType_Empty_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDiscType(""), "");
    GTEST_LOG_(INFO) << "GetDiscType_Empty_TestCase_001 End";
}

/**
 * @tc.name: GetDiscType_InvalidJson_TestCase_002
 * @tc.desc: 非法 JSON extraInfo 返回空 disc 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDiscType_InvalidJson_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiscType_InvalidJson_TestCase_002 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDiscType("not-json"), "");
    GTEST_LOG_(INFO) << "GetDiscType_InvalidJson_TestCase_002 End";
}

/**
 * @tc.name: GetDiscType_MissingOddInfo_TestCase_003
 * @tc.desc: 缺少 ODD_INFO 返回空 disc 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDiscType_MissingOddInfo_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiscType_MissingOddInfo_TestCase_003 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDiscType(R"({"OTHER":"value"})"), "");
    GTEST_LOG_(INFO) << "GetDiscType_MissingOddInfo_TestCase_003 End";
}

/**
 * @tc.name: GetDiscType_MissingDiscType_TestCase_004
 * @tc.desc: 缺少 DISC_TYPE 返回空 disc 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDiscType_MissingDiscType_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiscType_MissingDiscType_TestCase_004 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDiscType(R"({"ODD_INFO":{"DRIVE_TYPE":"DVD"}})"), "");
    GTEST_LOG_(INFO) << "GetDiscType_MissingDiscType_TestCase_004 End";
}

/**
 * @tc.name: GetDiscType_Success_TestCase_005
 * @tc.desc: 合法 ODD_INFO 解析 disc 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDiscType_Success_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDiscType_Success_TestCase_005 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDiscType(R"({"ODD_INFO":{"DISC_TYPE":"BD-R"}})"), "BD-R");
    GTEST_LOG_(INFO) << "GetDiscType_Success_TestCase_005 End";
}

/**
 * @tc.name: GetDriverType_Empty_TestCase_001
 * @tc.desc: 空 extraInfo 返回空 drive 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDriverType_Empty_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDriverType_Empty_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDriverType(""), "");
    GTEST_LOG_(INFO) << "GetDriverType_Empty_TestCase_001 End";
}

/**
 * @tc.name: GetDriverType_InvalidJson_TestCase_002
 * @tc.desc: 非法 JSON extraInfo 返回空 drive 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDriverType_InvalidJson_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDriverType_InvalidJson_TestCase_002 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDriverType("{bad json"), "");

    GTEST_LOG_(INFO) << "GetDriverType_InvalidJson_TestCase_002 End";
}

/**
 * @tc.name: GetDriverType_MissingOddInfo_TestCase_003
 * @tc.desc: 缺少 ODD_INFO 返回空 drive 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDriverType_MissingOddInfo_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDriverType_MissingOddInfo_TestCase_003 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDriverType(R"({"OTHER":"value"})"), "");

    GTEST_LOG_(INFO) << "GetDriverType_MissingOddInfo_TestCase_003 End";
}

/**
 * @tc.name: GetDriverType_MissingDriveType_TestCase_004
 * @tc.desc: 缺少 DRIVE_TYPE 返回空 drive 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDriverType_MissingDriveType_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDriverType_MissingDriveType_TestCase_004 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDriverType(R"({"ODD_INFO":{"DISC_TYPE":"CD-R"}})"), "");

    GTEST_LOG_(INFO) << "GetDriverType_MissingDriveType_TestCase_004 End";
}

/**
 * @tc.name: GetDriverType_Success_TestCase_005
 * @tc.desc: 合法 ODD_INFO 解析 drive 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDriverType_Success_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetDriverType_Success_TestCase_005 Start";

    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.GetDriverType(R"({"ODD_INFO":{"DRIVE_TYPE":"DVD-RW"}})"), "DVD-RW");

    GTEST_LOG_(INFO) << "GetDriverType_Success_TestCase_005 End";
}

/**
 * @tc.name: SetPartitions_NoHeader_TestCase_001
 * @tc.desc: 分区表内容缺少表头时不解析分区
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetPartitions_NoHeader_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetPartitions_NoHeader_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    std::vector<std::string> content = {"Disk /dev/block/sda: 8 GiB", "1 2048 500000"};
    PartitionTableInfo info;
    info.SetDiskId("disk-71-1");
    info.SetSectorSize(512);
    dm.SetPartitions(content, info);
    EXPECT_TRUE(info.GetPartitions().empty());

    GTEST_LOG_(INFO) << "SetPartitions_NoHeader_TestCase_001 End";
}

/**
 * @tc.name: SetPartitions_Success_TestCase_002
 * @tc.desc: 合法分区表解析单分区并匹配卷 fs 类型
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetPartitions_Success_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetPartitions_Success_TestCase_002 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-71-2"));
    VolumeExternal vol = MakeUsbVolume("vol-71-2", "disk-71-2", "uuid-sp-2", UNMOUNTED);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    std::vector<std::string> content = {
        "Disk /dev/block/disk-71-2: 8 GiB",
        "Number  Start   End",
        "1 2048 500000",
        "invalid line",
    };
    PartitionTableInfo info;
    info.SetDiskId("disk-71-2");
    info.SetSectorSize(512);
    dm.SetPartitions(content, info);
    ASSERT_EQ(info.GetPartitions().size(), 1U);
    EXPECT_EQ(info.GetPartitions()[0].GetPartitionNum(), 1);
    EXPECT_EQ(info.GetPartitions()[0].GetFsType(), "vfat");

    GTEST_LOG_(INFO) << "SetPartitions_Success_TestCase_002 End";
}

/**
 * @tc.name: SetPartitions_MultiPartition_TestCase_003
 * @tc.desc: 多分区解析及 size 计算
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, SetPartitions_MultiPartition_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "SetPartitions_MultiPartition_TestCase_003 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-71-3"));
    VolumeExternal vol1 = MakeUsbVolume("vol-71-4", "disk-71-3", "uuid-sp-3a", UNMOUNTED);
    vol1.SetPartitionNum(1);
    dm.OnVolumeCreated(vol1);
    VolumeExternal vol2 = MakeUsbVolume("vol-71-5", "disk-71-3", "uuid-sp-3b", UNMOUNTED);
    vol2.SetPartitionNum(2);
    vol2.SetFsType(static_cast<int32_t>(EXT4));
    dm.OnVolumeCreated(vol2);
    std::vector<std::string> content = {
        "Disk /dev/block/disk-71-3: 16 GiB",
        "Number  Start   End",
        "1 2048 500000",
        "2 500001 1000000",
    };
    PartitionTableInfo info;
    info.SetDiskId("disk-71-3");
    info.SetSectorSize(512);
    dm.SetPartitions(content, info);
    ASSERT_EQ(info.GetPartitions().size(), 2U);
    EXPECT_EQ(info.GetPartitions()[0].GetPartitionNum(), 1);
    EXPECT_EQ(info.GetPartitions()[0].GetFsType(), "vfat");
    EXPECT_EQ(info.GetPartitions()[1].GetPartitionNum(), 2);
    EXPECT_EQ(info.GetPartitions()[1].GetFsType(), "ext4");
    EXPECT_EQ(info.GetPartitions()[0].GetSizeBytes(), (500000LL - 2048LL + 1) * 512);

    GTEST_LOG_(INFO) << "SetPartitions_MultiPartition_TestCase_003 End";
}

/**
 * @tc.name: NotifyPartitionDone_NoWaiter_TestCase_001
 * @tc.desc: 无等待者时 NotifyPartitionDone 清除分区状态
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyPartitionDone_NoWaiter_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyPartitionDone_NoWaiter_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    dm.NotifyPartitionDone("disk-72-1");
    EXPECT_FALSE(dm.IsPartitioning("disk-72-1"));

    GTEST_LOG_(INFO) << "NotifyPartitionDone_NoWaiter_TestCase_001 End";
}

/**
 * @tc.name: WaitForPartitionDone_Timeout_TestCase_001
 * @tc.desc: WaitForPartitionDone 超时后清除分区状态
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, WaitForPartitionDone_Timeout_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "WaitForPartitionDone_Timeout_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    dm.WaitForPartitionDone("disk-73-1", 1);
    EXPECT_FALSE(dm.IsPartitioning("disk-73-1"));

    GTEST_LOG_(INFO) << "WaitForPartitionDone_Timeout_TestCase_001 End";
}

/**
 * @tc.name: WaitForPartitionDone_Notify_TestCase_002
 * @tc.desc: NotifyPartitionDone 唤醒 WaitForPartitionDone
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, WaitForPartitionDone_Notify_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "WaitForPartitionDone_Notify_TestCase_002 Start";

    auto &dm = DiskManager::GetInstance();
    std::thread waiter([&dm]() { dm.WaitForPartitionDone("disk-73-2", 3000); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    dm.NotifyPartitionDone("disk-73-2");
    waiter.join();

    GTEST_LOG_(INFO) << "WaitForPartitionDone_Notify_TestCase_002 End";
}

/**
 * @tc.name: NotifyVolumeEjecting_TestCase_001
 * @tc.desc: NotifyVolumeEjecting 将卷状态置为 EJECTING
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyVolumeEjecting_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyVolumeEjecting_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-74-1"));
    VolumeExternal vol = MakeUsbVolume("vol-74-1", "disk-74-1", "uuid-nve-1", MOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-74-1", volOut);
    EXPECT_EQ(dm.NotifyVolumeEjecting("vol-74-1", volOut), MOUNTED);
    EXPECT_EQ(volOut.GetState(), EJECTING);

    GTEST_LOG_(INFO) << "NotifyVolumeEjecting_TestCase_001 End";
}

/**
 * @tc.name: NotifyVolumeEjecting_UmountResult_TestCase_001
 * @tc.desc: NotifyVolumeEjecting 带空 umountResult 参数，volExternal 和 map 条目的 umountResult 为空
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyVolumeEjecting_UmountResult_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyVolumeEjecting_UmountResult_TestCase_001 Start";
 
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-80-1"));
    VolumeExternal vol = MakeUsbVolume("vol-80-1", "disk-80-1", "uuid-nvr-1", MOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-80-1", volOut);
    EXPECT_EQ(dm.NotifyVolumeEjecting("vol-80-1", volOut), MOUNTED);
    EXPECT_EQ(volOut.GetState(), EJECTING);
    EXPECT_EQ(volOut.GetUmountResult(), "");
    VolumeExternal volCheck;
    dm.GetVolumeById("vol-80-1", volCheck);
    EXPECT_EQ(volCheck.GetState(), EJECTING);
    EXPECT_EQ(volCheck.GetUmountResult(), "");
 
    GTEST_LOG_(INFO) << "NotifyVolumeEjecting_UmountResult_TestCase_001 End";
}
 
/**
 * @tc.name: NotifyVolumeEjecting_UmountResult_TestCase_002
 * @tc.desc: NotifyVolumeEjecting 带 umountFail 参数，volExternal 和 map 条目均设置 umountResult
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, NotifyVolumeEjecting_UmountResult_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "NotifyVolumeEjecting_UmountResult_TestCase_002 Start";
 
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-80-2"));
    VolumeExternal vol = MakeUsbVolume("vol-80-2", "disk-80-2", "uuid-nvr-2", MOUNTED);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-80-2", volOut);
    EXPECT_EQ(dm.NotifyVolumeEjecting("vol-80-2", volOut, "umountFail"), MOUNTED);
    EXPECT_EQ(volOut.GetState(), EJECTING);
    EXPECT_EQ(volOut.GetUmountResult(), "umountFail");
    VolumeExternal volCheck;
    dm.GetVolumeById("vol-80-2", volCheck);
    EXPECT_EQ(volCheck.GetState(), EJECTING);
    EXPECT_EQ(volCheck.GetUmountResult(), "umountFail");
 
    GTEST_LOG_(INFO) << "NotifyVolumeEjecting_UmountResult_TestCase_002 End";
}

/**
 * @tc.name: RestoreVolumeState_TestCase_001
 * @tc.desc: RestoreVolumeState 恢复卷先前状态
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, RestoreVolumeState_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "RestoreVolumeState_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-75-1"));
    VolumeExternal vol = MakeUsbVolume("vol-75-1", "disk-75-1", "uuid-rvs-1", EJECTING);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-75-1", volOut);
    dm.RestoreVolumeState("vol-75-1", volOut, MOUNTED);
    EXPECT_EQ(volOut.GetState(), MOUNTED);
    VolumeExternal volCheck;
    dm.GetVolumeById("vol-75-1", volCheck);
    EXPECT_EQ(volCheck.GetState(), MOUNTED);

    GTEST_LOG_(INFO) << "RestoreVolumeState_TestCase_001 End";
}

/**
 * @tc.name: QueryAndAppendEncryptionStatus_TestCase_001
 * @tc.desc: QueryAndAppendEncryptionStatus for SSD disk with voldata mount path
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, QueryAndAppendEncryptionStatus_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_001 Start";

    auto &dm = DiskManager::GetInstance();
    Disk ssdDisk = MakeSsdDisk("disk-qaes-ssd-1");
    dm.OnDiskCreated(ssdDisk);

    VolumeExternal vol = MakeUsbVolume("vol-qaes-1", "disk-qaes-ssd-1", "uuid-qaes-1", MOUNTED);
    vol.SetPath("/mnt/data/voldata/data1");
    dm.OnVolumeCreated(vol);

    std::vector<std::string> volumeIds;
    volumeIds.push_back("vol-qaes-1");
    ssdDisk.SetVolumeIds(volumeIds);

    {
        std::shared_lock<std::shared_mutex> lock(dm.volumeMapMutex_);
        dm.QueryAndAppendEncryptionStatusUnlocked(ssdDisk);
    }
    EXPECT_TRUE(ssdDisk.GetExtraInfo().empty() || ssdDisk.GetExtraInfo().find("encryptionStatus") != std::string::npos);

    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_001 End";
}

/**
 * @tc.name: QueryAndAppendEncryptionStatus_TestCase_002
 * @tc.desc: QueryAndAppendEncryptionStatus for HDD disk with voldata mount path
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, QueryAndAppendEncryptionStatus_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_002 Start";

    auto &dm = DiskManager::GetInstance();
    Disk hddDisk = MakeHddDisk("disk-qaes-hdd-1");
    dm.OnDiskCreated(hddDisk);

    VolumeExternal vol = MakeUsbVolume("vol-qaes-2", "disk-qaes-hdd-1", "uuid-qaes-2", MOUNTED);
    vol.SetPath("/mnt/data/voldata/data2");
    dm.OnVolumeCreated(vol);

    std::vector<std::string> volumeIds;
    volumeIds.push_back("vol-qaes-2");
    hddDisk.SetVolumeIds(volumeIds);

    {
        std::shared_lock<std::shared_mutex> lock(dm.volumeMapMutex_);
        dm.QueryAndAppendEncryptionStatusUnlocked(hddDisk);
    }
    EXPECT_TRUE(hddDisk.GetExtraInfo().empty() || hddDisk.GetExtraInfo().find("encryptionStatus") != std::string::npos);

    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_002 End";
}

/**
 * @tc.name: QueryAndAppendEncryptionStatus_TestCase_003
 * @tc.desc: QueryAndAppendEncryptionStatus for SSD disk with non-voldata path
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, QueryAndAppendEncryptionStatus_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_003 Start";

    auto &dm = DiskManager::GetInstance();
    Disk ssdDisk = MakeSsdDisk("disk-qaes-ssd-2");
    dm.OnDiskCreated(ssdDisk);

    VolumeExternal vol = MakeUsbVolume("vol-qaes-3", "disk-qaes-ssd-2", "uuid-qaes-3", MOUNTED);
    vol.SetPath("/mnt/data/external/uuid-qaes-3");
    dm.OnVolumeCreated(vol);

    std::vector<std::string> volumeIds;
    volumeIds.push_back("vol-qaes-3");
    ssdDisk.SetVolumeIds(volumeIds);

    std::string extraInfoBefore = ssdDisk.GetExtraInfo();
    {
        std::shared_lock<std::shared_mutex> lock(dm.volumeMapMutex_);
        dm.QueryAndAppendEncryptionStatusUnlocked(ssdDisk);
    }
    EXPECT_EQ(ssdDisk.GetExtraInfo(), extraInfoBefore);

    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_003 End";
}

/**
 * @tc.name: QueryAndAppendEncryptionStatus_TestCase_004
 * @tc.desc: QueryAndAppendEncryptionStatus for USB disk (should skip)
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, QueryAndAppendEncryptionStatus_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_004 Start";

    auto &dm = DiskManager::GetInstance();
    Disk usbDisk = MakeUsbDisk("disk-qaes-usb-1");
    dm.OnDiskCreated(usbDisk);

    VolumeExternal vol = MakeUsbVolume("vol-qaes-4", "disk-qaes-usb-1", "uuid-qaes-4", MOUNTED);
    vol.SetPath("/mnt/data/external/uuid-qaes-4");
    dm.OnVolumeCreated(vol);

    std::vector<std::string> volumeIds;
    volumeIds.push_back("vol-qaes-4");
    usbDisk.SetVolumeIds(volumeIds);

    std::string extraInfoBefore = usbDisk.GetExtraInfo();
    {
        std::shared_lock<std::shared_mutex> lock(dm.volumeMapMutex_);
        dm.QueryAndAppendEncryptionStatusUnlocked(usbDisk);
    }
    EXPECT_EQ(usbDisk.GetExtraInfo(), extraInfoBefore);

    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_004 End";
}

/**
 * @tc.name: QueryAndAppendEncryptionStatus_TestCase_005
 * @tc.desc: QueryAndAppendEncryptionStatus for SSD disk with no volumes
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, QueryAndAppendEncryptionStatus_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_005 Start";

    auto &dm = DiskManager::GetInstance();
    Disk ssdDisk = MakeSsdDisk("disk-qaes-ssd-3");
    dm.OnDiskCreated(ssdDisk);

    std::string extraInfoBefore = ssdDisk.GetExtraInfo();
    {
        std::shared_lock<std::shared_mutex> lock(dm.volumeMapMutex_);
        dm.QueryAndAppendEncryptionStatusUnlocked(ssdDisk);
    }
    EXPECT_EQ(ssdDisk.GetExtraInfo(), extraInfoBefore);

    GTEST_LOG_(INFO) << "QueryAndAppendEncryptionStatus_TestCase_005 End";
}

HWTEST_F(DiskManagerTest, PartitionType_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PartitionType_TestCase_001 Start";
    Disk disk;
    EXPECT_EQ(disk.GetPartitionType(), "");
    disk.SetPartitionType("gpt");
    EXPECT_EQ(disk.GetPartitionType(), "gpt");
    disk.SetPartitionType("mbr");
    EXPECT_EQ(disk.GetPartitionType(), "mbr");
    disk.SetPartitionType("cd");
    EXPECT_EQ(disk.GetPartitionType(), "cd");
    GTEST_LOG_(INFO) << "PartitionType_TestCase_001 End";
}

HWTEST_F(DiskManagerTest, Format_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Format_TestCase_007 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-28-6"));
    Disk disk;
    EXPECT_EQ(dm.GetDiskById("disk-28-6", disk), E_OK);
    disk.SetPartitionType("gpt");
    EXPECT_EQ(dm.UpdateDisk(disk), E_OK);
    VolumeExternal vol = MakeUsbVolume("vol-28-7", "disk-28-6", "uuid-fmt-7", UNMOUNTED);
    vol.SetPartitionNum(2);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume("/dev/block/vol-28-7", "vfat", "/dev/block/disk-28-6", "gpt", 2))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("new-uuid"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_EQ(dm.Format("vol-28-7", "vfat"), E_OK);
    GTEST_LOG_(INFO) << "Format_TestCase_007 End";
}

/**
 * @tc.name: GetOddFreeSize_RomType_TestCase_001
 * @tc.desc: ROM 光盘类型直接返回 freeSize=0
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetOddFreeSize_RomType_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetOddFreeSize_RomType_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    struct statvfs diskInfo {};
    diskInfo.f_bsize = 4096;
    diskInfo.f_blocks = 100;
    diskInfo.f_bfree = 50;
    int64_t freeSize = -1;
    std::string extraInfo = R"({"ODD_INFO":{"DISC_TYPE":"DVD-ROM"}})";
    EXPECT_EQ(dm.GetOddFreeSize(extraInfo, "vol-odd-1", diskInfo, freeSize), DiskManagerErrNo::E_OK);
    EXPECT_EQ(freeSize, 0);
    GTEST_LOG_(INFO) << "GetOddFreeSize_RomType_TestCase_001 End";
}

/**
 * @tc.name: GetOddFreeSize_FreeSizeNotZero_TestCase_002
 * @tc.desc: GetOddCapacity 返回 freeSize 非零时直接返回 oddRet
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetOddFreeSize_FreeSizeNotZero_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetOddFreeSize_FreeSizeNotZero_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    struct statvfs diskInfo {};
    diskInfo.f_bsize = 4096;
    diskInfo.f_blocks = 100;
    diskInfo.f_bfree = 50;
    const int64_t mockTotal = 409600;
    const int64_t mockFree = 1024;
    EXPECT_CALL(sdAdapter, GetCapacity(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(mockTotal), SetArgReferee<2>(mockFree), Return(ERR_OK)));
    int64_t freeSize = 0;
    std::string extraInfo = R"({"ODD_INFO":{"DISC_TYPE":"BD-R"}})";
    EXPECT_EQ(dm.GetOddFreeSize(extraInfo, "vol-odd-2", diskInfo, freeSize), ERR_OK);
    EXPECT_EQ(freeSize, mockFree);
    GTEST_LOG_(INFO) << "GetOddFreeSize_FreeSizeNotZero_TestCase_002 End";
}

/**
 * @tc.name: GetOddFreeSize_StartFreeSizeZero_TestCase_003
 * @tc.desc: startFreeSize==0 时 fallback 为 totalSize-startTotalSize
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetOddFreeSize_StartFreeSizeZero_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetOddFreeSize_StartFreeSizeZero_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    struct statvfs diskInfo {};
    diskInfo.f_bsize = 4096;
    diskInfo.f_blocks = 100;
    diskInfo.f_bfree = 0;
    const int64_t startTotalSize = static_cast<int64_t>(diskInfo.f_bsize) * static_cast<int64_t>(diskInfo.f_blocks);
    const int64_t mockTotal = 819200;
    const int64_t mockFree = 0;
    EXPECT_CALL(sdAdapter, GetCapacity(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(mockTotal), SetArgReferee<2>(mockFree), Return(ERR_OK)));
    int64_t freeSize = 0;
    std::string extraInfo = R"({"ODD_INFO":{"DISC_TYPE":"BD-R"}})";
    EXPECT_EQ(dm.GetOddFreeSize(extraInfo, "vol-odd-3", diskInfo, freeSize), DiskManagerErrNo::E_OK);
    EXPECT_EQ(freeSize, mockTotal - startTotalSize);
    GTEST_LOG_(INFO) << "GetOddFreeSize_StartFreeSizeZero_TestCase_003 End";
}

/**
 * @tc.name: GetOddFreeSize_Fallthrough_TestCase_004
 * @tc.desc: freeSize==0 且 startFreeSize!=0 时回退为 startFreeSize
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetOddFreeSize_Fallthrough_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetOddFreeSize_Fallthrough_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    struct statvfs diskInfo {};
    diskInfo.f_bsize = 4096;
    diskInfo.f_blocks = 100;
    diskInfo.f_bfree = 50;
    const int64_t startFreeSize = static_cast<int64_t>(diskInfo.f_bsize) * static_cast<int64_t>(diskInfo.f_bfree);
    const int64_t mockTotal = 409600;
    const int64_t mockFree = 0;
    EXPECT_CALL(sdAdapter, GetCapacity(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(mockTotal), SetArgReferee<2>(mockFree), Return(ERR_OK)));
    int64_t freeSize = 0;
    std::string extraInfo = R"({"ODD_INFO":{"DISC_TYPE":"BD-R"}})";
    EXPECT_EQ(dm.GetOddFreeSize(extraInfo, "vol-odd-4", diskInfo, freeSize), DiskManagerErrNo::E_OK);
    EXPECT_EQ(freeSize, startFreeSize);
    GTEST_LOG_(INFO) << "GetOddFreeSize_Fallthrough_TestCase_004 End";
}

/**
 * @tc.name: FormatPartition_FsTypeExt4_001
 * @tc.desc: FormatPartition with fsType=ext4 reaches the sgdisk typeIdentifier construction.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_FsTypeExt4_001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatPartition_FsTypeExt4_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-provider-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-provider-1", "disk-provider-1", "uuid-fp-ext4", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-provider-1"] = info;
    FormatParams params("ext4", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(_, _, _, _, _)).WillRepeatedly(Return(ERR_OK));
    EXPECT_EQ(dm.FormatPartition("disk-provider-1", 1, params), E_OK);
    GTEST_LOG_(INFO) << "FormatPartition_FsTypeExt4_001 End";
}

/**
 * @tc.name: FormatPartition_FsTypeExfat_001
 * @tc.desc: FormatPartition with fsType=exfat reaches the sgdisk typeIdentifier construction.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_FsTypeExfat_001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatPartition_FsTypeExfat_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-provider-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-provider-2", "disk-provider-2", "uuid-fp-exfat", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(2);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-provider-2"] = info;
    FormatParams params("exfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(_, _, _, _, _)).WillRepeatedly(Return(ERR_OK));
    EXPECT_EQ(dm.FormatPartition("disk-provider-2", 2, params), E_OK);
    GTEST_LOG_(INFO) << "FormatPartition_FsTypeExfat_001 End";
}

/**
 * @tc.name: FormatPartition_FsTypeVfat_001
 * @tc.desc: FormatPartition with fsType=vfat reaches the sgdisk typeIdentifier construction.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_FsTypeVfat_001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatPartition_FsTypeVfat_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-provider-3"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-provider-3", "disk-provider-3", "uuid-fp-vfat", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(3);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-provider-3"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(_, _, _, _, _)).WillRepeatedly(Return(ERR_OK));
    EXPECT_EQ(dm.FormatPartition("disk-provider-3", 3, params), E_OK);
    GTEST_LOG_(INFO) << "FormatPartition_FsTypeVfat_001 End";
}

/**
 * @tc.name: FormatPartition_FsTypeUnsupported_001
 * @tc.desc: FormatPartition with unsupported fsType returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_FsTypeUnsupported_001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatPartition_FsTypeUnsupported_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-provider-4"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-provider-4", "disk-provider-4", "uuid-fp-unsupported", UNMOUNTED));
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-provider-4"] = info;
    FormatParams params("ntfs", true, "volume");
    EXPECT_EQ(dm.FormatPartition("disk-provider-4", 1, params), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "FormatPartition_FsTypeUnsupported_001 End";
}

/**
 * @tc.name: FormatPartition_SD_Mmcblk_001
 * @tc.desc: SD 卡(mmcblk0)格式化分区时 devPath 拼接 'p' 分隔符，传 /dev/block/mmcblk0p1 给 daemon。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_SD_Mmcblk_001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatPartition_SD_Mmcblk_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk sdDisk("disk-mmc-1", SIZE, "mmcblk0", SD_FLAG);
    sdDisk.SetVolumeIds({"vol-mmc-1"});
    dm.OnDiskCreated(sdDisk);
    VolumeExternal vol = MakeUsbVolume("vol-mmc-1", "disk-mmc-1", "uuid-mmc-1", UNMOUNTED, EXFAT);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-mmc-1"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(StrEq("/dev/block/mmcblk0p1"), _, _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(StrEq("/dev/block/vol-mmc-1"), _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("new-uuid-mmc-1"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("new-label-mmc-1"), Return(ERR_OK)));
    EXPECT_EQ(dm.FormatPartition("disk-mmc-1", 1, params), E_OK);
    GTEST_LOG_(INFO) << "FormatPartition_SD_Mmcblk_001 End";
}

/**
 * @tc.name: FormatPartition_USB_Sda_001
 * @tc.desc: U 盘(sda)格式化分区时 devPath 不加 'p'，传 /dev/block/sda1 给 daemon。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, FormatPartition_USB_Sda_001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "FormatPartition_USB_Sda_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk usbDisk("disk-sda-1", SIZE, "sda", USB_FLAG);
    usbDisk.SetVolumeIds({"vol-sda-1"});
    dm.OnDiskCreated(usbDisk);
    VolumeExternal vol = MakeUsbVolume("vol-sda-1", "disk-sda-1", "uuid-sda-1", UNMOUNTED, EXFAT);
    vol.SetPartitionNum(1);
    dm.OnVolumeCreated(vol);
    PartitionTableInfo info;
    PartitionInfo pinfo;
    pinfo.SetPartitionNum(1);
    info.SetPartitions({pinfo});
    dm.partitionTableMap_["disk-sda-1"] = info;
    FormatParams params("vfat", true, "volume");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatPartition(StrEq("/dev/block/sda1"), _, _, _, _))
        .WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(StrEq("/dev/block/vol-sda-1"), _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("new-uuid-sda-1"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("new-label-sda-1"), Return(ERR_OK)));
    EXPECT_EQ(dm.FormatPartition("disk-sda-1", 1, params), E_OK);
    GTEST_LOG_(INFO) << "FormatPartition_USB_Sda_001 End";
}

/*
 * @tc.name: BindBlockLoopDev_TestCase_001
 * @tc.desc: BindBlockLoopDev returns E_OK when disk exists(USB) and adapter succeeds, forwards loopPath.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, BindBlockLoopDev_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-bld-1"));
    std::string loopPath;
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(E_OK),
            SetArgReferee<2>(std::vector<std::string>{"/dev/loop0"}), Return(E_OK)));
    EXPECT_EQ(dm.BindBlockLoopDev("disk-8-bld-1", 2048, 1048576, loopPath), E_OK);
    EXPECT_EQ(loopPath, "/dev/loop0");
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_001 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_002
 * @tc.desc: BindBlockLoopDev returns E_BIND_LOOP_DEV_FAILED when adapter returns error and keeps loopPath empty.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, BindBlockLoopDev_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-bld-2"));
    std::string loopPath;
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.BindBlockLoopDev("disk-8-bld-2", 2048, 1048576, loopPath), E_BIND_LOOP_DEV_FAILED);
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_002 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_003
 * @tc.desc: BindBlockLoopDev returns E_NON_EXIST when diskId is not in diskMap_.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, BindBlockLoopDev_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    std::string loopPath;
    EXPECT_EQ(dm.BindBlockLoopDev("disk-99-99", 2048, 1048576, loopPath), E_NON_EXIST);
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_003 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_004
 * @tc.desc: BindBlockLoopDev returns E_BIND_LOOP_DEV_FAILED when disk type is not USB.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, BindBlockLoopDev_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-bld-4"));
    std::string loopPath;
    EXPECT_EQ(dm.BindBlockLoopDev("disk-9-bld-4", 2048, 1048576, loopPath), E_BIND_LOOP_DEV_FAILED);
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_004 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_005
 * @tc.desc: BindBlockLoopDev passes offset/sizeLimit directly without DEFAULT_SECTOR_SIZE multiplication.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, BindBlockLoopDev_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-bld-5"));
    std::string loopPath;
    const uint64_t inputOffset = 2048;
    const uint64_t inputSizeLimit = 1048576;
    std::vector<std::string> capturedCmd;
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SaveArg<0>(&capturedCmd), SetArgReferee<1>(E_OK),
            SetArgReferee<2>(std::vector<std::string>{"/dev/loop0"}), Return(E_OK)));
    EXPECT_EQ(dm.BindBlockLoopDev("disk-8-bld-5", inputOffset, inputSizeLimit, loopPath), E_OK);
    EXPECT_EQ(capturedCmd[4], std::to_string(inputOffset));
    EXPECT_EQ(capturedCmd[6], std::to_string(inputSizeLimit));
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_005 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_006
 * @tc.desc: BindBlockLoopDev returns E_OK when IsVolumeBind finds an existing binding, forwards loopPath.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, BindBlockLoopDev_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-bld-6"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-bld-6", "uuid-bld-6", UNMOUNTED);
    vol.SetLoopPath("/dev/loop0");
    vol.SetOffset(2048);
    vol.SetSizeLimit(1048576);
    dm.OnVolumeCreated(vol);
    std::string loopPath;
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).Times(0);
    EXPECT_EQ(dm.BindBlockLoopDev("disk-8-bld-6", 2048, 1048576, loopPath), E_OK);
    EXPECT_EQ(loopPath, "/dev/loop0");
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_006 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_007
 * @tc.desc: BindBlockLoopDev returns E_BIND_LOOP_DEV_FAILED when adapter returns empty output.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, BindBlockLoopDev_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_007 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-bld-7"));
    std::string loopPath;
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(E_OK),
            SetArgReferee<2>(std::vector<std::string>{}), Return(E_OK)));
    EXPECT_EQ(dm.BindBlockLoopDev("disk-8-bld-7", 2048, 1048576, loopPath), E_BIND_LOOP_DEV_FAILED);
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_007 End";
}

/**
 * @tc.name: BindBlockLoopDev_TestCase_008
 * @tc.desc: BindBlockLoopDev returns E_BIND_LOOP_DEV_FAILED when output[0] is empty (parsed lines empty).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, BindBlockLoopDev_TestCase_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_008 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-bld-8"));
    std::string loopPath;
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    // output 非空但 output[0] 为空字符串，SplitRawDumpToLines 返回空，触发越界保护
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(E_OK),
            SetArgReferee<2>(std::vector<std::string>{""}), Return(E_OK)));
    EXPECT_EQ(dm.BindBlockLoopDev("disk-8-bld-8", 2048, 1048576, loopPath), E_BIND_LOOP_DEV_FAILED);
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "BindBlockLoopDev_TestCase_008 End";
}

/**
 * @tc.name: IsVolumeBind_EmptyVolumeIds_TestCase_001
 * @tc.desc: IsVolumeBind returns false when disk has no volumes.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeBind_EmptyVolumeIds_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsVolumeBind_EmptyVolumeIds_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk("disk-8-ivb-1");
    std::string loopPath = "unchanged";
    EXPECT_FALSE(dm.IsVolumeBind(disk, 2048, 1048576, loopPath));
    EXPECT_EQ(loopPath, "unchanged");
    GTEST_LOG_(INFO) << "IsVolumeBind_EmptyVolumeIds_TestCase_001 End";
}

/**
 * @tc.name: IsVolumeBind_MatchFound_TestCase_001
 * @tc.desc: IsVolumeBind returns true and sets loopPath when offset and sizeLimit both match.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeBind_MatchFound_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsVolumeBind_MatchFound_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-ivb-2"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-ivb-2", "uuid-ivb-2", UNMOUNTED);
    vol.SetLoopPath("/dev/loop0");
    vol.SetOffset(2048);
    vol.SetSizeLimit(1048576);
    dm.OnVolumeCreated(vol);
    Disk disk;
    ASSERT_EQ(dm.GetDiskById("disk-8-ivb-2", disk), E_OK);
    std::string loopPath;
    EXPECT_TRUE(dm.IsVolumeBind(disk, 2048, 1048576, loopPath));
    EXPECT_EQ(loopPath, "/dev/loop0");
    GTEST_LOG_(INFO) << "IsVolumeBind_MatchFound_TestCase_001 End";
}

/**
 * @tc.name: IsVolumeBind_OffsetMismatch_TestCase_001
 * @tc.desc: IsVolumeBind returns false when offset does not match.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeBind_OffsetMismatch_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsVolumeBind_OffsetMismatch_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-ivb-3"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-ivb-3", "uuid-ivb-3", UNMOUNTED);
    vol.SetLoopPath("/dev/loop0");
    vol.SetOffset(4096);
    vol.SetSizeLimit(1048576);
    dm.OnVolumeCreated(vol);
    Disk disk;
    ASSERT_EQ(dm.GetDiskById("disk-8-ivb-3", disk), E_OK);
    std::string loopPath;
    EXPECT_FALSE(dm.IsVolumeBind(disk, 2048, 1048576, loopPath));
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "IsVolumeBind_OffsetMismatch_TestCase_001 End";
}

/**
 * @tc.name: IsVolumeBind_SizeLimitMismatch_TestCase_001
 * @tc.desc: IsVolumeBind returns false when offset matches but sizeLimit does not.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeBind_SizeLimitMismatch_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsVolumeBind_SizeLimitMismatch_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-ivb-4"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-ivb-4", "uuid-ivb-4", UNMOUNTED);
    vol.SetLoopPath("/dev/loop0");
    vol.SetOffset(2048);
    vol.SetSizeLimit(2097152);
    dm.OnVolumeCreated(vol);
    Disk disk;
    ASSERT_EQ(dm.GetDiskById("disk-8-ivb-4", disk), E_OK);
    std::string loopPath;
    EXPECT_FALSE(dm.IsVolumeBind(disk, 2048, 1048576, loopPath));
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "IsVolumeBind_SizeLimitMismatch_TestCase_001 End";
}

/**
 * @tc.name: IsVolumeBind_VolumeNotInMap_TestCase_001
 * @tc.desc: IsVolumeBind skips volume IDs not found in volumeMap_ and returns false.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeBind_VolumeNotInMap_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsVolumeBind_VolumeNotInMap_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk("disk-8-ivb-5");
    disk.SetVolumeIds({"vol-crypt-nonexist"});
    std::string loopPath;
    EXPECT_FALSE(dm.IsVolumeBind(disk, 2048, 1048576, loopPath));
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "IsVolumeBind_VolumeNotInMap_TestCase_001 End";
}

/**
 * @tc.name: IsVolumeBind_MatchInSecondVolume_TestCase_001
 * @tc.desc: IsVolumeBind iterates multiple volumes and finds match in the second one.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeBind_MatchInSecondVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsVolumeBind_MatchInSecondVolume_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-ivb-6"));
    VolumeExternal vol1 = MakeUsbVolume("vol-crypt-loop0", "disk-8-ivb-6", "uuid-ivb-6a", UNMOUNTED);
    vol1.SetLoopPath("/dev/loop0");
    vol1.SetOffset(4096);
    vol1.SetSizeLimit(2097152);
    dm.OnVolumeCreated(vol1);
    VolumeExternal vol2 = MakeUsbVolume("vol-crypt-loop1", "disk-8-ivb-6", "uuid-ivb-6b", UNMOUNTED);
    vol2.SetLoopPath("/dev/loop1");
    vol2.SetOffset(2048);
    vol2.SetSizeLimit(1048576);
    dm.OnVolumeCreated(vol2);
    Disk disk;
    ASSERT_EQ(dm.GetDiskById("disk-8-ivb-6", disk), E_OK);
    std::string loopPath;
    EXPECT_TRUE(dm.IsVolumeBind(disk, 2048, 1048576, loopPath));
    EXPECT_EQ(loopPath, "/dev/loop1");
    GTEST_LOG_(INFO) << "IsVolumeBind_MatchInSecondVolume_TestCase_001 End";
}

/**
 * @tc.name: IsVolumeBind_MultipleVolumesNoMatch_TestCase_001
 * @tc.desc: IsVolumeBind iterates all volumes without finding a match and returns false.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, IsVolumeBind_MultipleVolumesNoMatch_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "IsVolumeBind_MultipleVolumesNoMatch_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-ivb-7"));
    VolumeExternal vol1 = MakeUsbVolume("vol-crypt-loop0", "disk-8-ivb-7", "uuid-ivb-7a", UNMOUNTED);
    vol1.SetLoopPath("/dev/loop0");
    vol1.SetOffset(4096);
    vol1.SetSizeLimit(2097152);
    dm.OnVolumeCreated(vol1);
    VolumeExternal vol2 = MakeUsbVolume("vol-crypt-loop1", "disk-8-ivb-7", "uuid-ivb-7b", UNMOUNTED);
    vol2.SetLoopPath("/dev/loop1");
    vol2.SetOffset(8192);
    vol2.SetSizeLimit(4194304);
    dm.OnVolumeCreated(vol2);
    Disk disk;
    ASSERT_EQ(dm.GetDiskById("disk-8-ivb-7", disk), E_OK);
    std::string loopPath;
    EXPECT_FALSE(dm.IsVolumeBind(disk, 2048, 1048576, loopPath));
    EXPECT_TRUE(loopPath.empty());
    GTEST_LOG_(INFO) << "IsVolumeBind_MultipleVolumesNoMatch_TestCase_001 End";
}

/**
 * @tc.name: CreateDmCryptVolume_TestCase_001
 * @tc.desc: CreateDmCryptVolume returns E_OK when bound volume exists and adapter succeeds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateDmCryptVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-cdc-1"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-cdc-1", "uuid-cdc-1", UNMOUNTED);
    vol.SetLoopPath("/dev/block/loop0");
    dm.OnVolumeCreated(vol);
    CryptParam param("luks", "aes", 256, "/keyfile");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    std::vector<std::string> capturedCmd;
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SaveArg<0>(&capturedCmd), Return(E_OK)));
    std::string mapperName = "mapper0";
    EXPECT_EQ(dm.CreateDmCryptVolume(param, "/dev/block/loop0", mapperName), E_OK);
    ASSERT_EQ(capturedCmd.size(), 12u);
    EXPECT_EQ(capturedCmd[0], "cryptsetup");
    EXPECT_EQ(capturedCmd[1], "open");
    EXPECT_EQ(capturedCmd[2], "--type");
    EXPECT_EQ(capturedCmd[3], "luks");
    EXPECT_EQ(capturedCmd[4], "--cipher");
    EXPECT_EQ(capturedCmd[5], "aes");
    EXPECT_EQ(capturedCmd[6], "--key-size");
    EXPECT_EQ(capturedCmd[7], "256");
    EXPECT_EQ(capturedCmd[8], "--key-file");
    EXPECT_EQ(capturedCmd[9], "/keyfile");
    EXPECT_EQ(capturedCmd[10], "/dev/block/loop0");
    EXPECT_EQ(capturedCmd[11], "mapper0");
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_001 End";
}

/**
 * @tc.name: CreateDmCryptVolume_TestCase_002
 * @tc.desc: CreateDmCryptVolume returns E_CREATE_DM_CRYPT_VOLUME_FAILED when adapter returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateDmCryptVolume_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-cdc-2"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-cdc-2", "uuid-cdc-2", UNMOUNTED);
    vol.SetLoopPath("/dev/block/loop0");
    dm.OnVolumeCreated(vol);
    CryptParam param("luks", "aes", 256, "/keyfile");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    std::string mapperName = "mapper0";
    EXPECT_EQ(dm.CreateDmCryptVolume(param, "/dev/block/loop0", mapperName), E_CREATE_DM_CRYPT_VOLUME_FAILED);
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_002 End";
}

/**
 * @tc.name: CreateDmCryptVolume_TestCase_003
 * @tc.desc: CreateDmCryptVolume returns E_OK when mapperPath already set, fills mapperName.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateDmCryptVolume_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-cdc-3"));
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-cdc-3", "uuid-cdc-3", UNMOUNTED);
    vol.SetLoopPath("/dev/block/loop0");
    vol.SetMapperPath("/dev/mapper/mapper0");
    dm.OnVolumeCreated(vol);
    CryptParam param("luks", "aes", 256, "/keyfile");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).Times(0);
    std::string mapperName = "mapper0";
    EXPECT_EQ(dm.CreateDmCryptVolume(param, "/dev/block/loop0", mapperName), E_OK);
    EXPECT_EQ(mapperName, "/dev/mapper/mapper0");
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_003 End";
}

/**
 * @tc.name: CreateDmCryptVolume_TestCase_004
 * @tc.desc: CreateDmCryptVolume returns E_NON_EXIST when loopPath is not bound (volume not in map).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateDmCryptVolume_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    CryptParam param("luks", "aes", 256, "/keyfile");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).Times(0);
    std::string mapperName = "mapper0";
    EXPECT_EQ(dm.CreateDmCryptVolume(param, "/dev/block/loop0", mapperName), E_NON_EXIST);
    GTEST_LOG_(INFO) << "CreateDmCryptVolume_TestCase_004 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_TestCase_001
 * @tc.desc: DestroyDmCryptVolume returns E_OK when adapter succeeds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, DestroyDmCryptVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    std::vector<std::string> capturedCmd;
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).WillOnce(DoAll(SaveArg<0>(&capturedCmd), Return(E_OK)));
    EXPECT_EQ(dm.DestroyDmCryptVolume("mapper0"), E_OK);
    ASSERT_EQ(capturedCmd.size(), 3u);
    EXPECT_EQ(capturedCmd[0], "cryptsetup");
    EXPECT_EQ(capturedCmd[1], "close");
    EXPECT_EQ(capturedCmd[2], "/dev/mapper/mapper0");
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_001 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_TestCase_002
 * @tc.desc: DestroyDmCryptVolume returns E_DESTROY_DM_CRYPT_VOLUME_FAILED when adapter returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, DestroyDmCryptVolume_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.DestroyDmCryptVolume("mapper0"), E_DESTROY_DM_CRYPT_VOLUME_FAILED);
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_002 End";
}

/**
 * @tc.name: DestroyDmCryptVolume_TestCase_003
 * @tc.desc: DestroyDmCryptVolume clears mapperPath in volumeMap_ on success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, DestroyDmCryptVolume_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-ddc-3", "uuid-ddc-3", UNMOUNTED);
    vol.SetLoopPath("/dev/block/loop0");
    vol.SetMapperPath("/dev/mapper/mapper0");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(E_OK), Return(E_OK)));
    EXPECT_EQ(dm.DestroyDmCryptVolume("mapper0"), E_OK);
    VolumeExternal updated;
    EXPECT_EQ(dm.GetVolumeById("vol-crypt-loop0", updated), E_OK);
    EXPECT_TRUE(updated.GetMapperPath().empty());
    GTEST_LOG_(INFO) << "DestroyDmCryptVolume_TestCase_003 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_TestCase_001
 * @tc.desc: UnbindBlockLoopDev returns E_OK when ExecuteCommand succeeds.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UnbindBlockLoopDev_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).WillOnce(DoAll(SetArgReferee<1>(E_OK), Return(E_OK)));
    EXPECT_EQ(dm.UnbindBlockLoopDev("/dev/block/loop0"), E_OK);
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_001 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_TestCase_002
 * @tc.desc: UnbindBlockLoopDev returns E_UNBIND_LOOP_DEV_FAILED when ExecuteCommand fails.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UnbindBlockLoopDev_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.UnbindBlockLoopDev("/dev/block/loop0"), E_UNBIND_LOOP_DEV_FAILED);
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_002 End";
}

/**
 * @tc.name: UnbindBlockLoopDev_TestCase_003
 * @tc.desc: UnbindBlockLoopDev destroys the crypt volume from volumeMap_ on success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UnbindBlockLoopDev_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    VolumeExternal vol = MakeUsbVolume("vol-crypt-loop0", "disk-8-ubd-3", "uuid-ubd-3", UNMOUNTED);
    vol.SetLoopPath("/dev/block/loop0");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ExecuteCommand(_, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(E_OK), Return(E_OK)));
    EXPECT_EQ(dm.UnbindBlockLoopDev("/dev/block/loop0"), E_OK);
    VolumeExternal removed;
    EXPECT_EQ(dm.GetVolumeById("vol-crypt-loop0", removed), E_NON_EXIST);
    GTEST_LOG_(INFO) << "UnbindBlockLoopDev_TestCase_003 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_001
 * @tc.desc: MountVolumeByPath on non-existent disk returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    MountParam param;
    EXPECT_EQ(dm.MountVolumeByPath("disk-99-99", "/dev/block/dm-mvp-1", param), E_NON_EXIST);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_001 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_002
 * @tc.desc: MountVolumeByPath on non-USB (CD) disk returns E_MOUNT_VOL_BY_PATH_FAILED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-mvp-2"));
    MountParam param;
    EXPECT_EQ(dm.MountVolumeByPath("disk-9-mvp-2", "/dev/block/dm-mvp-2", param),
              E_MOUNT_VOL_BY_PATH_FAILED);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_002 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_003
 * @tc.desc: MountVolumeByPath on existing volume in MOUNTED state returns E_VOL_STATE.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-3"));
    VolumeExternal vol = MakeUsbVolume("vol-mvp-3", "disk-8-mvp-3", "uuid-mvp-3", MOUNTED);
    vol.SetLoopPath("/dev/block/dm-mvp-3");
    dm.OnVolumeCreated(vol);
    MountParam param;
    EXPECT_EQ(dm.MountVolumeByPath("disk-8-mvp-3", "/dev/block/dm-mvp-3", param), E_VOL_STATE);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_003 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_004
 * @tc.desc: MountVolumeByPath on existing UNMOUNTED volume succeeds without creating a new volume.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-4"));
    VolumeExternal vol = MakeUsbVolume("vol-mvp-4", "disk-8-mvp-4", "uuid-mvp-4", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-mvp-4");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-mvp-4"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    std::vector<VolumeExternal> before;
    dm.GetAllVolumes(before);
    size_t countBefore = before.size();
    MountParam param;
    EXPECT_EQ(dm.MountVolumeByPath("disk-8-mvp-4", "/dev/block/dm-mvp-4", param), E_OK);
    std::vector<VolumeExternal> after;
    dm.GetAllVolumes(after);
    EXPECT_EQ(after.size(), countBefore);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_004 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_005
 * @tc.desc: MountVolumeByPath on existing volume with Mount failure returns error.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-5"));
    VolumeExternal vol = MakeUsbVolume("vol-mvp-5", "disk-8-mvp-5", "uuid-mvp-5", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-mvp-5");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-mvp-5"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    MountParam param;
    EXPECT_NE(dm.MountVolumeByPath("disk-8-mvp-5", "/dev/block/dm-mvp-5", param), E_OK);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_005 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_006
 * @tc.desc: MountVolumeByPath on existing volume with ReadMetadata failure returns error; Mount not called.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-6"));
    VolumeExternal vol = MakeUsbVolume("vol-mvp-6", "disk-8-mvp-6", "uuid-mvp-6", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-mvp-6");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).Times(0);
    MountParam param;
    EXPECT_NE(dm.MountVolumeByPath("disk-8-mvp-6", "/dev/block/dm-mvp-6", param), E_OK);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_006 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_007
 * @tc.desc: MountVolumeByPath returns E_NON_EXIST when no bound volume matches the volPath (loopPath/mapperPath).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_007 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-7"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).Times(0);
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).Times(0);
    MountParam param;
    EXPECT_EQ(dm.MountVolumeByPath("disk-8-mvp-7", "/dev/block/dm-mvp-7", param), E_NON_EXIST);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_007 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_008
 * @tc.desc: MountVolumeByPath on existing volume with Mount failure returns error; volume stays UNMOUNTED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_008 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-8"));
    VolumeExternal vol = MakeUsbVolume("vol-mvp-8", "disk-8-mvp-8", "uuid-mvp-8", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-mvp-8");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-mvp-8"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    MountParam param;
    EXPECT_NE(dm.MountVolumeByPath("disk-8-mvp-8", "/dev/block/dm-mvp-8", param), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-mvp-8", out), E_OK);
    EXPECT_EQ(out.GetState(), UNMOUNTED);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_008 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_009
 * @tc.desc: MountVolumeByPath on existing volume with ReadMetadata failure returns error; Mount not called.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_009, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_009 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-9"));
    VolumeExternal vol = MakeUsbVolume("vol-mvp-9", "disk-8-mvp-9", "uuid-mvp-9", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-mvp-9");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).Times(0);
    MountParam param;
    EXPECT_NE(dm.MountVolumeByPath("disk-8-mvp-9", "/dev/block/dm-mvp-9", param), E_OK);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_009 End";
}

/**
 * @tc.name: MountVolumeByPath_TestCase_010
 * @tc.desc: MountVolumeByPath with readOnly MountParam sets MS_RDONLY bit in mountFlag passed to adapter.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_TestCase_010, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_010 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-10"));
    VolumeExternal vol = MakeUsbVolume("vol-mvp-10", "disk-8-mvp-10", "uuid-mvp-10", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-mvp-10");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-mvp-10"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    uint64_t capturedFlag = 0;
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(DoAll(SaveArg<3>(&capturedFlag), Return(ERR_OK)));
    MountParam param(true);
    EXPECT_EQ(dm.MountVolumeByPath("disk-8-mvp-10", "/dev/block/dm-mvp-10", param), E_OK);
    EXPECT_TRUE((capturedFlag & static_cast<uint64_t>(MS_RDONLY)) != 0);
    GTEST_LOG_(INFO) << "MountVolumeByPath_TestCase_010 End";
}

/**
 * @tc.name: LookupVolumeByCryptPath_TestCase_001
 * @tc.desc: LookupVolumeByCryptPath finds existing volume by diskId + cryptPath; returns false otherwise.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, LookupVolumeByCryptPath_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "LookupVolumeByCryptPath_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-lk-1"));
    VolumeExternal vol = MakeUsbVolume("vol-lk-1", "disk-8-lk-1", "uuid-lk-1", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-lk-1");
    dm.OnVolumeCreated(vol);
    VolumeExternal out;
    EXPECT_TRUE(dm.LookupVolumeByCryptPath("disk-8-lk-1", "/dev/block/dm-lk-1", out));
    EXPECT_EQ(out.GetId(), "vol-lk-1");
    EXPECT_EQ(out.GetLoopPath(), "/dev/block/dm-lk-1");
    EXPECT_FALSE(dm.LookupVolumeByCryptPath("disk-8-lk-1", "/dev/block/dm-unknown", out));
    EXPECT_FALSE(dm.LookupVolumeByCryptPath("disk-99-99", "/dev/block/dm-lk-1", out));
    GTEST_LOG_(INFO) << "LookupVolumeByCryptPath_TestCase_001 End";
}

/**
 * @tc.name: InitAndMountVolume_TestCase_001
 * @tc.desc: InitAndMountVolume returns E_OK when ReadMetadata and Mount both succeed; fills volume metadata.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, InitAndMountVolume_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-imv-1"));
    VolumeExternal vol = MakeUsbVolume("vol-imv-1", "disk-8-imv-1", "", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-imv-1");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-imv-1"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.InitAndMountVolume(vol, "/dev/block/dm-imv-1", 0), E_OK);
    EXPECT_EQ(vol.GetUuid(), "uuid-imv-1");
    EXPECT_EQ(vol.GetPath(), "/mnt/data/external/uuid-imv-1");
    EXPECT_EQ(vol.GetFsTypeString(), "vfat");
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_001 End";
}

/**
 * @tc.name: InitAndMountVolume_TestCase_002
 * @tc.desc: InitAndMountVolume returns error when ReadMetadata fails; Mount not called.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, InitAndMountVolume_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-imv-2"));
    VolumeExternal vol = MakeUsbVolume("vol-imv-2", "disk-8-imv-2", "", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-imv-2");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).Times(0);
    EXPECT_NE(dm.InitAndMountVolume(vol, "/dev/block/dm-imv-2", 0), E_OK);
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_002 End";
}

/**
 * @tc.name: InitAndMountVolume_TestCase_003
 * @tc.desc: InitAndMountVolume returns error when Mount fails after ReadMetadata success.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, InitAndMountVolume_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-imv-3"));
    VolumeExternal vol = MakeUsbVolume("vol-imv-3", "disk-8-imv-3", "", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-imv-3");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-imv-3"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.InitAndMountVolume(vol, "/dev/block/dm-imv-3", 0), E_DAEMON_IPC_FAILED);
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_003 End";
}

/**
 * @tc.name: InitAndMountVolume_TestCase_004
 * @tc.desc: InitVolume sets description to "MyUSB" when label empty and MapperPath set.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, InitAndMountVolume_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-imv-4"));
    VolumeExternal vol = MakeUsbVolume("vol-imv-4", "disk-8-imv-4", "", UNMOUNTED);
    vol.SetMapperPath("/dev/mapper/mapper-imv-4");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-imv-4"), SetArgReferee<2>("vfat"), SetArgReferee<3>(""), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.InitAndMountVolume(vol, "/dev/mapper/mapper-imv-4", 0), E_OK);
    EXPECT_EQ(vol.GetDescription(), "MyUSB");
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_004 End";
}

/**
 * @tc.name: InitAndMountVolume_TestCase_005
 * @tc.desc: InitVolume sets description to "MyUSB" when label empty and only LoopPath set.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, InitAndMountVolume_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-imv-5"));
    VolumeExternal vol = MakeUsbVolume("vol-imv-5", "disk-8-imv-5", "", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-imv-5");
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-imv-5"), SetArgReferee<2>("vfat"), SetArgReferee<3>(""), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.InitAndMountVolume(vol, "/dev/block/dm-imv-5", 0), E_OK);
    EXPECT_EQ(vol.GetDescription(), "MyUSB");
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_005 End";
}

/**
 * @tc.name: InitAndMountVolume_TestCase_006
 * @tc.desc: InitVolume sets description to "MyUSB" when label empty and neither path set.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, InitAndMountVolume_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-imv-6"));
    VolumeExternal vol = MakeUsbVolume("vol-imv-6", "disk-8-imv-6", "", UNMOUNTED);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-imv-6"), SetArgReferee<2>("vfat"), SetArgReferee<3>(""), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.InitAndMountVolume(vol, "/dev/block/vol-imv-6", 0), E_OK);
    EXPECT_EQ(vol.GetDescription(), "MyUSB");
    GTEST_LOG_(INFO) << "InitAndMountVolume_TestCase_006 End";
}

/**
 * @tc.name: UmountVolumeByPath_TestCase_001
 * @tc.desc: UmountVolumeByPath on non-existent disk returns E_NON_EXIST.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UmountVolumeByPath_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    MountParam param;
    EXPECT_EQ(dm.UmountVolumeByPath("disk-99-99", "/dev/block/dm-uvb-1"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_001 End";
}

/**
 * @tc.name: UmountVolumeByPath_TestCase_002
 * @tc.desc: UmountVolumeByPath on non-USB (CD) disk returns E_UMOUNT_VOL_BY_PATH_FAILED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UmountVolumeByPath_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-9-uvb-2"));
    EXPECT_EQ(dm.UmountVolumeByPath("disk-9-uvb-2", "/dev/block/dm-uvb-2"), E_UMOUNT_VOL_BY_PATH_FAILED);
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_002 End";
}

/**
 * @tc.name: UmountVolumeByPath_TestCase_003
 * @tc.desc: UmountVolumeByPath returns E_NON_EXIST when no bound volume matches the volPath.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UmountVolumeByPath_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-uvb-3"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).Times(0);
    EXPECT_EQ(dm.UmountVolumeByPath("disk-8-uvb-3", "/dev/block/dm-uvb-3"), E_NON_EXIST);
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_003 End";
}

/**
 * @tc.name: UmountVolumeByPath_TestCase_004
 * @tc.desc: UmountVolumeByPath on MOUNTED volume succeeds when adapter Unmount returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UmountVolumeByPath_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-uvb-4"));
    VolumeExternal vol = MakeUsbVolume("vol-uvb-4", "disk-8-uvb-4", "uuid-uvb-4", MOUNTED);
    vol.SetLoopPath("/dev/block/dm-uvb-4");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.UmountVolumeByPath("disk-8-uvb-4", "/dev/block/dm-uvb-4"), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-uvb-4", out), E_OK);
    EXPECT_EQ(out.GetState(), UNMOUNTED);
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_004 End";
}

/**
 * @tc.name: UmountVolumeByPath_TestCase_005
 * @tc.desc: UmountVolumeByPath on non-MOUNTED volume returns E_VOL_STATE.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UmountVolumeByPath_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-uvb-5"));
    VolumeExternal vol = MakeUsbVolume("vol-uvb-5", "disk-8-uvb-5", "uuid-uvb-5", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-uvb-5");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).Times(0);
    EXPECT_EQ(dm.UmountVolumeByPath("disk-8-uvb-5", "/dev/block/dm-uvb-5"), E_VOL_STATE);
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_005 End";
}

/**
 * @tc.name: UmountVolumeByPath_TestCase_006
 * @tc.desc: UmountVolumeByPath on DAMAGED volume returns E_VOL_STATE without daemon unmount.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UmountVolumeByPath_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-uvb-6"));
    VolumeExternal vol = MakeUsbVolume("vol-uvb-6", "disk-8-uvb-6", "uuid-uvb-6", DAMAGED);
    vol.SetLoopPath("/dev/block/dm-uvb-6");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).Times(0);
    EXPECT_EQ(dm.UmountVolumeByPath("disk-8-uvb-6", "/dev/block/dm-uvb-6"), E_VOL_STATE);
    GTEST_LOG_(INFO) << "UmountVolumeByPath_TestCase_006 End";
}

/**
 * @tc.name: MapToPublicVolumeState_TestCase_001
 * @tc.desc: MapToPublicVolumeState maps MOUNTED to MOUNTED (2).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MapToPublicVolumeState_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MapToPublicVolumeState_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.MapToPublicVolumeState(VolumeState::MOUNTED), VolumeState::MOUNTED);
    GTEST_LOG_(INFO) << "MapToPublicVolumeState_TestCase_001 End";
}

/**
 * @tc.name: MapToPublicVolumeState_TestCase_003
 * @tc.desc: MapToPublicVolumeState maps CHECKING to CHECKING (1).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MapToPublicVolumeState_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MapToPublicVolumeState_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.MapToPublicVolumeState(VolumeState::CHECKING), VolumeState::CHECKING);
    GTEST_LOG_(INFO) << "MapToPublicVolumeState_TestCase_003 End";
}

/**
 * @tc.name: MapToPublicVolumeState_TestCase_006
 * @tc.desc: MapToPublicVolumeState maps EJECTING to EJECTING (3).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MapToPublicVolumeState_TestCase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MapToPublicVolumeState_TestCase_006 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.MapToPublicVolumeState(VolumeState::EJECTING), VolumeState::EJECTING);
    GTEST_LOG_(INFO) << "MapToPublicVolumeState_TestCase_006 End";
}

/**
 * @tc.name: MapToPublicVolumeState_TestCase_007
 * @tc.desc: MapToPublicVolumeState maps UNMOUNTED/REMOVED/DAMAGED to UNMOUNTED (0).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MapToPublicVolumeState_TestCase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MapToPublicVolumeState_TestCase_007 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.MapToPublicVolumeState(VolumeState::UNMOUNTED), VolumeState::UNMOUNTED);
    EXPECT_EQ(dm.MapToPublicVolumeState(VolumeState::REMOVED), VolumeState::UNMOUNTED);
    EXPECT_EQ(dm.MapToPublicVolumeState(VolumeState::DAMAGED), VolumeState::UNMOUNTED);
    EXPECT_EQ(dm.MapToPublicVolumeState(-1), VolumeState::UNMOUNTED);
    EXPECT_EQ(dm.MapToPublicVolumeState(999), VolumeState::UNMOUNTED);
    GTEST_LOG_(INFO) << "MapToPublicVolumeState_TestCase_007 End";
}

/**
 * @tc.name: GetExternalDiskInfos_TestCase_001
 * @tc.desc: GetExternalDiskInfos returns empty when no disks exist.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalDiskInfos_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    std::vector<ExternalDiskInfo> out;
    EXPECT_EQ(dm.GetExternalDiskInfos(out), E_OK);
    EXPECT_TRUE(out.empty());
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_001 End";
}

/**
 * @tc.name: GetExternalDiskInfos_TestCase_002
 * @tc.desc: GetExternalDiskInfos returns external disks and excludes internal data disks (SSD/HDD).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalDiskInfos_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-edi-2"));
    dm.OnDiskCreated(MakeSdDisk("disk-77-edi-2"));
    dm.OnDiskCreated(MakeSsdDisk("disk-77-ssd-2"));
    dm.OnDiskCreated(MakeHddDisk("disk-77-hdd-2"));
    std::vector<ExternalDiskInfo> out;
    EXPECT_EQ(dm.GetExternalDiskInfos(out), E_OK);
    EXPECT_EQ(out.size(), 2u);
    bool hasUsb = false;
    bool hasSd = false;
    for (const auto &info : out) {
        if (info.GetDiskId() == "disk-8-edi-2") {
            hasUsb = true;
            EXPECT_EQ(info.GetDiskType(), USB_FLAG);
        }
        if (info.GetDiskId() == "disk-77-edi-2") {
            hasSd = true;
            EXPECT_EQ(info.GetDiskType(), SD_FLAG);
        }
    }
    EXPECT_TRUE(hasUsb);
    EXPECT_TRUE(hasSd);
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_002 End";
}

/**
 * @tc.name: GetExternalDiskInfos_TestCase_003
 * @tc.desc: GetExternalDiskInfos passes through int32_t vendorId/productId.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalDiskInfos_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk("disk-8-edi-3");
    disk.SetVendorId(0x0781);
    disk.SetProductId(0x5580);
    dm.OnDiskCreated(disk);
    std::vector<ExternalDiskInfo> out;
    EXPECT_EQ(dm.GetExternalDiskInfos(out), E_OK);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].GetDiskId(), "disk-8-edi-3");
    EXPECT_EQ(out[0].GetVendorId(), 0x0781);
    EXPECT_EQ(out[0].GetProductId(), 0x5580);
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_003 End";
}

/**
 * @tc.name: GetExternalDiskInfos_TestCase_004
 * @tc.desc: GetExternalDiskInfos returns default 0 for unset vendorId/productId.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalDiskInfos_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeUsbDisk("disk-8-edi-4");
    dm.OnDiskCreated(disk);
    std::vector<ExternalDiskInfo> out;
    EXPECT_EQ(dm.GetExternalDiskInfos(out), E_OK);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].GetVendorId(), 0);
    EXPECT_EQ(out[0].GetProductId(), 0);
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_004 End";
}

/**
 * @tc.name: GetExternalDiskInfos_TestCase_005
 * @tc.desc: GetExternalDiskInfos associates volumeIds from volumeMap_.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalDiskInfos_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-edi-5"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-edi-5a", "disk-8-edi-5", "uuid-edi-5a"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-edi-5b", "disk-8-edi-5", "uuid-edi-5b"));
    std::vector<ExternalDiskInfo> out;
    EXPECT_EQ(dm.GetExternalDiskInfos(out), E_OK);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].GetVolumeIds().size(), 2u);
    GTEST_LOG_(INFO) << "GetExternalDiskInfos_TestCase_005 End";
}

/**
 * @tc.name: GetExternalVolumeInfos_TestCase_001
 * @tc.desc: GetExternalVolumeInfos returns empty when no disks/volumes exist.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalVolumeInfos_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    std::vector<ExternalVolumeInfo> out;
    EXPECT_EQ(dm.GetExternalVolumeInfos(out), E_OK);
    EXPECT_TRUE(out.empty());
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_001 End";
}

/**
 * @tc.name: GetExternalVolumeInfos_TestCase_002
 * @tc.desc: GetExternalVolumeInfos excludes volumes on internal data disks (SSD/HDD).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalVolumeInfos_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-evi-2"));
    dm.OnDiskCreated(MakeSsdDisk("disk-77-ssd-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-evi-2", "disk-8-evi-2", "uuid-evi-2"));
    VolumeCore ssdCore("vol-ssd-2", EXTERNAL, "disk-77-ssd-2", UNMOUNTED);
    VolumeExternal ssdVol(ssdCore);
    dm.OnVolumeCreated(ssdVol);
    std::vector<ExternalVolumeInfo> out;
    EXPECT_EQ(dm.GetExternalVolumeInfos(out), E_OK);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].GetVolumeId(), "vol-evi-2");
    EXPECT_EQ(out[0].GetDiskId(), "disk-8-evi-2");
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_002 End";
}

/**
 * @tc.name: GetExternalVolumeInfos_TestCase_003
 * @tc.desc: GetExternalVolumeInfos maps fields correctly for UNMOUNTED volume (size=0, state=0).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalVolumeInfos_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-evi-3"));
    VolumeExternal vol = MakeUsbVolume("vol-evi-3", "disk-8-evi-3", "uuid-evi-3", UNMOUNTED);
    vol.SetDescription("MyUSB");
    dm.OnVolumeCreated(vol);
    std::vector<ExternalVolumeInfo> out;
    EXPECT_EQ(dm.GetExternalVolumeInfos(out), E_OK);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].GetVolumeId(), "vol-evi-3");
    EXPECT_EQ(out[0].GetUuid(), "uuid-evi-3");
    EXPECT_EQ(out[0].GetDiskId(), "disk-8-evi-3");
    EXPECT_EQ(out[0].GetDescription(), "MyUSB");
    EXPECT_EQ(out[0].GetState(), VolumeState::UNMOUNTED);
    EXPECT_EQ(out[0].GetTotalSize(), 0);
    EXPECT_EQ(out[0].GetFreeSize(), 0);
    EXPECT_EQ(out[0].GetFsType(), "vfat");
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_003 End";
}

/**
 * @tc.name: GetExternalVolumeInfos_TestCase_004
 * @tc.desc: GetExternalVolumeInfos maps MOUNTED state; statvfs fails on fake path so size=0.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalVolumeInfos_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-evi-4"));
    VolumeExternal vol = MakeUsbVolume("vol-evi-4", "disk-8-evi-4", "uuid-evi-4", MOUNTED);
    vol.SetDescription("USB Drive");
    vol.SetPath("/mnt/data/external/uuid-evi-4");
    dm.OnVolumeCreated(vol);
    std::vector<ExternalVolumeInfo> out;
    EXPECT_EQ(dm.GetExternalVolumeInfos(out), E_OK);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].GetState(), VolumeState::MOUNTED);
    EXPECT_EQ(out[0].GetPath(), "/mnt/data/external/uuid-evi-4");
    EXPECT_EQ(out[0].GetDescription(), "USB Drive");
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_004 End";
}

/**
 * @tc.name: GetExternalVolumeInfos_TestCase_005
 * @tc.desc: GetExternalVolumeInfos maps non-MOUNTED states (EJECTING/CHECKING) correctly, size=0.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetExternalVolumeInfos_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    const int32_t testStates[] = {VolumeState::EJECTING, VolumeState::CHECKING};
    const int32_t expectedStates[] = {VolumeState::EJECTING, VolumeState::CHECKING};
    for (size_t i = 0; i < sizeof(testStates) / sizeof(testStates[0]); ++i) {
        std::string suffix = std::to_string(i);
        dm.OnDiskCreated(MakeUsbDisk("disk-8-evi-5-" + suffix));
        VolumeExternal vol = MakeUsbVolume("vol-evi-5-" + suffix, "disk-8-evi-5-" + suffix,
                                           "uuid-evi-5-" + suffix, testStates[i]);
        dm.OnVolumeCreated(vol);
        std::vector<ExternalVolumeInfo> out;
        EXPECT_EQ(dm.GetExternalVolumeInfos(out), E_OK);
        bool found = false;
        for (const auto &info : out) {
            if (info.GetVolumeId() == "vol-evi-5-" + suffix) {
                found = true;
                EXPECT_EQ(info.GetState(), expectedStates[i]);
                EXPECT_EQ(info.GetTotalSize(), 0);
                EXPECT_EQ(info.GetFreeSize(), 0);
            }
        }
        EXPECT_TRUE(found);
    }
    GTEST_LOG_(INFO) << "GetExternalVolumeInfos_TestCase_005 End";
}

namespace {
constexpr const char *DFX_AUDIT_FILE = "/data/log/hiaudit/disk_manager/disk_manager_audit.csv";
 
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
 
/**
 * @tc.name: Erase_DfxFailKeepsReturn_001
 * @tc.desc: Erase failure keeps business return and reports FAIL behavior with real error code.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_DfxFailKeepsReturn_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_DfxFailKeepsReturn_001 Start";
    EnsureDfxAuditDir();
    auto &dm = DiskManager::GetInstance();
    dm.OnVolumeCreated(MakeUdfVolume("vol-er-dfx", "disk-er-dfx", "uuid-er-dfx"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    const int64_t offset = GetAuditFileSize();
    EXPECT_EQ(dm.Erase("vol-er-dfx", "com.ohos.test", 100), E_ERASE_FAILED);
    const std::string tail = ReadAuditSince(offset);
    EXPECT_NE(tail.find("DiskManager::Erase"), std::string::npos);
    EXPECT_NE(tail.find("ret:13601803"), std::string::npos);
    GTEST_LOG_(INFO) << "Erase_DfxFailKeepsReturn_001 End";
}
 
/**
 * @tc.name: Eject_DfxFailKeepsReturn_001
 * @tc.desc: Eject failure keeps business return and reports FAIL behavior with real error code.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Eject_DfxFailKeepsReturn_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Eject_DfxFailKeepsReturn_001 Start";
    EnsureDfxAuditDir();
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-ej-dfx"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Eject(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    const int64_t offset = GetAuditFileSize();
    EXPECT_EQ(dm.Eject("disk-ej-dfx"), E_EJECT_FAILED);
    const std::string tail = ReadAuditSince(offset);
    EXPECT_NE(tail.find("DiskManager::Eject"), std::string::npos);
    EXPECT_NE(tail.find("ret:13601804"), std::string::npos);
    GTEST_LOG_(INFO) << "Eject_DfxFailKeepsReturn_001 End";
}
 
/**
 * @tc.name: CreateIsoImage_DfxFailKeepsReturn_001
 * @tc.desc: CreateIsoImage failure keeps business return and reports FAIL behavior with real error code.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CreateIsoImage_DfxFailKeepsReturn_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CreateIsoImage_DfxFailKeepsReturn_001 Start";
    EnsureDfxAuditDir();
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-iso-dfx"));
    dm.OnVolumeCreated(MakeUdfVolume("vol-iso-dfx", "disk-iso-dfx", "uuid-iso-dfx"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, CreateIsoImage(_, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    const int64_t offset = GetAuditFileSize();
    EXPECT_EQ(dm.CreateIsoImage("vol-iso-dfx", "/data/local/tmp/iso.img"), E_ISO_WRITE_FAILED);
    const std::string tail = ReadAuditSince(offset);
    EXPECT_NE(tail.find("DiskManager::CreateIsoImage"), std::string::npos);
    EXPECT_NE(tail.find("ret:13601802"), std::string::npos);
    GTEST_LOG_(INFO) << "CreateIsoImage_DfxFailKeepsReturn_001 End";
}
 
/**
 * @tc.name: Burn_DfxFailKeepsReturn_001
 * @tc.desc: Burn failure keeps business return and reports FAIL behavior with real error code.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_DfxFailKeepsReturn_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_DfxFailKeepsReturn_001 Start";
    EnsureDfxAuditDir();
    auto &dm = DiskManager::GetInstance();
    dm.OnVolumeCreated(MakeUdfVolume("vol-bn-dfx", "disk-bn-dfx", "uuid-bn-dfx"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_BURN_NOSPC));
    const int64_t offset = GetAuditFileSize();
    EXPECT_EQ(dm.Burn("vol-bn-dfx", "fsType=iso9660\nburnPath=/data/burn", "com.ohos.test", 100), E_BURN_NOSPC);
    const std::string tail = ReadAuditSince(offset);
    EXPECT_NE(tail.find("DiskManager::Burn"), std::string::npos);
    EXPECT_NE(tail.find("ret:13601806"), std::string::npos);
    GTEST_LOG_(INFO) << "Burn_DfxFailKeepsReturn_001 End";
}

/**
 * @tc.name: MountDmDevice_TestCase_001
 * @tc.desc: MountDmDevice on non-existent disk returns E_NON_EXIST.
 */
HWTEST_F(DiskManagerTest, MountDmDevice_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    MountParam param;
    EXPECT_EQ(dm.MountDmDevice("disk-99-99", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_NON_EXIST);
}

/**
 * @tc.name: MountDmDevice_TestCase_002
 * @tc.desc: MountDmDevice returns E_FSTYPE_NOT_EXIST when ReadMetadata returns empty type.
 */
HWTEST_F(DiskManagerTest, MountDmDevice_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-mdd-2"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(""), SetArgReferee<2>(""), SetArgReferee<3>(""),
                        Return(E_DAEMON_IPC_FAILED)));
    MountParam param;
    EXPECT_EQ(dm.MountDmDevice("disk-77-mdd-2", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_FSTYPE_NOT_EXIST);
}

/**
 * @tc.name: MountDmDevice_TestCase_003
 * @tc.desc: MountDmDevice returns E_FSTYPE_MISMATCH when ReadMetadata returns vfat but expected ext4.
 */
HWTEST_F(DiskManagerTest, MountDmDevice_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-mdd-3"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-3"), SetArgReferee<2>("vfat"),
                        SetArgReferee<3>("label"), Return(E_OK)));
    MountParam param;
    EXPECT_EQ(dm.MountDmDevice("disk-77-mdd-3", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_FSTYPE_MISMATCH);
}

/**
 * @tc.name: MountDmDevice_TestCase_004
 * @tc.desc: MountDmDevice succeeds when ReadMetadata returns ext4 and Mount returns E_OK.
 */
HWTEST_F(DiskManagerTest, MountDmDevice_TestCase_004, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-mdd-4"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-4"), SetArgReferee<2>("ext4"),
                        SetArgReferee<3>("label"), Return(E_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_OK));
    MountParam param;
    EXPECT_EQ(dm.MountDmDevice("disk-77-mdd-4", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param), E_OK);
}

/**
 * @tc.name: MountDmDevice_TestCase_005
 * @tc.desc: MountDmDevice returns E_DM_MOUNT_FAILED when Mount returns error.
 */
HWTEST_F(DiskManagerTest, MountDmDevice_TestCase_005, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-mdd-5"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-5"), SetArgReferee<2>("ext4"),
                        SetArgReferee<3>("label"), Return(E_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    MountParam param;
    EXPECT_EQ(dm.MountDmDevice("disk-77-mdd-5", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_DM_MOUNT_FAILED);
}

/**
 * @tc.name: MountDmDevice_TestCase_006
 * @tc.desc: MountDmDevice with readOnly MountParam sets MS_RDONLY bit in mountFlag.
 */
HWTEST_F(DiskManagerTest, MountDmDevice_TestCase_006, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-mdd-6"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-6"), SetArgReferee<2>("ext4"),
                        SetArgReferee<3>("label"), Return(E_OK)));
    uint64_t capturedFlag = 0;
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _))
        .WillOnce(DoAll(SaveArg<3>(&capturedFlag), Return(E_OK)));
    MountParam param(true);
    EXPECT_EQ(dm.MountDmDevice("disk-77-mdd-6", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param), E_OK);
    EXPECT_TRUE((capturedFlag & static_cast<uint64_t>(MS_RDONLY)) != 0);
}

/**
 * @tc.name: MountDmDevice_TestCase_007
 * @tc.desc: ReadMetadata fails but type is empty → E_FSTYPE_NOT_EXIST.
 */
HWTEST_F(DiskManagerTest, MountDmDevice_TestCase_007, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-mdd-7"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>(""), SetArgReferee<2>(""), SetArgReferee<3>(""),
                        Return(E_DAEMON_IPC_FAILED)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).Times(0);
    MountParam param;
    EXPECT_EQ(dm.MountDmDevice("disk-77-mdd-7", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param),
              E_FSTYPE_NOT_EXIST);
}

/**
 * @tc.name: MountDmDevice_TestCase_008
 * @tc.desc: ReadMetadata returns ext4 and Mount succeeds.
 */
HWTEST_F(DiskManagerTest, MountDmDevice_TestCase_008, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-mdd-8"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-8"), SetArgReferee<2>("ext4"),
                        SetArgReferee<3>("label"), Return(E_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(E_OK));
    MountParam param;
    EXPECT_EQ(dm.MountDmDevice("disk-77-mdd-8", "/dev/block/dm-0", "/mnt/data/crypt", "ext4", param), E_OK);
}

/**
 * @tc.name: FormatDmDevice_TestCase_001
 * @tc.desc: FormatDmDevice on non-existent disk returns E_NON_EXIST.
 */
HWTEST_F(DiskManagerTest, FormatDmDevice_TestCase_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.FormatDmDevice("disk-99-99", "/dev/block/dm-0", "ext4"), E_NON_EXIST);
}

/**
 * @tc.name: FormatDmDevice_TestCase_002
 * @tc.desc: FormatDmDevice succeeds when FormatVolume returns E_OK.
 */
HWTEST_F(DiskManagerTest, FormatDmDevice_TestCase_002, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-fdd-2"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(E_OK));
    EXPECT_EQ(dm.FormatDmDevice("disk-77-fdd-2", "/dev/block/dm-0", "ext4"), E_OK);
}

/**
 * @tc.name: FormatDmDevice_TestCase_003
 * @tc.desc: FormatDmDevice returns E_DM_FORMAT_FAILED when FormatVolume returns error.
 */
HWTEST_F(DiskManagerTest, FormatDmDevice_TestCase_003, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeSsdDisk("disk-77-fdd-3"));
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.FormatDmDevice("disk-77-fdd-3", "/dev/block/dm-0", "ext4"), E_DM_FORMAT_FAILED);
}

/**
 * @tc.name: MarkVolumeAbnormal_TestCase_001
 * @tc.desc: Mark UNMOUNTED volume abnormal migrates state to DAMAGED and returns E_OK (状态迁移路径).
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(DiskManagerTest, MarkVolumeAbnormal_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-abn-1"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-abn-1", "disk-abn-1", "uuid-abn-1", UNMOUNTED));
    EXPECT_EQ(dm.MarkVolumeAbnormal("vol-abn-1", METADATA_READ_FAILED), E_OK);
    VolumeExternal out;
    EXPECT_EQ(dm.GetVolumeById("vol-abn-1", out), E_OK);
    EXPECT_EQ(out.GetState(), static_cast<int32_t>(DAMAGED));
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_001 End";
}

/**
 * @tc.name: MarkVolumeAbnormal_TestCase_002
 * @tc.desc: Marking an already DAMAGED volume is idempotent: returns E_OK and state stays DAMAGED.
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(DiskManagerTest, MarkVolumeAbnormal_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-abn-2"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-abn-2", "disk-abn-2", "uuid-abn-2", UNMOUNTED));
    EXPECT_EQ(dm.MarkVolumeAbnormal("vol-abn-2", FSTYPE_UNSUPPORTED), E_OK);
    EXPECT_EQ(dm.MarkVolumeAbnormal("vol-abn-2", FSTYPE_UNSUPPORTED), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-abn-2", out);
    EXPECT_EQ(out.GetState(), static_cast<int32_t>(DAMAGED));
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_002 End";
}

/**
 * @tc.name: MarkVolumeAbnormal_TestCase_003
 * @tc.desc: Marking a non-existent volume returns E_NON_EXIST and changes nothing.
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(DiskManagerTest, MarkVolumeAbnormal_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_003 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.MarkVolumeAbnormal("nonexistent-vol", MOUNT_FAILED), E_NON_EXIST);
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_003 End";
}

/**
 * @tc.name: MarkVolumeAbnormal_TestCase_004
 * @tc.desc: DAMAGED volume is queryable via GetAllVolumes/GetVolumeById/GetVolumeByUuid with state=DAMAGED(6).
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(DiskManagerTest, MarkVolumeAbnormal_TestCase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-abn-4"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-abn-4", "disk-abn-4", "uuid-abn-4", UNMOUNTED));
    EXPECT_EQ(dm.MarkVolumeAbnormal("vol-abn-4", MOUNT_FAILED), E_OK);
    std::vector<VolumeExternal> volumes;
    EXPECT_EQ(dm.GetAllVolumes(volumes), E_OK);
    bool found = false;
    for (const auto &v : volumes) {
        if (v.GetId() == "vol-abn-4") {
            found = true;
            EXPECT_EQ(v.GetState(), static_cast<int32_t>(DAMAGED));
        }
    }
    EXPECT_TRUE(found);
    VolumeExternal byId;
    EXPECT_EQ(dm.GetVolumeById("vol-abn-4", byId), E_OK);
    EXPECT_EQ(byId.GetState(), static_cast<int32_t>(DAMAGED));
    VolumeExternal byUuid;
    EXPECT_EQ(dm.GetVolumeByUuid("uuid-abn-4", byUuid), E_OK);
    EXPECT_EQ(byUuid.GetState(), static_cast<int32_t>(DAMAGED));
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_004 End";
}

/**
 * @tc.name: MarkVolumeAbnormal_TestCase_005
 * @tc.desc: Marking a MOUNTED volume (defensive path) returns E_VOL_STATE and keeps state unchanged.
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(DiskManagerTest, MarkVolumeAbnormal_TestCase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-abn-5"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-abn-5", "disk-abn-5", "uuid-abn-5", MOUNTED));
    EXPECT_EQ(dm.MarkVolumeAbnormal("vol-abn-5", MOUNT_FAILED), E_VOL_STATE);
    VolumeExternal out;
    dm.GetVolumeById("vol-abn-5", out);
    EXPECT_EQ(out.GetState(), static_cast<int32_t>(MOUNTED));
    GTEST_LOG_(INFO) << "MarkVolumeAbnormal_TestCase_005 End";
}

/**
 * @tc.name: DamagedVolume_Format_Succeeds_TestCase_001
 * @tc.desc: DAMAGED volume passes extended Format gate, formats OK and state restores to UNMOUNTED.
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(DiskManagerTest, DamagedVolume_Format_Succeeds_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DamagedVolume_Format_Succeeds_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-dmg-fmt"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-dmg-fmt", "disk-dmg-fmt", "uuid-dmg-fmt", UNMOUNTED));
    EXPECT_EQ(dm.MarkVolumeAbnormal("vol-dmg-fmt", MOUNT_FAILED), E_OK);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, FormatVolume(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("new-uuid"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_EQ(dm.Format("vol-dmg-fmt", "vfat"), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-dmg-fmt", out);
    EXPECT_EQ(out.GetState(), static_cast<int32_t>(UNMOUNTED));

    GTEST_LOG_(INFO) << "DamagedVolume_Format_Succeeds_TestCase_001 End";
}

/**
 * @tc.name: DamagedVolume_Mount_Retry_Allowed_TestCase_001
 * @tc.desc: DAMAGED volume (marked via MarkVolumeAbnormal) retries Mount successfully and state becomes MOUNTED.
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(DiskManagerTest, DamagedVolume_Mount_Retry_Allowed_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "DamagedVolume_Mount_Retry_Allowed_TestCase_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-dmg-mnt"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-dmg-mnt", "disk-dmg-mnt", "uuid-dmg-mnt", UNMOUNTED));
    EXPECT_EQ(dm.MarkVolumeAbnormal("vol-dmg-mnt", FSTYPE_UNSUPPORTED), E_OK);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Mount("vol-dmg-mnt"), E_OK);
    VolumeExternal out;
    dm.GetVolumeById("vol-dmg-mnt", out);
    EXPECT_EQ(out.GetState(), static_cast<int32_t>(MOUNTED));

    GTEST_LOG_(INFO) << "DamagedVolume_Mount_Retry_Allowed_TestCase_001 End";
}

// ===== Burn audit helpers (file-scope functions in disk_manager.cpp) =====

std::string ParseBurnPathFromOptions(const std::string &burnOptions);
bool ParseIsIsoImageFromOptions(const std::string &burnOptions);
void CollectFilesRecursive(const std::string &dirPath, std::vector<std::string> &fileList);
std::string ResolveOddType(const std::string &diskId);
std::vector<std::vector<std::string>> SplitFileListByContent(const std::vector<std::string> &fileList);

// ===== Tier 1: Pure function tests =====

HWTEST_F(DiskManagerTest, ParseBurnPathFromOptions_001, TestSize.Level0)
{
    auto val = ParseBurnPathFromOptions("isIsoImage=false\nburnPath=/data/burn");
    EXPECT_EQ(val, "/data/burn");
}

HWTEST_F(DiskManagerTest, ParseBurnPathFromOptions_002, TestSize.Level0)
{
    auto val = ParseBurnPathFromOptions("isIsoImage=true");
    EXPECT_TRUE(val.empty());
}

HWTEST_F(DiskManagerTest, ParseBurnPathFromOptions_003, TestSize.Level0)
{
    auto val = ParseBurnPathFromOptions("");
    EXPECT_TRUE(val.empty());
}

HWTEST_F(DiskManagerTest, ParseIsIsoImageFromOptions_001, TestSize.Level0)
{
    EXPECT_TRUE(ParseIsIsoImageFromOptions("isIsoImage=true"));
}

HWTEST_F(DiskManagerTest, ParseIsIsoImageFromOptions_002, TestSize.Level0)
{
    EXPECT_FALSE(ParseIsIsoImageFromOptions("isIsoImage=false"));
}

HWTEST_F(DiskManagerTest, ParseIsIsoImageFromOptions_003, TestSize.Level0)
{
    EXPECT_TRUE(ParseIsIsoImageFromOptions("isIsoImage=1"));
}

HWTEST_F(DiskManagerTest, ParseIsIsoImageFromOptions_004, TestSize.Level0)
{
    EXPECT_FALSE(ParseIsIsoImageFromOptions("burnPath=/data/x"));
}

HWTEST_F(DiskManagerTest, SplitFileListByContent_001, TestSize.Level0)
{
    std::vector<std::string> empty;
    auto batches = SplitFileListByContent(empty);
    EXPECT_EQ(batches.size(), 1u);
    EXPECT_TRUE(batches[0].empty());
}

HWTEST_F(DiskManagerTest, SplitFileListByContent_002, TestSize.Level0)
{
    std::vector<std::string> files = {"/a/b.txt", "/a/c.txt", "/a/d.txt"};
    auto batches = SplitFileListByContent(files);
    EXPECT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].size(), 3u);
}

HWTEST_F(DiskManagerTest, SplitFileListByContent_003, TestSize.Level0)
{
    std::vector<std::string> files;
    for (int i = 0; i < 500; ++i) {
        files.push_back("/data/burn/dir/" + std::to_string(i) + ".txt");
    }
    auto batches = SplitFileListByContent(files);
    EXPECT_GT(batches.size(), 1u);
    for (const auto &batch : batches) {
        size_t sz = 512;
        for (const auto &p : batch) {
            sz += p.size() + 4;
        }
        EXPECT_LE(sz, 9 * 1024u);
    }
}

HWTEST_F(DiskManagerTest, SplitFileListByContent_004, TestSize.Level0)
{
    std::string huge(10240, 'x');
    std::vector<std::string> files = {huge};
    auto batches = SplitFileListByContent(files);
    EXPECT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].size(), 1u);
}

// ===== Tier 2: Mock-dependent function tests =====

HWTEST_F(DiskManagerTest, CollectFilesRecursive_001, TestSize.Level0)
{
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    std::vector<std::string> page1;
    page1.resize(2000, "/data/burn/f.txt");
    EXPECT_CALL(sdAdapter, GetBurnFileList(_, _, _, _, _))
        .WillOnce(DoAll(SetArgReferee<3>(page1), SetArgReferee<4>(true), Return(E_OK)))
        .WillOnce(DoAll(SetArgReferee<4>(false), Return(E_OK)));
    std::vector<std::string> result;
    CollectFilesRecursive("/data/burn", result);
    EXPECT_EQ(result.size(), 2000u);
}

HWTEST_F(DiskManagerTest, CollectFilesRecursive_002, TestSize.Level0)
{
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetBurnFileList(_, _, _, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    std::vector<std::string> result;
    CollectFilesRecursive("/data/burn", result);
    EXPECT_TRUE(result.empty());
}

HWTEST_F(DiskManagerTest, CollectFilesRecursive_003, TestSize.Level0)
{
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetBurnFileList(_, _, _, _, _))
        .WillOnce(DoAll(SetArgReferee<4>(false), Return(E_OK)));
    std::vector<std::string> result;
    CollectFilesRecursive("/data/burn", result);
    EXPECT_TRUE(result.empty());
}

HWTEST_F(DiskManagerTest, ResolveOddType_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-odd-cd"));
    EXPECT_EQ(ResolveOddType("disk-odd-cd"), "internal");
}

HWTEST_F(DiskManagerTest, ResolveOddType_003, TestSize.Level0)
{
    EXPECT_EQ(ResolveOddType("non-existent-disk"), "external");
}

// ===== Tier 3: Burn integration tests =====

HWTEST_F(DiskManagerTest, Burn_IsoImage_SkipsIPC_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-burn-iso"));
    VolumeExternal vol = MakeUdfVolume("vol-burn-iso", "disk-burn-iso", "uuid-iso");
    vol.SetState(UNMOUNTED);
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetBurnFileList(_, _, _, _, _)).Times(0);
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Burn("vol-burn-iso", "fsType=iso9660\nisIsoImage=true\nburnPath=/data/image.iso",
                      "test.bundle", 0), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, Burn_EmptyBurnPath_SkipsIPC_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-burn-empty"));
    VolumeExternal vol = MakeUdfVolume("vol-burn-empty", "disk-burn-empty", "uuid-empty");
    vol.SetState(UNMOUNTED);
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetBurnFileList(_, _, _, _, _)).Times(0);
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Burn("vol-burn-empty", "fsType=iso9660\nisIsoImage=true\nburnPath=/data/iso",
                      "test.bundle", 0),
              DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, Burn_NormalDir_CallsGetBurnFileList_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-burn-dir"));
    VolumeExternal vol = MakeUdfVolume("vol-burn-dir", "disk-burn-dir", "uuid-dir");
    vol.SetState(UNMOUNTED);
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    std::vector<std::string> files = {"/data/burn/a.txt", "/data/burn/b.txt"};
    EXPECT_CALL(sdAdapter, GetBurnFileList(_, _, _, _, _))
        .WillOnce(DoAll(SetArgReferee<3>(files), SetArgReferee<4>(false), Return(E_OK)));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Burn("vol-burn-dir", "fsType=iso9660\nisIsoImage=false\nburnPath=/data/burn",
                      "test.bundle", 0), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, Burn_GetBurnFileListFail_NotBlocks_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-burn-fail"));
    VolumeExternal vol = MakeUdfVolume("vol-burn-fail", "disk-burn-fail", "uuid-fail");
    vol.SetState(UNMOUNTED);
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, GetBurnFileList(_, _, _, _, _))
        .WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(ERR_OK));
    EXPECT_EQ(dm.Burn("vol-burn-fail", "fsType=iso9660\nisIsoImage=false\nburnPath=/data/burn",
                      "test.bundle", 0), DiskManagerErrNo::E_OK);
}

HWTEST_F(DiskManagerTest, Burn_FailureStillReports_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-burn-failrep"));
    VolumeExternal vol = MakeUdfVolume("vol-burn-failrep", "disk-burn-failrep", "uuid-failrep");
    vol.SetState(UNMOUNTED);
    vol.SetExtraInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD+RW"}})");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_BURN_FAILED));
    EXPECT_EQ(dm.Burn("vol-burn-failrep", "fsType=iso9660\nisIsoImage=true\nburnPath=/data/iso",
                      "test.bundle", 0), E_BURN_FAILED);
}

#ifdef CDC_STORAGE
namespace {
constexpr const char *CDC_EXISTING_PATH = "/data";
constexpr const char *CDC_MISSING_PATH = "/mnt/data/external/ut-cdc-missing";

VolumeExternal MakeHubVolume(const std::string &volId,
                             const std::string &diskId,
                             const std::string &fsUuid,
                             int32_t flags,
                             const std::string &path)
{
    VolumeExternal vol = MakeUsbVolume(volId, diskId, fsUuid, MOUNTED);
    vol.SetFlags(flags);
    vol.SetPath(path);
    return vol;
}

bool HasNoteDiskTypeCall(const std::string &diskId, int32_t diskType, const std::string &devPath)
{
    const auto &calls = MockStorageDaemonAdapter::noteDiskTypeCalls_;
    return std::any_of(calls.begin(), calls.end(), [&diskId, diskType, &devPath](const auto &call) {
        return call.diskId == diskId && call.diskType == diskType && call.devPath == devPath;
    });
}
} // namespace

/**
 * @tc.name: GetFreeSizeOfVolume_CdcDvrTimed_001
 * @tc.desc: 车机：DVR 卷查剩余容量经限时 worker 执行 statvfs，成功返回容量。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetFreeSizeOfVolume_CdcDvrTimed_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDvrDisk("disk-77-40"));
    dm.OnVolumeCreated(MakeHubVolume("vol-77-40", "disk-77-40", "uuid-cdc-free", DVR_USB, CDC_EXISTING_PATH));
    int64_t freeSize = 0;
    EXPECT_EQ(dm.GetFreeSizeOfVolume("uuid-cdc-free", freeSize), E_OK);
    EXPECT_GT(freeSize, 0);
}

/**
 * @tc.name: GetTotalSizeOfVolume_CdcMediaTimed_001
 * @tc.desc: 车机：媒体口 U 盘卷查总容量经限时 worker 执行 statvfs，成功返回容量。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetTotalSizeOfVolume_CdcMediaTimed_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-40"));
    dm.OnVolumeCreated(MakeHubVolume("vol-8-40", "disk-8-40", "uuid-cdc-total", USB_FLAG, CDC_EXISTING_PATH));
    int64_t totalSize = 0;
    EXPECT_EQ(dm.GetTotalSizeOfVolume("uuid-cdc-total", totalSize), E_OK);
    EXPECT_GT(totalSize, 0);
}

/**
 * @tc.name: GetFreeSizeOfVolume_CdcStatvfsFail_001
 * @tc.desc: 车机：限时 statvfs 失败（挂载路径不存在）时返回 E_STATVFS。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetFreeSizeOfVolume_CdcStatvfsFail_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDvrDisk("disk-77-41"));
    dm.OnVolumeCreated(MakeHubVolume("vol-77-41", "disk-77-41", "uuid-cdc-miss", DVR_USB, CDC_MISSING_PATH));
    int64_t freeSize = 0;
    EXPECT_EQ(dm.GetFreeSizeOfVolume("uuid-cdc-miss", freeSize), E_STATVFS);
    EXPECT_EQ(freeSize, 0);
}

/**
 * @tc.name: EnsureFsUuidReady_CdcNoteDiskType_001
 * @tc.desc: 车机：回读元数据前按卷所属 diskId 登记类型，并把卷节点登记为该盘的别名。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, EnsureFsUuidReady_CdcNoteDiskType_001, TestSize.Level0)
{
    MockStorageDaemonAdapter::noteDiskTypeCalls_.clear();
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDvrDisk("disk-77-42"));
    VolumeExternal vol = MakeUsbVolume("vol-77-42", "disk-77-42", "", UNMOUNTED);
    vol.SetFlags(DVR_USB);
    dm.OnVolumeCreated(vol);
    VolumeExternal volOut;
    dm.GetVolumeById("vol-77-42", volOut);
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-cdc-ens"), SetArgReferee<2>("exfat"), SetArgReferee<3>(""),
                        Return(ERR_OK)));
    std::string outUuid;
    EXPECT_EQ(dm.EnsureFsUuidReady(volOut, outUuid), DiskManagerErrNo::E_OK);
    EXPECT_TRUE(HasNoteDiskTypeCall("disk-77-42", volOut.GetFlags(), "/dev/block/vol-77-42"));
}

/**
 * @tc.name: UpdateVolumeAfterFormat_CdcNoteDiskType_001
 * @tc.desc: 车机：格式化后回读元数据前按磁盘类型登记 diskId，并把设备路径登记为别名。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, UpdateVolumeAfterFormat_CdcNoteDiskType_001, TestSize.Level0)
{
    MockStorageDaemonAdapter::noteDiskTypeCalls_.clear();
    const std::string devPath = "/dev/block/vol-77-43";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDvrDisk("disk-77-43"));
    dm.OnVolumeCreated(MakeUsbVolume("vol-77-43", "disk-77-43", "uuid-cdc-old", UNMOUNTED));
    EXPECT_CALL(MockStorageDaemonAdapter::GetInstance(), ReadMetadata(_, _, _, _))
        .WillOnce(DoAll(SetArgReferee<1>("uuid-cdc-new"), SetArgReferee<2>("ext4"), SetArgReferee<3>(""),
                        Return(ERR_OK)));
    EXPECT_EQ(dm.UpdateVolumeAfterFormat("vol-77-43", "ext4", "disk-77-43", "uuid-cdc-old", devPath), E_OK);
    EXPECT_TRUE(HasNoteDiskTypeCall("disk-77-43", DVR_USB, devPath));
}

/**
 * @tc.name: MountVolumeByPath_CdcNoteDiskType_001
 * @tc.desc: 车机：按路径挂载前按磁盘类型登记 diskId，并把 loop/mapper 路径登记为别名。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, MountVolumeByPath_CdcNoteDiskType_001, TestSize.Level0)
{
    MockStorageDaemonAdapter::noteDiskTypeCalls_.clear();
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeUsbDisk("disk-8-mvp-cdc"));
    VolumeExternal vol = MakeUsbVolume("vol-mvp-cdc", "disk-8-mvp-cdc", "uuid-mvp-cdc", UNMOUNTED);
    vol.SetLoopPath("/dev/block/dm-mvp-cdc");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, ReadMetadata(_, _, _, _)).WillOnce(DoAll(
        SetArgReferee<1>("uuid-mvp-cdc"), SetArgReferee<2>("vfat"), SetArgReferee<3>("label"), Return(ERR_OK)));
    EXPECT_CALL(sdAdapter, Mount(_, _, _, _, _)).WillOnce(Return(ERR_OK));
    MountParam param;
    EXPECT_EQ(dm.MountVolumeByPath("disk-8-mvp-cdc", "/dev/block/dm-mvp-cdc", param), E_OK);
    EXPECT_TRUE(HasNoteDiskTypeCall("disk-8-mvp-cdc", USB_FLAG, "/dev/block/dm-mvp-cdc"));
}

/**
 * @tc.name: GetDiskTypeById_Cdc_001
 * @tc.desc: 车机：已登记的盘返回其磁盘类型；未登记的盘返回 E_NON_EXIST，出参不变。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, GetDiskTypeById_Cdc_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeDvrDisk("disk-77-44"));
    int32_t diskType = DISK_TYPE_UNKNOWN;
    EXPECT_EQ(dm.GetDiskTypeById("disk-77-44", diskType), E_OK);
    EXPECT_EQ(diskType, static_cast<int32_t>(DVR_USB));

    diskType = DISK_TYPE_UNKNOWN;
    EXPECT_EQ(dm.GetDiskTypeById("disk-77-missing", diskType), E_NON_EXIST);
    EXPECT_EQ(diskType, static_cast<int32_t>(DISK_TYPE_UNKNOWN));
}
#endif

std::string ParseFsTypeFromOptions(const std::string &burnOptions);

/**
 * @tc.name: ParseFsTypeFromOptions_001
 * @tc.desc: Parse fsType=udf returns "udf".
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ParseFsTypeFromOptions_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_001 Start";
    EXPECT_EQ(ParseFsTypeFromOptions("fsType=udf"), "udf");
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_001 End";
}

/**
 * @tc.name: ParseFsTypeFromOptions_002
 * @tc.desc: Parse fsType=iso9660 returns "iso9660".
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ParseFsTypeFromOptions_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_002 Start";
    EXPECT_EQ(ParseFsTypeFromOptions("fsType=iso9660"), "iso9660");
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_002 End";
}

/**
 * @tc.name: ParseFsTypeFromOptions_003
 * @tc.desc: Parse options without fsType key returns empty string.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ParseFsTypeFromOptions_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_003 Start";
    EXPECT_EQ(ParseFsTypeFromOptions("burnPath=/tmp/test"), "");
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_003 End";
}

/**
 * @tc.name: ParseFsTypeFromOptions_004
 * @tc.desc: Parse empty string returns empty string.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ParseFsTypeFromOptions_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_004 Start";
    EXPECT_EQ(ParseFsTypeFromOptions(""), "");
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_004 End";
}

/**
 * @tc.name: ParseFsTypeFromOptions_005
 * @tc.desc: Line without '=' delimiter is skipped, returns empty string.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, ParseFsTypeFromOptions_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_005 Start";
    EXPECT_EQ(ParseFsTypeFromOptions("noequals"), "");
    GTEST_LOG_(INFO) << "ParseFsTypeFromOptions_005 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_001
 * @tc.desc: Valid options with iso9660 on empty disc returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-60-1");
    disk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(disk);
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-1";
    prepResult.fsType = "udf";
    prepResult.blockVolId = "vol-60-1";
    std::string burnOptions = "fsType=iso9660\nburnPath=/tmp/test";
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_OK);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_001 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_002
 * @tc.desc: Empty burnPath returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_002 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-60-2");
    disk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(disk);
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-2";
    prepResult.fsType = "udf";
    prepResult.blockVolId = "vol-60-2";
    std::string burnOptions = "fsType=iso9660";
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_002 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_003
 * @tc.desc: diskName exceeding 32 bytes returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_003 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-60-3");
    disk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(disk);
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-3";
    prepResult.fsType = "udf";
    prepResult.blockVolId = "vol-60-3";
    std::string diskName(33, 'a');
    std::string burnOptions = "fsType=iso9660\nburnPath=/tmp/test\ndiskName=" + diskName;
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_003 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_004
 * @tc.desc: udf on non-empty disc returns E_INCREMENTAL_BURN_NOT_SUPPORTED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_004 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-60-4");
    disk.SetCdromState(CdromState::NON_EMPTY_DISC);
    dm.OnDiskCreated(disk);
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-4";
    prepResult.fsType = "udf";
    prepResult.blockVolId = "vol-60-4";
    std::string burnOptions = "fsType=udf\nburnPath=/tmp/test";
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_INCREMENTAL_BURN_NOT_SUPPORTED);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_004 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_DiskNameDash_001
 * @tc.desc: diskName starting with '-' returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_DiskNameDash_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-5";
    prepResult.fsType = "iso9660";
    prepResult.blockVolId = "vol-60-5";
    std::string burnOptions = "fsType=iso9660\nburnPath=/tmp/test\ndiskName=-evil";
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_PARAMS_INVALID);
}

/**
 * @tc.name: CheckBurnOptionsValid_005
 * @tc.desc: udf on empty disc returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_005 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-60-5");
    disk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(disk);
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-5";
    prepResult.fsType = "udf";
    prepResult.blockVolId = "vol-60-5";
    std::string burnOptions = "fsType=udf\nburnPath=/tmp/test";
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_OK);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_005 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_006
 * @tc.desc: fsType empty in options falls back to prepResult.fsType, returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_006 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-60-6");
    disk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(disk);
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-6";
    prepResult.fsType = "udf";
    prepResult.blockVolId = "vol-60-6";
    std::string burnOptions = "burnPath=/tmp/test";
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_OK);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_006 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_007
 * @tc.desc: diskName exactly 32 bytes returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_007 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-60-7");
    disk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(disk);
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-7";
    prepResult.fsType = "udf";
    prepResult.blockVolId = "vol-60-7";
    std::string diskName(32, 'b');
    std::string burnOptions = "fsType=iso9660\nburnPath=/tmp/test\ndiskName=" + diskName;
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_OK);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_007 End";
}

/**
 * @tc.name: Erase_001
 * @tc.desc: Erase with non-existent volumeId returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_001 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Erase("vol-99-99", "com.ohos.test", 100), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "Erase_001 End";
}

/**
 * @tc.name: Erase_002
 * @tc.desc: Erase with non-ODD fsType returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_002 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-2"));
    VolumeExternal vol = MakeUsbVolume("vol-30-2", "disk-30-2", "uuid-er-2", UNMOUNTED, VFAT);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Erase("vol-30-2", "com.ohos.test", 100), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "Erase_002 End";
}

/**
 * @tc.name: Erase_003
 * @tc.desc: Storage returns E_DISC_TYPE_NOT_SUPPORTED returns E_DISC_TYPE_NOT_SUPPORTED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_003 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-3"));
    VolumeExternal vol = MakeUdfVolume("vol-30-3", "disk-30-3", "uuid-er-3");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(E_DISC_TYPE_NOT_SUPPORTED));
    EXPECT_EQ(dm.Erase("vol-30-3", "com.ohos.test", 100), E_DISC_TYPE_NOT_SUPPORTED);
    GTEST_LOG_(INFO) << "Erase_003 End";
}

/**
 * @tc.name: Erase_004
 * @tc.desc: Erase with oddMutex_ already locked returns E_OPTICAL_DRIVE_BUSY.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-4"));
    VolumeExternal vol = MakeUdfVolume("vol-30-4", "disk-30-4", "uuid-er-4");
    dm.OnVolumeCreated(vol);
    std::unique_lock<std::shared_mutex> lock(dm.oddMutex_);
    EXPECT_EQ(dm.Erase("vol-30-4", "com.ohos.test", 100), E_OPTICAL_DRIVE_BUSY);
    GTEST_LOG_(INFO) << "Erase_004 End";
}

/**
 * @tc.name: Erase_005
 * @tc.desc: Successful erase returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-5"));
    VolumeExternal vol = MakeUdfVolume("vol-30-5", "disk-30-5", "uuid-er-5");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(0));
    EXPECT_CALL(sdAdapter, Eject(_)).WillOnce(Return(0));
    EXPECT_EQ(dm.Erase("vol-30-5", "com.ohos.test", 100), DiskManagerErrNo::E_OK);
    GTEST_LOG_(INFO) << "Erase_005 End";
}

/**
 * @tc.name: Erase_006
 * @tc.desc: Daemon erase failure returns E_ERASE_FAILED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-6"));
    VolumeExternal vol = MakeUdfVolume("vol-30-6", "disk-30-6", "uuid-er-6");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.Erase("vol-30-6", "com.ohos.test", 100), E_ERASE_FAILED);
    GTEST_LOG_(INFO) << "Erase_006 End";
}

/**
 * @tc.name: Burn_001
 * @tc.desc: Burn with oddMutex_ already locked returns E_OPTICAL_DRIVE_BUSY.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_001 Start";
    auto &dm = DiskManager::GetInstance();
    std::unique_lock<std::shared_mutex> lock(dm.oddMutex_);
    EXPECT_EQ(dm.Burn("vol-99-99", "fsType=udf", "test.bundle", 0), E_OPTICAL_DRIVE_BUSY);
    GTEST_LOG_(INFO) << "Burn_001 End";
}

#ifdef EDM_ADAPTER_ENABLE
/**
 * @tc.name: Burn_002
 * @tc.desc: PrepareBurn EDM policy denied returns E_NOT_SUPPORT.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_002 Start";
    auto &dm = DiskManager::GetInstance();
    Disk cdDisk = MakeCdDisk("disk-40-2");
    cdDisk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(cdDisk);
    VolumeExternal vol = MakeUdfVolume("vol-40-2", "disk-40-2", "uuid-bn-2");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    OHOS::system::g_mockGetParameterResult = "true";
    OHOS::system::g_mockSataOddBurnDisabledResult = "true";
    EXPECT_EQ(dm.Burn("vol-40-2", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), E_NOT_SUPPORT);
    OHOS::system::g_mockGetParameterResult.clear();
    OHOS::system::g_mockSataOddBurnDisabledResult.clear();
    GTEST_LOG_(INFO) << "Burn_002 End";
}
#endif

/**
 * @tc.name: Burn_003
 * @tc.desc: PrepareBurn with non-existent volumeId returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_003 Start";
    auto &dm = DiskManager::GetInstance();
    EXPECT_EQ(dm.Burn("vol-99-99", "fsType=udf\nburnPath=/tmp/test", "test.bundle", 0), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "Burn_003 End";
}

/**
 * @tc.name: Burn_004
 * @tc.desc: Burn with empty burnPath returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_004, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_004 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-4"));
    VolumeExternal vol = MakeUdfVolume("vol-40-4", "disk-40-4", "uuid-bn-4");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Burn("vol-40-4", "fsType=iso9660", "test.bundle", 0), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "Burn_004 End";
}

/**
 * @tc.name: Burn_005
 * @tc.desc: Burn with diskName exceeding 32 bytes returns E_PARAMS_INVALID.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_005, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_005 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-5"));
    VolumeExternal vol = MakeUdfVolume("vol-40-5", "disk-40-5", "uuid-bn-5");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    std::string diskName(33, 'a');
    std::string burnOptions = "fsType=iso9660\nburnPath=/tmp/test\ndiskName=" + diskName;
    EXPECT_EQ(dm.Burn("vol-40-5", burnOptions, "test.bundle", 0), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "Burn_005 End";
}

/**
 * @tc.name: Burn_006
 * @tc.desc: Successful burn returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_006, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_006 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-6"));
    VolumeExternal vol = MakeUdfVolume("vol-40-6", "disk-40-6", "uuid-bn-6");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(0));
    EXPECT_EQ(dm.Burn("vol-40-6", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), DiskManagerErrNo::E_OK);
    GTEST_LOG_(INFO) << "Burn_006 End";
}

/**
 * @tc.name: Burn_007
 * @tc.desc: Daemon burn failure returns E_BURN_FAILED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_007 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-7"));
    VolumeExternal vol = MakeUdfVolume("vol-40-7", "disk-40-7", "uuid-bn-7");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_EQ(dm.Burn("vol-40-7", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), E_BURN_FAILED);
    GTEST_LOG_(INFO) << "Burn_007 End";
}

HWTEST_F(DiskManagerTest, Burn_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_008 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-8"));
    VolumeExternal vol = MakeUdfVolume("vol-40-8", "disk-40-8", "uuid-bn-8");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_PARAMS_INVALID));
    EXPECT_EQ(dm.Burn("vol-40-8", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "Burn_008 End";
}

/**
 * @tc.name: Burn_VerifyFailed_001
 * @tc.desc: Daemon burn verify failure returns E_BURN_VERIFY_FAILED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_VerifyFailed_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_VerifyFailed_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-10"));
    VolumeExternal vol = MakeUdfVolume("vol-40-10", "disk-40-10", "uuid-bn-10");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_BURN_VERIFY_FAILED));
    EXPECT_EQ(dm.Burn("vol-40-10", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), E_BURN_VERIFY_FAILED);
    GTEST_LOG_(INFO) << "Burn_VerifyFailed_001 End";
}

/**
 * @tc.name: Burn_IncrementalNotSupported_001
 * @tc.desc: Daemon incremental burn not supported returns E_INCREMENTAL_BURN_NOT_SUPPORTED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_IncrementalNotSupported_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-11"));
    VolumeExternal vol = MakeUdfVolume("vol-40-11", "disk-40-11", "uuid-bn-11");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_INCREMENTAL_BURN_NOT_SUPPORTED));
    EXPECT_EQ(dm.Burn("vol-40-11", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), E_INCREMENTAL_BURN_NOT_SUPPORTED);
}

HWTEST_F(DiskManagerTest, Burn_DaemonNotSupport_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-9"));
    VolumeExternal vol = MakeUdfVolume("vol-40-9", "disk-40-9", "uuid-bn-9");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_NOT_SUPPORT));
    EXPECT_EQ(dm.Burn("vol-40-9", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), E_NOT_SUPPORT);
}

HWTEST_F(DiskManagerTest, Burn_DaemonDiscCloseNotSupported_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-10"));
    VolumeExternal vol = MakeUdfVolume("vol-40-10", "disk-40-10", "uuid-bn-10");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_DISC_CLOSE_NOT_SUPPORTED));
    EXPECT_EQ(dm.Burn("vol-40-10", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), E_DISC_CLOSE_NOT_SUPPORTED);
}

HWTEST_F(DiskManagerTest, Burn_ConcurrentBusy_001, TestSize.Level0)
{
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-11"));
    VolumeExternal vol = MakeUdfVolume("vol-40-11", "disk-40-11", "uuid-bn-11");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    std::unique_lock<std::shared_mutex> lock(dm.oddMutex_);
    EXPECT_EQ(dm.Burn("vol-40-11", "fsType=iso9660\nburnPath=/tmp/nonexistent\nisIsoImage=true",
                      "test.bundle", 0), E_OPTICAL_DRIVE_BUSY);
}

/**
 * @tc.name: Erase_007
 * @tc.desc: Eject failure after successful erase returns E_ERASE_FAILED.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Erase_007, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Erase_007 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-30-7"));
    VolumeExternal vol = MakeUdfVolume("vol-30-7", "disk-30-7", "uuid-er-7");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Erase(_)).WillOnce(Return(0));
    EXPECT_CALL(sdAdapter, Eject(_)).WillOnce(Return(-1));
    EXPECT_EQ(dm.Erase("vol-30-7", "com.ohos.test", 100), E_ERASE_FAILED);
    GTEST_LOG_(INFO) << "Erase_007 End";
}

/**
 * @tc.name: Burn_009
 * @tc.desc: Daemon burn returns E_BURN_NOSPC propagates through Burn.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_009, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_009 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-40-9"));
    VolumeExternal vol = MakeUdfVolume("vol-40-9", "disk-40-9", "uuid-bn-9");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(E_BURN_NOSPC));
    EXPECT_EQ(dm.Burn("vol-40-9", "fsType=iso9660\nburnPath=/data/burn\ndao",
                      "test.bundle", 0), E_BURN_NOSPC);
    GTEST_LOG_(INFO) << "Burn_009 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_008
 * @tc.desc: Non-existent diskId in CheckBurnOptionsValid returns E_OK with iso9660.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_008, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_008 Start";
    auto &dm = DiskManager::GetInstance();
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-8-nonexistent";
    prepResult.fsType = "iso9660";
    prepResult.blockVolId = "vol-60-8";
    std::string burnOptions = "fsType=iso9660\nburnPath=/tmp/test";
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_OK);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_008 End";
}

/**
 * @tc.name: CheckBurnOptionsValid_009
 * @tc.desc: Line without '=' delimiter is skipped in CheckBurnOptionsValid, returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, CheckBurnOptionsValid_009, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_009 Start";
    auto &dm = DiskManager::GetInstance();
    Disk disk = MakeCdDisk("disk-60-9");
    disk.SetCdromState(CdromState::EMPTY_DISC);
    dm.OnDiskCreated(disk);
    BurnPrepareResult prepResult;
    prepResult.diskId = "disk-60-9";
    prepResult.fsType = "iso9660";
    prepResult.blockVolId = "vol-60-9";
    std::string burnOptions = "noequals\nfsType=iso9660\nburnPath=/tmp/test";
    EXPECT_EQ(dm.CheckBurnOptionsValid(prepResult, burnOptions), E_OK);
    GTEST_LOG_(INFO) << "CheckBurnOptionsValid_009 End";
}

/**
 * @tc.name: Burn_PrepareBurn_NonOddFsType_001
 * @tc.desc: PrepareBurn returns E_NOT_SUPPORT for non-ODD fsType.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_PrepareBurn_NonOddFsType_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_PrepareBurn_NonOddFsType_001 Start";
    auto &dm = DiskManager::GetInstance();
    Disk usbDisk("disk-41-1", SIZE, "/dev/block/disk-41-1", USB_FLAG);
    dm.OnDiskCreated(usbDisk);
    VolumeExternal vol = MakeUsbVolume("vol-41-1", "disk-41-1", "uuid-bn-1", UNMOUNTED, VFAT);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Burn("vol-41-1", "fsType=udf\nburnPath=/tmp/test\n", "testBundle", 100), E_NOT_SUPPORT);
    GTEST_LOG_(INFO) << "Burn_PrepareBurn_NonOddFsType_001 End";
}

/**
 * @tc.name: Burn_PrepareBurn_EmptyBurnOptions_001
 * @tc.desc: PrepareBurn returns E_PARAMS_INVALID for empty burnOptions.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_PrepareBurn_EmptyBurnOptions_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_PrepareBurn_EmptyBurnOptions_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-41-2"));
    VolumeExternal vol = MakeUdfVolume("vol-41-2", "disk-41-2", "uuid-bn-2");
    vol.SetState(UNMOUNTED);
    dm.OnVolumeCreated(vol);
    EXPECT_EQ(dm.Burn("vol-41-2", "", "testBundle", 100), E_PARAMS_INVALID);
    GTEST_LOG_(INFO) << "Burn_PrepareBurn_EmptyBurnOptions_001 End";
}

/**
 * @tc.name: Burn_PrepareBurn_MountedUnmountSuccess_001
 * @tc.desc: MOUNTED volume unmount succeeds before burn returns E_OK.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_PrepareBurn_MountedUnmountSuccess_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_PrepareBurn_MountedUnmountSuccess_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-41-3"));
    VolumeExternal vol = MakeUdfVolume("vol-41-3", "disk-41-3", "uuid-bn-3");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(0));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).WillOnce(Return(0));
    std::string opts = "fsType=iso9660\nburnPath=/data/burn\ndao";
    EXPECT_EQ(dm.Burn("vol-41-3", opts, "testBundle", 100), DiskManagerErrNo::E_OK);
    GTEST_LOG_(INFO) << "Burn_PrepareBurn_MountedUnmountSuccess_001 End";
}

/**
 * @tc.name: Burn_PrepareBurn_MountedUnmountFail_001
 * @tc.desc: MOUNTED volume unmount fails returns E_VOL_UMOUNT_ERR.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskManagerTest, Burn_PrepareBurn_MountedUnmountFail_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "Burn_PrepareBurn_MountedUnmountFail_001 Start";
    auto &dm = DiskManager::GetInstance();
    dm.OnDiskCreated(MakeCdDisk("disk-41-4"));
    VolumeExternal vol = MakeUdfVolume("vol-41-4", "disk-41-4", "uuid-bn-4");
    dm.OnVolumeCreated(vol);
    auto &sdAdapter = MockStorageDaemonAdapter::GetInstance();
    EXPECT_CALL(sdAdapter, Unmount(_, _, _)).WillOnce(Return(E_DAEMON_IPC_FAILED));
    EXPECT_CALL(sdAdapter, Burn(_, _, _)).Times(0);
    EXPECT_EQ(dm.Burn("vol-41-4", "fsType=iso9660\nburnPath=/tmp/test\nisIsoImage=true",
                      "testBundle", 100), E_VOL_UMOUNT_ERR);
    GTEST_LOG_(INFO) << "Burn_PrepareBurn_MountedUnmountFail_001 End";
}
} // namespace DiskManager
} // namespace OHOS