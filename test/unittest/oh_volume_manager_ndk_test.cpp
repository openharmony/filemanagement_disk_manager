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

#include <gtest/gtest.h>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <future>
#include <string>
#include <vector>

#include "oh_volume_manager.h"
#include "disk.h"
#include "disk_manager_client.h"
#include "disk_manager_errno.h"
#include "disk_manager_hilog.h"
#include "disk_manager_napi_errno.h"
#include "disk_manager_utils.h"
#include "securec.h"
#include "volume_external.h"
#include "nlohmann/json.hpp"
#include "volume_manager_error_code.h"
#include "oh_volume_manager.cpp"

#include <gtest/gtest.h>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <future>
#include <string>
#include <thread>
#include <vector>

using namespace testing::ext;
using namespace OHOS::DiskManager;

namespace {

class VolumeManagerNdkTest : public testing::Test {
public:
    static void SetUpTestCase(void) {}
    static void TearDownTestCase(void) {}
    void SetUp() {}
    void TearDown() {}
};

HWTEST_F(VolumeManagerNdkTest, Convert2NdkErrNum_001, TestSize.Level1)
{
    EXPECT_EQ(Convert2NdkErrNum(E_OK), VOLUME_MANAGER_OK);
    EXPECT_EQ(Convert2NdkErrNum(E_PERMISSION_DENIED), VOLUME_MANAGER_PERMISSION_DENIED);
    EXPECT_EQ(Convert2NdkErrNum(E_SYS_APP_PERMISSION_DENIED), VOLUME_MANAGER_PERMISSION_DENIED);
    EXPECT_EQ(Convert2NdkErrNum(E_PARAMS_INVALID), VOLUME_MANAGER_INVALID_INPUT);
    EXPECT_EQ(Convert2NdkErrNum(E_NON_EXIST), VOLUME_MANAGER_NO_SUCH_OBJECT);
    EXPECT_EQ(Convert2NdkErrNum(E_NOT_SUPPORT), VOLUME_MANAGER_NOT_SUPPORTED);
    EXPECT_EQ(Convert2NdkErrNum(E_VOL_STATE), VOLUME_MANAGER_INCORRECT_STATE);
    EXPECT_EQ(Convert2NdkErrNum(E_SA_IS_NULLPTR), VOLUME_MANAGER_IPC_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_REMOTE_IS_NULLPTR), VOLUME_MANAGER_IPC_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_SERVICE_IS_NULLPTR), VOLUME_MANAGER_IPC_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_DEATH_RECIPIENT_IS_NULLPTR), VOLUME_MANAGER_IPC_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_EMPTY_DISC), VOLUME_MANAGER_EMPTY_DISC);
    EXPECT_EQ(Convert2NdkErrNum(E_ERASE_FAILED), VOLUME_MANAGER_ERASE_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_BURN_FAILED), VOLUME_MANAGER_BURN_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_FILE_TOO_LARGE), VOLUME_MANAGER_FILE_TOO_LARGE);
    EXPECT_EQ(Convert2NdkErrNum(E_BURN_NOSPC), VOLUME_MANAGER_INSUFFICIENT_SPACE);
    EXPECT_EQ(Convert2NdkErrNum(E_DISK_PHY_INFO_UNKNOWN), VOLUME_MANAGER_UNKNOWN_ERROR);
    EXPECT_EQ(Convert2NdkErrNum(99999), VOLUME_MANAGER_UNKNOWN_ERROR);
    EXPECT_EQ(Convert2NdkErrNum(-1), VOLUME_MANAGER_UNKNOWN_ERROR);
}

HWTEST_F(VolumeManagerNdkTest, StrDupUnsafe_001, TestSize.Level1)
{
    char *dup = StrDupUnsafe("hello");
    ASSERT_NE(dup, nullptr);
    EXPECT_STREQ(dup, "hello");
    free(dup);
    char *empty = StrDupUnsafe("");
    ASSERT_NE(empty, nullptr);
    EXPECT_EQ(empty[0], '\0');
    free(empty);
}

