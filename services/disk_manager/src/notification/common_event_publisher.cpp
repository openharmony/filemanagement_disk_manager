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

#include "notification/common_event_publisher.h"

#include <chrono>
#include <future>
#include <memory>
#include <thread>

#include "common_event_data.h"
#include "common_event_manager.h"
#include "common_event_support.h"
#include "disk.h"
#include "disk_manager_hilog.h"
#include "disk_manager_errno.h"
#include "disk/disk_manager.h"
#include "int_wrapper.h"
#include "long_wrapper.h"
#include "string_wrapper.h"
#include "want.h"
#include "want_params.h"
#ifdef CDC_STORAGE
#include "common_event_publish_info.h"
#endif

namespace OHOS {
namespace DiskManager {

namespace {

constexpr const char *DEV_BLOCK = "/dev/block/";

struct VolumeStateInfo {
    VolumeState state;
    const char *logMessage;
    std::string eventAction;
};

/*
 * 卷公共事件映射。拔插/安全弹出预期时序：
 * 1) 接入：DISK_MOUNTED → 各卷 VOLUME_MOUNTED
 * 2) 安全弹出(Unmount)：VOLUME_EJECT → VOLUME_UNMOUNTED（设备仍在，可再挂载）
 * 3) 安全弹出后再拔出：仅 VOLUME_REMOVED（随后 DISK_REMOVED）；勿再发 EJECT/UNMOUNTED
 * 4) 未安全弹出直接拔出：VOLUME_EJECT → VOLUME_UNMOUNTED → VOLUME_BAD_REMOVAL（随后 DISK_REMOVED）
 * 5) 从未挂载（DAMAGED）卷拔出：仅 VOLUME_REMOVED（随后 DISK_REMOVED）；无卸载动作，勿发 EJECT/UNMOUNTED/BAD_REMOVAL
 */
const VolumeStateInfo STATE_INFOS[] = {
    {REMOVED, "VOLUME_REMOVED", EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_REMOVED},
    {UNMOUNTED, "VOLUME_UNMOUNTED", EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_UNMOUNTED},
    {MOUNTED, "VOLUME_MOUNTED", EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_MOUNTED},
    {BAD_REMOVAL, "VOLUME_BAD_REMOVAL", EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_BAD_REMOVAL},
    {EJECTING, "VOLUME_EJECT", EventFwk::CommonEventSupport::COMMON_EVENT_VOLUME_EJECT},
    {DAMAGED, "DeskDamaged", EventFwk::CommonEventSupport::COMMON_EVENT_DISK_UNMOUNTABLE},
    {CHECKING, "CHECKING", EventFwk::CommonEventSupport::COMMON_EVENT_DISK_VOLUME_STATE_CHANGE},
    {REPAIR_FINISH_FAIL, "REPAIR_FINISH_FAIL", EventFwk::CommonEventSupport::COMMON_EVENT_DISK_VOLUME_STATE_CHANGE},
    {REPAIR_FINISH_SUCCESS, "REPAIR_FINISH_SUCCESS",
        EventFwk::CommonEventSupport::COMMON_EVENT_DISK_VOLUME_STATE_CHANGE},
    {FORMAT_FINISH_FAIL, "FORMAT_FINISH_FAIL", EventFwk::CommonEventSupport::COMMON_EVENT_DISK_VOLUME_STATE_CHANGE},
};

enum class OpticalDriveState {
    DISK_INSERTED = 0,
    DISK_REMOVED = 1,
    VOLUME_MOUNTED = 2,
    VOLUME_UNMOUNTED = 3,
};

#ifndef GET_FREE_SIZE_TIMEOUT_S
constexpr int32_t GET_FREE_SIZE_TIMEOUT_S = 5;
#endif

struct FreeSizeResult {
    int32_t ret{E_OK};
    int64_t freeSize{0};
};

bool GetFreeSizeWithTimeout(const std::string &uuid, FreeSizeResult &result)
{
    auto promisePtr = std::make_shared<std::promise<FreeSizeResult>>();
    std::future<FreeSizeResult> future = promisePtr->get_future();
    std::thread([promisePtr, uuid]() {
        FreeSizeResult res;
        res.ret = DiskManager::GetInstance().GetFreeSizeOfVolume(uuid, res.freeSize);
        promisePtr->set_value(res);
    }).detach();
    if (future.wait_for(std::chrono::seconds(GET_FREE_SIZE_TIMEOUT_S)) != std::future_status::ready) {
        return false;
    }
    result = future.get();
    return true;
}

void SetMountedEventParams(AAFwk::WantParams &wantParams, const VolumeExternal &volume)
{
    wantParams.SetParam("path", AAFwk::String::Box(volume.GetPath()));
    wantParams.SetParam("fsType", AAFwk::Integer::Box(volume.GetFsType()));
    if (volume.GetFsType() == FsType::MTP || volume.GetFsType() == FsType::PTP) {
        LOGI("Volume mounted: id=%{public}s, fsType=%{public}d (MTP/PTP device, freeSize not set)",
            volume.GetId().c_str(), volume.GetFsType());
        return;
    }
    FreeSizeResult result;
    if (!GetFreeSizeWithTimeout(volume.GetUuid(), result)) {
        LOGW("Volume mounted: id=%{public}s, GetFreeSizeOfVolume timeout(%{public}ds), skip freeSize",
            volume.GetId().c_str(), GET_FREE_SIZE_TIMEOUT_S);
        return;
    }
    if (result.ret != E_OK) {
        LOGW("Volume mounted: id=%{public}s, failed to get freeSize, ret=%{public}d",
            volume.GetId().c_str(), result.ret);
        return;
    }
    if (result.freeSize < 0) {
        LOGW("Volume mounted: id=%{public}s, invalid freeSize=%{public}lld, skip setting",
            volume.GetId().c_str(), static_cast<long long>(result.freeSize));
        return;
    }
    wantParams.SetParam("freeSize", AAFwk::Long::Box64(result.freeSize));
    LOGI("Volume mounted: id=%{public}s, fsType=%{public}d, freeSize=%{public}lld",
        volume.GetId().c_str(), volume.GetFsType(), static_cast<long long>(result.freeSize));
}

void SetUnmountedEventParams(AAFwk::WantParams &wantParams, const VolumeExternal &volume)
{
    wantParams.SetParam("fsType", AAFwk::Integer::Box(volume.GetFsType()));

    // MTP/PTP devices do not support statvfs, so freeSize is not applicable
    if (volume.GetFsType() == FsType::MTP || volume.GetFsType() == FsType::PTP) {
        LOGI("Volume unmounted: id=%{public}s, fsType=%{public}d (MTP/PTP device, freeSize not set)",
            volume.GetId().c_str(), volume.GetFsType());
    } else {
        int64_t freeSize = volume.GetFreeSize();
        if (freeSize < 0) {
            LOGW("Volume unmounted: id=%{public}s, invalid freeSize=%{public}lld, skip setting",
                volume.GetId().c_str(), static_cast<long long>(freeSize));
        } else {
            wantParams.SetParam("freeSize", AAFwk::Long::Box64(freeSize));
            LOGI("Volume unmounted: id=%{public}s, fsType=%{public}d, freeSize=%{public}lld",
                volume.GetId().c_str(), volume.GetFsType(), static_cast<long long>(freeSize));
        }
    }
}

void SetEjectEventParams(AAFwk::WantParams &wantParams, const VolumeExternal &volume)
{
    wantParams.SetParam("fsType", AAFwk::Integer::Box(volume.GetFsType()));
    wantParams.SetParam("umountResult", AAFwk::String::Box(volume.GetUmountResult()));
    LOGI("Volume ejecting: id=%{public}s, fsType=%{public}d, umountResult=%{public}s",
        volume.GetId().c_str(), volume.GetFsType(), volume.GetUmountResult().c_str());
}

std::string ReasonCodeToMessage(int32_t reasonCode)
{
    switch (reasonCode) {
        case PARTITION_TABLE_READ_FAILED:
            return "partition table read failed";
        case METADATA_READ_FAILED:
            return "metadata read failed";
        case FSTYPE_UNSUPPORTED:
            return "fstype unsupported";
        case MOUNT_FAILED:
            return "mount failed";
        default:
            return "unknown";
    }
}
} // namespace

void CommonEventPublisher::PublishOpticalDriveVolumeStateChange(
    VolumeState notifyCode,
    const VolumeExternal &volume)
{
    if (volume.GetFlags() != CD_FLAG || (notifyCode != MOUNTED && notifyCode != UNMOUNTED)) {
        return;
    }
    OpticalDriveState opticalState = notifyCode == MOUNTED ?
        OpticalDriveState::VOLUME_MOUNTED : OpticalDriveState::VOLUME_UNMOUNTED;
    AAFwk::Want opticalWant;
    AAFwk::WantParams wantParams;
    wantParams.SetParam("volumeId", AAFwk::String::Box(volume.GetId()));
    wantParams.SetParam("diskId", AAFwk::String::Box(volume.GetDiskId()));
    wantParams.SetParam("uuid", AAFwk::String::Box(volume.GetUuid()));
    wantParams.SetParam("diskType", AAFwk::String::Box(std::to_string(volume.GetFlags())));
    wantParams.SetParam("state", AAFwk::Integer::Box(static_cast<int32_t>(opticalState)));
    wantParams.SetParam("path", AAFwk::String::Box(volume.GetPath()));
    wantParams.SetParam("fsType", AAFwk::String::Box(volume.GetFsTypeString()));
    opticalWant.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE);
    opticalWant.SetParams(wantParams);
    EventFwk::CommonEventData opticalData{opticalWant};
    bool opticalRet = EventFwk::CommonEventManager::PublishCommonEvent(opticalData);
    LOGI("CommonEventPublisher external storage ret=%{public}d, id=%{public}s, volumeState=%{public}d",
        opticalRet, volume.GetId().c_str(), static_cast<int32_t>(opticalState));
}

void CommonEventPublisher::PublishOpticalDriveDiskStateChange(DiskEventKind kind, const Disk &disk)
{
    if (disk.GetDiskType() != CD_FLAG) {
        return;
    }
    OpticalDriveState opticalState = kind == DiskEventKind::MOUNTED ?
        OpticalDriveState::DISK_INSERTED : OpticalDriveState::DISK_REMOVED;
    AAFwk::Want opticalWant;
    AAFwk::WantParams wantParams;
    wantParams.SetParam("diskId", AAFwk::String::Box(disk.GetDiskId()));
    wantParams.SetParam("state", AAFwk::Integer::Box(static_cast<int32_t>(opticalState)));
    opticalWant.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_EXTERNAL_STORAGE_STATE_CHANGE);
    opticalWant.SetParams(wantParams);
    EventFwk::CommonEventData opticalData{opticalWant};
    bool opticalRet = EventFwk::CommonEventManager::PublishCommonEvent(opticalData);
    LOGI("CommonEventPublisher external storage ret=%{public}d, diskId=%{public}s, diskState=%{public}d",
        opticalRet, disk.GetDiskId().c_str(), static_cast<int32_t>(opticalState));
}

