/*
 * Copyright (c) 2021-2025 Huawei Device Co., Ltd.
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

#include "sysevent_source.h"

#include "bundle_util.h"
#include "event_json_parser.h"
#include "hiview_logger.h"
#include "hiview_platform.h"
#include "plugin_factory.h"
#include "sys_event.h"

namespace OHOS {
namespace HiviewDFX {
REGISTER(SysEventSource);
namespace {
DEFINE_LOG_TAG("SysEventSource");
constexpr int32_t SYS_APP_UID_THRESHOLD = 10000;

bool PublishEventToMatchedPipeline(const PipelineConfigMap& pipelineRules,
    const std::map<std::string, std::shared_ptr<Pipeline>>& pipelineMap,
    std::shared_ptr<PipelineEvent> event)
{
    for (auto it = pipelineRules.begin(); it != pipelineRules.end(); it++) {
        auto pipelineIter = pipelineMap.find(it->first);
        auto dispatchRule = it->second;
        if ((pipelineIter != pipelineMap.end()) && dispatchRule->FindEvent(event->domain_, event->eventName_)) {
            if (pipelineIter->second == nullptr) {
                continue;
            }
            pipelineIter->second->ProcessEvent(event);
            return true;
        }
    }
    return false;
}

bool PublishEventToDefaultPipeline(const std::map<std::string, std::shared_ptr<Pipeline>>& pipelineMap,
    std::shared_ptr<PipelineEvent> event)
{
    auto iter = pipelineMap.find("SysEventPipeline");
    if (iter == pipelineMap.end()) {
        HIVIEW_LOGW("default SysEventPipeline does not exist");
        return false;
    }
    if (iter->second == nullptr) {
        return false;
    }
    iter->second->ProcessEvent(event);
    return true;
}
}

void SysEventReceiver::HandlerEvent(std::shared_ptr<EventRaw::RawData> rawData, bool authenticated)
{
    if (rawData == nullptr || rawData->GetData() == nullptr) {
        HIVIEW_LOGW("raw data of sys event is null");
        return;
    }
    auto event = std::make_shared<SysEvent>("SysEventSource",
        static_cast<PipelineEventProducer*>(&eventSource), rawData);
    eventSource.HandlerEvent(event, authenticated);
}

void SysEventSource::OnLoad()
{
    HIVIEW_LOGI("SysEventSource load");
    std::shared_ptr<EventLoop> looper = GetHiviewContext()->GetSharedWorkLoop();
    platformMonitor_.StartMonitor(looper);

    // start sys event service
    SysEventServiceAdapter::StartService(this);
    SysEventServiceAdapter::SetWorkLoop(looper);
}

void SysEventSource::OnUnload()
{
    HIVIEW_LOGI("SysEventSource unload");
    eventServer_.Stop();
}

void SysEventSource::StartEventSource()
{
    HIVIEW_LOGI("SysEventSource start");
    EventJsonParser::GetInstance()->ReadDefFile();
    std::shared_ptr<EventReceiver> sysEventReceiver = std::make_shared<SysEventReceiver>(*this);
    eventServer_.AddReceiver(sysEventReceiver);
    eventServer_.Start();
}

void SysEventSource::Recycle(PipelineEvent *event)
{
    platformMonitor_.CollectCostTime(event);
}

void SysEventSource::PauseDispatch(std::weak_ptr<Plugin> plugin)
{
    auto requester = plugin.lock();
    if (requester != nullptr) {
        HIVIEW_LOGI("process pause dispatch event from plugin:%s.\n", requester->GetName().c_str());
    }
}

void SysEventSource::HandlerEvent(std::shared_ptr<SysEvent> event, bool authenticated)
{
    if (event == nullptr) {
        HIVIEW_LOGW("invalid sys event");
        return;
    }
    int32_t uid = event->GetUid();
    if (uid < SYS_APP_UID_THRESHOLD) {
        PublishPipelineEvent(event);
        return;
    }
    if (authenticated) {
        bool isSystemApp = false;
        auto iter = systemUidMap_.find(uid);
        if (iter != systemUidMap_.end()) {
            isSystemApp = (iter->second == 1);
        } else {
            isSystemApp = BundleUtil::IsSystemHap(uid);
            systemUidMap_[uid] = isSystemApp;
        }
        if (isSystemApp) {
            PublishPipelineEvent(event);
            return;
        }
        HIVIEW_LOGD("reject non-system authenticated event, uid=%{public}" PRId32
            "domain=%{public}s, name=%{public}s", uid, event->domain_.c_str(), event->eventName_.c_str());
        return;
    }
    uint8_t action = EventJsonParser::GetInstance()->GetActionByDomainAndName(event->domain_, event->eventName_);
    if (action == SYS_PROCESS_EVENT) {
        HIVIEW_LOGW("normal hap isn't allowed to write sys process event");
        return;
    }
    event->allowSubscribe_ = (action == SUPPORT_SUBSCRIBE_EVENT);
    PublishPipelineEvent(event);
}

bool SysEventSource::PublishPipelineEvent(std::shared_ptr<PipelineEvent> event)
{
    platformMonitor_.Breaking();
    auto context = GetHiviewContext();
    HiviewPlatform* hiviewPlatform = static_cast<HiviewPlatform*>(context);
    if (hiviewPlatform == nullptr) {
        HIVIEW_LOGW("hiviewPlatform is null");
        return false;
    }
    const auto& pipelineRules = hiviewPlatform->GetPipelineConfigMap();
    const auto& pipelineMap = hiviewPlatform->GetPipelineMap();
    if (event->allowSubscribe_ && PublishEventToMatchedPipeline(pipelineRules, pipelineMap, event)) {
        return true;
    }
    return PublishEventToDefaultPipeline(pipelineMap, event);
}
} // namespace HiviewDFX
} // namespace OHOS