HWTEST_F(VolumeManagerNdkTest, MapDiskType_001, TestSize.Level1)
{
    EXPECT_EQ(MapDiskType(1), VOLUME_MANAGER_SD_CARD);
    EXPECT_EQ(MapDiskType(2), VOLUME_MANAGER_USB_FLASH);
    EXPECT_EQ(MapDiskType(3), VOLUME_MANAGER_CD_DVD_BD);
    EXPECT_EQ(MapDiskType(4), VOLUME_MANAGER_UNKNOWN_DISK_TYPE);
    EXPECT_EQ(MapDiskType(255), VOLUME_MANAGER_UNKNOWN_DISK_TYPE);
    EXPECT_EQ(MapDiskType(-1), VOLUME_MANAGER_UNKNOWN_DISK_TYPE);
}

HWTEST_F(VolumeManagerNdkTest, MapVolumeState_001, TestSize.Level1)
{
    EXPECT_EQ(MapVolumeState(0), VOLUME_MANAGER_UNMOUNTED);
    EXPECT_EQ(MapVolumeState(1), VOLUME_MANAGER_CHECKING);
    EXPECT_EQ(MapVolumeState(2), VOLUME_MANAGER_MOUNTED);
    EXPECT_EQ(MapVolumeState(3), VOLUME_MANAGER_EJECTING);
    EXPECT_EQ(MapVolumeState(4), VOLUME_MANAGER_BUSY);
    EXPECT_EQ(MapVolumeState(99), VOLUME_MANAGER_UNMOUNTED);
}

HWTEST_F(VolumeManagerNdkTest, AssembleOpticalDriveInfo_001, TestSize.Level1)
{
    EXPECT_EQ(AssembleOpticalDriveInfo(""), "");
    EXPECT_EQ(AssembleOpticalDriveInfo("not json"), "");
    EXPECT_EQ(AssembleOpticalDriveInfo("[]"), "");
    EXPECT_EQ(AssembleOpticalDriveInfo(R"({"other":"data"})"), "");
    EXPECT_EQ(AssembleOpticalDriveInfo(R"({"ODD_INFO":"not_object"})"), "");
    EXPECT_EQ(AssembleOpticalDriveInfo(R"({"ODD_INFO":123})"), "");

    std::string result = AssembleOpticalDriveInfo(
        R"({"ODD_INFO":{"MAX_WRITE_SPEED":"64X","DRIVE_TYPE":"external"}})");
    EXPECT_NE(result.find("MaxBurnSpeed"), std::string::npos);
    EXPECT_NE(result.find("64X"), std::string::npos);
    EXPECT_NE(result.find("DriveType"), std::string::npos);
    EXPECT_NE(result.find("external"), std::string::npos);

    EXPECT_NE(AssembleOpticalDriveInfo(R"({"ODD_INFO":{"ODD_DRIVER_TYPE":"usb-storage"}})").find("external"),
              std::string::npos);
    EXPECT_NE(AssembleOpticalDriveInfo(R"({"ODD_INFO":{"ODD_DRIVER_TYPE":"AHCI"}})").find("internal"),
              std::string::npos);
    std::string unknownDriver = AssembleOpticalDriveInfo(R"({"ODD_INFO":{"ODD_DRIVER_TYPE":"unknown"}})");
    EXPECT_EQ(unknownDriver.find("external"), std::string::npos);
    EXPECT_EQ(unknownDriver.find("internal"), std::string::npos);
    EXPECT_EQ(AssembleOpticalDriveInfo(R"({"ODD_INFO":{}})"), "null");

    EXPECT_EQ(AssembleOpticalDriveInfo(R"({"ODD_INFO":{"MAX_WRITE_SPEED":123}})").find("MaxBurnSpeed"),
              std::string::npos);
    EXPECT_EQ(AssembleOpticalDriveInfo(R"({"ODD_INFO":{"DRIVE_TYPE":123}})").find("DriveType"),
              std::string::npos);
    EXPECT_EQ(AssembleOpticalDriveInfo(R"({"ODD_INFO":{"ODD_DRIVER_TYPE":123}})").find("external"),
              std::string::npos);

    std::string onlyDriver = AssembleOpticalDriveInfo(R"({"ODD_INFO":{"ODD_DRIVER_TYPE":"usb-storage"}})");
    EXPECT_EQ(onlyDriver.find("MaxBurnSpeed"), std::string::npos);
}

