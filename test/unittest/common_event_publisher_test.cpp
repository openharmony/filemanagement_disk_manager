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
 * @file common_event_publisher_test.cpp
 * @brief 单元测试：CommonEventPublisher（卷/盘公共事件发布）。
 *
 * 覆盖目标对齐 common_event_publisher.cpp：STATE_INFOS 循环与提前返回、MOUNTED 附加参数、
 * PublishDiskChange 的 MOUNTED/REMOVED 分支。单用例行数约束：大于 5 行且小于 50 行（仅计函数体）。
 *
 * 分支覆盖以 EXPECT_NO_THROW 为主；本 UT 目标在 BUILD.gn 中已开启 use_exceptions。
 */

#include <gtest/gtest.h>

#include <vector>

#include "common_event_data.h"
#include "common_event_manager.h"
#include "common_event_support.h"
#include "disk.h"
#include "notification/common_event_publisher.h"
#include "volume_external.h"
#include "want.h"

namespace {

std::vector<OHOS::AAFwk::Want> gPublishedCommonEventWants;

constexpr int32_t kOpticalDiskInserted = 0;
constexpr int32_t kOpticalDiskRemoved = 1;
constexpr int32_t kOpticalVolumeMounted = 2;
constexpr int32_t kOpticalVolumeUnmounted = 3;

const OHOS::AAFwk::Want *FindPublishedEvent(const std::string &action)
{
    for (const auto &want : gPublishedCommonEventWants) {
        if (want.GetAction() == action) {
            return &want;
        }
    }
    return nullptr;
}

} // namespace

namespace OHOS {
namespace EventFwk {

bool CommonEventManager::PublishCommonEvent(const CommonEventData &data)
{
    gPublishedCommonEventWants.emplace_back(data.GetWant());
    return true;
}

} // namespace EventFwk
} // namespace OHOS

namespace OHOS {
namespace DiskManager {

using namespace testing::ext;

namespace {

constexpr int32_t kUtVolumeFlags = 0x0b;
constexpr int64_t kUtDiskSizeBytes = 4096;
constexpr int64_t kUtRemovedDiskSizeBytes = 2048;

VolumeExternal MakeSampleVolume()
{
    VolumeCore core("vol-ut-1", EXTERNAL, "disk-ut-1");
    VolumeExternal v(core);
    v.SetFlags(kUtVolumeFlags);
    v.SetFsUuid("fs-uuid-ut");
    v.SetPath("/mnt/ut_volume");
    v.SetFsType(static_cast<int32_t>(VFAT));
    return v;
}

#ifdef CDC_STORAGE
VolumeExternal MakeDvrVolume()
{
    VolumeCore core("vol-dvr-ut", EXTERNAL, "disk-dvr-ut");
    VolumeExternal v(core);
    v.SetFlags(static_cast<int32_t>(DVR_USB));
    v.SetFsUuid("fs-uuid-dvr");
    v.SetPath("/mnt/data/dvr/fs-uuid-dvr");
    v.SetFsType(static_cast<int32_t>(VFAT));
    return v;
}
#endif

Disk MakeSampleDisk()
{
    return Disk("disk-ut-1", kUtDiskSizeBytes, "/dev/block/disk-ut-1", USB_FLAG);
}

} // namespace

class CommonEventPublisherTest : public testing::Test {
public:
    static void SetUpTestCase(void)
    {
        GTEST_LOG_(INFO) << "CommonEventPublisherTest SetUpTestCase";
    }

    static void TearDownTestCase(void)
    {
        GTEST_LOG_(INFO) << "CommonEventPublisherTest TearDownTestCase";
    }

    void SetUp() override
    {
        gPublishedCommonEventWants.clear();
        GTEST_LOG_(INFO) << "CommonEventPublisherTest SetUp";
    }

