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

#ifndef OHOS_DISK_MANAGER_TEST_MOCK_APPLICATION_INSTANCE_H
#define OHOS_DISK_MANAGER_TEST_MOCK_APPLICATION_INSTANCE_H

#include <cstdint>
#include <string>

namespace OHOS {
namespace EDM {

class ApplicationInstanceHandle {
public:
    static std::string GetAppIdentifierByBundleName(const std::string &bundleName, int32_t callerUserId)
    {
        MockLastBundleName() = bundleName;
        MockLastUserId() = callerUserId;
        ++MockCallCount();
        return MockAppIdentifier();
    }

    static void Reset()
    {
        MockAppIdentifier() = "mock-app-identifier";
        MockLastBundleName().clear();
        MockLastUserId() = -1;
        MockCallCount() = 0;
    }

    static std::string &MockAppIdentifier()
    {
        static std::string appIdentifier = "mock-app-identifier";
        return appIdentifier;
    }

    static std::string &MockLastBundleName()
    {
        static std::string bundleName;
        return bundleName;
    }

    static int32_t &MockLastUserId()
    {
        static int32_t userId = -1;
        return userId;
    }

    static int32_t &MockCallCount()
    {
        static int32_t callCount = 0;
        return callCount;
    }
};

} // namespace EDM
} // namespace OHOS

#endif // OHOS_DISK_MANAGER_TEST_MOCK_APPLICATION_INSTANCE_H
