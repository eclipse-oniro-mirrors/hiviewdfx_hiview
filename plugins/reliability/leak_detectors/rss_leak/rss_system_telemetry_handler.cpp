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

#include "rss_system_telemetry_handler.h"
#include "dfr_util.h"
#include "fault_common.h"
#include "native_leak/native_leak_detector.h"
#include "native_leak/native_leak_info.h"

namespace OHOS {
namespace HiviewDFX {

DEFINE_LOG_LABEL(0xD002DA0, "RssSystemTelemetryHandler");

RssSystemTelemetryHandler::RssSystemTelemetryHandler() {}
RssSystemTelemetryHandler::~RssSystemTelemetryHandler() {}

void RssSystemTelemetryHandler::HandleSystemTelemetryBySubLeakType(pid_t pid,
                                                                   const TelemetryLeakInfo& telemetryInfo,
                                                                   const std::string& bundleName,
                                                                   std::shared_ptr<FaultInfoBase>& faultInfo)
{
    auto nlInfo = std::static_pointer_cast<NativeLeakInfo>(faultInfo);
    switch (telemetryInfo.subLeakType) {
        case SUB_ARKTS_LEAK: {
            RssLeakCommon::UpdateLastLeakInfo(SUB_ARKTS_LEAK, pid, bundleName);
            nlInfo->DumpArkTsRawHeapInfo(RSS_SYSTEM_TELEMETRY_TYPE);
            break;
        }
        case SUB_ARKWEB_JS_LEAK: {
            RssLeakCommon::UpdateLastLeakInfo(SUB_ARKWEB_JS_LEAK, pid, bundleName);
            nlInfo->DumpRawHeapMemoryForThirdParty(RSS_SYSTEM_TELEMETRY_TYPE,
                                                   OHOS::AppExecFwk::MemDumpType::ARKWEB_JS);
            break;
        }
        case SUB_JSVM_LEAK: {
            RssLeakCommon::UpdateLastLeakInfo(SUB_JSVM_LEAK, pid, bundleName);
            nlInfo->DumpRawHeapMemoryForThirdParty(RSS_SYSTEM_TELEMETRY_TYPE, OHOS::AppExecFwk::MemDumpType::JSVM);
            break;
        }
        case SUB_KMP_LEAK: {
            RssLeakCommon::UpdateLastLeakInfo(SUB_KMP_LEAK, pid, bundleName);
            nlInfo->DumpRawHeapMemoryForThirdParty(RSS_SYSTEM_TELEMETRY_TYPE,
                                                   OHOS::AppExecFwk::MemDumpType::KMP_KOTLIN);
            break;
        }
        case SUB_ARKTS_STA_LEAK: {
            RssLeakCommon::UpdateLastLeakInfo(SUB_ARKTS_STA_LEAK, pid, bundleName);
            nlInfo->DumpArkTsRawHeapInfo(RSS_SYSTEM_TELEMETRY_TYPE);
            break;
        }
        default:
            break;
    }
}

void RssSystemTelemetryHandler::HandleSystemTelemetry(std::shared_ptr<FaultInfoBase>& faultInfo,
                                                      SubLeakType subLeakType)
{
    auto nlInfo = std::static_pointer_cast<NativeLeakInfo>(faultInfo);
    nlInfo->SetLeakSource(LeakSource::RSS);
    if (!nlInfo->CouldTelemetry()) {
        return;
    }
    EventQuota eq = nlInfo->GetEventQuota();
    if (!eq.subLeakType) {
        return;
    }
    nlInfo->SetTelemetrySubLeakType(subLeakType);
    RssLeakCommon::UpdateLastLeakInfo(subLeakType, faultInfo->GetPid(), faultInfo->GetBundleName());
    nlInfo->SetTelemetryFlag();
    nlInfo->SetAllDumpLogType(static_cast<DumpLogType>(PSS_LOG));
    nlInfo->SetDumpLogType(BASIC_AND_EXTERNAL_LOG);
    nlInfo->ReportMemoryLeakEvent();
    nlInfo->SetLeakGrade(LEAK_CONTROL);
    NativeLeakDetector::GetInstance().AddToLeakingList(faultInfo);
}

void RssSystemTelemetryHandler::TriggerSystemTelemetry(pid_t pid, const TelemetryLeakInfo& telemetryInfo,
                                                       const std::string& bundleName)
{
    std::string name = DfrUtil::GetInstance().GetProcessName(pid);
    std::shared_ptr<FaultInfoBase> faultInfo = std::make_shared<NativeLeakInfo>(pid, name);
    auto nlInfo = std::static_pointer_cast<NativeLeakInfo>(faultInfo);
    nlInfo->SetEventName(RSS_LEAK_STR);
    if (!DfrUtil::GetInstance().IsDeviceLowmem()) {
        HandleSystemTelemetryBySubLeakType(pid, telemetryInfo, bundleName, faultInfo);
    }
    if (telemetryInfo.subLeakType == SUB_NATIVE_HEAP_LEAK &&
        !NativeLeakDetector::GetInstance().IsLeakingPidsContain(pid)) {
        HandleSystemTelemetry(faultInfo, telemetryInfo.subLeakType);
    } else if (telemetryInfo.subLeakType == SUB_ASHMEM_LEAK &&
               !NativeLeakDetector::GetInstance().IsLeakingPidsContain(pid)) {
        HandleSystemTelemetry(faultInfo, telemetryInfo.subLeakType);
    } else if (telemetryInfo.subLeakType == SUB_ANON_LEAK &&
               !NativeLeakDetector::GetInstance().IsLeakingPidsContain(pid)) {
        HandleSystemTelemetry(faultInfo, telemetryInfo.subLeakType);
    }
}

bool RssSystemTelemetryHandler::TriggerNow(pid_t pid, int32_t rssThreshold,
                                           const TelemetryLeakInfo& telemetryInfo)
{
    (void)rssThreshold;
    std::string bundleName;
    if (!RssLeakCommon::CheckSubLeakOverThreshold(pid, telemetryInfo, bundleName)) {
        return false;
    }
    HIVIEW_LOGI("pid %{public}d sub-leak over threshold, trigger system telemetry", pid);
    TriggerSystemTelemetry(pid, telemetryInfo, bundleName);
    return true;
}

void RssSystemTelemetryHandler::Handle(pid_t pid, const TelemetryLeakInfo& telemetryInfo)
{
    int32_t rssThreshold = DfrUtil::GetInstance().GetRssThreshold(pid);
    if (rssThreshold <= 0) {
        HIVIEW_LOGE("invalid rss_threshold for pid %{public}d, skip", pid);
        return;
    }

    if (!RssLeakCommon::IsRssOverThreeQuarterThreshold(pid, rssThreshold)) {
        HIVIEW_LOGD("pid %{public}d below 3/4 threshold, skip", pid);
        return;
    }

    if (TriggerNow(pid, rssThreshold, telemetryInfo)) {
        return;
    }

    tracker_.TrackAndSubmit(pid, rssThreshold, telemetryInfo, this);
}

void RssSystemTelemetryHandler::NotifyProcessDied(pid_t pid)
{
    tracker_.NotifyProcessDied(pid);
}

} // namespace HiviewDFX
} // namespace OHOS
