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
 * @brief Provides system external disk management APIs.
 *
 * @since 26.1.0
 */

/**
 * @file oh_volume_manager.h
 *
 * @brief Defines the APIs for the volume manager module.
 *
 * @syscap SystemCapability.FileManagement.StorageService.Volume
 * @include <filemanagement/volumemanager/oh_volume_manager.h>
 * @library libohvolumemanager.so
 * @kit CoreFileKit
 * @since 26.1.0
 */

#ifndef FILEMANAGEMENT_KIT_OH_VOLUME_MANAGER_H
#define FILEMANAGEMENT_KIT_OH_VOLUME_MANAGER_H

#include <stdbool.h>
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
typedef enum OH_VolumeManager_DiskType {
    /**
     * @brief SD card type recognized by the built-in card slot of the device.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_SD_CARD = 1,
    /**
     * @brief Flash disks such as USB flash drives and portable hard drives connected
     *     through interfaces such as USB/Type-C.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_USB_FLASH = 2,
    /**
     * @brief CD/DVD/BD optical drive.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_CD_DVD_BD = 3,
    /**
     * @brief Unknown disk type.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_UNKNOWN_DISK_TYPE = 255,
} OH_VolumeManager_DiskType;

/**
 * @brief Enumerates the volume mount states.
 *
 * @since 26.1.0
 */
typedef enum OH_VolumeManager_State {
    /**
     * @brief The volume is unmounted.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_UNMOUNTED = 0,
    /**
     * @brief The volume is being checked.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_CHECKING = 1,
    /**
     * @brief The volume is mounted.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_MOUNTED = 2,
    /**
     * @brief The volume is being ejected.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_EJECTING = 3,
    /**
     * @brief The volume is busy.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_BUSY = 4,
} OH_VolumeManager_State;

/**
 * @brief Defines the disk information.
 *
 * @since 26.1.0
 */
typedef struct OH_VolumeManager_Disk {
    /**
     * @brief Disk ID, in the format of disk-{major}-{minor}.
     *
     * @since 26.1.0
     */
    char *diskId;
    /**
     * @brief Disk type. For details, see {@link OH_VolumeManager_DiskType}.
     *
     * @since 26.1.0
     */
    OH_VolumeManager_DiskType type;
    /**
     * @brief List of volume IDs under this disk.
     *
     * @since 26.1.0
     */
    const char **volumeIds;
    /**
     * @brief Number of elements in the volume ID list.
     *
     * @since 26.1.0
     */
    uint32_t volumeIdsCount;
    /**
     * @brief Bus number.
     *
     * @since 26.1.0
     */
    uint32_t busNum;
    /**
     * @brief Device address.
     *
     * @since 26.1.0
     */
    uint32_t devAddress;
    /**
     * @brief Optical drive info in JSON format.
     *     Example: {"MaxBurnSpeed":"64X", "DriveType":"external"}
     *
     * @since 26.1.0
     */
    char *opticalDriveInfo;
} OH_VolumeManager_Disk;

/**
 * @brief Defines the volume information.
 *
 * @since 26.1.0
 */
typedef struct OH_VolumeManager_Volume {
    /**
     * @brief Volume ID, in the format of vol-{major}-{minor}.
     *
     * @since 26.1.0
     */
    char *volumeId;
    /**
     * @brief Disk ID that the volume belongs to.
     *
     * @since 26.1.0
     */
    char *diskId;
    /**
     * @brief Volume description.
     *
     * @since 26.1.0
     */
    char *description;
    /**
     * @brief Volume mount state. For details, see {@link OH_VolumeManager_State}.
     *
     * @since 26.1.0
     */
    OH_VolumeManager_State state;
    /**
     * @brief File system type, such as "udf" or "iso9660".
     *
     * @since 26.1.0
     */
    char *fsType;
    /**
     * @brief Mount path.
     *
     * @since 26.1.0
     */
    char *path;
    /**
     * @brief Total capacity of the volume, in bytes.
     *
     * @since 26.1.0
     */
    uint64_t totalSize;
    /**
     * @brief Free capacity of the volume, in bytes.
     *
     * @since 26.1.0
     */
    uint64_t freeSize;
    /**
     * @brief Optical disc info in JSON format.
     *     Example: {"DiscType":"CD-R", "SupportSpeed":["8","16","24"],
     *               "IsEmptyDisc":true, "DiscCloseStatus":1, "FsVersion":"udf1.02"}
     *
     * @since 26.1.0
     */
    char *opticalDiscInfo;
} OH_VolumeManager_Volume;

/**
 * @brief Defines the burn options.
 *
 * @since 26.1.0
 */
typedef struct OH_VolumeManager_BurnOption {
    /**
     * @brief URI of the directory to be burned or the ISO file to be burned. Must be non-null and non-empty.
     *
     * @since 26.1.0
     */
    char *dirUri;
    /**
     * @brief Target file system type, such as "udf" or "iso9660".
     *
     * @since 26.1.0
     */
    char *fsType;
    /**
     * @brief Burn speed, such as "2.4" or "4", which indicates the burn speed multiplier.
     *
     * @since 26.1.0
     */
    char *burnSpeed;
    /**
     * @brief Whether to burn using an ISO image.
     *
     * @since 26.1.0
     */
    bool isIsoImage;
    /**
     * @brief Whether to seal (finalize) the disc after burning.
     *
     * @since 26.1.0
     */
    bool isCloseDisc;
    /**
     * @brief Whether to verify content consistency after burning.
     *
     * @since 26.1.0
     */
    bool isVerifyBurn;
    /**
     * @brief Disc name. The maximum length is 32 bytes.
     *
     * @since 26.1.0
     */
    char *description;
} OH_VolumeManager_BurnOption;

/**
 * @brief Gets information about all external disk devices.
 *
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @param disk [out] Output parameter. Returns the disk array.
 *     The memory is allocated by the API and must be released
 *     by calling {@link OH_VolumeManager_FreeDisks}.
 * @param count [out] Output parameter. Returns the number of disks.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation successful.</li>
 *     <li>{@link OH_VOLUME_MANAGER_PERMISSION_DENIED} - Permission denied.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - disk or count is NULL.</li>
 *     <li>{@link OH_VOLUME_MANAGER_IPC_FAILED} - IPC error occurs.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_GetAllDisks(OH_VolumeManager_Disk **disk, uint32_t *count);

/**
 * @brief Gets volume information of all external storage.
 *
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @param volume [out] Output parameter. Returns the volume array.
 *     The memory is allocated by the API and must be released
 *     by calling {@link OH_VolumeManager_FreeVolumes}.
 * @param count [out] Output parameter. Returns the number of volumes.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation successful.</li>
 *     <li>{@link OH_VOLUME_MANAGER_PERMISSION_DENIED} - Permission denied.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - volume or count is NULL.</li>
 *     <li>{@link OH_VOLUME_MANAGER_IPC_FAILED} - IPC error occurs.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_GetAllVolumes(OH_VolumeManager_Volume **volume, uint32_t *count);

/**
 * @brief Burns data to the specified optical disc volume device.
 *
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @param volumeId [in] Volume ID of the target optical disc. Must be non-null.
 * @param option [in] Burn options. For details, see {@link OH_VolumeManager_BurnOption}.
 * @param callback [in] Progress callback function. Called with a progress percentage
 *     (0-100) during the burn process. Must be non-null.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation successful.</li>
 *     <li>{@link OH_VOLUME_MANAGER_PERMISSION_DENIED} - Permission denied.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - Parameters are invalid.</li>
 *     <li>{@link OH_VOLUME_MANAGER_DEVICE_NOT_SUPPORT} - The current device does not support this function.</li>
 *     <li>{@link OH_VOLUME_MANAGER_IPC_FAILED} - IPC error occurs.</li>
 *     <li>{@link OH_VOLUME_MANAGER_NOT_SUPPORTED} - Unsupported file system.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_INPUT} - Input parameter verification failed.</li>
 *     <li>{@link OH_VOLUME_MANAGER_BURN_FAILED} - The burn operation fails.</li>
 *     <li>{@link OH_VOLUME_MANAGER_UNSUPPORTED_DISC_TYPE} - The disc type is not supported.</li>
 *     <li>{@link OH_VOLUME_MANAGER_DISC_CLOSE_NOT_SUPPORTED} - The disc type does not support closing
 *         a first-time or incremental burn.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INCREMENTAL_BURN_NOT_SUPPORTED} - The file system of the optical disc
 *         does not support incremental burning.</li>
 *     <li>{@link OH_VOLUME_MANAGER_OPTICAL_DRIVE_BUSY} - The optical drive device is busy.</li>
 *     <li>{@link OH_VOLUME_MANAGER_FILE_TOO_LARGE} - The burn function does not support a single file
 *         exceeding the 4GB size limit.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INSUFFICIENT_SPACE} - The remaining space on the optical disc is insufficient.</li>
 *     <li>{@link OH_VOLUME_MANAGER_BURN_VERIFY_FAILED} - The burning is successful, but the data
 *         consistency check fails.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_Burn(const char *volumeId,
    const OH_VolumeManager_BurnOption option, void (*callback)(uint32_t burnProcess));

/**
 * @brief Erases a rewritable optical disc.
 *
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @param volumeId [in] Volume ID of the target optical disc. Must be non-null.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation successful.</li>
 *     <li>{@link OH_VOLUME_MANAGER_PERMISSION_DENIED} - Permission denied.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - volumeId is NULL.</li>
 *     <li>{@link OH_VOLUME_MANAGER_DEVICE_NOT_SUPPORT} - The current device does not support this function.</li>
 *     <li>{@link OH_VOLUME_MANAGER_IPC_FAILED} - IPC error occurs.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_INPUT} - volumeId is invalid or not found.</li>
 *     <li>{@link OH_VOLUME_MANAGER_ERASE_FAILED} - The erase operation fails.</li>
 *     <li>{@link OH_VOLUME_MANAGER_OPTICAL_DRIVE_BUSY} - The optical drive device is busy.</li>
 *     <li>{@link OH_VOLUME_MANAGER_UNSUPPORTED_DISC_TYPE} - The disc type is not supported.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_Erase(const char *volumeId);

/**
 * @brief Frees the memory of a disk array allocated by {@link OH_VolumeManager_GetAllDisks}.
 *
 * @param disk [in] Pointer to the disk array to free.
 * @param count [in] Number of elements in the array. Must be the count returned by
 *     {@link OH_VolumeManager_GetAllDisks}.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - The memory is freed successfully.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - disk is NULL. No memory is released.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_FreeDisks(OH_VolumeManager_Disk *disk, uint32_t count);

/**
 * @brief Frees the memory of a volume array allocated by {@link OH_VolumeManager_GetAllVolumes}.
 *
 * @param volume [in] Pointer to the volume array to free.
 * @param count [in] Number of elements in the array. Must be the count returned by
 *     {@link OH_VolumeManager_GetAllVolumes}.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - The memory is freed successfully.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - volume is NULL. No memory is released.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_FreeVolumes(OH_VolumeManager_Volume *volume, uint32_t count);

#ifdef __cplusplus
}
#endif
/** @} */
#endif // FILEMANAGEMENT_KIT_OH_VOLUME_MANAGER_H
