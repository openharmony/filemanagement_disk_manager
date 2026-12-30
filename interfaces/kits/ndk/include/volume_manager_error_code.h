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
 * @brief Provides error codes for the volume manager module.
 *
 * @since 26.1.0
 */

/**
 * @file volume_manager_error_code.h
 *
 * @brief Defines the error codes for the volume manager module.
 *
 * @syscap SystemCapability.FileManagement.StorageService.Volume
 * @include <filemanagement/volumemanager/volume_manager_error_code.h>
 * @library libohvolumemanager.so
 * @kit CoreFileKit
 * @since 26.1.0
 */

#ifndef FILEMANAGEMENT_KIT_VOLUME_MANAGER_ERROR_CODE_H
#define FILEMANAGEMENT_KIT_VOLUME_MANAGER_ERROR_CODE_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Error code of the volume management module.
 *
 * @since 26.1.0
 */
typedef enum OH_VolumeManager_ErrorCode {
    /**
     * @brief The operation is successful.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_OK = 0,
    /**
     * @brief Failed to verify the permission.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_PERMISSION_DENIED = 201,
    /**
     * @brief The input parameter is invalid.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_INVALID_ARG = 401,
    /**
     * @brief The current device does not support this function.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_DEVICE_NOT_SUPPORT = 801,
    /**
     * @brief The IPC fails.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_IPC_FAILED = 13600001,
    /**
     * @brief Unsupported file system.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_NOT_SUPPORTED = 13600002,
    /**
     * @brief The input parameter is invalid.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_INVALID_INPUT = 13600010,
    /**
     * @brief Erase operation failed.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_ERASE_FAILED = 13600026,
    /**
     * @brief Burn operation failed.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_BURN_FAILED = 13600028,
    /**
     * @brief Unsupported disc type.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_UNSUPPORTED_DISC_TYPE = 13600035,
    /**
     * @brief The disc type does not support first-time or incremental burn seals.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_DISC_CLOSE_NOT_SUPPORTED = 13600036,
    /**
     * @brief The CD's file system does not support incremental burning.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_INCREMENTAL_BURN_NOT_SUPPORTED = 13600037,
    /**
     * @brief The CD-ROM drive is busy.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_OPTICAL_DRIVE_BUSY = 13600038,
    /**
     * @brief The ISO9660 file system does not support the size of a single file larger than 4 GB.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_FILE_TOO_LARGE = 13600039,
    /**
     * @brief There is not enough free space on the CD.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_INSUFFICIENT_SPACE = 13600040,
    /**
     * @brief Burn succeeded but data consistency check failed.
     *
     * @since 26.1.0
     */
    OH_VOLUME_MANAGER_DATA_CONSISTENCY_VERIFY_FAILED = 13600041,
} OH_VolumeManager_ErrorCode;

#ifdef __cplusplus
}
#endif
/** @} */
#endif // FILEMANAGEMENT_KIT_VOLUME_MANAGER_ERROR_CODE_H
