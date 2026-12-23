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

#ifndef SYS_EVENT_SOURCE_H
#define SYS_EVENT_SOURCE_H

#include <memory>
#include <string>

#include "event_server.h"
#include "event_source.h"
#include "platform_monitor.h"
#include "sys_event_service_adapter.h"
#include "sys_event.h"

namespace OHOS {
namespace HiviewDFX {
class SysEventSource;
class SysEventReceiver : public EventReceiver {
public:
    explicit SysEventReceiver(SysEventSource& source): eventSource(source) {};
    ~SysEventReceiver() override {};
    void HandlerEvent(std::shared_ptr<EventRaw::RawData> rawData, bool authenticated) override;
private:
    SysEventSource& eventSource;
};

class SysEventSource : public EventSource, public SysEventServiceBase {
public:
    void OnLoad() override;
    void OnUnload() override;
    void StartEventSource() override;
    void Recycle(PipelineEvent *event) override;
    void PauseDispatch(std::weak_ptr<Plugin> plugin) override;
    void HandlerEvent(std::shared_ptr<SysEvent> event, bool authenticated);

private:
    bool PublishPipelineEvent(std::shared_ptr<PipelineEvent> event);

    EventServer eventServer_;
    PlatformMonitor platformMonitor_;
    std::map<int32_t, int> systemUidMap_;
};
} // namespace HiviewDFX
} // namespace OHOS
#endif // SYS_EVENT_SOURCE_H