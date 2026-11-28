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
#include "xperf_monitor_manager.h"

#include "xperf_constant.h"
#include "xperf_service_log.h"
#include "passthrough_monitor.h"
#include "user_action_monitor.h"
#include "video_play_state_monitor.h"
#include "video_xperf_monitor.h"
#include "avcodec_perf_monitor.h"
#include "video_play_latency_monitor.h"

namespace OHOS {
namespace HiviewDFX {
XperfMonitorManager::XperfMonitorManager()
{
    InitPlayStateMonitor();
    InitVideoJankMonitor();
    InitUserActionMonitor();
    InitPassthroughMonitor();
    InitAvcodecPerfMonitor();
    InitPlayLatencyMonitor();
    InitInteractionMonitor();
}

void XperfMonitorManager::RegisterMonitorByLogID(int32_t logId, XperfMonitor* monitor)
{
    if (dispatchers.find(logId) == dispatchers.end()) {
        std::vector<XperfMonitor*> monitors;
        monitors.push_back(monitor);
        dispatchers.emplace(logId, monitors);
    } else {
        std::vector<XperfMonitor*>& monitors = dispatchers.at(logId);
        monitors.push_back(monitor);
    }
}

std::vector<XperfMonitor*> XperfMonitorManager::GetMonitors(int32_t logId)
{
    auto monitors = dispatchers.find(logId);
    if (monitors == dispatchers.end()) {
        std::vector<XperfMonitor*> empty;
        return empty;
    }
    return monitors->second;
}

void XperfMonitorManager::InitPlayStateMonitor()
{
    XperfMonitor* monitor = &VideoPlayStateMonitor::GetInstance();
    RegisterMonitorByLogID(XperfConstants::AUDIO_RENDER_START, monitor);
    RegisterMonitorByLogID(XperfConstants::AUDIO_RENDER_PAUSE_STOP, monitor);
    RegisterMonitorByLogID(XperfConstants::AUDIO_RENDER_RELEASE, monitor);
    RegisterMonitorByLogID(XperfConstants::AVCODEC_FIRST_FRAME_START, monitor);
    RegisterMonitorByLogID(XperfConstants::AVCODEC_SECOND_FRAME, monitor);
}

void XperfMonitorManager::InitVideoJankMonitor()
{
    XperfMonitor* monitor = &VideoXperfMonitor::GetInstance();
    RegisterMonitorByLogID(XperfConstants::VIDEO_JANK_FRAME, monitor); // 卡顿事件
    RegisterMonitorByLogID(XperfConstants::VIDEO_JANK_DUR, monitor); // 卡顿时长
    RegisterMonitorByLogID(XperfConstants::PERF_USER_ACTION, monitor); // 用户手势
    RegisterMonitorByLogID(XperfConstants::NETWORK_JANK_REPORT, monitor);
    RegisterMonitorByLogID(XperfConstants::AVCODEC_JANK_REPORT, monitor);
    RegisterMonitorByLogID(XperfConstants::VIDEO_FRAME_STATS, monitor);
}

void XperfMonitorManager::InitUserActionMonitor()
{
    XperfMonitor* monitor = &UserActionMonitor::GetInstance();
    RegisterMonitorByLogID(XperfConstants::PERF_USER_ACTION, monitor);
}

void XperfMonitorManager::InitPassthroughMonitor()
{
    XperfMonitor* monitor = &PassthroughMonitor::GetInstance();
    RegisterMonitorByLogID(XperfConstants::PERF_LOAD_COMPLETE, monitor);
    RegisterMonitorByLogID(XperfConstants::PERF_SPLASH_EXIT, monitor);
    RegisterMonitorByLogID(XperfConstants::PERF_APP_FOREGROUND, monitor);
    RegisterMonitorByLogID(XperfConstants::VIDEO_FIRST_FRAME, monitor);
    RegisterMonitorByLogID(XperfConstants::VIDEO_SECOND_FRAME, monitor);
    RegisterMonitorByLogID(XperfConstants::PERF_USER_ACTION, monitor);
    RegisterMonitorByLogID(XperfConstants::AUDIO_RENDER_START, monitor);
}

void XperfMonitorManager::InitAvcodecPerfMonitor()
{
    XperfMonitor *monitor = &AvcodecPerfMonitor::GetInstance();
    RegisterMonitorByLogID(XperfConstants::AVCODEC_INIT, monitor);
    RegisterMonitorByLogID(XperfConstants::AVCODEC_RELEASE, monitor);
    RegisterMonitorByLogID(XperfConstants::AVCODEC_JANK_FAULT, monitor);
    RegisterMonitorByLogID(XperfConstants::AVCODEC_FRAME_STATS, monitor);
}

void XperfMonitorManager::InitPlayLatencyMonitor()
{
    XperfMonitor* monitor = &VideoPlayLatencyMonitor::GetInstance();
    RegisterMonitorByLogID(XperfConstants::PERF_USER_ACTION, monitor);
    RegisterMonitorByLogID(XperfConstants::PERF_COMPONENT_DETACH, monitor);
    RegisterMonitorByLogID(XperfConstants::VIDEO_FIRST_FRAME, monitor);
    RegisterMonitorByLogID(XperfConstants::VIDEO_SECOND_FRAME, monitor);
    RegisterMonitorByLogID(XperfConstants::AUDIO_RENDER_START, monitor);
    RegisterMonitorByLogID(XperfConstants::AVCODEC_FRAME_STATS, monitor);
    RegisterMonitorByLogID(XperfConstants::VIDEO_FRAME_STATS, monitor);
}

void XperfMonitorManager::InitInteractionMonitor()
{
    XperfMonitor* monitor = &PassthroughMonitor::GetInstance();
    RegisterMonitorByLogID(XperfConstants::RS_GRAPHIC_INTERACTION_COMPLETED_LATENCY, monitor);
    RegisterMonitorByLogID(XperfConstants::RS_GRAPHIC_INTERACTION_RESPONSE_LATENCY, monitor);
    RegisterMonitorByLogID(XperfConstants::RS_GRAPHIC_INTERACTION_RENDER_JANK, monitor);
    RegisterMonitorByLogID(XperfConstants::PERFMONITOR_ACE_INTERACTION_COMPLETED_LATENCY, monitor);
    RegisterMonitorByLogID(XperfConstants::PERFMONITOR_ACE_INTERACTION_APP_JANK, monitor);
}

} // namespace HiviewDFX
} // namespace OHOS