void CommonEventPublisher::PublishVolumeChange(VolumeState notifyCode, const VolumeExternal &volume)
{
    AAFwk::Want want;
    AAFwk::WantParams wantParams;
    wantParams.SetParam("id", AAFwk::String::Box(volume.GetId()));
    wantParams.SetParam("diskId", AAFwk::String::Box(volume.GetDiskId()));
    wantParams.SetParam("fsUuid", AAFwk::String::Box(volume.GetUuid()));
    wantParams.SetParam("flags", AAFwk::Integer::Box(volume.GetFlags()));
    wantParams.SetParam("volumeState", AAFwk::Integer::Box(static_cast<int32_t>(notifyCode)));

    bool actionSet = false;
    for (const auto &info : STATE_INFOS) {
        if (info.state == notifyCode) {
            LOGI("CommonEventPublisher volume evt %{public}s id=%{public}s", info.logMessage, volume.GetId().c_str());
            want.SetAction(info.eventAction);
            actionSet = true;
            break;
        }
    }

    if (!actionSet) {
        LOGW("CommonEventPublisher skip publish: no action for volumeState=%{public}d id=%{public}s",
             static_cast<int32_t>(notifyCode), volume.GetId().c_str());
        return;
    }

    if (notifyCode == MOUNTED) {
        SetMountedEventParams(wantParams, volume);
    }
    if (notifyCode == UNMOUNTED) {
        SetUnmountedEventParams(wantParams, volume);
    }
    if (notifyCode == EJECTING) {
        SetEjectEventParams(wantParams, volume);
    }
    want.SetParams(wantParams);
    EventFwk::CommonEventData commonData{want};
#ifdef CDC_STORAGE
    // for car：DVR USB volume's common event only sent to user 0, other users should not be aware of DVR volume change
    constexpr int32_t DVR_ALLOWED_USER_ID = 0;
    if (volume.GetFlags() == static_cast<int32_t>(DVR_USB)) {
        LOGI("CommonEventPublisher DVR volume, only publish to user 0, id=%{public}s, volumeState=%{public}d",
             volume.GetId().c_str(), static_cast<int32_t>(notifyCode));
        bool publishRet = EventFwk::CommonEventManager::PublishCommonEventAsUser(commonData, DVR_ALLOWED_USER_ID);
        LOGI("CommonEventPublisher PublishCommonEventAsUser ret=%{public}d, id=%{public}s", publishRet,
             volume.GetId().c_str());
        return;
    }
#endif
    bool publishRet = EventFwk::CommonEventManager::PublishCommonEvent(commonData);
    LOGI("CommonEventPublisher PublishCommonEvent ret=%{public}d, id=%{public}s", publishRet, volume.GetId().c_str());
    PublishOpticalDriveVolumeStateChange(notifyCode, volume);
}

