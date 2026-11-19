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

#include "rss_random_telemetry_handler.h"
#include "rss_system_telemetry_handler.h"
#include "dfr_util.h"
#include "detail_info_parser.h"
#include "i_telemetry.h"

namespace OHOS {
namespace HiviewDFX {

DEFINE_LOG_LABEL(0xD002DA0, "RssRandomTelemetryHandler");

RssRandomTelemetryHandler::RssRandomTelemetryHandler() {}
RssRandomTelemetryHandler::~RssRandomTelemetryHandler() {}

bool RssRandomTelemetryHandler::CheckSubLeakOverHalfThreshold(pid_t pid,
                                                              const TelemetryLeakInfo& telemetryInfo,
                                                              int32_t rssThreshold)
{
    DetailSmapsInfo detail = DetailInfoParser::GetInstance().GetSmapsAndParse(
        pid, "RSS_LEAK", SmapsStatType::RSS_TYPE);
    int32_t halfTh = RssLeakCommon::CalcHalfThreshold(rssThreshold);
    int subTypeValue = detail.nativeHeap;
    HIVIEW_LOGI("pid %{public}d subLeakType=%{public}d subTypeValue=%{public}d halfTh=%{public}d",
                pid, telemetryInfo.subLeakType, subTypeValue, halfTh);
    if (subTypeValue <= halfTh) {
        HIVIEW_LOGW("pid %{public}d subTypeValue %{public}d <= halfTh %{public}d, skip telemetry",
                    pid, subTypeValue, halfTh);
        return false;
    }
    return true;
}

bool RssRandomTelemetryHandler::TriggerRandomTelemetry(pid_t pid, int32_t rssThreshold,
                                                       const TelemetryLeakInfo& telemetryInfo)
{
    HIVIEW_LOGI("TriggerRandomTelemetry pid=%{public}d threshold=%{public}d", pid, rssThreshold);
    if (!CheckSubLeakOverHalfThreshold(pid, telemetryInfo, rssThreshold)) {
        return false;
    }
    // Random gray's terminal telemetry path is the system telemetry; delegate to
    // the system handler instead of duplicating the dump+report logic.
    RssSystemTelemetryHandler::GetInstance().TriggerSystemTelemetry(pid, telemetryInfo, telemetryInfo.bundleName);
    return true;
}

bool RssRandomTelemetryHandler::PreCheck(pid_t pid, const TelemetryLeakInfo& telemetryInfo)
{
    (void)telemetryInfo;
    std::string filterList = GetTelemetry().GetRandomFilterList(RSS_LEAK_TYPE);
    if (filterList.empty()) {
        return true;
    }
    std::string bundleName = DfrUtil::GetInstance().GetProcessName(pid);
    if (RssLeakCommon::IsBundleInFilterList(bundleName, filterList)) {
        HIVIEW_LOGE("pid %{public}d bundle %{public}s is in filterList, skip", pid, bundleName.c_str());
        return false;
    }
    return true;
}

bool RssRandomTelemetryHandler::TriggerNow(pid_t pid, int32_t rssThreshold,
                                           const TelemetryLeakInfo& telemetryInfo)
{
    return TriggerRandomTelemetry(pid, rssThreshold, telemetryInfo);
}

void RssRandomTelemetryHandler::Handle(pid_t pid, const TelemetryLeakInfo& telemetryInfo)
{
    if (!PreCheck(pid, telemetryInfo)) {
        return;
    }

    int32_t rssThreshold = DfrUtil::GetInstance().GetRssThreshold(pid);
    if (rssThreshold <= 0) {
        HIVIEW_LOGE("invalid rss_threshold for pid %{public}d, skip", pid);
        return;
    }

    if (TriggerNow(pid, rssThreshold, telemetryInfo)) {
        return;
    }

    tracker_.TrackAndSubmit(pid, rssThreshold, telemetryInfo, this);
}

void RssRandomTelemetryHandler::NotifyProcessDied(pid_t pid)
{
    tracker_.NotifyProcessDied(pid);
}

} // namespace HiviewDFX
} // namespace OHOS
