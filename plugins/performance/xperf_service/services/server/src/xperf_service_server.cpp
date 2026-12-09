/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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
#include "ipc_skeleton.h"
#include "perf_trace.h"
#include "system_ability_definition.h"
#include "xperf_service_action_type.h"
#include "xperf_service_server.h"
#include "xperf_register_manager.h"
#include "xcollie/xcollie.h"
#include "xcollie/xcollie_define.h"
#include "xperf_collie_timer.h"

namespace OHOS {
namespace HiviewDFX {

const int32_t XPERF_IPC_XCOLLIE_TIMEOUT = 60; // 60 seconds

XperfServiceServer::XperfServiceServer() : SystemAbility(XPERF_SERVICE_SA_ID, true)
{
}

XperfServiceServer::~XperfServiceServer()
{
#ifdef AUDIO_FRAMEWORK_ENABLE
    if (xperfAudioListener == nullptr) {
        return;
    }
    AudioStandard::AudioRoutingClientManager::GetInstance()
        .UnsetPreferredOutputDeviceChangeCallback(xperfAudioListener);
    auto audioSystemManager = AudioStandard::AudioSystemManager::GetInstance();
    if (audioSystemManager == nullptr) {
        LOGE("audioSystemManager is null");
        xperfAudioListener = nullptr;
        return;
    }
    audioSystemManager->UnregisterFocusInfoChangeCallback(xperfAudioListener);
    xperfAudioListener = nullptr;
#endif
}

void XperfServiceServer::Start()
{
    if (!Publish(DelayedSingleton<XperfServiceServer>::GetInstance().get())) {
        LOGE("Register SystemAbility for XperfService FAILED.");
        return;
    }
#ifdef AUDIO_FRAMEWORK_ENABLE
    RegisterAudioListener();
#endif
}

ErrCode XperfServiceServer::NotifyToXperf(int32_t domainId, int32_t eventId, const std::string& msg)
{
    LOGD("XperfServiceServer_NotifyToXperf domainId:%{public}d eventId:%{public}d msg:%{public}s", domainId, eventId,
        msg.c_str());
    XperfCollieTimer timer("XPerfIPC_NotifyToXperf", XPERF_IPC_XCOLLIE_TIMEOUT);
    XperfService::GetInstance().DispatchMsg(domainId, eventId, msg);
    return ERR_OK;
}

int32_t XperfServiceServer::RegisterEventListener(const std::string& caller, const sptr<IEventCallback>& cb,
    const std::vector<int>& eventCodes)
{
    LOGD("XperfServiceServer_RegisterEventListener caller:%{private}s", caller.c_str());
    XperfCollieTimer timer("XPerfIPC_RegisterEventListener", XPERF_IPC_XCOLLIE_TIMEOUT);
    int32_t res = XperfRegisterManager::GetInstance().RegisterEventListener(caller, cb, eventCodes);
    return res;
}

#ifdef AUDIO_FRAMEWORK_ENABLE
void XperfServiceServer::RegisterAudioListener()
{
    if (xperfAudioListener == nullptr) {
        xperfAudioListener = std::make_shared<XperfAudioListener>();
    }
    AudioStandard::AudioRendererInfo rendererInfo;
    rendererInfo.contentType = AudioStandard::ContentType::CONTENT_TYPE_MUSIC;
    rendererInfo.streamUsage = AudioStandard::StreamUsage::STREAM_USAGE_MUSIC;
    auto odcRet = AudioStandard::AudioRoutingClientManager::GetInstance().SetPreferredOutputDeviceChangeCallback(
        rendererInfo, xperfAudioListener);
    if (odcRet != 0) {
        LOGE("SetPreferredOutputDeviceChangeCallback failed");
    }
    auto audioSystemManager = AudioStandard::AudioSystemManager::GetInstance();
    if (audioSystemManager == nullptr) {
        LOGE("audioSystemManager is null");
        return;
    }
    auto ficRet = audioSystemManager->RegisterFocusInfoChangeCallback(xperfAudioListener);
    if (ficRet != 0) {
        LOGE("RegisterFocusInfoChangeCallback failed");
    }
}
#endif
} // namespace HiviewDFX
} // namespace OHOS