HWTEST_F(VolumeManagerNdkTest, AssembleOpticalDiscInfo_001, TestSize.Level1)
{
    EXPECT_EQ(AssembleOpticalDiscInfo(""), "");
    EXPECT_EQ(AssembleOpticalDiscInfo("not json"), "");
    EXPECT_EQ(AssembleOpticalDiscInfo("[]"), "");
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"other":"data"})"), "");
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":"not_object"})"), "");
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":42})"), "");

    std::string r1 = AssembleOpticalDiscInfo(R"({"ODD_INFO":{"DISC_TYPE":"CD-R"}})");
    EXPECT_NE(r1.find("DiscType"), std::string::npos);
    EXPECT_NE(r1.find("CD-R"), std::string::npos);
    EXPECT_NE(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"SPEED_INFO":["8","16"]}})").find("8x"),
              std::string::npos);
    EXPECT_NE(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"DISC_STATE":1}})").find("true"), std::string::npos);
    EXPECT_NE(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"DISC_STATE":2}})").find("false"), std::string::npos);
    EXPECT_NE(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"UDF_REV":"udf2.01"}})").find("udf2.01"),
              std::string::npos);
}

HWTEST_F(VolumeManagerNdkTest, AssembleOpticalDiscInfo_002, TestSize.Level1)
{
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"DISC_TYPE":123}})").find("DiscType"),
              std::string::npos);
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"SPEED_INFO":"not_array"}})").find("SupportSpeed"),
              std::string::npos);
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"DISC_STATE":"not_int"}})").find("IsEmptyDisc"),
              std::string::npos);
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"UDF_REV":123}})").find("FsVersion"),
              std::string::npos);
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":{}})").find("DiscCloseStatus"), std::string::npos);
}

HWTEST_F(VolumeManagerNdkTest, AssembleOpticalDiscInfo_003, TestSize.Level1)
{
    std::string r10 = AssembleOpticalDiscInfo(R"({"ODD_INFO":{"DISC_CLOSE_STATUS":2}})");
    EXPECT_NE(r10.find("DiscCloseStatus"), std::string::npos);
    EXPECT_NE(r10.find("2"), std::string::npos);
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"DISC_CLOSE_STATUS":"not_int"}})").find("DiscCloseStatus"),
              std::string::npos);

    std::string discOnly = AssembleOpticalDiscInfo(R"({"ODD_INFO":{"DISC_TYPE":"DVD-R"}})");
    EXPECT_EQ(discOnly.find("SupportSpeed"), std::string::npos);
    EXPECT_EQ(discOnly.find("IsEmptyDisc"), std::string::npos);
    EXPECT_EQ(discOnly.find("FsVersion"), std::string::npos);
    EXPECT_EQ(discOnly.find("DiscCloseStatus"), std::string::npos);
}

HWTEST_F(VolumeManagerNdkTest, FreeDiskFields_001, TestSize.Level1)
{
    VolumeManager_Disk disk = {};
    disk.diskId = strdup("disk-1");
    disk.volumeIdsCount = 2;
    disk.volumeIds = static_cast<const char **>(calloc(2, sizeof(char *)));
    disk.volumeIds[0] = strdup("vol-1");
    disk.volumeIds[1] = strdup("vol-2");
    disk.opticalDriveInfo = strdup("{}");
    FreeDiskFields(disk);
    EXPECT_EQ(disk.diskId, nullptr);
    EXPECT_EQ(disk.volumeIds, nullptr);
    EXPECT_EQ(disk.opticalDriveInfo, nullptr);

    VolumeManager_Disk disk2 = {};
    disk2.diskId = strdup("disk-2");
    disk2.volumeIds = nullptr;
    disk2.volumeIdsCount = 0;
    disk2.opticalDriveInfo = nullptr;
    FreeDiskFields(disk2);
    EXPECT_EQ(disk2.diskId, nullptr);

    VolumeManager_Disk disk3 = {};
    disk3.diskId = strdup("disk-3");
    disk3.volumeIds = nullptr;
    disk3.volumeIdsCount = 5;
    disk3.opticalDriveInfo = strdup("{}");
    FreeDiskFields(disk3);
    EXPECT_EQ(disk3.diskId, nullptr);
    EXPECT_EQ(disk3.opticalDriveInfo, nullptr);
}

