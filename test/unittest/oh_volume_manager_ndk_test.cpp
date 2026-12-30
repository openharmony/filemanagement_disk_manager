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
    EXPECT_EQ(Convert2NdkErrNum(E_OK), OH_VOLUME_MANAGER_OK);
    EXPECT_EQ(Convert2NdkErrNum(E_PERMISSION_DENIED), OH_VOLUME_MANAGER_PERMISSION_DENIED);
    EXPECT_EQ(Convert2NdkErrNum(E_PARAMS_INVALID), OH_VOLUME_MANAGER_INVALID_INPUT);
    EXPECT_EQ(Convert2NdkErrNum(E_NOT_SUPPORT), OH_VOLUME_MANAGER_NOT_SUPPORTED);
    EXPECT_EQ(Convert2NdkErrNum(OHOS::E_VOL_UMOUNT_ERR), OH_VOLUME_MANAGER_BURN_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_SA_IS_NULLPTR), OH_VOLUME_MANAGER_IPC_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_REMOTE_IS_NULLPTR), OH_VOLUME_MANAGER_IPC_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_SERVICE_IS_NULLPTR), OH_VOLUME_MANAGER_IPC_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_ERASE_FAILED), OH_VOLUME_MANAGER_ERASE_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_DISC_TYPE_NOT_SUPPORTED), OH_VOLUME_MANAGER_UNSUPPORTED_DISC_TYPE);
    EXPECT_EQ(Convert2NdkErrNum(E_DISC_CLOSE_NOT_SUPPORTED), OH_VOLUME_MANAGER_DISC_CLOSE_NOT_SUPPORTED);
    EXPECT_EQ(Convert2NdkErrNum(E_INCREMENTAL_BURN_NOT_SUPPORTED),
              OH_VOLUME_MANAGER_INCREMENTAL_BURN_NOT_SUPPORTED);
    EXPECT_EQ(Convert2NdkErrNum(E_OPTICAL_DRIVE_BUSY), OH_VOLUME_MANAGER_OPTICAL_DRIVE_BUSY);
    EXPECT_EQ(Convert2NdkErrNum(E_BURN_FAILED), OH_VOLUME_MANAGER_BURN_FAILED);
    EXPECT_EQ(Convert2NdkErrNum(E_FILE_TOO_LARGE), OH_VOLUME_MANAGER_FILE_TOO_LARGE);
    EXPECT_EQ(Convert2NdkErrNum(E_BURN_NOSPC), OH_VOLUME_MANAGER_INSUFFICIENT_SPACE);
    EXPECT_EQ(Convert2NdkErrNum(E_BURN_VERIFY_FAILED), OH_VOLUME_MANAGER_DATA_CONSISTENCY_VERIFY_FAILED);
    EXPECT_EQ(static_cast<int32_t>(Convert2NdkErrNum(99999)), 99999);
}

#ifdef PC_CAPABILITY_ENABLE
HWTEST_F(VolumeManagerNdkTest, BuildNdkBurnOptions_DirUri_001, TestSize.Level1)
{
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/a.iso");
    option.fsType = const_cast<char *>("iso9660");
    option.isIsoImage = true;
    std::string options = BuildNdkBurnOptions(option);
    EXPECT_NE(options.find("burnPath=file://com.demo/data/storage/el2/base/files/a.iso"), std::string::npos);
    EXPECT_NE(options.find("fsType=iso9660"), std::string::npos);
}

