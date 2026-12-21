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

#ifndef OHOS_DISK_MANAGER_TEST_MOCK_APPLICATION_MANAGER_PROXY_H
#define OHOS_DISK_MANAGER_TEST_MOCK_APPLICATION_MANAGER_PROXY_H

#include <cstdint>
#include <memory>
#include <string>

namespace OHOS {
namespace EDM {

class ApplicationManagerProxy {
public:
    static std::shared_ptr<ApplicationManagerProxy> GetApplicationManagerProxy()
    {
        if (!MockProxyAvailable()) {
            return nullptr;
        }
        return std::make_shared<ApplicationManagerProxy>();
    }

    bool IsAllowedOddApp(int32_t controlType, const std::string &appIdentifier)
    {
        MockLastControlType() = controlType;
        MockLastAppIdentifier() = appIdentifier;
        ++MockCallCount();
        return MockAllowed();
    }

    static void Reset()
    {
        MockProxyAvailable() = true;
        MockAllowed() = true;
        MockLastControlType() = -1;
        MockLastAppIdentifier().clear();
        MockCallCount() = 0;
    }

    static bool &MockProxyAvailable()
    {
        static bool available = true;
        return available;
    }

    static bool &MockAllowed()
    {
        static bool allowed = true;
        return allowed;
    }

    static int32_t &MockLastControlType()
    {
        static int32_t controlType = -1;
        return controlType;
    }

    static std::string &MockLastAppIdentifier()
    {
        static std::string appIdentifier;
        return appIdentifier;
    }

    static int32_t &MockCallCount()
    {
        static int32_t callCount = 0;
        return callCount;
    }
};

} // namespace EDM
} // namespace OHOS

#endif // OHOS_DISK_MANAGER_TEST_MOCK_APPLICATION_MANAGER_PROXY_H