HWTEST_F(VolumeManagerNdkTest, FillDiskVolumeIds_001, TestSize.Level1)
{
    VolumeManager_Disk disk1 = {};
    std::vector<std::string> empty;
    FillDiskVolumeIds(disk1, empty);
    EXPECT_EQ(disk1.volumeIdsCount, 0);

    VolumeManager_Disk disk2 = {};
    std::vector<std::string> ids = {"vol-1", "vol-2", "vol-3"};
    FillDiskVolumeIds(disk2, ids);
    EXPECT_EQ(disk2.volumeIdsCount, 3);
    ASSERT_NE(disk2.volumeIds, nullptr);
    EXPECT_STREQ(disk2.volumeIds[0], "vol-1");
    EXPECT_STREQ(disk2.volumeIds[2], "vol-3");
    FreeDiskFields(disk2);
}

HWTEST_F(VolumeManagerNdkTest, FillDiskInfo_001, TestSize.Level1)
{
    VolumeManager_Disk disk1 = {};
    Disk srcCd("disk-9-1", 1024, "/dev/block/disk-9-1", 3);
    srcCd.SetExtraInfo(R"({"ODD_INFO":{"MAX_WRITE_SPEED":"48X","DRIVE_TYPE":"internal"}})");
    FillDiskInfo(disk1, srcCd);
    EXPECT_STREQ(disk1.diskId, "disk-9-1");
    EXPECT_EQ(disk1.type, VOLUME_MANAGER_CD_DVD_BD);
    ASSERT_NE(disk1.opticalDriveInfo, nullptr);
    FreeDiskFields(disk1);

    VolumeManager_Disk disk2 = {};
    Disk srcUsb("disk-8-1", 1024, "/dev/block/disk-8-1", 2);
    FillDiskInfo(disk2, srcUsb);
    EXPECT_STREQ(disk2.diskId, "disk-8-1");
    EXPECT_EQ(disk2.type, VOLUME_MANAGER_USB_FLASH);
    EXPECT_EQ(disk2.opticalDriveInfo, nullptr);
    FreeDiskFields(disk2);
}

HWTEST_F(VolumeManagerNdkTest, FreeVolumeFields_001, TestSize.Level1)
{
    VolumeManager_Volume vol1 = {};
    vol1.volumeId = strdup("vol-1");
    vol1.diskId = strdup("disk-1");
    vol1.description = strdup("test");
    vol1.fsType = strdup("udf");
    vol1.path = strdup("/mnt/test");
    vol1.opticalDiscInfo = strdup("{}");
    FreeVolumeFields(vol1);
    EXPECT_EQ(vol1.volumeId, nullptr);
    EXPECT_EQ(vol1.diskId, nullptr);
    EXPECT_EQ(vol1.description, nullptr);
    EXPECT_EQ(vol1.fsType, nullptr);
    EXPECT_EQ(vol1.path, nullptr);
    EXPECT_EQ(vol1.opticalDiscInfo, nullptr);

    VolumeManager_Volume vol2 = {};
    FreeVolumeFields(vol2);
    EXPECT_EQ(vol2.volumeId, nullptr);
}

