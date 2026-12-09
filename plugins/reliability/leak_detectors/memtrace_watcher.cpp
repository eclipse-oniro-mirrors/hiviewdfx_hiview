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

#include "memtrace_watcher.h"

#include "dfr_profiler_manager.h"
#include "dfr_util.h"
#include "ffrt.h"
#include "hiview_logger.h"
#include "native_leak_detector.h"
#include "native_leak_info.h"
#include "old_log_cleaner.h"
#include "parameter_ex.h"

namespace OHOS {
namespace HiviewDFX {
DEFINE_LOG_LABEL(0xD002DA0, "MemTraceWatcher");

namespace {
void OnMemTraceParameterChange(const char *key, const char *value, void *context)
{
    if (key == nullptr || value == nullptr) {
        return;
    }
    MemTraceWatcher::GetInstance().OnParameterChange(value);
}
}  // namespace

// ===== MemTraceWatcher implementation =====
MemTraceWatcher::MemTraceWatcher()
{
}

MemTraceWatcher::~MemTraceWatcher()
{
}

void MemTraceWatcher::Init()
{
    if (DfrUtil::GetInstance().IsBetaOrDevelopMode()) {
        return;
    }
    int ret = Parameter::WatchParamChange(MEMTRACE_PARAM_KEY, OnMemTraceParameterChange, nullptr);
    if (ret != 0) {
        HIVIEW_LOGE("WatchParamChange failed, key=%{public}s, ret=%{public}d", MEMTRACE_PARAM_KEY, ret);
    } else {
        HIVIEW_LOGI("WatchParamChange success, key=%{public}s", MEMTRACE_PARAM_KEY);
    }
}

void MemTraceWatcher::OnParameterChange(const char *value)
{
    if (value == nullptr) {
        return;
    }
    std::string strValue(value);
    HIVIEW_LOGI("memtrace param changed, value=%{public}s", strValue.c_str());
    // Dispatch to ffrt to avoid blocking the parameter-watcher thread, since
    // querying the event store and starting the profiler are non-trivial.
    ffrt::submit([strValue] {
        if (strValue == MEMTRACE_ACTION_OFF) {
            MemTraceWatcher::GetInstance().StopMemTrace();
            return;
        }
        std::string bundleName;
        if (!MemTraceWatcher::GetInstance().ParseBundleNameFromValue(strValue, bundleName)) {
            HIVIEW_LOGE("ParseBundleNameFromValue failed, value=%{public}s", strValue.c_str());
            return;
        }
        MemTraceWatcher::GetInstance().StartMemTrace(bundleName);
        }, {}, {}, {ffrt::task_attr().name("ffrt_memtrace_param_change")});
}

bool MemTraceWatcher::ParseBundleNameFromValue(const std::string &value, std::string &bundleName)
{
    // Expected format: {"action":"bundlename=xxx"}
    // If we use param set, must use {\"action\":\"bundlename=xxx\"}
    std::string searchKey = "bundlename=";
    auto pos = value.find(searchKey);
    if (pos == std::string::npos) {
        return false;
    }
    pos += searchKey.size();
    auto endPos = value.find('"', pos);
    if (endPos == std::string::npos) {
        endPos = value.size();
    }
    if (endPos <= pos) {
        return false;
    }
    bundleName = value.substr(pos, endPos - pos);
    if (bundleName.empty()) {
        return false;
    }
    return true;
}

bool MemTraceWatcher::GetPidByBundleName(const std::string &bundleName, pid_t &pid)
{
    std::lock_guard<ffrt::mutex> lock(NativeLeakDetector::GetInstance().GetAllListMtx());
    auto &allList = NativeLeakDetector::GetInstance().allList_;
    for (const auto &elem : allList) {
        if (elem.second != nullptr && elem.second->GetProcessName() == bundleName) {
            pid = elem.first;
            return true;
        }
    }
    return false;
}

bool MemTraceWatcher::QueryLatestProcessKillEvent(const std::string &bundleName, std::shared_ptr<SysEvent> &latestEvent)
{
    // Query the event store directly (in-process) instead of going through
    // HiSysEventManager::Query. The latter performs an in-process binder
    // transaction to SysEventServiceStub, which crashes in iface_cast when the
    // callback stub is unflattened on the same process. SysEventDao::BuildQuery
    // is the same path used by bbox_detectors and freeze_detector for in-process
    // queries.
    long long endTime = static_cast<long long>(time(nullptr) * 1000); // ms
    long long beginTime = endTime - MEMTRACE_QUERY_TIME_RANGE_MS;
    auto eventQuery = EventStore::SysEventDao::BuildQuery("FRAMEWORK", { "PROCESS_KILL" });
    if (eventQuery == nullptr) {
        HIVIEW_LOGE("BuildQuery failed");
        return false;
    }
    EventStore::Cond timeCond;
    timeCond.And(EventStore::EventCol::TS, EventStore::Op::GE, static_cast<int64_t>(beginTime))
        .And(EventStore::EventCol::TS, EventStore::Op::LE, static_cast<int64_t>(endTime));
    eventQuery->Where(timeCond).Order(EventStore::EventCol::TS, false); // desc
    // Execute() defaults to limit=100, which truncates the result set. PROCESS_KILL events
    // within a 1-week window can easily exceed 100, causing the target event to be missed.
    // Pass a larger limit to cover the full time range. (Inner-query limit over 50 only
    // triggers a running-status log, it does not block the query.)
    EventStore::ResultSet resultSet = eventQuery->Execute(2000);
    if (resultSet.GetErrCode() != 0) {
        HIVIEW_LOGE("Query Execute failed, err=%{public}d", resultSet.GetErrCode());
        return false;
    }

    // Pick the latest PROCESS_KILL event whose PROCESS_NAME contains the target bundleName
    // AND whose REASON is a threshold-killer reason. A bundle can be killed multiple times
    // within the time window; we want the most recent threshold-killer kill, not just the
    // most recent kill of any kind. Results are ordered by TS desc, so the first match is
    // the latest qualifying event.
    while (resultSet.HasNext()) {
        auto record = resultSet.Next();
        std::string processName = record->GetEventValue("PROCESS_NAME");
        if (processName.find(bundleName) == std::string::npos) {
            continue;
        }
        std::string reason = record->GetEventValue("REASON");
        if (MEMTRACE_THRESHOLD_KILLER_REASONS.find(reason) == MEMTRACE_THRESHOLD_KILLER_REASONS.end()) {
            continue;
        }
        latestEvent = std::make_shared<SysEvent>(*record);
        return true;
    }
    HIVIEW_LOGI("no threshold-killer ProcessKill event found for bundleName=%{public}s", bundleName.c_str());
    return false;
}

ProfilerType MemTraceWatcher::GetProfilerTypeByReason(const std::string &reason)
{
    if (reason == "RSS_THRESHOLD_KILLER") {
        return ProfilerType::SIMPLIFIED_PROFILER;
    } else if (reason == "ASHMEM_THRESHOLD_KILLER") {
        return ProfilerType::ASHMEM;
    } else if (reason == "GPU_THRESHOLD_KILLER") {
        return ProfilerType::GPU;
    } else if (reason == "DMA_THRESHOLD_KILLER") {
        return ProfilerType::ION;
    }
    return ProfilerType::NO_PROFILER_TYPE;
}

std::string MemTraceWatcher::GetEventNameByReason(const std::string &reason)
{
    if (reason == "RSS_THRESHOLD_KILLER") {
        return "RSS_LEAK";
    } else if (reason == "ASHMEM_THRESHOLD_KILLER") {
        return "ASHMEM_LEAK";
    } else if (reason == "GPU_THRESHOLD_KILLER") {
        return "GPU_LEAK";
    } else if (reason == "DMA_THRESHOLD_KILLER") {
        return "ION_LEAK";
    }
    return "";
}

void MemTraceWatcher::StartMemTrace(const std::string &bundleName)
{
    // Only one memtrace session at a time. A new trigger is rejected while the
    // previous session is still running; the previous session must finish
    // (ExecuteMemTrace clears memTraceRunning_) before a new one can start.
    bool expected = false;
    if (!memTraceRunning_.compare_exchange_strong(expected, true)) {
        HIVIEW_LOGI("a memtrace session is already in progress, skip new request, bundleName=%{public}s",
                    bundleName.c_str());
        return;
    }
    HIVIEW_LOGI("StartMemTrace, bundleName=%{public}s", bundleName.c_str());

    pid_t pid = -1;
    if (!GetPidByBundleName(bundleName, pid)) {
        HIVIEW_LOGE("process %{public}s is not alive", bundleName.c_str());
        memTraceRunning_.store(false);
        return;
    }
    HIVIEW_LOGI("process %{public}s is alive, pid=%{public}d", bundleName.c_str(), pid);

    std::shared_ptr<SysEvent> latestEvent;
    if (!QueryLatestProcessKillEvent(bundleName, latestEvent)) {
        HIVIEW_LOGI("no threshold-killer ProcessKill event found for %{public}s, skip memtrace",
                    bundleName.c_str());
        memTraceRunning_.store(false);
        return;
    }

    std::string reasonStr = latestEvent->GetEventValue("REASON");
    HIVIEW_LOGI("latest threshold-killer ProcessKill event reason=%{public}s", reasonStr.c_str());

    ProfilerType profilerType = GetProfilerTypeByReason(reasonStr);
    if (!IsMemTraceProfilerType(profilerType)) {
        memTraceRunning_.store(false);
        return;
    }

    MemProfilerParam param;
    if (!PrepareMemTraceParam(pid, bundleName, reasonStr, profilerType, param)) {
        memTraceRunning_.store(false);
        return;
    }
    ExecuteMemTrace(param);
    memTraceRunning_.store(false);
}

bool MemTraceWatcher::PrepareMemTraceParam(pid_t pid, const std::string &bundleName, const std::string &reasonStr,
                                           ProfilerType profilerType, MemProfilerParam &param)
{
    auto faultInfo = std::make_shared<NativeLeakInfo>(pid, bundleName);
    if (faultInfo == nullptr) {
        HIVIEW_LOGE("create NativeLeakInfo failed, pid=%{public}d", pid);
        return false;
    }
    // if not set, profileFileName may lose time and type
    faultInfo->SetLeakedTime();
    faultInfo->SetEventName(GetEventNameByReason(reasonStr));

    int fd = -1;
    OldLogCleaner::GetInstance().GetLogFile(NATIVE_PROFILER, faultInfo.get(), fd);
    if (fd < 0) {
        HIVIEW_LOGE("failed to open profiler log file, bundleName=%{public}s", bundleName.c_str());
        return false;
    }
    fdsan_exchange_owner_tag(fd, 0, FDSAN_TAG);

    param.profilerType = profilerType;
    param.duration = MEMTRACE_PROFILER_DURATION;
    param.waitProfilerTime = MEMTRACE_PROFILER_DURATION + MEMTRACE_PROFILER_WAIT_TIME;
    param.faultInfo = faultInfo;
    param.fd = fd;

    // Record the faultInfo so StopMemTrace can stop the in-progress profiler.
    {
        std::lock_guard<ffrt::mutex> lock(memTraceMtx_);
        currentFaultInfo_ = faultInfo;
    }
    return true;
}

void MemTraceWatcher::ExecuteMemTrace(MemProfilerParam &param)
{
    HIVIEW_LOGI("start DoMemtrace, pid=%{public}d, type=%{public}s",
                param.faultInfo->GetPid(), PROFILER_TYPE_STR[param.profilerType]);
    bool ret = DfrProfilerManager::GetInstance().DoMemtrace(param);
    if (!ret) {
        HIVIEW_LOGE("DoMemtrace failed, bundleName=%{public}s", param.faultInfo->GetProcessName().c_str());
    }
    fdsan_close_with_tag(param.fd, FDSAN_TAG);

    // After memtrace completes (the target process may have died from the threshold killer),
    // notify the remote diagnosis service if the feature switch is on.
    if (!param.faultInfo->CheckIfProcessAlive()) {
        DfrUtil::GetInstance().NotifyRemoteDiagnosis();
    }

    // Clear the recorded faultInfo now that the session has finished. Subsequent
    // StopMemTrace calls will see nullptr and become a no-op.
    {
        std::lock_guard<ffrt::mutex> lock(memTraceMtx_);
        currentFaultInfo_.reset();
    }
}

void MemTraceWatcher::StopMemTrace()
{
    std::shared_ptr<FaultInfoBase> faultInfo;
    {
        std::lock_guard<ffrt::mutex> lock(memTraceMtx_);
        faultInfo = currentFaultInfo_;
    }
    if (faultInfo == nullptr) {
        HIVIEW_LOGI("StopMemTrace: no in-progress memtrace, nothing to stop");
        return;
    }
    HIVIEW_LOGI("StopMemTrace: stopping profiler for pid=%{public}d, name=%{public}s",
                faultInfo->GetPid(), faultInfo->GetProcessName().c_str());
    bool ret = DfrProfilerManager::GetInstance().StopProfiler(faultInfo);
    if (!ret) {
        HIVIEW_LOGE("StopMemTrace: StopProfiler failed, pid=%{public}d", faultInfo->GetPid());
    }
}

}  // namespace HiviewDFX
}  // namespace OHOS
