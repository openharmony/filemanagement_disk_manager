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

#ifndef OHOS_DISK_MANAGER_DISK_UEVENT_BOOTSTRAP_H
#define OHOS_DISK_MANAGER_DISK_UEVENT_BOOTSTRAP_H

#include "uevent_env_parser.h"
#include "disk_config.h"
#include "storage_spec_models.h"

#include <list>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace OHOS {
namespace DiskManager {

/**
 * 解析块设备（disk）uevent，并驱动外置盘初始化：创建设备节点、读分区表、更新状态、按需挂载。
 * 需 root 的操作经 StorageDaemonAdapter 调用 IStorageDaemon（与 storage_daemon Netlink 处理链对齐）。
 */
class UeventBootstrap {
public:
    static int32_t OnBlockDiskUevent(const std::string &rawUeventMsg);
    static void Init();
    static uint32_t MatchConfig(const UeventEnv &env);

    /** 复用 DiscoverPartitionsAndVolumes；Partition 完成后调用，不发布新盘事件。 */
    static int32_t RediscoverDiskVolumes(const std::string &diskId);

    static void ResetPartitionSnapshotForTest();

private:
    static int32_t HandleDiskRemove(const UeventEnv &env);
    /** 首次出现 / 重新枚举：发布磁盘事件（若本事件首次见到该 diskId）。 */
    static int32_t HandleDiskAdd(const UeventEnv &env);
    /** change 刷新分区与卷；内置数据盘 Partition 中跳过（由 RediscoverDiskVolumes 处理）。 */
    static int32_t HandleDiskChange(const UeventEnv &env);
#ifdef CDC_STORAGE
    /** 车机：分发 add/remove/change，并在处理超时时上报。 */
    static int32_t HandleBlockDiskUevent(const UeventEnv &env);
#endif
    static int32_t DiscoverPartitionsAndVolumes(const UeventEnv &env, bool publishNewDiskEvent);
    static std::vector<std::string> SplitLine(std::string &line, std::string &token);
    static bool ParasConfig();
    static bool ParasConfigFile(const std::string &configPath);

    static void ComputePartitionDiff(const std::string &diskId,
                                     const std::vector<PartitionRecord> &newParts,
                                     std::vector<PartitionRecord> &added,
                                     std::vector<PartitionRecord> &removed);
    static void ClearPartitionSnapshot(const std::string &diskId);

private:
    static std::list<DiskConfig> diskConfigList_;
    static std::mutex diskConfigListMutex_;

    static std::map<std::string, std::vector<PartitionRecord>> diskPartsSnapshot_;
    static std::mutex diskPartsSnapshotMutex_;
};

} // namespace DiskManager
} // namespace OHOS

#endif // OHOS_DISK_MANAGER_DISK_UEVENT_BOOTSTRAP_H
