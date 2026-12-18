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

#include <unistd.h>
#include "xperf_service_client.h"
#include "iservice_registry.h"
#include "ixperf_service.h"
#include "perf_utils.h"
#include "xperf_service_log.h"
#include "system_ability_definition.h"
#include "xperf_service_action_type.h"

namespace {
    OHOS::sptr<OHOS::HiviewDFX::IXperfService> client = nullptr;
}

namespace OHOS {
namespace HiviewDFX {

XperfServiceClient::XperfServiceClient()
{
}

XperfServiceClient::~XperfServiceClient()
{
    LOGI("XperfServiceClient:~XperfServiceClient");
    ResetClient();
}

XperfServiceClient& XperfServiceClient::GetInstance()
{
    static XperfServiceClient instance;
    return instance;
}

bool XperfServiceClient::CheckClientValid()
{
    if (client) {
        return true;
    }

    sptr<ISystemAbilityManager> samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (!samgr) {
        LOGE("Failed to get SystemAbilityManager.");
        return false;
    }

    sptr<IRemoteObject> object = samgr->CheckSystemAbility(XPERF_SERVICE_SA_ID);
    if (!object) {
        LOGE("Failed to get SystemAbility[XPERF_SA_ID].");
        return false;
    }

    client = iface_cast<IXperfService>(object);
    if (!client || !client->AsObject()) {
        LOGE("Failed to get XperfServiceClient.");
        return false;
    }

    recipient = new (std::nothrow) XPerfServiceDeathRecipient(*this);
    if (!recipient) {
        LOGE("create XPerfServiceDeathRecipient failed");
        client = nullptr;  // 回滚 client 状态，确保下次调用重新初始化
        return false;
    }
    client->AsObject()->AddDeathRecipient(recipient);
    return true;
}

void XperfServiceClient::ResetClient()
{
    std::lock_guard<std::mutex> lock(mutex);
    if (client && client->AsObject()) {
        client->AsObject()->RemoveDeathRecipient(recipient);
    }
    client = nullptr;
    if (recipient) {
        recipient = nullptr;
    }
}

XperfServiceClient::XPerfServiceDeathRecipient::XPerfServiceDeathRecipient(XperfServiceClient &client)
    : xperfServiceClient(client) {}

XperfServiceClient::XPerfServiceDeathRecipient::~XPerfServiceDeathRecipient() {}

void XperfServiceClient::XPerfServiceDeathRecipient::OnRemoteDied(const wptr<IRemoteObject> &remote)
{
    xperfServiceClient.ResetClient();
}

void XperfServiceClient::NotifyToXperf(int32_t domainId, int32_t eventId, const std::string& msg)
{
    // 在加锁/发起 IPC 前补充 HAPPEN_TIME，避免等待锁或 IPC 排队导致时间戳偏晚。
    // 若消息已携带（通常是更精确的事件发生时间），则不重复追加。
    std::string data = msg;
    if (data.find("#HAPPEN_TIME:") == std::string::npos) {
        data.append("#HAPPEN_TIME:").append(std::to_string(GetCurrentSystimeMs()));
    }
    sptr<IXperfService> service = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!CheckClientValid()) {
            return;
        }
        service = client;
    }
    if (service) {
        service->NotifyToXperf(domainId, eventId, data);
    }
}

int32_t XperfServiceClient::RegisterEventListener(const std::string& caller, const sptr<IEventCallback>& cb,
    const std::vector<int>& eventCodes)
{
    sptr<IXperfService> service = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!CheckClientValid()) {
            return XPERF_SERVICE_ERR;
        }
        service = client;
    }
    if (service == nullptr) {
        return XPERF_SERVICE_ERR;
    }
    return service->RegisterEventListener(caller, cb, eventCodes);
}

} // namespace HiviewDFX
} // namespace OHOS
