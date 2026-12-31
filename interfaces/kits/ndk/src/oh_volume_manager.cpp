/**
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

#include "oh_volume_manager.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <future>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "disk.h"
#include "disk_manager_client.h"
#include "disk_manager_errno.h"
#include "disk_manager_hilog.h"
#include "disk_manager_napi_errno.h"
#include "securec.h"
#include "volume_external.h"

#include "nlohmann/json.hpp"

namespace {
constexpr int32_t DISK_TYPE_SD_FLAG = 1;
constexpr int32_t DISK_TYPE_USB_FLAG = 2;
constexpr int32_t DISK_TYPE_CD_FLAG = 3;
constexpr const char *PLACEHOLDER_VOLUME_ID = "0";
constexpr const char *ODD_DISK_ID_PREFIX = "vol-11";
constexpr int32_t VOLUME_STATE_UNMOUNTED = 0;
constexpr int32_t VOLUME_STATE_CHECKING = 1;
constexpr int32_t VOLUME_STATE_MOUNTED = 2;
constexpr int32_t VOLUME_STATE_EJECTING = 3;
constexpr int32_t VOLUME_STATE_BUSY = 4;
#ifdef PC_CAPABILITY_ENABLE
constexpr int32_t BURN_PROGRESS_POLL_INTERVAL_MS = 500;
constexpr int32_t BURN_RAW_WRITE_DONE = 100;
constexpr int32_t BURN_RAW_VERIFY_STAGE = 101;
constexpr uint32_t BURN_PROGRESS_COMPLETE = 100;
constexpr uint32_t BURN_PROGRESS_MAX_BEFORE_DONE = 99;
constexpr uint32_t BURN_PHASE_TOTAL = 100;
constexpr uint32_t BURN_VERIFY_BASE_PROGRESS = 90;
constexpr int32_t BURN_PROGRESS_FINISH_STEP_MS = 30;
constexpr int32_t BURN_PROGRESS_FINISH_MIN_MS = 400;
constexpr int32_t BURN_PROGRESS_FINISH_MAX_MS = 2000;
constexpr uint32_t BURN_PROGRESS_FINISH_MIN_STEPS = 10;
constexpr uint32_t BURN_PROGRESS_FINISH_MAX_STEPS = 40;
constexpr int32_t VERIFY_PROGRESS_CD_DURATION_MS = 5 * 60 * 1000;
constexpr int32_t VERIFY_PROGRESS_DVD_DURATION_MS = 10 * 60 * 1000;
constexpr char ISO_IMAGE_SUFFIX[] = ".iso";
constexpr const char *FS_TYPE_UDF_UPPER = "UDF";
constexpr const char *FS_TYPE_UDF_LOWER = "udf";
constexpr const char *FS_TYPE_ISO9660_UPPER = "ISO9660";
constexpr const char *FS_TYPE_ISO9660_LOWER = "iso9660";
#endif

const std::unordered_map<int32_t, OH_VolumeManager_ErrorCode> g_errCodeTable {
    { OHOS::DiskManager::E_OK,                            OH_VOLUME_MANAGER_OK },
    { OHOS::DiskManager::E_PERMISSION_DENIED,             OH_VOLUME_MANAGER_PERMISSION_DENIED },
    { OHOS::DiskManager::E_PARAMS_INVALID,                OH_VOLUME_MANAGER_INVALID_INPUT },
    { OHOS::DiskManager::E_NOT_SUPPORT,                   OH_VOLUME_MANAGER_NOT_SUPPORTED },
    { OHOS::E_VOL_UMOUNT_ERR,                             OH_VOLUME_MANAGER_BURN_FAILED },
    { OHOS::DiskManager::E_SA_IS_NULLPTR,                 OH_VOLUME_MANAGER_IPC_FAILED },
    { OHOS::DiskManager::E_REMOTE_IS_NULLPTR,             OH_VOLUME_MANAGER_IPC_FAILED },
    { OHOS::DiskManager::E_SERVICE_IS_NULLPTR,            OH_VOLUME_MANAGER_IPC_FAILED },
    { OHOS::E_WRITE_PARCEL_ERR,                           OH_VOLUME_MANAGER_IPC_FAILED },
    { OHOS::E_WRITE_REPLY_ERR,                            OH_VOLUME_MANAGER_IPC_FAILED },
    { OHOS::E_WRITE_DESCRIPTOR_ERR,                       OH_VOLUME_MANAGER_IPC_FAILED },
    { OHOS::DiskManager::E_ERASE_FAILED,                  OH_VOLUME_MANAGER_ERASE_FAILED },
    { OHOS::DiskManager::E_DISC_TYPE_NOT_SUPPORTED,       OH_VOLUME_MANAGER_UNSUPPORTED_DISC_TYPE },
    { OHOS::DiskManager::E_DISC_CLOSE_NOT_SUPPORTED,      OH_VOLUME_MANAGER_DISC_CLOSE_NOT_SUPPORTED },
    { OHOS::DiskManager::E_INCREMENTAL_BURN_NOT_SUPPORTED,
      OH_VOLUME_MANAGER_INCREMENTAL_BURN_NOT_SUPPORTED },
    { OHOS::DiskManager::E_OPTICAL_DRIVE_BUSY,            OH_VOLUME_MANAGER_OPTICAL_DRIVE_BUSY },
    { OHOS::DiskManager::E_BURN_FAILED,                   OH_VOLUME_MANAGER_BURN_FAILED },
    { OHOS::DiskManager::E_FILE_TOO_LARGE,                OH_VOLUME_MANAGER_FILE_TOO_LARGE },
    { OHOS::DiskManager::E_BURN_NOSPC,                    OH_VOLUME_MANAGER_INSUFFICIENT_SPACE },
    { OHOS::DiskManager::E_BURN_VERIFY_FAILED,            OH_VOLUME_MANAGER_DATA_CONSISTENCY_VERIFY_FAILED },
};

OH_VolumeManager_ErrorCode Convert2NdkErrNum(int32_t errNum)
{
    auto iter = g_errCodeTable.find(errNum);
    if (iter != g_errCodeTable.end()) {
        return iter->second;
    }
    return static_cast<OH_VolumeManager_ErrorCode>(errNum);
}

char *StrDupUnsafe(const std::string &str)
{
    char *dupStr = static_cast<char *>(malloc(str.size() + 1));
    if (dupStr != nullptr) {
        if (memcpy_s(dupStr, str.size() + 1, str.c_str(), str.size() + 1) != 0) {
            free(dupStr);
            return nullptr;
        }
    }
    return dupStr;
}

OH_VolumeManager_DiskType MapDiskType(int32_t type)
{
    switch (type) {
        case DISK_TYPE_SD_FLAG: return OH_VOLUME_MANAGER_SD_CARD;
        case DISK_TYPE_USB_FLAG: return OH_VOLUME_MANAGER_USB_FLASH;
        case DISK_TYPE_CD_FLAG: return OH_VOLUME_MANAGER_CD_DVD_BD;
        default: return OH_VOLUME_MANAGER_UNKNOWN_DISK_TYPE;
    }
}

OH_VolumeManager_State MapVolumeState(int32_t state)
{
    switch (state) {
        case VOLUME_STATE_UNMOUNTED: return OH_VOLUME_MANAGER_UNMOUNTED;
        case VOLUME_STATE_CHECKING: return OH_VOLUME_MANAGER_CHECKING;
        case VOLUME_STATE_MOUNTED: return OH_VOLUME_MANAGER_MOUNTED;
        case VOLUME_STATE_EJECTING: return OH_VOLUME_MANAGER_EJECTING;
        case VOLUME_STATE_BUSY: return OH_VOLUME_MANAGER_BUSY;
        default: return OH_VOLUME_MANAGER_UNMOUNTED;
    }
}

std::string AssembleOpticalDriveInfo(const std::string &extraInfo)
{
    if (extraInfo.empty()) {
        return "";
    }
    nlohmann::json root = nlohmann::json::parse(extraInfo, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return "";
    }
    if (!root.contains("ODD_INFO") || !root["ODD_INFO"].is_object()) {
        return "";
    }
    const auto &oddInfo = root["ODD_INFO"];
    nlohmann::json opticalInfo;
    if (oddInfo.contains("MAX_WRITE_SPEED") && oddInfo["MAX_WRITE_SPEED"].is_string()) {
        opticalInfo["MaxBurnSpeed"] = oddInfo["MAX_WRITE_SPEED"].get<std::string>();
    }
    if (oddInfo.contains("DRIVE_TYPE") && oddInfo["DRIVE_TYPE"].is_string()) {
        opticalInfo["DriveType"] = oddInfo["DRIVE_TYPE"].get<std::string>();
    }
    if (oddInfo.contains("ODD_DRIVER_TYPE") && oddInfo["ODD_DRIVER_TYPE"].is_string()) {
        std::string driverType = oddInfo["ODD_DRIVER_TYPE"].get<std::string>();
        if (driverType == "usb-storage") {
            opticalInfo["DriveType"] = "external";
        } else if (driverType == "AHCI") {
            opticalInfo["DriveType"] = "internal";
        }
    }
    return opticalInfo.dump();
}

std::string AssembleOpticalDiscInfo(const std::string &extraInfo)
{
    if (extraInfo.empty()) {
        return "";
    }
    nlohmann::json root = nlohmann::json::parse(extraInfo, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return "";
    }
    if (!root.contains("ODD_INFO") || !root["ODD_INFO"].is_object()) {
        return "";
    }
    const auto &oddInfo = root["ODD_INFO"];
    nlohmann::json opticalInfo;
    if (oddInfo.contains("DISC_TYPE") && oddInfo["DISC_TYPE"].is_string()) {
        opticalInfo["DiscType"] = oddInfo["DISC_TYPE"].get<std::string>();
    }
    if (oddInfo.contains("SPEED_INFO") && oddInfo["SPEED_INFO"].is_array()) {
        nlohmann::json speedArray = nlohmann::json::array();
        for (const auto &speed : oddInfo["SPEED_INFO"]) {
            if (speed.is_string()) {
                speedArray.push_back(speed.get<std::string>());
            }
        }
        opticalInfo["SupportSpeed"] = speedArray;
    }
    if (oddInfo.contains("DISC_STATE") && oddInfo["DISC_STATE"].is_number_integer()) {
        opticalInfo["IsEmptyDisc"] = (oddInfo["DISC_STATE"].get<int32_t>() == 1);
    }
    if (oddInfo.contains("DISC_CLOSE_STATUS") && oddInfo["DISC_CLOSE_STATUS"].is_number_integer()) {
        opticalInfo["DiscCloseStatus"] = oddInfo["DISC_CLOSE_STATUS"].get<int32_t>();
        LOGI("AssembleOpticalDiscInfo DiscCloseStatus=%{public}d",
            opticalInfo["DiscCloseStatus"].get<int32_t>());
    }
    if (oddInfo.contains("UDF_REV") && oddInfo["UDF_REV"].is_string()) {
        opticalInfo["FsVersion"] = oddInfo["UDF_REV"].get<std::string>();
    }
    return opticalInfo.dump();
}

#ifdef PC_CAPABILITY_ENABLE
bool HasControlChar(const char *val)
{
    if (val == nullptr) {
        return false;
    }
    for (const char *p = val; *p != '\0'; ++p) {
        if (*p == '\n' || *p == '\r' || *p == '=') {
            return true;
        }
    }
    return false;
}

void AppendOption(std::ostringstream &oss, const char *key, const char *val)
{
    if (val != nullptr && val[0] != '\0' && !HasControlChar(val)) {
        oss << key << '=' << val << '\n';
    }
}

void AppendOption(std::ostringstream &oss, const char *key, bool val)
{
    oss << key << '=' << (val ? "true" : "false") << '\n';
}

bool HasIsoImageSuffix(const char *path)
{
    const std::string pathStr(path);
    constexpr size_t suffixLen = sizeof(ISO_IMAGE_SUFFIX) - 1;
    if (pathStr.size() < suffixLen) {
        return false;
    }
    return pathStr.compare(pathStr.size() - suffixLen, suffixLen, ISO_IMAGE_SUFFIX) == 0;
}

std::string NormalizeBurnFsType(const char *fsType)
{
    if (fsType == nullptr) {
        return "";
    }
    if (strcmp(fsType, FS_TYPE_UDF_UPPER) == 0) {
        return FS_TYPE_UDF_LOWER;
    }
    if (strcmp(fsType, FS_TYPE_ISO9660_UPPER) == 0) {
        return FS_TYPE_ISO9660_LOWER;
    }
    return fsType;
}

std::string BuildNdkBurnOptions(const OH_VolumeManager_BurnOption &option)
{
    std::ostringstream oss;
    AppendOption(oss, "diskName", option.description);
    AppendOption(oss, "burnPath", option.dirUri);
    AppendOption(oss, "isIsoImage", option.isIsoImage);
    AppendOption(oss, "burnSpeed", option.burnSpeed);
    const std::string fsType = NormalizeBurnFsType(option.fsType);
    AppendOption(oss, "fsType", fsType.c_str());
    AppendOption(oss, "isCloseDisc", option.isCloseDisc);
    AppendOption(oss, "isVerifyBurn", option.isVerifyBurn);
    return oss.str();
}
#endif

#ifdef PC_CAPABILITY_ENABLE
// Burn progress state machine.
// Raw values from storage_daemon via GetVolumeOpProcess: 0..100 for write
// progress (often absent, in which case a time-based estimate is used), 101
// for the verification stage (only when isVerifyBurn is set).
// A burn is modelled as ordered REAL/FAKE phases. A REAL phase maps raw 0..100
// into its weight span with a time-based fallback; a FAKE phase advances
// linearly over a fixed duration. Fallback rates match the file manager
// (CD: 0.5%/s, DVD/BD: 1%/s).
// Four scenarios:
//   CD       : A1(real,5) A2(fake 20s,10) A3(real,65) B(fake 40s,20)
//   CD ISO   : A1(real,10) A2(real,70) B(fake 40s,20)
//   DVD      : A(real,70) B(fake 30s,30)
//   DVD ISO  : A(fake 10s,10) B(real,90)
// The burn phases are compressed to 0..90 when verification is enabled, and
// the verification stage continues from 90 to 99 (100 on completion).

enum class BurnPhaseKind {
    REAL,
    FAKE,
};

struct BurnPhase {
    BurnPhaseKind kind;
    uint32_t weight;
    int32_t durationMs;
};

// CD non-ISO: A1(real,5) A2(fake 20s,10) A3(real,65) B(fake 40s,20)
const BurnPhase CD_BURN_PHASES[] = {
    { BurnPhaseKind::REAL,  5,  5 * 2000 },
    { BurnPhaseKind::FAKE, 10,    20000 },
    { BurnPhaseKind::REAL, 65, 65 * 2000 },
    { BurnPhaseKind::FAKE, 20,    40000 },
};

// CD ISO: A1(real,10) A2(real,70) B(fake 40s,20)
const BurnPhase CD_ISO_BURN_PHASES[] = {
    { BurnPhaseKind::REAL, 10, 10 * 2000 },
    { BurnPhaseKind::REAL, 70, 70 * 2000 },
    { BurnPhaseKind::FAKE, 20,    40000 },
};

// DVD non-ISO: A(real,70) B(fake 30s,30)
const BurnPhase DVD_BURN_PHASES[] = {
    { BurnPhaseKind::REAL, 70, 70 * 1000 },
    { BurnPhaseKind::FAKE, 30,    30000 },
};

// DVD ISO: A(fake 10s,10) B(real,90)
const BurnPhase DVD_ISO_BURN_PHASES[] = {
    { BurnPhaseKind::FAKE, 10,    10000 },
    { BurnPhaseKind::REAL, 90, 90 * 1000 },
};

struct BurnProgressState {
    const BurnPhase *phases = nullptr;
    size_t phaseCount = 0;
    size_t phaseIndex = 0;
    uint32_t phaseBase = 0;
    std::chrono::steady_clock::time_point phaseStart;
    int32_t rawMax = -1;
    bool sawRawBelowDone = false;
    bool sawFreshRawProgress = false;
    uint32_t displayed = 0;
    bool finished = false;
    bool verifyEnabled = false;
    bool verifying = false;
    std::chrono::steady_clock::time_point verifyStart;
    int32_t verifyDurationMs = 0;
};

uint32_t GetBurnProgressLimit(const BurnProgressState &state)
{
    return state.verifyEnabled ? BURN_VERIFY_BASE_PROGRESS : BURN_PROGRESS_MAX_BEFORE_DONE;
}

void ResetBurnProgress(BurnProgressState &state, const BurnPhase *phases, size_t phaseCount)
{
    state = BurnProgressState {};
    state.phases = phases;
    state.phaseCount = phaseCount;
    state.phaseStart = std::chrono::steady_clock::now();
}

void AdvanceBurnPhase(BurnProgressState &state)
{
    if (state.phaseIndex < state.phaseCount) {
        state.phaseBase += state.phases[state.phaseIndex].weight;
    }
    ++state.phaseIndex;
    state.rawMax = -1;
    state.sawRawBelowDone = false;
    state.phaseStart = std::chrono::steady_clock::now();
}

uint32_t TimeFraction(int64_t elapsedMs, uint32_t weight, int32_t durationMs)
{
    if (durationMs <= 0 || elapsedMs <= 0) {
        return 0;
    }
    int64_t totalWeight = static_cast<int64_t>(weight);
    int64_t totalDuration = static_cast<int64_t>(durationMs);
    int64_t value = elapsedMs * totalWeight / totalDuration;
    return static_cast<uint32_t>(std::min<int64_t>(value, totalWeight));
}

uint32_t ComputeVerifyProgress(BurnProgressState &state,
    std::chrono::steady_clock::time_point now)
{
    uint32_t verifyBase = GetBurnProgressLimit(state);
    if (!state.verifying) {
        state.verifying = true;
        state.verifyStart = now;
        state.displayed = std::max(state.displayed, verifyBase);
    }
    uint32_t value = BURN_PROGRESS_MAX_BEFORE_DONE;
    if (state.verifyDurationMs > 0) {
        int64_t elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - state.verifyStart).count();
        uint32_t verifySpan = BURN_PROGRESS_MAX_BEFORE_DONE - verifyBase;
        int64_t add = std::min<int64_t>(
            elapsedMs * static_cast<int64_t>(verifySpan) / state.verifyDurationMs,
            static_cast<int64_t>(verifySpan));
        value = verifyBase + static_cast<uint32_t>(std::max<int64_t>(add, 0));
    }
    state.displayed = std::max(state.displayed, value);
    return state.displayed;
}

uint32_t ComputeRealPhaseProgress(BurnProgressState &state, const BurnPhase &phase,
    int32_t rawProgress, int64_t elapsedMs)
{
    if (rawProgress >= 0) {
        if (rawProgress < BURN_RAW_WRITE_DONE) {
            state.sawRawBelowDone = true;
        }
        // Ignore a stale 100/101 until this pass has seen a value below 100.
        if (state.sawRawBelowDone && rawProgress > state.rawMax) {
            state.rawMax = rawProgress;
        }
    }
    uint32_t realValue = state.phaseBase;
    if (state.sawRawBelowDone && state.rawMax > 0) {
        realValue = state.phaseBase + static_cast<uint32_t>(
            static_cast<int64_t>(state.rawMax) * phase.weight / BURN_RAW_WRITE_DONE);
    }
    uint32_t fallbackValue =
        state.phaseBase + TimeFraction(elapsedMs, phase.weight, phase.durationMs);
    return std::max(realValue, fallbackValue);
}

bool IsVerifyStage(const BurnProgressState &state, int32_t rawProgress)
{
    if (!state.verifyEnabled || rawProgress != BURN_RAW_VERIFY_STAGE) {
        return false;
    }
    return state.sawFreshRawProgress || state.phaseIndex >= state.phaseCount;
}

uint32_t ComputeBurnProgress(BurnProgressState &state, int32_t rawProgress,
    std::chrono::steady_clock::time_point now)
{
    if (state.finished) {
        return BURN_PROGRESS_COMPLETE;
    }

    if (rawProgress >= 0 && rawProgress < BURN_RAW_WRITE_DONE) {
        state.sawFreshRawProgress = true;
    }
    // Verification stage: advance smoothly from 90 to 99 over the verify
    // duration (CD 5min / DVD 10min / BD 20min).
    // Ignore a stale 101 left by the previous burn until this pass has observed
    // fresh write progress or estimated burn phases have completed.
    if (state.verifying || IsVerifyStage(state, rawProgress)) {
        return ComputeVerifyProgress(state, now);
    }

    if (state.phases == nullptr || state.phaseIndex >= state.phaseCount) {
        return GetBurnProgressLimit(state);
    }

    // Advance over completed phases (bounded by phaseCount).
    while (state.phaseIndex < state.phaseCount) {
        const BurnPhase &phase = state.phases[state.phaseIndex];
        uint32_t phaseEnd = state.phaseBase + phase.weight;
        int64_t elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - state.phaseStart).count();
        bool phaseDone = false;
        uint32_t value = state.phaseBase;

        if (phase.kind == BurnPhaseKind::FAKE) {
            value = state.phaseBase + TimeFraction(elapsedMs, phase.weight, phase.durationMs);
            phaseDone = (phase.durationMs <= 0) || (elapsedMs >= phase.durationMs);
        } else {
            value = ComputeRealPhaseProgress(state, phase, rawProgress, elapsedMs);
            phaseDone = (state.sawRawBelowDone && state.rawMax >= BURN_RAW_WRITE_DONE) ||
                (phase.durationMs > 0 && elapsedMs >= phase.durationMs);
        }

        value = std::min(value, phaseEnd);
        uint32_t burnLimit = GetBurnProgressLimit(state);
        uint32_t scaledValue = value;
        if (state.verifyEnabled) {
            scaledValue = static_cast<uint32_t>(
                static_cast<uint64_t>(value) * burnLimit / BURN_PHASE_TOTAL);
        }
        scaledValue = std::min(scaledValue, burnLimit);
        state.displayed = std::max(state.displayed, scaledValue);

        if (!phaseDone) {
            break;
        }
        AdvanceBurnPhase(state);
    }
    return state.displayed;
}

// Emit progress changes in small steps to avoid abrupt jumps on the progress bar.
void ReportProgressRange(uint32_t fromProgress, uint32_t toProgress, void (*callback)(uint32_t))
{
    if (toProgress <= fromProgress) {
        return;
    }
    uint32_t progressRange = toProgress - fromProgress;
    uint32_t totalSteps = std::min<uint32_t>(progressRange, BURN_PROGRESS_FINISH_MAX_STEPS);
    if (totalSteps > 1 && totalSteps < BURN_PROGRESS_FINISH_MIN_STEPS) {
        totalSteps = std::min<uint32_t>(progressRange, BURN_PROGRESS_FINISH_MIN_STEPS);
    }
    int32_t totalDurationMs = static_cast<int32_t>(progressRange) * BURN_PROGRESS_FINISH_STEP_MS;
    totalDurationMs = std::max(BURN_PROGRESS_FINISH_MIN_MS,
        std::min(BURN_PROGRESS_FINISH_MAX_MS, totalDurationMs));
    int32_t stepDurationMs = std::max<int32_t>(1,
        totalDurationMs / static_cast<int32_t>(totalSteps));
    for (uint32_t i = 1; i <= totalSteps; ++i) {
        callback(fromProgress + progressRange * i / totalSteps);
        if (i < totalSteps) {
            std::this_thread::sleep_for(std::chrono::milliseconds(stepDurationMs));
        }
    }
}

void ReportBurnComplete(uint32_t fromProgress, void (*callback)(uint32_t))
{
    if (fromProgress >= BURN_PROGRESS_COMPLETE) {
        return;
    }
    callback(BURN_PROGRESS_COMPLETE);
}

bool GetOpticalDiscType(const std::string &volumeId, std::string &discType)
{
    std::vector<OHOS::DiskManager::VolumeExternal> volumes;
    int32_t err = OHOS::DiskManager::DiskManagerClient::GetInstance().GetAllVolumes(volumes);
    if (err != OHOS::DiskManager::E_OK) {
        LOGE("GetOpticalDiscType GetAllVolumes failed, err=%{public}d", err);
        return false;
    }
    for (const auto &volume : volumes) {
        if (volume.GetId() != volumeId && volume.GetUuid() != volumeId) {
            continue;
        }
        std::string discInfoStr = AssembleOpticalDiscInfo(volume.GetExtraInfo());
        if (discInfoStr.empty()) {
            return false;
        }
        nlohmann::json root = nlohmann::json::parse(discInfoStr, nullptr, false);
        if (root.is_discarded() || !root.is_object() ||
            !root.contains("DiscType") || !root["DiscType"].is_string()) {
            return false;
        }
        discType = root["DiscType"].get<std::string>();
        return true;
    }
    return false;
}

void SelectBurnPhases(const std::string &discType, bool isIso,
    const BurnPhase *&phases, size_t &phaseCount, int32_t &verifyDurationMs)
{
    bool isCd = !discType.empty() && discType.find("CD") != std::string::npos;

    phases = DVD_BURN_PHASES;
    phaseCount = sizeof(DVD_BURN_PHASES) / sizeof(DVD_BURN_PHASES[0]);
    if (isCd && isIso) {
        phases = CD_ISO_BURN_PHASES;
        phaseCount = sizeof(CD_ISO_BURN_PHASES) / sizeof(CD_ISO_BURN_PHASES[0]);
    } else if (isCd) {
        phases = CD_BURN_PHASES;
        phaseCount = sizeof(CD_BURN_PHASES) / sizeof(CD_BURN_PHASES[0]);
    } else if (isIso) {
        phases = DVD_ISO_BURN_PHASES;
        phaseCount = sizeof(DVD_ISO_BURN_PHASES) / sizeof(DVD_ISO_BURN_PHASES[0]);
    }
    verifyDurationMs = isCd ? VERIFY_PROGRESS_CD_DURATION_MS : VERIFY_PROGRESS_DVD_DURATION_MS;
}

int32_t QueryRawProgress(const std::string &volumeIdStr, bool &queryFailureLogged)
{
    int32_t rawProgress = -1;
    int32_t ret = OHOS::DiskManager::DiskManagerClient::GetInstance().GetVolumeOpProcess(
        volumeIdStr, rawProgress);
    if (ret == OHOS::DiskManager::E_OK) {
        queryFailureLogged = false;
        if (rawProgress > BURN_RAW_VERIFY_STAGE) {
            rawProgress = BURN_RAW_VERIFY_STAGE;
        }
        return rawProgress;
    }
    if (!queryFailureLogged) {
        LOGW("GetVolumeOpProcess failed, err=%{public}d, fallback to time-based", ret);
        queryFailureLogged = true;
    }
    return -1;
}

void PollBurnProgress(std::future<int32_t> &future, const std::string &volumeIdStr,
    BurnProgressState &progress, uint32_t &lastReportedProgress,
    void (*callback)(uint32_t))
{
    bool queryFailureLogged = false;
    while (future.wait_for(std::chrono::milliseconds(BURN_PROGRESS_POLL_INTERVAL_MS)) !=
        std::future_status::ready) {
        int32_t rawProgress = progress.verifying ? -1 :
            QueryRawProgress(volumeIdStr, queryFailureLogged);

        bool wasVerifying = progress.verifying;
        uint32_t currentProgress = ComputeBurnProgress(progress, rawProgress,
            std::chrono::steady_clock::now());
        if (!wasVerifying && progress.verifying) {
            ReportProgressRange(lastReportedProgress, currentProgress, callback);
            lastReportedProgress = std::max(lastReportedProgress, currentProgress);
            continue;
        }
        if (currentProgress > lastReportedProgress) {
            lastReportedProgress = currentProgress;
            callback(currentProgress);
        }
    }
}
#endif

void FreeDiskFields(OH_VolumeManager_Disk &disk)
{
    free(disk.diskId);
    disk.diskId = nullptr;
    if (disk.volumeIds != nullptr) {
        for (uint32_t i = 0; i < disk.volumeIdsCount; ++i) {
            free(const_cast<char *>(disk.volumeIds[i]));
        }
        free(disk.volumeIds);
        disk.volumeIds = nullptr;
    }
    free(disk.opticalDriveInfo);
    disk.opticalDriveInfo = nullptr;
}

void FillDiskVolumeIds(OH_VolumeManager_Disk &diskInfo, const std::vector<std::string> &volumeIds)
{
    diskInfo.volumeIdsCount = static_cast<uint32_t>(volumeIds.size());
    if (volumeIds.empty()) {
        return;
    }
    diskInfo.volumeIds = static_cast<const char **>(
        calloc(volumeIds.size(), sizeof(char *)));
    if (diskInfo.volumeIds == nullptr) {
        diskInfo.volumeIdsCount = 0;
        return;
    }
    for (size_t j = 0; j < volumeIds.size(); ++j) {
        diskInfo.volumeIds[j] = StrDupUnsafe(volumeIds[j]);
    }
}

void FillDiskInfo(OH_VolumeManager_Disk &diskInfo, const OHOS::DiskManager::Disk &srcDisk)
{
    diskInfo.diskId = StrDupUnsafe(srcDisk.GetDiskId());
    diskInfo.type = MapDiskType(srcDisk.GetDiskType());
    FillDiskVolumeIds(diskInfo, srcDisk.GetVolumeIds());
    diskInfo.busNum = static_cast<uint32_t>(srcDisk.GetBusnum());
    diskInfo.devAddress = static_cast<uint32_t>(srcDisk.GetDevAddress());
    if (srcDisk.GetDiskType() == DISK_TYPE_CD_FLAG) {
        std::string opticalDriveInfo = AssembleOpticalDriveInfo(srcDisk.GetExtraInfo());
        diskInfo.opticalDriveInfo = StrDupUnsafe(opticalDriveInfo);
    }
}

void FreeVolumeFields(OH_VolumeManager_Volume &volume)
{
    free(volume.volumeId);
    volume.volumeId = nullptr;
    free(volume.diskId);
    volume.diskId = nullptr;
    free(volume.description);
    volume.description = nullptr;
    free(volume.fsType);
    volume.fsType = nullptr;
    free(volume.path);
    volume.path = nullptr;
    free(volume.opticalDiscInfo);
    volume.opticalDiscInfo = nullptr;
}
} // namespace

OH_VolumeManager_ErrorCode OH_VolumeManager_GetAllDisks(OH_VolumeManager_Disk **disk, uint32_t *count)
{
    if (disk == nullptr || count == nullptr) {
        LOGE("GetAllDisks invalid param");
        return OH_VOLUME_MANAGER_INVALID_ARG;
    }
    *disk = nullptr;
    *count = 0;

    std::vector<OHOS::DiskManager::Disk> vecOfDisk;
    int32_t err = OHOS::DiskManager::DiskManagerClient::GetInstance().GetAllDisks(vecOfDisk);
    if (err != OHOS::DiskManager::E_OK) {
        LOGE("GetAllDisks failed, err=%{public}d", err);
        return Convert2NdkErrNum(err);
    }
    vecOfDisk.erase(std::remove_if(vecOfDisk.begin(), vecOfDisk.end(),
        [](const OHOS::DiskManager::Disk &diskInfo) {
            return diskInfo.GetDiskType() != DISK_TYPE_CD_FLAG;
        }), vecOfDisk.end());
    if (vecOfDisk.empty()) {
        return OH_VOLUME_MANAGER_OK;
    }

    OH_VolumeManager_Disk *diskArray = static_cast<OH_VolumeManager_Disk *>(
        calloc(vecOfDisk.size(), sizeof(OH_VolumeManager_Disk)));
    if (diskArray == nullptr) {
        LOGE("GetAllDisks calloc failed");
        return OH_VOLUME_MANAGER_IPC_FAILED;
    }

    for (size_t i = 0; i < vecOfDisk.size(); ++i) {
        FillDiskInfo(diskArray[i], vecOfDisk[i]);
    }

    *disk = diskArray;
    *count = static_cast<uint32_t>(vecOfDisk.size());
    return OH_VOLUME_MANAGER_OK;
}

OH_VolumeManager_ErrorCode OH_VolumeManager_GetAllVolumes(OH_VolumeManager_Volume **volume, uint32_t *count)
{
    if (volume == nullptr || count == nullptr) {
        LOGE("GetAllVolumes invalid param");
        return OH_VOLUME_MANAGER_INVALID_ARG;
    }
    *volume = nullptr;
    *count = 0;

    std::vector<OHOS::DiskManager::VolumeExternal> vecOfVol;
    int32_t err = OHOS::DiskManager::DiskManagerClient::GetInstance().GetAllVolumes(vecOfVol);
    if (err != OHOS::DiskManager::E_OK) {
        LOGE("GetAllVolumes failed, err=%{public}d", err);
        return Convert2NdkErrNum(err);
    }
    vecOfVol.erase(std::remove_if(vecOfVol.begin(), vecOfVol.end(),
        [](const OHOS::DiskManager::VolumeExternal &volumeInfo) {
            return volumeInfo.GetId() == PLACEHOLDER_VOLUME_ID ||
                   volumeInfo.GetId().rfind(ODD_DISK_ID_PREFIX, 0) != 0;
        }), vecOfVol.end());
    if (vecOfVol.empty()) {
        return OH_VOLUME_MANAGER_OK;
    }

    OH_VolumeManager_Volume *volumeArray = static_cast<OH_VolumeManager_Volume *>(
        calloc(vecOfVol.size(), sizeof(OH_VolumeManager_Volume)));
    if (volumeArray == nullptr) {
        LOGE("GetAllVolumes calloc failed");
        return OH_VOLUME_MANAGER_IPC_FAILED;
    }

    for (size_t i = 0; i < vecOfVol.size(); ++i) {
        const auto &volumeInfo = vecOfVol[i];
        volumeArray[i].volumeId = StrDupUnsafe(volumeInfo.GetId());
        volumeArray[i].diskId = StrDupUnsafe(volumeInfo.GetDiskId());
        volumeArray[i].description = StrDupUnsafe(volumeInfo.GetDescription());
        volumeArray[i].state = volumeInfo.IsOddBusy() ? OH_VOLUME_MANAGER_BUSY :
            MapVolumeState(volumeInfo.GetState());
        volumeArray[i].fsType = StrDupUnsafe(volumeInfo.GetFsTypeString());
        volumeArray[i].path = StrDupUnsafe(volumeInfo.GetPath());

        int64_t totalSize = 0;
        int64_t freeSize = 0;
        std::string volUuid = volumeInfo.GetUuid();
        OHOS::DiskManager::DiskManagerClient::GetInstance().GetTotalSizeOfVolume(volUuid, totalSize);
        OHOS::DiskManager::DiskManagerClient::GetInstance().GetFreeSizeOfVolume(volUuid, freeSize);
        volumeArray[i].totalSize = static_cast<uint64_t>(totalSize);
        volumeArray[i].freeSize = static_cast<uint64_t>(freeSize);

        std::string opticalDiscInfo = AssembleOpticalDiscInfo(volumeInfo.GetExtraInfo());
        volumeArray[i].opticalDiscInfo = StrDupUnsafe(opticalDiscInfo);
    }

    *volume = volumeArray;
    *count = static_cast<uint32_t>(vecOfVol.size());
    return OH_VOLUME_MANAGER_OK;
}

OH_VolumeManager_ErrorCode OH_VolumeManager_Burn(const char *volumeId,
    const OH_VolumeManager_BurnOption option, void (*callback)(uint32_t burnProcess))
{
#ifndef PC_CAPABILITY_ENABLE
    LOGE("Burn not supported on non-PC");
    return OH_VOLUME_MANAGER_DEVICE_NOT_SUPPORT;
#else
    if (volumeId == nullptr || volumeId[0] == '\0' || callback == nullptr) {
        LOGE("Burn invalid param");
        return OH_VOLUME_MANAGER_INVALID_ARG;
    }
    if (option.dirUri == nullptr || option.dirUri[0] == '\0' ||
        option.fsType == nullptr || option.fsType[0] == '\0' ||
        option.burnSpeed == nullptr || option.burnSpeed[0] == '\0' ||
        option.description == nullptr || option.description[0] == '\0') {
        LOGE("Burn invalid option");
        return OH_VOLUME_MANAGER_INVALID_ARG;
    }
    if (option.isIsoImage && !HasIsoImageSuffix(option.dirUri)) {
        LOGE("Burn iso image suffix invalid");
        return OH_VOLUME_MANAGER_INVALID_INPUT;
    }
    std::string volumeIdStr(volumeId);
    std::string discType;
    if (GetOpticalDiscType(volumeIdStr, discType) && discType.find("BD") != std::string::npos) {
        LOGE("Burn not supported for BD disc, discType=%{public}s", discType.c_str());
        return OH_VOLUME_MANAGER_UNSUPPORTED_DISC_TYPE;
    }
    std::string burnOptions = BuildNdkBurnOptions(option);

    callback(0);

    const BurnPhase *phases = nullptr;
    size_t phaseCount = 0;
    int32_t verifyDurationMs = 0;
    SelectBurnPhases(discType, option.isIsoImage, phases, phaseCount, verifyDurationMs);

    auto future = std::async(std::launch::async, [&volumeIdStr, &burnOptions]() {
        return OHOS::DiskManager::DiskManagerClient::GetInstance().BurnForNdk(volumeIdStr, burnOptions);
    });

    BurnProgressState progress;
    ResetBurnProgress(progress, phases, phaseCount);
    progress.verifyEnabled = option.isVerifyBurn;
    progress.verifyDurationMs = verifyDurationMs;
    uint32_t lastReportedProgress = 0;

    PollBurnProgress(future, volumeIdStr, progress, lastReportedProgress, callback);

    int32_t result = future.get();
    if (result == OHOS::DiskManager::E_OK) {
        progress.finished = true;
        ReportBurnComplete(lastReportedProgress, callback);
    }
    LOGI("Burn exit ret=%{public}d", result);
    return Convert2NdkErrNum(result);
#endif
}

OH_VolumeManager_ErrorCode OH_VolumeManager_Erase(const char *volumeId)
{
#ifndef PC_CAPABILITY_ENABLE
    LOGE("Erase not supported on non-PC");
    return OH_VOLUME_MANAGER_DEVICE_NOT_SUPPORT;
#else
    if (volumeId == nullptr || volumeId[0] == '\0') {
        LOGE("Erase invalid param");
        return OH_VOLUME_MANAGER_INVALID_ARG;
    }

    std::string volumeIdStr(volumeId);
    int32_t err = OHOS::DiskManager::DiskManagerClient::GetInstance().Erase(volumeIdStr);
    LOGI("Erase exit ret=%{public}d", err);
    return Convert2NdkErrNum(err);
#endif
}

OH_VolumeManager_ErrorCode OH_VolumeManager_FreeDisks(OH_VolumeManager_Disk *disk, uint32_t count)
{
    if (disk == nullptr) {
        return OH_VOLUME_MANAGER_INVALID_ARG;
    }
    for (uint32_t i = 0; i < count; ++i) {
        FreeDiskFields(disk[i]);
    }
    free(disk);
    return OH_VOLUME_MANAGER_OK;
}

OH_VolumeManager_ErrorCode OH_VolumeManager_FreeVolumes(OH_VolumeManager_Volume *volume, uint32_t count)
{
    if (volume == nullptr) {
        return OH_VOLUME_MANAGER_INVALID_ARG;
    }
    for (uint32_t i = 0; i < count; ++i) {
        FreeVolumeFields(volume[i]);
    }
    free(volume);
    return OH_VOLUME_MANAGER_OK;
}
