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

#ifndef DFR_RSS_LEAK_COMMON_H
#define DFR_RSS_LEAK_COMMON_H

#include <string>
#include <map>
#include <sys/types.h>
#include "fault_common.h"
#include "fault_info_base.h"
#include "telemetry_types.h"
#include "detail_info_parser.h"
#include "ffrt.h"

namespace OHOS {
namespace HiviewDFX {

struct RssLeakTrackingInfo {
    int32_t rssThreshold{0};
    TelemetryLeakInfo telemetryInfo{};
};

struct LastLeakInfo {
    pid_t pid { -1 };
    std::string bundleName;
};

// Strategy interface: each gray-type handler (random/system/app) implements
// this and hands itself to RssLeakTracker / RssLeakDispatcher as a callback
// target, so the dispatcher and tracker stay free of gray-type-specific
// branching.
//
// - PreCheck:    handler-specific gate run before the common 3/4 threshold
//                check (e.g. random gray's filterList). Returning false skips
//                the whole event. Default no-op.
// - TriggerNow:  fire the handler's telemetry path when the sub-leak is
//                already over its configured threshold. Used both for the
//                immediate trigger and inside the tracker's async loop.
//                Returns true if fired.
class RssTelemetryStrategy {
public:
    virtual ~RssTelemetryStrategy() = default;
    virtual bool PreCheck(pid_t pid, const TelemetryLeakInfo& telemetryInfo)
    {
        (void)pid;
        (void)telemetryInfo;
        return true;
    }
    virtual bool TriggerNow(pid_t pid, int32_t rssThreshold, const TelemetryLeakInfo& telemetryInfo) = 0;
};

// RssLeakCommon now only owns genuinely shared utilities: threshold math,
// the 3/4 threshold probe, duplicate-leak bookkeeping, and the over-threshold
// smaps probe. Gray-type-specific telemetry trigger / dump paths live on the
// respective handler classes.
class RssLeakCommon {
public:
    // threshold calculations
    static int32_t CalcThreeQuarterThreshold(int32_t rssThreshold);
    static int32_t CalcHalfThreshold(int32_t rssThreshold);

    // 3/4 threshold check: returns true if rss+swaprss > 3/4 threshold
    static bool IsRssOverThreeQuarterThreshold(pid_t pid, int32_t rssThreshold);

    // sub-leak type over-threshold check (using configured threshold from telemetryInfo).
    // On success fills bundleName from telemetryInfo. Returns true if the sub-leak
    // heap is over its configured threshold (and is not a duplicate).
    static bool CheckSubLeakOverThreshold(pid_t pid, const TelemetryLeakInfo& telemetryInfo,
                                          std::string& bundleName);

    // filter list check (used by random gray handler)
    static bool IsBundleInFilterList(const std::string& bundleName, const std::string& filterList);

    // duplicate leak check and update
    static bool IsDuplicateLeak(SubLeakType subLeakType, pid_t pid, const std::string& bundleName);
    static void UpdateLastLeakInfo(SubLeakType subLeakType, pid_t pid, const std::string& bundleName);

    // sub-leak type over-threshold check (exposed for unit testing)
    static bool IsMemoryOverThreshold(SubLeakType subLeakType, int32_t threshold,
                                      const DetailSmapsInfo& detailSmapsInfo);

private:
    static std::map<SubLeakType, LastLeakInfo>& GetLastLeakInfoMap();
    static ffrt::mutex& GetLastLeakMtx();
};

} // namespace HiviewDFX
} // namespace OHOS

#endif // DFR_RSS_LEAK_COMMON_H
