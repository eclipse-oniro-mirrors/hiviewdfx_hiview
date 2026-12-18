/*
 * Copyright (c) 2025-2025 Huawei Device Co., Ltd.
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
#include "event_bridge.h"
#include "xperf_service_log.h"

namespace OHOS {
namespace HiviewDFX {

EventBridge& EventBridge::GetInstance()
{
    static EventBridge instance;
    return instance;
}

void EventBridge::OnEvent(const std::string& domain, const std::string& event, const std::string& data)
{
    std::lock_guard<std::mutex> lock(mtx_);
    for (auto& func : listeners) {
        func(domain, event, data);
    }
}

void EventBridge::OnEvent(const std::string& event, const std::string& data)
{
    OnEvent("PERFORMANCE", event, data);
}

void EventBridge::RegEventListener(
    std::function<void(const std::string&, const std::string&, const std::string&)> listener)
{
    std::lock_guard<std::mutex> lock(mtx_);
    listeners.push_back(std::move(listener));
}
} // namespace HiviewDFX
} // namespace OHOS