HWTEST_F(VolumeManagerNdkTest, GetAllDisks_001, TestSize.Level1)
{
    EXPECT_EQ(OH_VolumeManager_GetAllDisks(nullptr, nullptr), VOLUME_MANAGER_INVALID_ARG);
    size_t count = 0;
    EXPECT_EQ(OH_VolumeManager_GetAllDisks(nullptr, &count), VOLUME_MANAGER_INVALID_ARG);
    VolumeManager_Disk *disk = nullptr;
    EXPECT_EQ(OH_VolumeManager_GetAllDisks(&disk, nullptr), VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, GetAllDisks_002, TestSize.Level1)
{
    VolumeManager_Disk *disk = reinterpret_cast<VolumeManager_Disk *>(0xDEAD);
    size_t count = 999;
    auto ret = OH_VolumeManager_GetAllDisks(&disk, &count);
    EXPECT_TRUE(ret == VOLUME_MANAGER_OK || ret == VOLUME_MANAGER_IPC_FAILED ||
                ret == VOLUME_MANAGER_PERMISSION_DENIED || ret == VOLUME_MANAGER_UNKNOWN_ERROR);
    if (ret != VOLUME_MANAGER_OK) {
        EXPECT_EQ(disk, nullptr);
        EXPECT_EQ(count, 0);
    }
    if (disk != nullptr) {
        OH_VolumeManager_FreeDisks(disk, count);
        disk = nullptr;
    }
    EXPECT_EQ(disk, nullptr);
}

HWTEST_F(VolumeManagerNdkTest, GetAllVolumes_001, TestSize.Level1)
{
    EXPECT_EQ(OH_VolumeManager_GetAllVolumes(nullptr, nullptr), VOLUME_MANAGER_INVALID_ARG);
    size_t count = 0;
    EXPECT_EQ(OH_VolumeManager_GetAllVolumes(nullptr, &count), VOLUME_MANAGER_INVALID_ARG);
    VolumeManager_Volume *volume = nullptr;
    EXPECT_EQ(OH_VolumeManager_GetAllVolumes(&volume, nullptr), VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, GetAllVolumes_002, TestSize.Level1)
{
    VolumeManager_Volume *volume = reinterpret_cast<VolumeManager_Volume *>(0xDEAD);
    size_t count = 999;
    auto ret = OH_VolumeManager_GetAllVolumes(&volume, &count);
    EXPECT_TRUE(ret == VOLUME_MANAGER_OK || ret == VOLUME_MANAGER_IPC_FAILED ||
                ret == VOLUME_MANAGER_PERMISSION_DENIED || ret == VOLUME_MANAGER_UNKNOWN_ERROR);
    if (ret != VOLUME_MANAGER_OK) {
        EXPECT_EQ(volume, nullptr);
        EXPECT_EQ(count, 0);
    }
    if (volume != nullptr) {
        OH_VolumeManager_FreeVolumes(volume, count);
        volume = nullptr;
    }
    EXPECT_EQ(volume, nullptr);
}

HWTEST_F(VolumeManagerNdkTest, FreeDisks_001, TestSize.Level1)
{
    OH_VolumeManager_FreeDisks(nullptr, 0);

    VolumeManager_Disk *emptyDisk = static_cast<VolumeManager_Disk *>(calloc(1, sizeof(VolumeManager_Disk)));
    ASSERT_NE(emptyDisk, nullptr);
    OH_VolumeManager_FreeDisks(emptyDisk, 0);

    VolumeManager_Disk *disk1 = static_cast<VolumeManager_Disk *>(calloc(1, sizeof(VolumeManager_Disk)));
    ASSERT_NE(disk1, nullptr);
    disk1->diskId = strdup("disk-1");
    disk1->volumeIdsCount = 1;
    disk1->volumeIds = static_cast<const char **>(calloc(1, sizeof(char *)));
    disk1->volumeIds[0] = strdup("vol-1");
    disk1->opticalDriveInfo = strdup("{}");
    OH_VolumeManager_FreeDisks(disk1, 1);

    VolumeManager_Disk *disk2 = static_cast<VolumeManager_Disk *>(calloc(1, sizeof(VolumeManager_Disk)));
    ASSERT_NE(disk2, nullptr);
    disk2->diskId = strdup("disk-2");
    disk2->volumeIds = nullptr;
    disk2->opticalDriveInfo = nullptr;
    OH_VolumeManager_FreeDisks(disk2, 1);

    VolumeManager_Disk *disk3 = static_cast<VolumeManager_Disk *>(calloc(2, sizeof(VolumeManager_Disk)));
    ASSERT_NE(disk3, nullptr);
    disk3[0].diskId = strdup("a");
    disk3[1].diskId = strdup("b");
    disk3[1].opticalDriveInfo = strdup("{}");
    OH_VolumeManager_FreeDisks(disk3, 2);
}

HWTEST_F(VolumeManagerNdkTest, FreeVolumes_001, TestSize.Level1)
{
    OH_VolumeManager_FreeVolumes(nullptr, 0);

    VolumeManager_Volume *emptyVol = static_cast<VolumeManager_Volume *>(calloc(1, sizeof(VolumeManager_Volume)));
    ASSERT_NE(emptyVol, nullptr);
    OH_VolumeManager_FreeVolumes(emptyVol, 0);

    VolumeManager_Volume *vol1 = static_cast<VolumeManager_Volume *>(calloc(1, sizeof(VolumeManager_Volume)));
    ASSERT_NE(vol1, nullptr);
    vol1->volumeId = strdup("vol-1");
    vol1->diskId = strdup("disk-1");
    vol1->description = strdup("test");
    vol1->fsType = strdup("udf");
    vol1->path = strdup("/mnt");
    vol1->opticalDiscInfo = strdup("{}");
    OH_VolumeManager_FreeVolumes(vol1, 1);

    VolumeManager_Volume *vol2 = static_cast<VolumeManager_Volume *>(calloc(1, sizeof(VolumeManager_Volume)));
    ASSERT_NE(vol2, nullptr);
    OH_VolumeManager_FreeVolumes(vol2, 1);

    VolumeManager_Volume *vol3 = static_cast<VolumeManager_Volume *>(calloc(2, sizeof(VolumeManager_Volume)));
    ASSERT_NE(vol3, nullptr);
    vol3[0].volumeId = strdup("a");
    vol3[1].volumeId = strdup("b");
    vol3[1].opticalDiscInfo = strdup("{}");
    OH_VolumeManager_FreeVolumes(vol3, 2);
}

HWTEST_F(VolumeManagerNdkTest, RoundTrip_001, TestSize.Level1)
{
    VolumeManager_Disk *disk = nullptr;
    size_t count = 0;
    auto ret = OH_VolumeManager_GetAllDisks(&disk, &count);
    if (ret == VOLUME_MANAGER_OK && disk != nullptr && count > 0) {
        OH_VolumeManager_FreeDisks(disk, count);
        disk = nullptr;
    }
    if (ret != VOLUME_MANAGER_OK) {
        EXPECT_EQ(disk, nullptr);
    }

    VolumeManager_Volume *volume = nullptr;
    size_t vcount = 0;
    auto vret = OH_VolumeManager_GetAllVolumes(&volume, &vcount);
    if (vret == VOLUME_MANAGER_OK && volume != nullptr && vcount > 0) {
        OH_VolumeManager_FreeVolumes(volume, vcount);
        volume = nullptr;
    }
    if (vret != VOLUME_MANAGER_OK) {
        EXPECT_EQ(volume, nullptr);
    }
}

#ifdef PC_CAPABILITY_ENABLE
HWTEST_F(VolumeManagerNdkTest, ComputeVerifyProgress_001, TestSize.Level1)
{
    BurnProgressState state;
    state.verifyDurationMs = 10000;
    auto now = std::chrono::steady_clock::now();
    uint32_t result = ComputeVerifyProgress(state, now);
    EXPECT_TRUE(state.verifying);
    EXPECT_EQ(state.displayed, 0u);
    EXPECT_EQ(result, 0u);
}

HWTEST_F(VolumeManagerNdkTest, ComputeVerifyProgress_002, TestSize.Level1)
{
    BurnProgressState state;
    state.verifying = true;
    state.verifyDurationMs = 10000;
    auto now = std::chrono::steady_clock::now();
    state.verifyStart = now - std::chrono::milliseconds(5000);
    uint32_t result = ComputeVerifyProgress(state, now);
    EXPECT_EQ(result, 49u);
}

HWTEST_F(VolumeManagerNdkTest, ComputeVerifyProgress_003, TestSize.Level1)
{
    BurnProgressState state;
    state.verifying = true;
    state.verifyDurationMs = 10000;
    auto now = std::chrono::steady_clock::now();
    state.verifyStart = now - std::chrono::milliseconds(10000);
    uint32_t result = ComputeVerifyProgress(state, now);
    EXPECT_EQ(result, 99u);
}

HWTEST_F(VolumeManagerNdkTest, ComputeVerifyProgress_004, TestSize.Level1)
{
    BurnProgressState state;
    state.verifyDurationMs = 0;
    auto now = std::chrono::steady_clock::now();
    uint32_t result = ComputeVerifyProgress(state, now);
    EXPECT_EQ(result, 99u);
}

HWTEST_F(VolumeManagerNdkTest, ComputeVerifyProgress_005, TestSize.Level1)
{
    BurnProgressState state;
    state.verifying = true;
    state.verifyDurationMs = 10000;
    auto now = std::chrono::steady_clock::now();
    state.verifyStart = now - std::chrono::milliseconds(10000);
    uint32_t result1 = ComputeVerifyProgress(state, now);
    EXPECT_EQ(result1, 99u);
    state.verifyStart = now;
    uint32_t result2 = ComputeVerifyProgress(state, now);
    EXPECT_EQ(result2, 99u);
    EXPECT_GE(state.displayed, result1);
}
#endif // PC_CAPABILITY_ENABLE

#ifdef PC_CAPABILITY_ENABLE
static bool g_callbackCalled = false;
void PollTestCallback(uint32_t progress)
{
    g_callbackCalled = true;
}

HWTEST_F(VolumeManagerNdkTest, PollBurnProgress_001, TestSize.Level1)
{
    std::promise<int32_t> promise;
    promise.set_value(0);
    std::future<int32_t> future = promise.get_future();
    BurnProgressState progress;
    uint32_t lastReportedProgress = 0;
    PollBurnProgress(future, "vol-poll-001", progress, lastReportedProgress,
        [](uint32_t) {});
    EXPECT_EQ(future.get(), 0);
}

HWTEST_F(VolumeManagerNdkTest, PollBurnProgress_002, TestSize.Level1)
{
    BurnProgressState state;
    state.phases = DVD_BURN_PHASES;
    state.phaseCount = sizeof(DVD_BURN_PHASES) / sizeof(DVD_BURN_PHASES[0]);
    state.phaseStart = std::chrono::steady_clock::now();
    state.verifyEnabled = true;
    state.verifyDurationMs = 10000;
    auto now = std::chrono::steady_clock::now();
    uint32_t result = ComputeBurnProgress(state, BURN_RAW_VERIFY_STAGE, now);
    EXPECT_TRUE(state.verifying);
    EXPECT_LE(result, 99u);
}

HWTEST_F(VolumeManagerNdkTest, QueryRawProgress_001, TestSize.Level1)
{
    bool logged = false;
    int32_t result = QueryRawProgress("vol-nonexistent", logged);
    EXPECT_EQ(result, -1);
    EXPECT_TRUE(logged);
    int32_t result2 = QueryRawProgress("vol-nonexistent", logged);
    EXPECT_EQ(result2, -1);
    EXPECT_TRUE(logged);
}

HWTEST_F(VolumeManagerNdkTest, PollBurnProgress_Verifying, TestSize.Level1)
{
    std::promise<int32_t> promise;
    auto future = promise.get_future();
    std::thread t([&promise]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        promise.set_value(0);
    });
    BurnProgressState progress;
    progress.verifying = true;
    progress.verifyStart = std::chrono::steady_clock::now();
    progress.verifyDurationMs = 10000;
    progress.displayed = 0;
    uint32_t lastReportedProgress = 0;
    g_callbackCalled = false;
    PollBurnProgress(future, "vol-verify", progress, lastReportedProgress, PollTestCallback);
    EXPECT_TRUE(g_callbackCalled);
    t.join();
}

HWTEST_F(VolumeManagerNdkTest, PollBurnProgress_QueryFail, TestSize.Level1)
{
    std::promise<int32_t> promise;
    auto future = promise.get_future();
    std::thread t([&promise]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(1200));
        promise.set_value(0);
    });
    BurnProgressState progress;
    BurnPhase phases[] = {{BurnPhaseKind::FAKE, 100, 1000}};
    progress.phases = phases;
    progress.phaseCount = 1;
    progress.phaseStart = std::chrono::steady_clock::now();
    uint32_t lastReportedProgress = 0;
    g_callbackCalled = false;
    PollBurnProgress(future, "vol-queryfail", progress, lastReportedProgress, PollTestCallback);
    EXPECT_TRUE(g_callbackCalled);
    t.join();
}
#endif // PC_CAPABILITY_ENABLE

} // namespace