    void TearDown() override
    {
        GTEST_LOG_(INFO) << "CommonEventPublisherTest TearDown";
    }
};

/**
 * @tc.name: PublishVolumeChange_TestCase_001
 * @tc.desc: 静态 API 冒烟（已映射 UNMOUNTED）及 CHECKING 无 STATE_INFOS 映射时的提前返回分支。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_001 Start";

    VolumeExternal vMapped = MakeSampleVolume();
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(UNMOUNTED, vMapped));

    VolumeExternal vChecking = MakeSampleVolume();
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(CHECKING, vChecking));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_001 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_002
 * @tc.desc: STATE_INFOS 中除 MOUNTED 外的状态各调用一次，覆盖循环内匹配与 break，以及非 MOUNTED 路径。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_002 Start";

    const VolumeState nonMountedMapped[] = {
        REMOVED,
        UNMOUNTED,
        BAD_REMOVAL,
        EJECTING,
        DAMAGED,
    };
    for (VolumeState s : nonMountedMapped) {
        VolumeExternal vol = MakeSampleVolume();
        EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(s, vol));
    }

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_002 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_003
 * @tc.desc: UNMOUNTED 与 MOUNTED 组合：覆盖已映射非 MOUNTED 与 MOUNTED 下 path/fsType 附加及发布路径。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_003 Start";

    VolumeExternal vUnmounted = MakeSampleVolume();
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(UNMOUNTED, vUnmounted));

    VolumeExternal vMountedShort = MakeSampleVolume();
    vMountedShort.SetPath("/data/ut_mounted");
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, vMountedShort));

    VolumeExternal vMountedExfat = MakeSampleVolume();
    vMountedExfat.SetPath("/mnt/mounted_branch");
    vMountedExfat.SetFsType(static_cast<int32_t>(EXFAT));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, vMountedExfat));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_003 End";
}

/**
 * @tc.name: PublishDiskChange_TestCase_001
 * @tc.desc: kind==MOUNTED 的 if 分支与 kind==REMOVED 的 else 分支各执行一次。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishDiskChange_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishDiskChange_TestCase_001 Start";

    Disk diskMounted = MakeSampleDisk();
    EXPECT_NO_THROW(CommonEventPublisher::PublishDiskChange(DiskEventKind::MOUNTED, diskMounted));

    Disk diskRemoved("disk-removed-ut", kUtRemovedDiskSizeBytes, "/dev/block/disk-removed-ut", CD_FLAG);
    EXPECT_NO_THROW(CommonEventPublisher::PublishDiskChange(DiskEventKind::REMOVED, diskRemoved));

    GTEST_LOG_(INFO) << "PublishDiskChange_TestCase_001 End";
}

/**
 * @tc.name: PublishVolumeChange_001
 * @tc.desc: 验证光驱卷挂载事件和新事件的状态值。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_001, TestSize.Level1)
{
    VolumeExternal volume = MakeSampleVolume();
    volume.SetFlags(CD_FLAG);

    gPublishedCommonEventWants.clear();
    CommonEventPublisher::PublishVolumeChange(MOUNTED, volume);

    EXPECT_NE(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_MOUNTED), nullptr);
    const AAFwk::Want *opticalWant =
        FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE);
    ASSERT_NE(opticalWant, nullptr);
    EXPECT_EQ(opticalWant->GetParams().GetIntParam("state", -1), kOpticalVolumeMounted);
    EXPECT_EQ(opticalWant->GetParams().GetStringParam("fsType"), volume.GetFsTypeString());
}

/**
 * @tc.name: PublishVolumeChange_002
 * @tc.desc: 验证光驱卷卸载事件和新事件的状态值。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_002, TestSize.Level1)
{
    VolumeExternal volume = MakeSampleVolume();
    volume.SetFlags(CD_FLAG);

    gPublishedCommonEventWants.clear();
    CommonEventPublisher::PublishVolumeChange(UNMOUNTED, volume);

    EXPECT_NE(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_UNMOUNTED), nullptr);
    const AAFwk::Want *opticalWant =
        FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE);
    ASSERT_NE(opticalWant, nullptr);
    EXPECT_EQ(opticalWant->GetParams().GetIntParam("state", -1), kOpticalVolumeUnmounted);
    EXPECT_EQ(opticalWant->GetParams().GetStringParam("fsType"), volume.GetFsTypeString());
}

/**
 * @tc.name: PublishVolumeChange_003
 * @tc.desc: 验证非光驱卷不发送外置存储状态变更事件。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_003, TestSize.Level2)
{
    VolumeExternal volume = MakeSampleVolume();

    gPublishedCommonEventWants.clear();
    CommonEventPublisher::PublishVolumeChange(UNMOUNTED, volume);

    EXPECT_NE(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_UNMOUNTED), nullptr);
    EXPECT_EQ(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE), nullptr);
}

/**
 * @tc.name: PublishVolumeChange_004
 * @tc.desc: 验证光驱非挂载或卸载状态不发送外置存储状态变更事件。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_004, TestSize.Level2)
{
    VolumeExternal volume = MakeSampleVolume();
    volume.SetFlags(CD_FLAG);

    gPublishedCommonEventWants.clear();
    CommonEventPublisher::PublishVolumeChange(EJECTING, volume);

    EXPECT_NE(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_EJECT), nullptr);
    EXPECT_EQ(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE), nullptr);
}

/**
 * @tc.name: PublishDiskChange_001
 * @tc.desc: 验证光驱插入事件和新事件的状态值。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishDiskChange_001, TestSize.Level1)
{
    Disk disk("disk-optical-inserted", kUtDiskSizeBytes, "/dev/block/disk-optical-inserted", CD_FLAG);

    gPublishedCommonEventWants.clear();
    CommonEventPublisher::PublishDiskChange(DiskEventKind::MOUNTED, disk);

    EXPECT_NE(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_DISK_MOUNTED), nullptr);
    const AAFwk::Want *opticalWant =
        FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE);
    ASSERT_NE(opticalWant, nullptr);
    EXPECT_EQ(opticalWant->GetParams().GetIntParam("state", -1), kOpticalDiskInserted);
}

/**
 * @tc.name: PublishDiskChange_002
 * @tc.desc: 验证光驱拔出事件和新事件的状态值。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishDiskChange_002, TestSize.Level1)
{
    Disk disk("disk-optical-removed", kUtRemovedDiskSizeBytes, "/dev/block/disk-optical-removed", CD_FLAG);

    gPublishedCommonEventWants.clear();
    CommonEventPublisher::PublishDiskChange(DiskEventKind::REMOVED, disk);

    EXPECT_NE(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_DISK_REMOVED), nullptr);
    const AAFwk::Want *opticalWant =
        FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE);
    ASSERT_NE(opticalWant, nullptr);
    EXPECT_EQ(opticalWant->GetParams().GetIntParam("state", -1), kOpticalDiskRemoved);
}

/**
 * @tc.name: PublishDiskChange_003
 * @tc.desc: 验证非光驱磁盘不发送外置存储状态变更事件。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishDiskChange_003, TestSize.Level2)
{
    Disk disk = MakeSampleDisk();

    gPublishedCommonEventWants.clear();
    CommonEventPublisher::PublishDiskChange(DiskEventKind::MOUNTED, disk);

    EXPECT_NE(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_DISK_MOUNTED), nullptr);
    EXPECT_EQ(FindPublishedEvent(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE), nullptr);
}

#ifdef CDC_STORAGE
/**
 * @tc.name: PublishVolumeChange_DvrOnlyU0_TestCase_001
 * @tc.desc: CDC_STORAGE 下，volume.GetFlags()==DVR 时 PublishVolumeChange 必须走
 *           PublishCommonEventAsUser(DVR_ALLOWED_USER_ID=0) 提前返回分支；用例覆盖
 *           MOUNTED / UNMOUNTED / BAD_REMOVAL / EJECTING 等多种状态，均不应抛异常。
 *           本用例仅在 car 平台（car_device_enable=true）构建。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_DvrOnlyU0_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_DvrOnlyU0_TestCase_001 Start";

    const VolumeState dvrStates[] = {MOUNTED, UNMOUNTED, BAD_REMOVAL, EJECTING, REMOVED};
    for (VolumeState s : dvrStates) {
        VolumeExternal vol = MakeDvrVolume();
        ASSERT_EQ(vol.GetFlags(), static_cast<int32_t>(DVR_USB));
        EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(s, vol));
    }

    GTEST_LOG_(INFO) << "PublishVolumeChange_DvrOnlyU0_TestCase_001 End";
}

/**
 * @tc.name: PublishVolumeChange_DvrOnlyU0_TestCase_002
 * @tc.desc: 同一发布器对 DVR 卷与普通卷应能无副作用地连续调用——验证 DVR 分支 return 后
 *           普通卷的全用户广播路径仍可正常进入，不会因 DVR 卷状态而被卡住。
 *           本用例仅在 car 平台（car_device_enable=true）构建。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_DvrOnlyU0_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_DvrOnlyU0_TestCase_002 Start";

    VolumeExternal vDvr = MakeDvrVolume();
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, vDvr));

    VolumeExternal vNormal = MakeSampleVolume();
    ASSERT_NE(vNormal.GetFlags(), static_cast<int32_t>(DVR_USB));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, vNormal));

    VolumeExternal vDvr2 = MakeDvrVolume();
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(UNMOUNTED, vDvr2));

    GTEST_LOG_(INFO) << "PublishVolumeChange_DvrOnlyU0_TestCase_002 End";
}

/**
 * @tc.name: PublishVolumeChange_DvrOnlyU0_TestCase_003
 * @tc.desc: 严格相等判定：仅 volume.GetFlags() == DVR(=6) 才走 PublishCommonEventAsUser(0)
 *           U0 分支；其它常见 flag（SD_FLAG=1、USB_FLAG=2、CD_FLAG=3、0）均走全用户广播；
 *           各情形均不应抛异常。本用例仅在 car 平台（car_device_enable=true）构建。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_DvrOnlyU0_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_DvrOnlyU0_TestCase_003 Start";

    const int32_t nonDvrFlags[] = {
        static_cast<int32_t>(SD_FLAG),
        static_cast<int32_t>(USB_FLAG),
        static_cast<int32_t>(CD_FLAG),
        0,
    };

    for (int32_t f : nonDvrFlags) {
        VolumeExternal v = MakeDvrVolume();
        v.SetFlags(f);
        EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, v));
    }

    VolumeExternal exact = MakeDvrVolume();
    exact.SetFlags(static_cast<int32_t>(DVR_USB));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, exact));

    GTEST_LOG_(INFO) << "PublishVolumeChange_DvrOnlyU0_TestCase_003 End";
}
#endif // CDC_STORAGE

/**
 * @tc.name: PublishVolumeResult_TestCase_001
 * @tc.desc: PublishVolumeResult 各映射状态调用，覆盖 actionSet=true 及 PublishCommonEvent 路径。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeResult_TestCase_001, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeResult_TestCase_001 Start";

    const VolumeState mappedStates[] = {
        REMOVED, UNMOUNTED, MOUNTED, BAD_REMOVAL, EJECTING,
        DAMAGED, CHECKING,
        REPAIR_FINISH_FAIL, REPAIR_FINISH_SUCCESS, FORMAT_FINISH_FAIL,
    };
    for (VolumeState s : mappedStates) {
        VolumeExternal vol = MakeSampleVolume();
        EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeResult(s, vol));
    }

    GTEST_LOG_(INFO) << "PublishVolumeResult_TestCase_001 End";
}

/**
 * @tc.name: PublishVolumeResult_TestCase_002
 * @tc.desc: PublishVolumeResult CHECKING 无 STATE_INFOS 映射，覆盖 actionSet=false early return。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeResult_TestCase_002, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeResult_TestCase_002 Start";

    VolumeExternal vol = MakeSampleVolume();
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeResult(CHECKING, vol));

    GTEST_LOG_(INFO) << "PublishVolumeResult_TestCase_002 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_004
 * @tc.desc: MOUNTED + fsType=MTP 覆盖 SetMountedEventParams MTP 分支（跳过 GetFreeSizeOfVolume）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_004, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_004 Start";

    VolumeExternal vMtp = MakeSampleVolume();
    vMtp.SetFsType(static_cast<int32_t>(FsType::MTP));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, vMtp));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_004 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_005
 * @tc.desc: MOUNTED + fsType=PTP 覆盖 SetMountedEventParams PTP 分支（跳过 GetFreeSizeOfVolume）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_005, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_005 Start";

    VolumeExternal vPtp = MakeSampleVolume();
    vPtp.SetFsType(static_cast<int32_t>(FsType::PTP));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, vPtp));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_005 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_006
 * @tc.desc: UNMOUNTED + MTP/PTP fsType 覆盖 SetUnmountedEventParams MTP/PTP 分支（跳过 freeSize）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_006, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_006 Start";

    VolumeExternal vMtp = MakeSampleVolume();
    vMtp.SetFsType(static_cast<int32_t>(FsType::MTP));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(UNMOUNTED, vMtp));

    VolumeExternal vPtp = MakeSampleVolume();
    vPtp.SetFsType(static_cast<int32_t>(FsType::PTP));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(UNMOUNTED, vPtp));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_006 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_007
 * @tc.desc: UNMOUNTED + freeSize<0 覆盖 SetUnmountedEventParams freeSize<0 分支（跳过设置 freeSize 参数）。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_007, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_007 Start";

    VolumeExternal vNeg = MakeSampleVolume();
    vNeg.SetFreeSize(-1);
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(UNMOUNTED, vNeg));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_007 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_008
 * @tc.desc: UNMOUNTED + freeSize>=0 覆盖 SetUnmountedEventParams 正常设置 freeSize 参数分支。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_008, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_008 Start";

    VolumeExternal vValid = MakeSampleVolume();
    vValid.SetFreeSize(1024);
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(UNMOUNTED, vValid));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_008 End";
}

/**
 * @tc.name: PublishDiskChange_TestCase_002
 * @tc.desc: MOUNTED 分支覆盖 SSD 类型磁盘及 sysPath 参数传递。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishDiskChange_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishDiskChange_TestCase_002 Start";

    Disk ssdDisk("disk-ssd-ut", kUtDiskSizeBytes, "/dev/block/disk-ssd-ut", DATA_DISK_SSD);
    ssdDisk.SetDiskType(DATA_DISK_SSD);
    EXPECT_NO_THROW(CommonEventPublisher::PublishDiskChange(DiskEventKind::MOUNTED, ssdDisk));

    GTEST_LOG_(INFO) << "PublishDiskChange_TestCase_002 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_009
 * @tc.desc: MOUNTED + 默认 VFAT 覆盖 SetMountedEventParams 调用 GetFreeSizeOfVolume 路径。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_009, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_009 Start";

    VolumeExternal vMounted = MakeSampleVolume();
    vMounted.SetPath("/mnt/data/external/fs-uuid-ut");
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, vMounted));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_009 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_010
 * @tc.desc: EJECTING + 默认空 umountResult 覆盖 SetEjectEventParams 空串路径。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_010, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_010 Start";

    VolumeExternal vEject = MakeSampleVolume();
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(EJECTING, vEject));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_010 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_011
 * @tc.desc: EJECTING + umountResult="umountFail" 覆盖 SetEjectEventParams 携带卸载失败信息路径。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_011, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_011 Start";

    VolumeExternal vEjectFail = MakeSampleVolume();
    vEjectFail.SetUmountResult("umountFail");
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(EJECTING, vEjectFail));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_011 End";
}

/**
 * @tc.name: PublishVolumeAbnormal_TestCase_001
 * @tc.desc: 异常卷广播装配断言：action 为 COMMON_EVENT_DISK_UNMOUNTABLE，volumeState=DAMAGED(6)，
 *           字段集：既有五字段 + reasonCode + reason + devPath（设备节点路径），向后兼容；多原因码发布冒烟。
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeAbnormal_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeAbnormal_TestCase_001 Start";

    VolumeExternal vol = MakeSampleVolume();
    AAFwk::Want want = CommonEventPublisher::BuildVolumeAbnormalWant(vol,
        static_cast<int32_t>(FSTYPE_UNSUPPORTED));
    EXPECT_EQ(want.GetAction(), EventFwk::CommonEventSupport::COMMON_EVENT_DISK_UNMOUNTABLE);
    EXPECT_EQ(want.GetParams().GetIntParam("volumeState", -1), static_cast<int32_t>(DAMAGED));
    EXPECT_EQ(want.GetParams().GetIntParam("reasonCode", -1), static_cast<int32_t>(FSTYPE_UNSUPPORTED));
    EXPECT_EQ(want.GetParams().GetStringParam("id"), "vol-ut-1");
    EXPECT_EQ(want.GetParams().GetStringParam("diskId"), "disk-ut-1");
    EXPECT_EQ(want.GetParams().GetIntParam("flags", -1), kUtVolumeFlags);
    EXPECT_EQ(want.GetParams().GetStringParam("reason"), "fstype unsupported");
    EXPECT_EQ(want.GetParams().GetStringParam("devPath"), "/dev/block/vol-ut-1");

    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeAbnormal(vol,
        static_cast<int32_t>(METADATA_READ_FAILED)));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeAbnormal(vol,
        static_cast<int32_t>(MOUNT_FAILED)));

    GTEST_LOG_(INFO) << "PublishVolumeAbnormal_TestCase_001 End";
}

/**
 * @tc.name: PublishVolumeAbnormal_TestCase_002
 * @tc.desc: 未知原因码发布冒烟：reasonCode 原样透传、reason 回落 "unknown"，发布不崩溃。
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeAbnormal_TestCase_002, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeAbnormal_TestCase_002 Start";

    VolumeExternal vol = MakeSampleVolume();
    AAFwk::Want want = CommonEventPublisher::BuildVolumeAbnormalWant(vol, 99);
    EXPECT_EQ(want.GetParams().GetIntParam("reasonCode", -1), 99);
    EXPECT_EQ(want.GetParams().GetStringParam("reason"), "unknown");
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeAbnormal(vol, 99));

    GTEST_LOG_(INFO) << "PublishVolumeAbnormal_TestCase_002 End";
}

/**
 * @tc.name: PublishVolumeAbnormal_TestCase_003
 * @tc.desc: 分区表读取失败原因码发布：reasonCode 为 PARTITION_TABLE_READ_FAILED(1)。
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeAbnormal_TestCase_003, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishVolumeAbnormal_TestCase_003 Start";

    VolumeExternal vol = MakeSampleVolume();
    AAFwk::Want want = CommonEventPublisher::BuildVolumeAbnormalWant(vol,
        static_cast<int32_t>(PARTITION_TABLE_READ_FAILED));
    EXPECT_EQ(want.GetAction(), EventFwk::CommonEventSupport::COMMON_EVENT_DISK_UNMOUNTABLE);
    EXPECT_EQ(want.GetParams().GetIntParam("volumeState", -1), static_cast<int32_t>(DAMAGED));
    EXPECT_EQ(want.GetParams().GetIntParam("reasonCode", -1),
        static_cast<int32_t>(PARTITION_TABLE_READ_FAILED));
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeAbnormal(vol,
        static_cast<int32_t>(PARTITION_TABLE_READ_FAILED)));

    GTEST_LOG_(INFO) << "PublishVolumeAbnormal_TestCase_003 End";
}

/**
 * @tc.name: PublishDiskAbnormal_TestCase_001
 * @tc.desc: 盘级分区表异常广播发布冒烟（无卷载体）：仅携带 diskId/volumeState/reasonCode/reason/devPath，
 *           发布不崩溃，reasonCode 原样透传（含未知码值）。
 * @tc.type: FUNC
 * @tc.require: 20260807939139
 */
HWTEST_F(CommonEventPublisherTest, PublishDiskAbnormal_TestCase_001, TestSize.Level0)
{
    GTEST_LOG_(INFO) << "PublishDiskAbnormal_TestCase_001 Start";

    EXPECT_NO_THROW(CommonEventPublisher::PublishDiskAbnormal("disk-ut-1",
        static_cast<int32_t>(PARTITION_TABLE_READ_FAILED)));
    EXPECT_NO_THROW(CommonEventPublisher::PublishDiskAbnormal("disk-ut-1", 99));

    GTEST_LOG_(INFO) << "PublishDiskAbnormal_TestCase_001 End";
}

/**
 * @tc.name: PublishVolumeChange_TestCase_012
 * @tc.desc: MOUNTED + VFAT + GET_FREE_SIZE_TIMEOUT_S=0 覆盖 SetMountedEventParams 超时分支：
 *           GetFreeSizeWithTimeout 返回 false，跳过 freeSize，广播仍发布不崩溃。
 * @tc.type: FUNC
 * @tc.require: NA
 */
HWTEST_F(CommonEventPublisherTest, PublishVolumeChange_TestCase_012, TestSize.Level1)
{
    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_012 Start";

    VolumeExternal vMounted = MakeSampleVolume();
    vMounted.SetPath("/mnt/data/external/fs-uuid-ut");
    EXPECT_NO_THROW(CommonEventPublisher::PublishVolumeChange(MOUNTED, vMounted));

    GTEST_LOG_(INFO) << "PublishVolumeChange_TestCase_012 End";
}

} // namespace DiskManager
} // namespace OHOS
