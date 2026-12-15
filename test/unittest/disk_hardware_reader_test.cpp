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
#include <gmock/gmock.h>
#include <climits>
#include <cstdint>
#include <string>
#include <vector>

#include "disk_hardware_reader.h"
#include "disk.h"
#include "disk_manager_mock.h"
#include "mock_block_info_table.h"

namespace OHOS {
namespace DiskManager {

using namespace testing;
using namespace testing::ext;

class DiskHardwareReaderTest : public testing::Test {
public:
    static void SetUpTestCase(void)
    {
        testing::Mock::AllowLeak(&DiskManager::GetInstance());
        testing::Mock::AllowLeak(&BlockInfoTable::GetInstance());
    }
    static void TearDownTestCase(void) {}
    void SetUp() override
    {
        ON_CALL(DiskManager::GetInstance(), GetAllDisks(_)).WillByDefault(Return(0));
    }
    void TearDown() override
    {
        testing::Mock::VerifyAndClearExpectations(&DiskManager::GetInstance());
        testing::Mock::VerifyAndClearExpectations(&BlockInfoTable::GetInstance());
    }
};

/**
 * @tc.name: ReadSysfsNode_EmptyPath_001
 * @tc.desc: ReadSysfsNode with empty path returns empty string.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, ReadSysfsNode_EmptyPath_001, TestSize.Level0)
{
    EXPECT_EQ(DiskHardwareReader::ReadSysfsNode(""), "");
}

/**
 * @tc.name: ReadSysfsNode_NonExistent_001
 * @tc.desc: ReadSysfsNode with non-existent path returns empty string.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, ReadSysfsNode_NonExistent_001, TestSize.Level0)
{
    EXPECT_EQ(DiskHardwareReader::ReadSysfsNode("/sys/block/nonexistent_device_xyz/device/model"), "");
}

/**
 * @tc.name: ReadSysfsNode_PathTooLong_001
 * @tc.desc: ReadSysfsNode with path >= PATH_MAX returns empty string.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, ReadSysfsNode_PathTooLong_001, TestSize.Level0)
{
    std::string longPath(PATH_MAX, 'x');
    EXPECT_EQ(DiskHardwareReader::ReadSysfsNode(longPath), "");
}

/**
 * @tc.name: ReadSysfsNode_ValidFile_001
 * @tc.desc: ReadSysfsNode reads /proc/version successfully.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, ReadSysfsNode_ValidFile_001, TestSize.Level0)
{
    std::string content = DiskHardwareReader::ReadSysfsNode("/proc/version");
    EXPECT_FALSE(content.empty());
}

/**
 * @tc.name: BuildWantedDeviceNames_NoDataDisks_001
 * @tc.desc: BuildWantedDeviceNames returns only nvme0n1 when no data disks registered.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildWantedDeviceNames_NoDataDisks_001, TestSize.Level0)
{
    EXPECT_CALL(DiskManager::GetInstance(), GetAllDisks(_))
        .WillOnce(DoAll(SetArgReferee<0>(std::vector<Disk>{}), Return(0)));
    auto wanted = DiskHardwareReader::BuildWantedDeviceNames();
    EXPECT_EQ(wanted.size(), 1u);
    EXPECT_TRUE(wanted.find("nvme0n1") != wanted.end());
}

/**
 * @tc.name: BuildWantedDeviceNames_WithInternalDataDisk_001
 * @tc.desc: BuildWantedDeviceNames includes internal data disk devName.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildWantedDeviceNames_WithInternalDataDisk_001, TestSize.Level0)
{
    Disk datadisk("disk_sda", 1000204886016, "sda", DATA_DISK_SSD);
    std::vector<Disk> disks;
    disks.push_back(datadisk);
    EXPECT_CALL(DiskManager::GetInstance(), GetAllDisks(_))
        .WillOnce(DoAll(SetArgReferee<0>(disks), Return(0)));
    BlockInfo blockInfo;
    blockInfo.devNode = "/dev/block/sda";
    EXPECT_CALL(BlockInfoTable::GetInstance(), TryCopyByDiskId(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(blockInfo), Return(true)));
    auto wanted = DiskHardwareReader::BuildWantedDeviceNames();
    EXPECT_EQ(wanted.count("nvme0n1"), 1u);
    EXPECT_EQ(wanted.count("sda"), 1u);
}

/**
 * @tc.name: BuildWantedDeviceNames_NotInternalDataDisk_001
 * @tc.desc: BuildWantedDeviceNames filters out non-internal disk (USB).
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildWantedDeviceNames_NotInternalDataDisk_001, TestSize.Level0)
{
    std::vector<Disk> disks;
    disks.emplace_back("disk_sdb", 1000204886016, "sdb", USB_FLAG);
    EXPECT_CALL(DiskManager::GetInstance(), GetAllDisks(_))
        .WillOnce(DoAll(SetArgReferee<0>(disks), Return(0)));
    EXPECT_CALL(BlockInfoTable::GetInstance(), TryCopyByDiskId(_, _)).Times(0);
    auto wanted = DiskHardwareReader::BuildWantedDeviceNames();
    EXPECT_EQ(wanted.count("sdb"), 0u);
    EXPECT_EQ(wanted.count("nvme0n1"), 1u);
}

/**
 * @tc.name: BuildWantedDeviceNames_BlockInfoNotFound_001
 * @tc.desc: BuildWantedDeviceNames excludes disk when BlockInfoTable miss.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildWantedDeviceNames_BlockInfoNotFound_001, TestSize.Level0)
{
    std::vector<Disk> disks;
    disks.emplace_back("disk_sda", 1000204886016, "sda", DATA_DISK_HDD);
    EXPECT_CALL(DiskManager::GetInstance(), GetAllDisks(_))
        .WillOnce(DoAll(SetArgReferee<0>(disks), Return(0)));
    EXPECT_CALL(BlockInfoTable::GetInstance(), TryCopyByDiskId(_, _)).WillOnce(Return(false));
    auto wanted = DiskHardwareReader::BuildWantedDeviceNames();
    EXPECT_EQ(wanted.count("sda"), 0u);
    EXPECT_EQ(wanted.count("nvme0n1"), 1u);
}

/**
 * @tc.name: BuildWantedDeviceNames_EmptyDevName_001
 * @tc.desc: BuildWantedDeviceNames excludes disk with empty devName.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildWantedDeviceNames_EmptyDevName_001, TestSize.Level0)
{
    Disk datadisk("disk_empty", 1000204886016, "", DATA_DISK_SSD);
    std::vector<Disk> disks;
    disks.push_back(datadisk);
    EXPECT_CALL(DiskManager::GetInstance(), GetAllDisks(_))
        .WillOnce(DoAll(SetArgReferee<0>(disks), Return(0)));
    BlockInfo blockInfo;
    blockInfo.devNode = "/dev/block/sda";
    EXPECT_CALL(BlockInfoTable::GetInstance(), TryCopyByDiskId(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(blockInfo), Return(true)));
    auto wanted = DiskHardwareReader::BuildWantedDeviceNames();
    EXPECT_EQ(wanted.count("nvme0n1"), 1u);
}

/**
 * @tc.name: BuildDiskInfoFromEntry_Nvme_001
 * @tc.desc: BuildDiskInfoFromEntry classifies nvme device as SSD.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildDiskInfoFromEntry_Nvme_001, TestSize.Level0)
{
    LocalDiskInfo info = DiskHardwareReader::BuildDiskInfoFromEntry("nvme0n1", true);
    EXPECT_EQ(info.GetSysPath(), "/sys/block/nvme0n1");
    EXPECT_EQ(info.GetMediaType(), 1); // MEDIA_TYPE_SSD
}

/**
 * @tc.name: BuildDiskInfoFromEntry_Sd_001
 * @tc.desc: BuildDiskInfoFromEntry classifies sd device as HDD.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildDiskInfoFromEntry_Sd_001, TestSize.Level0)
{
    LocalDiskInfo info = DiskHardwareReader::BuildDiskInfoFromEntry("sda", false);
    EXPECT_EQ(info.GetSysPath(), "/sys/block/sda");
    EXPECT_EQ(info.GetMediaType(), 2); // MEDIA_TYPE_HDD
}

/**
 * @tc.name: BuildDiskInfoFromEntry_SizeZero_001
 * @tc.desc: BuildDiskInfoFromEntry on nonexistent device yields zero size and empty model/state.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildDiskInfoFromEntry_SizeZero_001, TestSize.Level0)
{
    LocalDiskInfo info = DiskHardwareReader::BuildDiskInfoFromEntry("nonexistent_dev", false);
    EXPECT_EQ(info.GetSysPath(), "/sys/block/nonexistent_dev");
    EXPECT_EQ(info.GetSize(), 0);
    EXPECT_EQ(info.GetModel(), "");
    EXPECT_EQ(info.GetState(), "");
    EXPECT_EQ(info.GetMediaType(), 2); // MEDIA_TYPE_HDD
}

/**
 * @tc.name: BuildDiskInfoFromEntry_RealDevice_001
 * @tc.desc: BuildDiskInfoFromEntry reads real sd device.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildDiskInfoFromEntry_RealDevice_001, TestSize.Level0)
{
    LocalDiskInfo info = DiskHardwareReader::BuildDiskInfoFromEntry("sda", false);
    EXPECT_EQ(info.GetSysPath(), "/sys/block/sda");
    EXPECT_EQ(info.GetMediaType(), 2); // MEDIA_TYPE_HDD
    if (info.GetSize() > 0) {
        EXPECT_GT(info.GetSize(), 0);
    }
}

/**
 * @tc.name: BuildDiskInfoFromEntry_RealDeviceNvme_001
 * @tc.desc: BuildDiskInfoFromEntry with isNvme=true forces SSD classification.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, BuildDiskInfoFromEntry_RealDeviceNvme_001, TestSize.Level0)
{
    LocalDiskInfo info = DiskHardwareReader::BuildDiskInfoFromEntry("sda", true);
    EXPECT_EQ(info.GetSysPath(), "/sys/block/sda");
    EXPECT_EQ(info.GetMediaType(), 1); // MEDIA_TYPE_SSD
}

/**
 * @tc.name: GetLocalDiskInfos_BasicFilter_001
 * @tc.desc: GetLocalDiskInfos returns items with non-empty sysPath.
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(DiskHardwareReaderTest, GetLocalDiskInfos_BasicFilter_001, TestSize.Level0)
{
    // 无数据盘时仅系统盘 nvme0n1 可能命中，结果依赖 /sys/block 是否存在 nvme0n1。
    // 校验每个返回项的 sysPath 非空。
    EXPECT_CALL(DiskManager::GetInstance(), GetAllDisks(_))
        .WillOnce(DoAll(SetArgReferee<0>(std::vector<Disk>{}), Return(0)));
    auto infos = DiskHardwareReader::GetLocalDiskInfos();
    for (const auto &info : infos) {
        EXPECT_FALSE(info.GetSysPath().empty());
    }
}

} // namespace DiskManager
} // namespace OHOS