void CommonEventPublisher::PublishVolumeResult(VolumeState notifyCode, const VolumeExternal &volume)
{
    AAFwk::Want want;
    AAFwk::WantParams wantParams;
    wantParams.SetParam("id", AAFwk::String::Box(volume.GetId()));
    wantParams.SetParam("diskId", AAFwk::String::Box(volume.GetDiskId()));
    wantParams.SetParam("fsUuid", AAFwk::String::Box(volume.GetUuid()));
    wantParams.SetParam("flags", AAFwk::Integer::Box(volume.GetFlags()));
    wantParams.SetParam("volumeState", AAFwk::Integer::Box(static_cast<int32_t>(notifyCode)));

    bool actionSet = false;
    for (const auto &info : STATE_INFOS) {
        if (info.state == notifyCode) {
            LOGI("CommonEventPublisher volume result evt %{public}s id=%{public}s",
                info.logMessage, volume.GetId().c_str());
            want.SetAction(info.eventAction);
            actionSet = true;
            break;
        }
    }

    if (!actionSet) {
        LOGW("CommonEventPublisher skip publish: no action for volumeState=%{public}d id=%{public}s",
             static_cast<int32_t>(notifyCode), volume.GetId().c_str());
        return;
    }

    want.SetParams(wantParams);
    EventFwk::CommonEventData commonData{want};
    bool publishRet = EventFwk::CommonEventManager::PublishCommonEvent(commonData);
    LOGI("CommonEventPublisher PublishCommonEvent ret=%{public}d, id=%{public}s", publishRet, volume.GetId().c_str());
}