HWTEST_F(VolumeManagerNdkTest, Burn_EmptyDescription_001, TestSize.Level1)
{
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/a");
    option.fsType = const_cast<char *>("iso9660");
    option.burnSpeed = const_cast<char *>("4");
    option.description = const_cast<char *>("");
    auto err = OH_VolumeManager_Burn("vol-11-0", option, [](uint32_t) {});
    EXPECT_EQ(err, OH_VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, Burn_NullDescription_001, TestSize.Level1)
{
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/a");
    option.fsType = const_cast<char *>("iso9660");
    option.burnSpeed = const_cast<char *>("4");
    option.description = nullptr;
    auto err = OH_VolumeManager_Burn("vol-11-0", option, [](uint32_t) {});
    EXPECT_EQ(err, OH_VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, HasIsoImageSuffix_001, TestSize.Level1)
{
    EXPECT_TRUE(HasIsoImageSuffix("file://com.demo/data/a.iso"));
    EXPECT_FALSE(HasIsoImageSuffix("a"));
    EXPECT_FALSE(HasIsoImageSuffix("file://com.demo/data/a"));
    EXPECT_FALSE(HasIsoImageSuffix("file://com.demo/data/a.iso.bak"));
    EXPECT_FALSE(HasIsoImageSuffix("file://com.demo/data/a.ISO"));
}

static int g_burnCallbackCount = 0;
void CountBurnCallback(uint32_t)
{
    ++g_burnCallbackCount;
}

HWTEST_F(VolumeManagerNdkTest, Burn_IsoSuffixInvalid_001, TestSize.Level1)
{
    g_burnCallbackCount = 0;
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/dir");
    option.fsType = const_cast<char *>("iso9660");
    option.burnSpeed = const_cast<char *>("4");
    option.description = const_cast<char *>("test");
    option.isIsoImage = true;
    auto err = OH_VolumeManager_Burn("vol-11-0", option, CountBurnCallback);
    EXPECT_EQ(err, OH_VOLUME_MANAGER_INVALID_INPUT);
    EXPECT_EQ(static_cast<int32_t>(err), 13600010);
    EXPECT_EQ(g_burnCallbackCount, 0);
}

HWTEST_F(VolumeManagerNdkTest, Burn_NonIsoOptionReachesCallback_001, TestSize.Level1)
{
    g_burnCallbackCount = 0;
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/dir");
    option.fsType = const_cast<char *>("iso9660");
    option.burnSpeed = const_cast<char *>("4");
    option.description = const_cast<char *>("test");
    option.isIsoImage = false;
    (void)OH_VolumeManager_Burn("vol-99-99", option, CountBurnCallback);
    EXPECT_GT(g_burnCallbackCount, 0);
}

HWTEST_F(VolumeManagerNdkTest, Burn_IsoOptionReachesCallback_001, TestSize.Level1)
{
    g_burnCallbackCount = 0;
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/a.iso");
    option.fsType = const_cast<char *>("iso9660");
    option.burnSpeed = const_cast<char *>("4");
    option.description = const_cast<char *>("test");
    option.isIsoImage = true;
    (void)OH_VolumeManager_Burn("vol-99-99", option, CountBurnCallback);
    EXPECT_GT(g_burnCallbackCount, 0);
}

HWTEST_F(VolumeManagerNdkTest, Burn_NullVolumeIdOrCallback_001, TestSize.Level1)
{
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/a.iso");
    option.fsType = const_cast<char *>("iso9660");
    option.burnSpeed = const_cast<char *>("4");
    option.description = const_cast<char *>("test");
    option.isIsoImage = true;
    EXPECT_EQ(OH_VolumeManager_Burn(nullptr, option, CountBurnCallback), OH_VOLUME_MANAGER_INVALID_ARG);
    EXPECT_EQ(OH_VolumeManager_Burn("vol-11-0", option, nullptr), OH_VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, Burn_NullDirUri_001, TestSize.Level1)
{
    OH_VolumeManager_BurnOption option {};
    option.dirUri = nullptr;
    option.fsType = const_cast<char *>("udf");
    option.burnSpeed = const_cast<char *>("4");
    option.description = const_cast<char *>("test");
    auto err = OH_VolumeManager_Burn("vol-11-0", option, [](uint32_t) {});
    EXPECT_EQ(err, OH_VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, Burn_NullFsType_001, TestSize.Level1)
{
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/a");
    option.fsType = nullptr;
    option.burnSpeed = const_cast<char *>("4");
    option.description = const_cast<char *>("test");
    auto err = OH_VolumeManager_Burn("vol-11-0", option, [](uint32_t) {});
    EXPECT_EQ(err, OH_VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, Burn_NullBurnSpeed_001, TestSize.Level1)
{
    OH_VolumeManager_BurnOption option {};
    option.dirUri = const_cast<char *>("file://com.demo/data/storage/el2/base/files/a");
    option.fsType = const_cast<char *>("udf");
    option.burnSpeed = nullptr;
    option.description = const_cast<char *>("test");
    auto err = OH_VolumeManager_Burn("vol-11-0", option, [](uint32_t) {});
    EXPECT_EQ(err, OH_VOLUME_MANAGER_INVALID_ARG);
}
#endif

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
    EXPECT_EQ(MapDiskType(1), OH_VOLUME_MANAGER_SD_CARD);
    EXPECT_EQ(MapDiskType(2), OH_VOLUME_MANAGER_USB_FLASH);
    EXPECT_EQ(MapDiskType(3), OH_VOLUME_MANAGER_CD_DVD_BD);
    EXPECT_EQ(MapDiskType(4), OH_VOLUME_MANAGER_UNKNOWN_DISK_TYPE);
    EXPECT_EQ(MapDiskType(255), OH_VOLUME_MANAGER_UNKNOWN_DISK_TYPE);
    EXPECT_EQ(MapDiskType(-1), OH_VOLUME_MANAGER_UNKNOWN_DISK_TYPE);
}

HWTEST_F(VolumeManagerNdkTest, MapVolumeState_001, TestSize.Level1)
{
    EXPECT_EQ(MapVolumeState(0), OH_VOLUME_MANAGER_UNMOUNTED);
    EXPECT_EQ(MapVolumeState(1), OH_VOLUME_MANAGER_CHECKING);
    EXPECT_EQ(MapVolumeState(2), OH_VOLUME_MANAGER_MOUNTED);
    EXPECT_EQ(MapVolumeState(3), OH_VOLUME_MANAGER_EJECTING);
    EXPECT_EQ(MapVolumeState(4), OH_VOLUME_MANAGER_BUSY);
    EXPECT_EQ(MapVolumeState(99), OH_VOLUME_MANAGER_UNMOUNTED);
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
    EXPECT_NE(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"SPEED_INFO":["8","16"]}})").find("\"8\""),
              std::string::npos);
    EXPECT_EQ(AssembleOpticalDiscInfo(R"({"ODD_INFO":{"SPEED_INFO":["8","16"]}})").find("8x"),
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
    OH_VolumeManager_Disk disk = {};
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

    OH_VolumeManager_Disk disk2 = {};
    disk2.diskId = strdup("disk-2");
    disk2.volumeIds = nullptr;
    disk2.volumeIdsCount = 0;
    disk2.opticalDriveInfo = nullptr;
    FreeDiskFields(disk2);
    EXPECT_EQ(disk2.diskId, nullptr);

    OH_VolumeManager_Disk disk3 = {};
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
    OH_VolumeManager_Disk disk1 = {};
    std::vector<std::string> empty;
    FillDiskVolumeIds(disk1, empty);
    EXPECT_EQ(disk1.volumeIdsCount, 0);

    OH_VolumeManager_Disk disk2 = {};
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
    OH_VolumeManager_Disk disk1 = {};
    Disk srcCd("disk-9-1", 1024, "/dev/block/disk-9-1", 3);
    srcCd.SetExtraInfo(R"({"ODD_INFO":{"MAX_WRITE_SPEED":"48X","DRIVE_TYPE":"internal"}})");
    FillDiskInfo(disk1, srcCd);
    EXPECT_STREQ(disk1.diskId, "disk-9-1");
    EXPECT_EQ(disk1.type, OH_VOLUME_MANAGER_CD_DVD_BD);
    ASSERT_NE(disk1.opticalDriveInfo, nullptr);
    FreeDiskFields(disk1);

    OH_VolumeManager_Disk disk2 = {};
    Disk srcUsb("disk-8-1", 1024, "/dev/block/disk-8-1", 2);
    FillDiskInfo(disk2, srcUsb);
    EXPECT_STREQ(disk2.diskId, "disk-8-1");
    EXPECT_EQ(disk2.type, OH_VOLUME_MANAGER_USB_FLASH);
    EXPECT_EQ(disk2.opticalDriveInfo, nullptr);
    FreeDiskFields(disk2);
}

HWTEST_F(VolumeManagerNdkTest, FreeVolumeFields_001, TestSize.Level1)
{
    OH_VolumeManager_Volume vol1 = {};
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

    OH_VolumeManager_Volume vol2 = {};
    FreeVolumeFields(vol2);
    EXPECT_EQ(vol2.volumeId, nullptr);
}

HWTEST_F(VolumeManagerNdkTest, GetAllDisks_001, TestSize.Level1)
{
    EXPECT_EQ(OH_VolumeManager_GetAllDisks(nullptr, nullptr), OH_VOLUME_MANAGER_INVALID_ARG);
    uint32_t count = 0;
    EXPECT_EQ(OH_VolumeManager_GetAllDisks(nullptr, &count), OH_VOLUME_MANAGER_INVALID_ARG);
    OH_VolumeManager_Disk *disk = nullptr;
    EXPECT_EQ(OH_VolumeManager_GetAllDisks(&disk, nullptr), OH_VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, GetAllDisks_002, TestSize.Level1)
{
    OH_VolumeManager_Disk *disk = reinterpret_cast<OH_VolumeManager_Disk *>(0xDEAD);
    uint32_t count = 999;
    auto ret = OH_VolumeManager_GetAllDisks(&disk, &count);
    EXPECT_TRUE(ret == OH_VOLUME_MANAGER_OK || ret == OH_VOLUME_MANAGER_IPC_FAILED ||
                ret == OH_VOLUME_MANAGER_PERMISSION_DENIED);
    if (ret != OH_VOLUME_MANAGER_OK) {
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
    EXPECT_EQ(OH_VolumeManager_GetAllVolumes(nullptr, nullptr), OH_VOLUME_MANAGER_INVALID_ARG);
    uint32_t count = 0;
    EXPECT_EQ(OH_VolumeManager_GetAllVolumes(nullptr, &count), OH_VOLUME_MANAGER_INVALID_ARG);
    OH_VolumeManager_Volume *volume = nullptr;
    EXPECT_EQ(OH_VolumeManager_GetAllVolumes(&volume, nullptr), OH_VOLUME_MANAGER_INVALID_ARG);
}

HWTEST_F(VolumeManagerNdkTest, GetAllVolumes_002, TestSize.Level1)
{
    OH_VolumeManager_Volume *volume = reinterpret_cast<OH_VolumeManager_Volume *>(0xDEAD);
    uint32_t count = 999;
    auto ret = OH_VolumeManager_GetAllVolumes(&volume, &count);
    EXPECT_TRUE(ret == OH_VOLUME_MANAGER_OK || ret == OH_VOLUME_MANAGER_IPC_FAILED ||
                ret == OH_VOLUME_MANAGER_PERMISSION_DENIED);
    if (ret != OH_VOLUME_MANAGER_OK) {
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
    EXPECT_EQ(OH_VolumeManager_FreeDisks(nullptr, 0), OH_VOLUME_MANAGER_INVALID_ARG);

    OH_VolumeManager_Disk *emptyDisk =
        static_cast<OH_VolumeManager_Disk *>(calloc(1, sizeof(OH_VolumeManager_Disk)));
    ASSERT_NE(emptyDisk, nullptr);
    EXPECT_EQ(OH_VolumeManager_FreeDisks(emptyDisk, 0), OH_VOLUME_MANAGER_OK);

    OH_VolumeManager_Disk *disk1 =
        static_cast<OH_VolumeManager_Disk *>(calloc(1, sizeof(OH_VolumeManager_Disk)));
    ASSERT_NE(disk1, nullptr);
    disk1->diskId = strdup("disk-1");
    disk1->volumeIdsCount = 1;
    disk1->volumeIds = static_cast<const char **>(calloc(1, sizeof(char *)));
    disk1->volumeIds[0] = strdup("vol-1");
    disk1->opticalDriveInfo = strdup("{}");
    EXPECT_EQ(OH_VolumeManager_FreeDisks(disk1, 1), OH_VOLUME_MANAGER_OK);

    OH_VolumeManager_Disk *disk2 =
        static_cast<OH_VolumeManager_Disk *>(calloc(1, sizeof(OH_VolumeManager_Disk)));
    ASSERT_NE(disk2, nullptr);
    disk2->diskId = strdup("disk-2");
    disk2->volumeIds = nullptr;
    disk2->opticalDriveInfo = nullptr;
    EXPECT_EQ(OH_VolumeManager_FreeDisks(disk2, 1), OH_VOLUME_MANAGER_OK);

    OH_VolumeManager_Disk *disk3 =
        static_cast<OH_VolumeManager_Disk *>(calloc(2, sizeof(OH_VolumeManager_Disk)));
    ASSERT_NE(disk3, nullptr);
    disk3[0].diskId = strdup("a");
    disk3[1].diskId = strdup("b");
    disk3[1].opticalDriveInfo = strdup("{}");
    OH_VolumeManager_FreeDisks(disk3, 2);
}

HWTEST_F(VolumeManagerNdkTest, FreeVolumes_001, TestSize.Level1)
{
    EXPECT_EQ(OH_VolumeManager_FreeVolumes(nullptr, 0), OH_VOLUME_MANAGER_INVALID_ARG);

    OH_VolumeManager_Volume *emptyVol =
        static_cast<OH_VolumeManager_Volume *>(calloc(1, sizeof(OH_VolumeManager_Volume)));
    ASSERT_NE(emptyVol, nullptr);
    EXPECT_EQ(OH_VolumeManager_FreeVolumes(emptyVol, 0), OH_VOLUME_MANAGER_OK);

    OH_VolumeManager_Volume *vol1 =
        static_cast<OH_VolumeManager_Volume *>(calloc(1, sizeof(OH_VolumeManager_Volume)));
    ASSERT_NE(vol1, nullptr);
    vol1->volumeId = strdup("vol-1");
    vol1->diskId = strdup("disk-1");
    vol1->description = strdup("test");
    vol1->fsType = strdup("udf");
    vol1->path = strdup("/mnt");
    vol1->opticalDiscInfo = strdup("{}");
    EXPECT_EQ(OH_VolumeManager_FreeVolumes(vol1, 1), OH_VOLUME_MANAGER_OK);

    OH_VolumeManager_Volume *vol2 =
        static_cast<OH_VolumeManager_Volume *>(calloc(1, sizeof(OH_VolumeManager_Volume)));
    ASSERT_NE(vol2, nullptr);
    EXPECT_EQ(OH_VolumeManager_FreeVolumes(vol2, 1), OH_VOLUME_MANAGER_OK);

    OH_VolumeManager_Volume *vol3 =
        static_cast<OH_VolumeManager_Volume *>(calloc(2, sizeof(OH_VolumeManager_Volume)));
    ASSERT_NE(vol3, nullptr);
    vol3[0].volumeId = strdup("a");
    vol3[1].volumeId = strdup("b");
    vol3[1].opticalDiscInfo = strdup("{}");
    OH_VolumeManager_FreeVolumes(vol3, 2);
}

HWTEST_F(VolumeManagerNdkTest, RoundTrip_001, TestSize.Level1)
{
    OH_VolumeManager_Disk *disk = nullptr;
    uint32_t count = 0;
    auto ret = OH_VolumeManager_GetAllDisks(&disk, &count);
    if (ret == OH_VOLUME_MANAGER_OK && disk != nullptr && count > 0) {
        OH_VolumeManager_FreeDisks(disk, count);
        disk = nullptr;
    }
    if (ret != OH_VOLUME_MANAGER_OK) {
        EXPECT_EQ(disk, nullptr);
    }

    OH_VolumeManager_Volume *volume = nullptr;
    uint32_t vcount = 0;
    auto vret = OH_VolumeManager_GetAllVolumes(&volume, &vcount);
    if (vret == OH_VOLUME_MANAGER_OK && volume != nullptr && vcount > 0) {
        OH_VolumeManager_FreeVolumes(volume, vcount);
        volume = nullptr;
    }
    if (vret != OH_VOLUME_MANAGER_OK) {
        EXPECT_EQ(volume, nullptr);
    }
}

#ifdef PC_CAPABILITY_ENABLE
HWTEST_F(VolumeManagerNdkTest, ComputeVerifyProgress_001, TestSize.Level1)
{
    BurnProgressState state;
    state.verifyEnabled = true;
    state.verifyDurationMs = 10000;
    auto now = std::chrono::steady_clock::now();
    uint32_t result = ComputeVerifyProgress(state, now);
    EXPECT_TRUE(state.verifying);
    EXPECT_EQ(state.displayed, 90u);
    EXPECT_EQ(result, 90u);
}

HWTEST_F(VolumeManagerNdkTest, ComputeVerifyProgress_002, TestSize.Level1)
{
    BurnProgressState state;
    state.verifying = true;
    state.verifyEnabled = true;
    state.verifyDurationMs = 10000;
    auto now = std::chrono::steady_clock::now();
    state.verifyStart = now - std::chrono::milliseconds(5000);
    uint32_t result = ComputeVerifyProgress(state, now);
    EXPECT_EQ(result, 94u);
}

HWTEST_F(VolumeManagerNdkTest, ComputeVerifyProgress_003, TestSize.Level1)
{
    BurnProgressState state;
    state.verifying = true;
    state.verifyEnabled = true;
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
    state.verifyEnabled = true;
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

HWTEST_F(VolumeManagerNdkTest, ComputeBurnProgress_NormalPhase_001, TestSize.Level1)
{
    BurnProgressState state;
    BurnPhase phases[] = {{BurnPhaseKind::REAL, 100, 10000}};
    state.phases = phases;
    state.phaseCount = 1;
    auto now = std::chrono::steady_clock::now();
    state.phaseStart = now - std::chrono::milliseconds(5000);
    uint32_t result = ComputeBurnProgress(state, 90, now);
    EXPECT_FALSE(state.verifying);
    EXPECT_EQ(result, 90u);
}

HWTEST_F(VolumeManagerNdkTest, ComputeBurnProgress_VerifyCompressed_001, TestSize.Level1)
{
    BurnProgressState state;
    BurnPhase phases[] = {{BurnPhaseKind::REAL, 100, 10000}};
    state.phases = phases;
    state.phaseCount = 1;
    state.verifyEnabled = true;
    auto now = std::chrono::steady_clock::now();
    state.phaseStart = now - std::chrono::milliseconds(5000);
    uint32_t result = ComputeBurnProgress(state, 50, now);
    EXPECT_FALSE(state.verifying);
    EXPECT_EQ(result, 45u);
}

HWTEST_F(VolumeManagerNdkTest, ComputeBurnProgress_VerifyCompressed_002, TestSize.Level1)
{
    BurnProgressState state;
    BurnPhase phases[] = {{BurnPhaseKind::REAL, 100, 10000}};
    state.phases = phases;
    state.phaseCount = 1;
    state.verifyEnabled = true;
    state.sawRawBelowDone = true;
    auto now = std::chrono::steady_clock::now();
    state.phaseStart = now - std::chrono::milliseconds(5000);
    uint32_t result = ComputeBurnProgress(state, BURN_RAW_WRITE_DONE, now);
    EXPECT_FALSE(state.verifying);
    EXPECT_EQ(result, BURN_VERIFY_BASE_PROGRESS);
}
#endif // PC_CAPABILITY_ENABLE

#ifdef PC_CAPABILITY_ENABLE
static bool g_callbackCalled = false;
static std::vector<uint32_t> g_reportValues;
void PollTestCallback(uint32_t progress)
{
    g_callbackCalled = true;
}

void ReportRangeCallback(uint32_t progress)
{
    g_reportValues.push_back(progress);
}

HWTEST_F(VolumeManagerNdkTest, ReportProgressRange_001, TestSize.Level1)
{
    g_reportValues.clear();
    ReportProgressRange(80, 90, ReportRangeCallback);
    ASSERT_FALSE(g_reportValues.empty());
    EXPECT_EQ(g_reportValues.front(), 81u);
    EXPECT_EQ(g_reportValues.back(), 90u);
    uint32_t last = 80;
    for (uint32_t value : g_reportValues) {
        EXPECT_GE(value, last);
        EXPECT_LE(value, 90u);
        last = value;
    }
}

HWTEST_F(VolumeManagerNdkTest, ReportProgressRange_002, TestSize.Level1)
{
    g_reportValues.clear();
    ReportProgressRange(90, 90, ReportRangeCallback);
    EXPECT_TRUE(g_reportValues.empty());
}

HWTEST_F(VolumeManagerNdkTest, ReportBurnComplete_001, TestSize.Level1)
{
    g_reportValues.clear();
    ReportBurnComplete(0, ReportRangeCallback);
    ASSERT_EQ(g_reportValues.size(), 1u);
    EXPECT_EQ(g_reportValues.front(), BURN_PROGRESS_COMPLETE);
}

HWTEST_F(VolumeManagerNdkTest, ReportBurnComplete_002, TestSize.Level1)
{
    g_reportValues.clear();
    ReportBurnComplete(BURN_PROGRESS_COMPLETE, ReportRangeCallback);
    EXPECT_TRUE(g_reportValues.empty());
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
    uint32_t staleResult = ComputeBurnProgress(state, BURN_RAW_VERIFY_STAGE, now);
    EXPECT_FALSE(state.verifying);
    EXPECT_LT(staleResult, BURN_VERIFY_BASE_PROGRESS);
    uint32_t writeResult = ComputeBurnProgress(state, 50, now);
    EXPECT_FALSE(state.verifying);
    EXPECT_LT(writeResult, BURN_VERIFY_BASE_PROGRESS);
    uint32_t result = ComputeBurnProgress(state, BURN_RAW_VERIFY_STAGE, now);
    EXPECT_TRUE(state.verifying);
    EXPECT_GE(result, BURN_VERIFY_BASE_PROGRESS);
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
    progress.verifyEnabled = true;
    progress.verifyStart = std::chrono::steady_clock::now();
    progress.verifyDurationMs = 10000;
    progress.displayed = BURN_VERIFY_BASE_PROGRESS;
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
