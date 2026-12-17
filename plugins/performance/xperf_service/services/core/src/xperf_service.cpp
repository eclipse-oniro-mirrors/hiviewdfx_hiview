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

#include "xperf_service.h"
#include "xperf_dispatcher.h"
#include "xperf_service_log.h"
#include "xperf_service_action_type.h"
#include "accesstoken_kit.h"
#include "ipc_skeleton.h"

namespace OHOS {
namespace HiviewDFX {

constexpr std::size_t MSG_MAX_LENGTH = 2000;

XperfService::XperfService()
{
    dispatcher = new XperfDispatcher();
}

XperfService::~XperfService()
{
    if (dispatcher) {
        delete dispatcher;
        dispatcher = nullptr;
    }
}

XperfService& XperfService::GetInstance()
{
    static XperfService service;
    return service;
}

void XperfService::DispatchMsg(int32_t domainId, int32_t eventId, const std::string& msg)
{
    if (msg.size() > MSG_MAX_LENGTH) {
        LOGW("msg too length, domainId:%{public}d eventId:%{public}d msg_size:%{public}lu", domainId, eventId,
            static_cast<unsigned long>(msg.size()));
        return;
    }
    OHOS::Security::AccessToken::AccessTokenID callerToken = OHOS::IPCSkeleton::GetCallingTokenID();
    Security::AccessToken::ATokenTypeEnum tokenType = OHOS::Security::AccessToken::AccessTokenKit::GetTokenTypeFlag(
        callerToken);
    if (tokenType != OHOS::Security::AccessToken::ATokenTypeEnum::TOKEN_NATIVE &&
        tokenType != OHOS::Security::AccessToken::ATokenTypeEnum::TOKEN_HAP) {
        LOGW("XperfService_DispatchMsg caller is not a SA or app. domainId:%{public}d, eventId:%{public}d", domainId,
            eventId);
        return;
    }

    if (dispatcher == nullptr) {
        LOGE("XperfService dispatcher is nullptr");
        return;
    }
    OhosXperfEvent* event = dispatcher->DispatchMsgToParser(domainId, eventId, msg);
    if (event == nullptr) {
        LOGE("Parser msg failed domainId:%{public}d eventId:%{public}d", domainId, eventId);
        return;
    }
    dispatcher->DispatchEventToMonitor(event);
    if (event) {
        delete event;
        event = nullptr;
    }
}

}
}