// 异常卷广播字段取最小集：复用 master 既有五字段（id/diskId/fsUuid/flags/volumeState）保证向后兼容，
// 追加 reasonCode（封闭枚举，跨版本稳定）与 reason（稳定英文原因短语，未知码回落 "unknown"）
// 供应用区分失败环节并引导恢复；本地化文案由应用按码值自行处理；
// devPath 由 id 推导（/dev/block/<id>，语义与 id 等价，无额外敏感暴露），按需求下发供应用直接消费。
AAFwk::Want CommonEventPublisher::BuildVolumeAbnormalWant(const VolumeExternal &volume, int32_t reasonCode)
{
    AAFwk::Want want;
    AAFwk::WantParams wantParams;
    wantParams.SetParam("id", AAFwk::String::Box(volume.GetId()));
    wantParams.SetParam("diskId", AAFwk::String::Box(volume.GetDiskId()));
    wantParams.SetParam("fsUuid", AAFwk::String::Box(volume.GetUuid()));
    wantParams.SetParam("flags", AAFwk::Integer::Box(volume.GetFlags()));
    wantParams.SetParam("volumeState", AAFwk::Integer::Box(static_cast<int32_t>(DAMAGED)));
    wantParams.SetParam("reasonCode", AAFwk::Integer::Box(reasonCode));
    wantParams.SetParam("reason", AAFwk::String::Box(ReasonCodeToMessage(reasonCode)));
    wantParams.SetParam("devPath", AAFwk::String::Box(std::string(DEV_BLOCK) + volume.GetId()));
    want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_DISK_UNMOUNTABLE);
    want.SetParams(wantParams);
    return want;
}

