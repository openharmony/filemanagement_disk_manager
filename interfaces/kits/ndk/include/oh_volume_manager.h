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
 * @addtogroup VolumeManager
 * @{
 *
 * @brief Provides APIs for managing optical drives, including burn, erase,
 *        and property query capabilities.
 *
 * @since 26.1.0
 */

/**
 * @file oh_volume_manager.h
 *
 * @brief Defines the APIs for the volume manager module.
 *
 * @library libohvolumemanager.so
 * @kit CoreFileKit
 * @syscap SystemCapability.FileManagement.StorageService.Volume
 * @since 26.1.0
 */

#ifndef FILEMANAGEMENT_KIT_OH_VOLUME_MANAGER_H
#define FILEMANAGEMENT_KIT_OH_VOLUME_MANAGER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "volume_manager_error_code.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Enumerates the disk types.
 *
 * @since 26.1.0
 */
typedef enum VolumeManager_DiskType {
    /** SD card. */
    VOLUME_MANAGER_SD_CARD = 1,
    /** USB flash drive. */
    VOLUME_MANAGER_USB_FLASH = 2,
    /** CD/DVD/BD optical drive. */
    VOLUME_MANAGER_CD_DVD_BD = 3,
    /** Unknown disk type. */
    VOLUME_MANAGER_UNKNOWN_DISK_TYPE = 255,
} VolumeManager_DiskType;

/**
 * @brief Enumerates the volume mount states.
 *
 * @since 26.1.0
 */
typedef enum VolumeManager_State {
    /** The volume is unmounted. */
    VOLUME_MANAGER_UNMOUNTED = 0,
    /** The volume is being checked. */
    VOLUME_MANAGER_CHECKING = 1,
    /** The volume is mounted. */
    VOLUME_MANAGER_MOUNTED = 2,
    /** The volume is being ejected. */
    VOLUME_MANAGER_EJECTING = 3,
    /** The volume is busy. */
    VOLUME_MANAGER_BUSY = 4,
} VolumeManager_State;

/**
 * @brief Defines the disk information.
 *
 * @since 26.1.0
 */
typedef struct VolumeManager_Disk {
    /** Disk ID, in the format of disk-{major}-{minor}. */
    char *diskId;
    /** Disk type. For details, see {@link VolumeManager_DiskType}. */
    VolumeManager_DiskType type;
    /** List of volume IDs under this disk. */
    const char **volumeIds;
    /** Number of elements in the volume ID list. */
    uint32_t volumeIdsCount;
    /** Bus number. */
    uint32_t busNum;
    /** Device address. */
    uint32_t devAddress;
    /** Optical drive info in JSON format. Example: {"MaxBurnSpeed":"64X", "DriveType":"external"} */
    char *opticalDriveInfo;
} VolumeManager_Disk;

/**
 * @brief Defines the volume information.
 *
 * @since 26.1.0
 */
typedef struct VolumeManager_Volume {
    /** Volume ID, in the format of vol-{major}-{minor}. */
    char *volumeId;
    /** Disk ID that the volume belongs to. */
    char *diskId;
    /** Volume description. */
    char *description;
    /** Volume mount state. For details, see {@link VolumeManager_State}. */
    VolumeManager_State state;
    /** File system type, such as "udf" or "iso9660". */
    char *fsType;
    /** Mount path. */
    char *path;
    /** Total capacity of the volume, in bytes. */
    uint64_t totalSize;
    /** Free capacity of the volume, in bytes. */
    uint64_t freeSize;
    /** Optical disc info in JSON format.
     *  Example: {"DiscType":"CD", "SupportSpeed":["8","16","24"],
     *            "IsEmptyDisc":true, "DiscCloseStatus":1, "FsVersion":"udf2.01"} */
    char *opticalDiscInfo;
} VolumeManager_Volume;

/**
 * @brief Defines the burn options.
 *
 * @since 26.1.0
 */
typedef struct VolumeManager_BurnOption {
    /** Source path for burning. Must be non-null and non-empty. */
    char *burnPath;
    /** Target file system type, such as "udf" or "iso9660". */
    char *fsType;
    /** Burn speed, such as "4x" or "16x". NULL means auto. */
    char *burnSpeed;
    /** Whether the source is an ISO image. */
    bool isIsoImage;
    /** Whether to seal (finalize) the disc after burning. */
    bool isCloseDisc;
    /** Whether to verify content consistency after burning. */
    bool isVerifyBurn;
    /** Burn description. Max 32 bytes. */
    char *description;
    /** File system version. Can be NULL. */
    char *fsVersion;
} VolumeManager_BurnOption;

/**
 * @brief Gets all disks (including optical drives).
 *
 * @param disk [out] Output parameter. Returns the disk array.
 *        The memory is allocated by the API and must be released
 *        by calling {@link OH_VolumeManager_FreeDisks}.
 * @param count [out] Output parameter. Returns the number of disks.
 * @return Returns {@link VOLUME_MANAGER_OK} if the operation is successful;
 *     <br>returns {@link VOLUME_MANAGER_PERMISSION_DENIED} if permission denied;
 *     <br>returns {@link VOLUME_MANAGER_INVALID_ARG} if disk or count is NULL;
 *     <br>returns {@link VOLUME_MANAGER_IPC_FAILED} if IPC error occurs;
 *     <br>returns {@link VOLUME_MANAGER_UNKNOWN_ERROR} for other errors.
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @since 26.1.0
 */
VolumeManager_ErrorCode OH_VolumeManager_GetAllDisks(VolumeManager_Disk **disk, size_t *count);

/**
 * @brief Gets all volumes (including optical discs).
 *
 * @param volume [out] Output parameter. Returns the volume array.
 *        The memory is allocated by the API and must be released
 *        by calling {@link OH_VolumeManager_FreeVolumes}.
 * @param count [out] Output parameter. Returns the number of volumes.
 * @return Returns {@link VOLUME_MANAGER_OK} if the operation is successful;
 *     <br>returns {@link VOLUME_MANAGER_PERMISSION_DENIED} if permission denied;
 *     <br>returns {@link VOLUME_MANAGER_INVALID_ARG} if volume or count is NULL;
 *     <br>returns {@link VOLUME_MANAGER_IPC_FAILED} if IPC error occurs;
 *     <br>returns {@link VOLUME_MANAGER_UNKNOWN_ERROR} for other errors.
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @since 26.1.0
 */
VolumeManager_ErrorCode OH_VolumeManager_GetAllVolumes(VolumeManager_Volume **volume, size_t *count);

/**
 * @brief Burns data to an optical disc.
 *
 * @param volumeId [in] Volume ID of the target optical disc. Must be non-null.
 * @param option [in] Burn options. For details, see {@link VolumeManager_BurnOption}.
 * @param callback [in] Progress callback function. Called with a progress percentage
 *        (0-100) during the burn process. Must be non-null.
 * @return Returns {@link VOLUME_MANAGER_OK} if the operation is successful;
 *     <br>returns {@link VOLUME_MANAGER_PERMISSION_DENIED} if permission denied;
 *     <br>returns {@link VOLUME_MANAGER_INVALID_ARG} if parameters are invalid;
 *     <br>returns {@link VOLUME_MANAGER_IPC_FAILED} if IPC error occurs;
 *     <br>returns {@link VOLUME_MANAGER_NOT_SUPPORTED_FS} if the file system is not supported;
 *     <br>returns {@link VOLUME_MANAGER_UNMOUNT_FAILED} if unmount fails before burn;
 *     <br>returns {@link VOLUME_MANAGER_INVALID_INPUT} if burnOptions are invalid or volume not found;
 *     <br>returns {@link VOLUME_MANAGER_BURN_FAILED} if the burn operation fails (including concurrent burn);
 *     <br>returns {@link VOLUME_MANAGER_FILE_TOO_LARGE} if a file exceeds the 4GB limit;
 *     <br>returns {@link VOLUME_MANAGER_INSUFFICIENT_SPACE} if disc space is insufficient;
 *     <br>returns {@link VOLUME_MANAGER_UNKNOWN_ERROR} for other errors.
 * @permission ohos.permission.ENTERPRISE_MANAGE_DISK
 * @since 26.1.0
 */
VolumeManager_ErrorCode OH_VolumeManager_Burn(const char *volumeId,
    const VolumeManager_BurnOption option, void (*callback)(uint32_t burnProcess));

/**
 * @brief Erases a rewritable optical disc.
 *
 * @param volumeId [in] Volume ID of the target optical disc. Must be non-null.
 * @return Returns {@link VOLUME_MANAGER_OK} if the operation is successful;
 *     <br>returns {@link VOLUME_MANAGER_PERMISSION_DENIED} if permission denied;
 *     <br>returns {@link VOLUME_MANAGER_INVALID_ARG} if volumeId is NULL;
 *     <br>returns {@link VOLUME_MANAGER_IPC_FAILED} if IPC error occurs;
 *     <br>returns {@link VOLUME_MANAGER_NOT_SUPPORTED_FS} if the file system is not supported;
 *     <br>returns {@link VOLUME_MANAGER_INVALID_INPUT} if volumeId is invalid or not found;
 *     <br>returns {@link VOLUME_MANAGER_ERASE_FAILED} if the erase operation fails;
 *     <br>returns {@link VOLUME_MANAGER_UNKNOWN_ERROR} for other errors.
 * @permission ohos.permission.ENTERPRISE_MANAGE_DISK
 * @since 26.1.0
 */
VolumeManager_ErrorCode OH_VolumeManager_Erase(const char *volumeId);

/**
 * @brief Frees the memory of a disk array allocated by {@link OH_VolumeManager_GetAllDisks}.
 *
 * @param disk [in] Pointer to the disk array to free.
 * @param count [in] Number of elements in the array.
 * @since 26.1.0
 */
void OH_VolumeManager_FreeDisks(VolumeManager_Disk *disk, size_t count);

/**
 * @brief Frees the memory of a volume array allocated by {@link OH_VolumeManager_GetAllVolumes}.
 *
 * @param volume [in] Pointer to the volume array to free.
 * @param count [in] Number of elements in the array.
 * @since 26.1.0
 */
void OH_VolumeManager_FreeVolumes(VolumeManager_Volume *volume, size_t count);

#ifdef __cplusplus
}
#endif
/** @} */
#endif // FILEMANAGEMENT_KIT_OH_VOLUME_MANAGER_H
