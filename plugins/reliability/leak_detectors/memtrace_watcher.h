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

#ifndef MEMTRACE_WATCHER_H
#define MEMTRACE_WATCHER_H

#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include <sys/types.h>
#include "dfr_profiler_manager.h"
#include "fault_info_base.h"
#include "singleton.h"
#include "sys_event.h"
#include "sys_event_dao.h"

namespace OHOS {
namespace HiviewDFX {

constexpr const char *MEMTRACE_PARAM_KEY = "sys.hiview.diag.memtrace";
constexpr const char *MEMTRACE_ACTION_OFF = "off";
constexpr int MEMTRACE_QUERY_TIME_RANGE_MS = 24 * 3600 * 1000 * 7; // 1 week
constexpr uint32_t MEMTRACE_PROFILER_DURATION = 60 * 15; // 15 mins
constexpr int MEMTRACE_PROFILER_WAIT_TIME = 120;

class MemTraceWatcher : public Singleton<MemTraceWatcher> {
    DECLARE_SINGLETON(MemTraceWatcher);

public:
    void Init();
    void OnParameterChange(const char *value);

private:
    void StartMemTrace(const std::string &bundleName);
    void StopMemTrace();
    bool PrepareMemTraceParam(pid_t pid, const std::string &bundleName, const std::string &reasonStr,
                              ProfilerType profilerType, MemProfilerParam &param);
    void ExecuteMemTrace(MemProfilerParam &param);
    bool ParseBundleNameFromValue(const std::string &value, std::string &bundleName);
    bool GetPidByBundleName(const std::string &bundleName, pid_t &pid);
    bool QueryLatestProcessKillEvent(const std::string &bundleName, std::shared_ptr<SysEvent> &latestEvent);
    ProfilerType GetProfilerTypeByReason(const std::string &reason);
    std::string GetEventNameByReason(const std::string &reason);

    // true while a memtrace session is in progress (between StartMemTrace and the
    // completion of ExecuteMemTrace). Guarded by memTraceMtx_.
    std::atomic<bool> memTraceRunning_{false};
    // The faultInfo of the in-progress memtrace, used by StopMemTrace to call
    // DfrProfilerManager::StopProfiler. Set in PrepareMemTraceParam, cleared in
    // ExecuteMemTrace. Guarded by memTraceMtx_.
    std::shared_ptr<FaultInfoBase> currentFaultInfo_;
    ffrt::mutex memTraceMtx_;
};

}  // namespace HiviewDFX
}  // namespace OHOS

#endif  // MEMTRACE_WATCHER_H
