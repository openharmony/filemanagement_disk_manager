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
 * @brief Defines the APIs of the volume manager module. This module provides functions for querying and managing
 * volume devices and disk devices, including querying volume device information, disk device information, and
 * optical drive burning and erasing functions.
 * @since 26.1.0
 */

/**
 * @file oh_volume_manager.h
 *
 * @brief Defines the APIs of the volume manager module. This module provides functions for querying and managing
 * volume devices and disk devices, including querying volume device information, disk device information, and
 * optical drive burning and erasing functions.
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
 * @brief Enumerated disk type.
 *
 * @since 26.1.0
 */
typedef enum OH_VolumeManager_DiskType {
    /**
     * @brief SD card.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_SD_CARD = 1,
    /**
     * @brief USB flash drive.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_USB_FLASH = 2,
    /**
     * @brief CD/DVD/BD drive.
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
 * @brief Specifies the volume mounting status.
 *
 * @since 26.1.0
 */
typedef enum OH_VolumeManager_State {
    /**
     * @brief The volume has been unmounted.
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
     * @brief The volume has been mounted.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_MOUNTED = 2,
    /**
     * @brief The volume is ejecting.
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
 * @brief Defines disk information.
 *
 * @since 26.1.0
 */
typedef struct OH_VolumeManager_Disk {
    /**
     * @brief Specifies the disk ID. The format is disk-{master device ID}-{slave device ID},
     * for example, **disk-11-0**.
     *
     * @since 26.1.0
     */
    char *diskId;
    /**
     * @brief Specifies the disk type. For details, see {@link OH_VolumeManager_DiskType}.
     *
     * @since 26.1.0
     */
    OH_VolumeManager_DiskType type;
    /**
     * @brief Indicates the list of volume IDs of the disk. The format is vol-{master device ID}-{slave device ID},
     * for example, **vol-11-0**.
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
     * @brief USB bus number.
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
     * @brief CD-ROM drive information in JSON format, for example, {"MaxBurnSpeed":"64X", "DriveType":"external"}.
     *
     * @since 26.1.0
     */
    char *opticalDriveInfo;
} OH_VolumeManager_Disk;

/**
 * @brief Defines volume information.
 *
 * @since 26.1.0
 */
typedef struct OH_VolumeManager_Volume {
    /**
     * @brief Specifies the volume ID. The format is vol-{master device ID}-{slave device ID},
     * for example, **vol-11-0**.
     *
     * @since 26.1.0
     */
    char *volumeId;
    /**
     * @brief ID of the disk to which the volume belongs. A disk can have one or more volumes. The format is
     * disk-{master device ID}-{slave device ID}, for example, **disk-11-0**.
     *
     * @since 26.1.0
     */
    char *diskId;
    /**
     * @brief Description of the volume. Formatting the volume resets its description, for example**"MyUSB"**.
     *
     * @since 26.1.0
     */
    char *description;
    /**
     * @brief Specifies the volume mounting status. For details, see {@link OH_VolumeManager_State}.
     *
     * @since 26.1.0
     */
    OH_VolumeManager_State state;
    /**
     * @brief File system type, for example, udf or ISO9660.
     *
     * @since 26.1.0
     */
    char *fsType;
    /**
     * @brief Mount path of the volume. Generally, the path is **\/mnt/data/external/{uuid}**. Formatting a volume
     * changes its mount path.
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
     * @brief Available capacity of the volume, in bytes.
     *
     * @since 26.1.0
     */
    uint64_t freeSize;
    /**
     * @brief CD-ROM information in JSON format, for example, {"DiscType":"CD-R", "SupportSpeed":["8","16","24"],
     * "IsEmptyDisc":true, "DiscCloseStatus":1, "FsVersion":"udf1.02"}.
     *
     * @since 26.1.0
     */
    char *opticalDiscInfo;
} OH_VolumeManager_Volume;

/**
 * @brief Define burn options.
 *
 * @since 26.1.0
 */
typedef struct OH_VolumeManager_BurnOption {
    /**
     * @brief URI of the directory to be burned or the URI of the ISO file to be burned.
     *
     * @since 26.1.0
     */
    char *dirUri;
    /**
     * @brief Type of the target file system, for example, udf or ISO9660.
     *
     * @since 26.1.0
     */
    char *fsType;
    /**
     * @brief Recording speed, such as "2.4" or "4", which represents the multiple of the recording speed.
     *
     * @since 26.1.0
     */
    char *burnSpeed;
    /**
     * @brief Indicates whether to use the ISO image for burning. true: The ISO image is used for burning.
     * false: The image is not an ISO image.
     *
     * @since 26.1.0
     */
    bool isIsoImage;
    /**
     * @brief Indicates whether to seal the disk after burning. true: The disk is sealed after being recorded.
     * false: The disk is not sealed after being burned.
     *
     * @since 26.1.0
     */
    bool isCloseDisc;
    /**
     * @brief Indicates whether to verify content consistency after burning. true: Verify content consistency
     * after burning. false: The content consistency is not verified after burning.
     *
     * @since 26.1.0
     */
    bool isVerifyBurn;
    /**
     * @brief Description of the volume. The maximum length is 32 bytes.
     *
     * @since 26.1.0
     */
    char *description;
} OH_VolumeManager_BurnOption;

/**
 * @brief Obtain information about all external disks.
 *
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @param disk [out] Output parameter. Returns a disk array.
 *     The memory is allocated by the API and must be released
 *     by calling {@link OH_VolumeManager_FreeDisks}.
 * @param count [out] Output parameter. Returns the number of disks.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation succeeded.</li>
 *     <li>{@link OH_VOLUME_MANAGER_PERMISSION_DENIED} - Permission verification failed.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - Invalid input parameter.</li>
 *     <li>{@link OH_VOLUME_MANAGER_IPC_FAILED} - IPC failed.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_GetAllDisks(OH_VolumeManager_Disk **disk, uint32_t *count);

/**
 * @brief Obtain the volume information of all external storage devices.
 *
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @param volume [out] Output parameter. Returns an array of volumes.
 *     The memory is allocated by the API and must be released
 *     by calling {@link OH_VolumeManager_FreeVolumes}.
 * @param count [out] Output parameter. Returns the number of volumes.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation succeeded.</li>
 *     <li>{@link OH_VOLUME_MANAGER_PERMISSION_DENIED} - Permission verification failed.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - Invalid input parameter.</li>
 *     <li>{@link OH_VOLUME_MANAGER_IPC_FAILED} - IPC failed.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_GetAllVolumes(OH_VolumeManager_Volume **volume, uint32_t *count);

/**
 * @brief Burns data to the specified optical volume device.
 *
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @param volumeId [in] Volume ID of the target CD-ROM.
 * @param option [in] Burn options. For details, see {@link OH_VolumeManager_BurnOption}.
 * @param callback [in] Progress callback function. Called as a percentage of progress (0 - 100) during burning.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation succeeded. </li>
 *     <li>{@link OH_VOLUME_MANAGER_PERMISSION_DENIED} - Permission verification failed. </li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - Invalid input parameter. </li>
 *     <li>{@link OH_VOLUME_MANAGER_DEVICE_NOT_SUPPORT} - The current device does not support this function. </li>
 *     <li>{@link OH_VOLUME_MANAGER_IPC_FAILED} - IPC failed. </li>
 *     <li>{@link OH_VOLUME_MANAGER_NOT_SUPPORTED} - Unsupported file system. </li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_INPUT} - Invalid input parameter. </li>
 *     <li>{@link OH_VOLUME_MANAGER_BURN_FAILED} - Burn operation failed. </li>
 *     <li>{@link OH_VOLUME_MANAGER_UNSUPPORTED_DISC_TYPE} - Unsupported disc type. </li>
 *     <li>{@link OH_VOLUME_MANAGER_DISC_CLOSE_NOT_SUPPORTED} - The disc type does not support first-time or incremental
 *     burn seals. </li>
 *     <li>{@link OH_VOLUME_MANAGER_INCREMENTAL_BURN_NOT_SUPPORTED} - The disc's file system does not support
 *     incremental burning. </li>
 *     <li>{@link OH_VOLUME_MANAGER_OPTICAL_DRIVE_BUSY} - The CD-ROM drive is busy. </li>
 *     <li>{@link OH_VOLUME_MANAGER_FILE_TOO_LARGE} - The ISO9660 file system does not support a single file size larger
 *     than 4 GB. </li>
 *     <li>{@link OH_VOLUME_MANAGER_INSUFFICIENT_SPACE} - There is not enough free space on the disc. </li>
 *     <li>{@link OH_VOLUME_MANAGER_DATA_CONSISTENCY_VERIFY_FAILED} - Burn succeeded but data consistency check failed.
 *     </li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_Burn(const char *volumeId,
    const OH_VolumeManager_BurnOption option, void (*callback)(uint32_t burnProcess));

/**
 * @brief Erase the rewritable disc.
 *
 * @permission ohos.permission.GET_STORAGE_VOLUME_INFO
 * @param volumeId [in] Volume ID of the target CD-ROM.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation succeeded.</li>
 *     <li>{@link OH_VOLUME_MANAGER_PERMISSION_DENIED} - Permission verification failed.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - Invalid input parameter.</li>
 *     <li>{@link OH_VOLUME_MANAGER_DEVICE_NOT_SUPPORT} - The current device does not support this function.</li>
 *     <li>{@link OH_VOLUME_MANAGER_IPC_FAILED} - IPC failed.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_INPUT} - The input parameter is invalid.</li>
 *     <li>{@link OH_VOLUME_MANAGER_ERASE_FAILED} - Erase operation failed.</li>
 *     <li>{@link OH_VOLUME_MANAGER_OPTICAL_DRIVE_BUSY} - The CD-ROM drive is busy.</li>
 *     <li>{@link OH_VOLUME_MANAGER_UNSUPPORTED_DISC_TYPE} - Unsupported disc type.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_Erase(const char *volumeId);

/**
 * @brief Frees the disk array memory allocated by {@link OH_VolumeManager_GetAllDisks}.
 *
 * @param disk [in] Pointer to the disk array to be released.
 * @param count [in] Number of elements in the array. Must be the quantity returned by
 *     {@link OH_VolumeManager_GetAllDisks}.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation succeeded.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - Invalid input parameter.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_FreeDisks(OH_VolumeManager_Disk *disk, uint32_t count);

/**
 * @brief Release the volume array memory allocated by {@link OH_VolumeManager_GetAllVolumes}.
 *
 * @param volume [in] Pointer to the volume array to be released.
 * @param count [in] Number of elements in the array. Must be the quantity returned by
 *     {@link OH_VolumeManager_GetAllVolumes}.
 * @return <ul><li>{@link OH_VOLUME_MANAGER_OK} - Operation succeeded.</li>
 *     <li>{@link OH_VOLUME_MANAGER_INVALID_ARG} - Invalid input parameter.</li>
 *     </ul>
 * @since 26.1.0
 */
OH_VolumeManager_ErrorCode OH_VolumeManager_FreeVolumes(OH_VolumeManager_Volume *volume, uint32_t count);

#ifdef __cplusplus
}
#endif
/** @} */
#endif // FILEMANAGEMENT_KIT_OH_VOLUME_MANAGER_H