void CommonEventPublisher::PublishVolumeAbnormal(const VolumeExternal &volume, int32_t reasonCode)
{
    AAFwk::Want want = BuildVolumeAbnormalWant(volume, reasonCode);
    EventFwk::CommonEventData commonData{want};
    bool publishRet = EventFwk::CommonEventManager::PublishCommonEvent(commonData);
    LOGI("CommonEventPublisher PublishCommonEvent ret=%{public}d, id=%{public}s, reasonCode=%{public}d", publishRet,
         volume.GetId().c_str(), reasonCode);
}

void CommonEventPublisher::PublishDiskAbnormal(const std::string &diskId, int32_t reasonCode)
{
    AAFwk::Want want;
    AAFwk::WantParams wantParams;
    wantParams.SetParam("diskId", AAFwk::String::Box(diskId));
    wantParams.SetParam("volumeState", AAFwk::Integer::Box(static_cast<int32_t>(DAMAGED)));
    wantParams.SetParam("reasonCode", AAFwk::Integer::Box(reasonCode));
    wantParams.SetParam("reason", AAFwk::String::Box(ReasonCodeToMessage(reasonCode)));
    wantParams.SetParam("devPath", AAFwk::String::Box(std::string(DEV_BLOCK) + diskId));
    want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_DISK_UNMOUNTABLE);
    want.SetParams(wantParams);
    EventFwk::CommonEventData commonData{want};
    bool publishRet = EventFwk::CommonEventManager::PublishCommonEvent(commonData);
    LOGI("CommonEventPublisher PublishDiskAbnormal ret=%{public}d, diskId=%{public}s, reasonCode=%{public}d",
         publishRet, diskId.c_str(), reasonCode);
}

void CommonEventPublisher::PublishDiskChange(DiskEventKind kind, const Disk &disk)
{
    AAFwk::Want want;
    AAFwk::WantParams wantParams;
    wantParams.SetParam("diskId", AAFwk::String::Box(disk.GetDiskId()));
    wantParams.SetParam("sizeBytes", AAFwk::Integer::Box(disk.GetSizeBytes()));
    wantParams.SetParam("sysPath", AAFwk::String::Box(disk.GetSysPath()));
    wantParams.SetParam("flag", AAFwk::Integer::Box(disk.GetDiskType()));
    // vendor：U 盘为 SCSI vendor 串、SD 卡为 manfid 映射厂商名
    wantParams.SetParam("vendor", AAFwk::String::Box(disk.GetVendor()));

    if (kind == DiskEventKind::MOUNTED) {
        // 与 storage_daemon DiskInfo::DiskState::MOUNTED 一致（枚举首项为 0）
        wantParams.SetParam("diskState", AAFwk::Integer::Box(0));
        want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_DISK_MOUNTED);
        LOGI("CommonEventPublisher DISK_MOUNTED diskId=%{public}s", disk.GetDiskId().c_str());
    } else {
        want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_DISK_REMOVED);
        LOGI("CommonEventPublisher DISK_REMOVED diskId=%{public}s", disk.GetDiskId().c_str());
    }

    want.SetParams(wantParams);
    EventFwk::CommonEventData commonData{want};
    bool publishRet = EventFwk::CommonEventManager::PublishCommonEvent(commonData);
    LOGI("CommonEventPublisher PublishCommonEvent ret=%{public}d diskId=%{public}s", publishRet,
         disk.GetDiskId().c_str());
    PublishOpticalDriveDiskStateChange(kind, disk);
}
} // namespace DiskManager
} // namespace OHOS
