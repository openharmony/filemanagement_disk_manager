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
 * @library libohvolumemanager.so
 * @kit CoreFileKit
 * @syscap SystemCapability.FileManagement.StorageService.Volume
 * @since 26.1.0
 */

#ifndef FILEMANAGEMENT_KIT_VOLUME_MANAGER_ERROR_CODE_H
#define FILEMANAGEMENT_KIT_VOLUME_MANAGER_ERROR_CODE_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Enumerates the error codes of the volume manager module.
 *
 * @since 26.1.0
 */
typedef enum VolumeManager_ErrorCode {
    /** Operation successful. */
    VOLUME_MANAGER_OK = 0,
    /** Permission verification failed. */
    VOLUME_MANAGER_PERMISSION_DENIED = 201,
    /** Invalid input parameter. */
    VOLUME_MANAGER_INVALID_ARG = 401,
    /** IPC connection failed. */
    VOLUME_MANAGER_IPC_FAILED = 13600001,
    /** The operation is not supported. */
    VOLUME_MANAGER_NOT_SUPPORTED = 13600002,
    /** The unmount operation failed. */
    VOLUME_MANAGER_UNMOUNT_FAILED = 13600004,
    /** The volume state is incorrect. */
    VOLUME_MANAGER_INCORRECT_STATE = 13600005,
    /** The specified volume does not exist. */
    VOLUME_MANAGER_NO_SUCH_OBJECT = 13600008,
    /** Invalid input parameter. */
    VOLUME_MANAGER_INVALID_INPUT = 13600010,
    /** The optical disc is empty. */
    VOLUME_MANAGER_EMPTY_DISC = 13600024,
    /** The erase operation failed. */
    VOLUME_MANAGER_ERASE_FAILED = 13600026,
    /** The disc type is not supported. */
    VOLUME_MANAGER_DISC_TYPE_NOT_SUPPORTED = 13601831,
    /** The burn operation failed. */
    VOLUME_MANAGER_BURN_FAILED = 13600028,
    /** A file exceeds the 4GB limit. */
    VOLUME_MANAGER_FILE_TOO_LARGE = 13600035,
    /** The optical disc space is insufficient. */
    VOLUME_MANAGER_INSUFFICIENT_SPACE = 13900025,
    /** An internal unknown error occurred. */
    VOLUME_MANAGER_UNKNOWN_ERROR = 13900042,
} VolumeManager_ErrorCode;

#ifdef __cplusplus
}
#endif
/** @} */
#endif // FILEMANAGEMENT_KIT_VOLUME_MANAGER_ERROR_CODE_H
