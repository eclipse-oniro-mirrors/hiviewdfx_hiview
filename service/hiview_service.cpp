/*
 * Copyright (c) 2021-2026 Huawei Device Co., Ltd.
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

#include "hiview_service.h"

#include <cinttypes>
#include <cstdio>
#include <fcntl.h>
#include <sys/sendfile.h>
#include <sys/stat.h>

#include "bundle_mgr_client.h"
#include "collect_event.h"
#include "event_publish.h"
#include "file_util.h"
#include "hisysevent_util.h"
#include "hiview_logger.h"
#include "hiview_platform.h"
#include "hiview_service_adapter.h"
#include "sys_event.h"
#include "obj_sys_event.h"
#include "sys_event_dao.h"
#include "string_util.h"
#include "time_util.h"
#include "trace_common.h"
#ifdef UNIFIED_COLLECTOR_TRACE_ENABLE
#include "trace_state_machine.h"
#include "trace_strategy.h"
#include "json/json.h"
#endif
namespace OHOS {
namespace HiviewDFX {
using namespace UCollect;
DEFINE_LOG_TAG("HiView-Service");
namespace {
constexpr int MIN_SUPPORT_CMD_SIZE = 1;
constexpr int32_t ERR_DEFAULT = -1;
constexpr int32_t APP_TRACE_STOP_TIME = 10 * 1000 * 1000; // 10S
constexpr int32_t OOM_FORK_SLEEP_TIME = 300; // 300ms

void ShareAppEvent(const UCollectClient::AppCaller &appCaller, const std::string& externalLog)
{
    Json::Value eventJson;
    eventJson[UCollectUtil::APP_EVENT_PARAM_UID] = appCaller.uid;
    eventJson[UCollectUtil::APP_EVENT_PARAM_PID] = appCaller.pid;
    eventJson[UCollectUtil::APP_EVENT_PARAM_TIME] = appCaller.happenTime;
    eventJson[UCollectUtil::APP_EVENT_PARAM_BUNDLE_NAME] = appCaller.bundleName;
    eventJson[UCollectUtil::APP_EVENT_PARAM_BUNDLE_VERSION] = appCaller.bundleVersion;
    eventJson[UCollectUtil::APP_EVENT_PARAM_BEGIN_TIME] = appCaller.beginTime;
    eventJson[UCollectUtil::APP_EVENT_PARAM_END_TIME] = appCaller.endTime;
    eventJson[UCollectUtil::APP_EVENT_PARAM_ISBUSINESSJANK] = appCaller.isBusinessJank;
    Json::Value externalLogJson;
    externalLogJson.append(externalLog);
    eventJson[UCollectUtil::APP_EVENT_PARAM_EXTERNAL_LOG] = externalLogJson;
    std::string param = Json::FastWriter().write(eventJson);
    HIVIEW_LOGI("send for uid=%{public}d pid=%{public}d", appCaller.uid, appCaller.pid);
    EventPublish::GetInstance().PushEvent(appCaller.uid, UCollectUtil::MAIN_THREAD_JANK,
        HiSysEvent::EventType::FAULT, param);
}

void ReportMainThreadJankForTrace(const UCollectClient::AppCaller &appCaller, int32_t dumpCode,
    const std::string& externalLog)
{
    HiSysEventParam params[] = {
        BUILD_PARAM(PARAM_BUNDLE_NAME_LITERAL, HISYSEVENT_STRING, s, PARAM_STR(appCaller.bundleName)),
        BUILD_PARAM(PARAM_BUNDLE_VERSION_LITERAL, HISYSEVENT_STRING, s, PARAM_STR(appCaller.bundleVersion)),
        BUILD_PARAM(PARAM_BEGIN_TIME_LITERAL, HISYSEVENT_INT64, i64, appCaller.beginTime),
        BUILD_PARAM(PARAM_END_TIME_LITERAL, HISYSEVENT_INT64, i64, appCaller.endTime),
        BUILD_PARAM(PARAM_THREAD_NAME_LITERAL, HISYSEVENT_STRING, s, PARAM_STR(appCaller.threadName)),
        BUILD_PARAM(PARAM_FOREGROUND_LITERAL, HISYSEVENT_INT32, i32, appCaller.foreground),
        BUILD_PARAM(TRACE_DUMP_CODE_LITERAL, HISYSEVENT_INT32, i32, dumpCode),
        BUILD_PARAM(PARAM_EXTERNAL_LOG_LITERAL, HISYSEVENT_STRING, s, PARAM_STR(externalLog)),
        BUILD_PARAM(PARAM_JANK_LEVEL_LITERAL, HISYSEVENT_INT32, i32, 1), // 1: over 450ms
    };
    (void)OH_HiSysEvent_Write(HiSysEvent::Domain::FRAMEWORK, UCollectUtil::MAIN_THREAD_JANK, HISYSEVENT_FAULT,
        params, sizeof(params) / sizeof(HiSysEventParam));
}
}

HiviewService::HiviewService()
{
    cpuCollector_ = UCollectUtil::CpuCollector::Create();
    graphicMemoryCollector_ = UCollectUtil::GraphicMemoryCollector::Create();
}

void HiviewService::StartService()
{
    std::unique_ptr<HiviewServiceAdapter> adapter = std::make_unique<HiviewServiceAdapter>();
    adapter->StartService(this);
}

void HiviewService::DumpRequestDispatcher(int fd, const std::vector<std::string> &cmds)
{
    if (fd < 0) {
        HIVIEW_LOGW("invalid fd.");
        return;
    }

    if (cmds.size() == 0) {
        DumpLoadedPluginInfo(fd);
        return;
    }

    // hidumper hiviewdfx -p
    if ((cmds.size() >= MIN_SUPPORT_CMD_SIZE) && (cmds[0] == "-p")) {
        DumpPluginInfo(fd, cmds);
        return;
    }

    if ((cmds.size() >= MIN_SUPPORT_CMD_SIZE) && (cmds[0] == "--sysevent_backup")) {
        EventStore::SysEventDao::Backup();
        dprintf(fd, "System Events Backup Done.\n");
        return;
    }

    PrintUsage(fd);
    return;
}

void HiviewService::DumpPluginInfo(int fd, const std::vector<std::string> &cmds) const
{
    std::string pluginName = "";
    const int pluginNameSize = 2;
    const int pluginNamePos = 1;
    std::vector<std::string> newCmd;
    if (cmds.size() >= pluginNameSize) {
        pluginName = cmds[pluginNamePos];
        newCmd.insert(newCmd.begin(), cmds.begin() + pluginNamePos, cmds.end());
    }

    auto &platform = HiviewPlatform::GetInstance();
    auto const &curPluginMap = platform.GetPluginMap();
    for (auto const &entry : curPluginMap) {
        auto const &pluginPtr = entry.second;
        if (pluginPtr == nullptr) {
            continue;
        }

        if (pluginName.empty()) {
            pluginPtr->Dump(fd, newCmd);
            continue;
        }

        if (pluginPtr->GetName() == pluginName) {
            pluginPtr->Dump(fd, newCmd);
            break;
        }
    }
}

void HiviewService::DumpLoadedPluginInfo(int fd) const
{
    auto &platform = HiviewPlatform::GetInstance();
    auto const &curPluginMap = platform.GetPluginMap();
    dprintf(fd, "Current Loaded Plugins:\n");
    for (auto const &entry : curPluginMap) {
        auto const &pluginName = entry.first;
        if (entry.second != nullptr) {
            dprintf(fd, "PluginName:%s ", pluginName.c_str());
            dprintf(fd, "IsDynamic:%s ",
                (entry.second->GetType() == Plugin::PluginType::DYNAMIC) ? "True" : "False");
            dprintf(fd, "Version:%s ", (entry.second->GetVersion().c_str()));
            dprintf(fd,
                "ThreadName:%s\n",
                ((entry.second->GetWorkLoop() == nullptr) ? "Null" : entry.second->GetWorkLoop()->GetName().c_str()));
        }
    }
    dprintf(fd, "Dump Plugin Loaded Info Done.\n\n");
}

void HiviewService::PrintUsage(int fd) const
{
    dprintf(fd, "Hiview Plugin Platform dump options:\n");
    dprintf(fd, "hidumper hiviewdfx [-p(lugin) pluginName]\n");
    dprintf(fd, "hidumper hiviewdfx [--sysevent_backup]\n");
}

int32_t HiviewService::CopyFile(const std::string& srcFilePath, const std::string& destFilePath)
{
    int srcFd = open(srcFilePath.c_str(), O_RDONLY | O_NOFOLLOW);
    if (srcFd == -1) {
        HIVIEW_LOGE("failed to open source file");
        return ERR_DEFAULT;
    }
    fdsan_exchange_owner_tag(srcFd, 0, logLabelDomain);
    struct stat st{};
    if (fstat(srcFd, &st) == -1) {
        HIVIEW_LOGE("failed to stat file.");
        fdsan_close_with_tag(srcFd, logLabelDomain);
        return ERR_DEFAULT;
    }
    int destFd = open(destFilePath.c_str(), O_WRONLY | O_CREAT | O_NOFOLLOW, S_IRUSR | S_IWUSR | S_IROTH);
    if (destFd == -1) {
        HIVIEW_LOGE("failed to open destination file, errno: %{public}d", errno);
        fdsan_close_with_tag(srcFd, logLabelDomain);
        return ERR_DEFAULT;
    }
    fdsan_exchange_owner_tag(destFd, 0, logLabelDomain);
    off_t offset = 0;
    int cycleNum = 0;
    while (offset < st.st_size) {
        size_t count = static_cast<size_t>((st.st_size - offset) > SSIZE_MAX ? SSIZE_MAX : st.st_size - offset);
        ssize_t ret = sendfile(destFd, srcFd, &offset, count);
        if (cycleNum > 0) {
            HIVIEW_LOGI("sendfile cycle num:%{public}d, ret:%{public}zd, offset:%{public}lld, size:%{public}lld",
                cycleNum, ret, static_cast<long long>(offset), static_cast<long long>(st.st_size));
        }
        cycleNum++;
        if (ret < 0 || offset > st.st_size) {
            HIVIEW_LOGE("sendfile fail, ret:%{public}zd, offset:%{public}lld, size:%{public}lld",
                ret, static_cast<long long>(offset), static_cast<long long>(st.st_size));
            fdsan_close_with_tag(srcFd, logLabelDomain);
            fdsan_close_with_tag(destFd, logLabelDomain);
            return ERR_DEFAULT;
        }
    }
    fdsan_close_with_tag(srcFd, logLabelDomain);
    fdsan_close_with_tag(destFd, logLabelDomain);
    return 0;
}

int32_t HiviewService::Copy(const std::string& srcFilePath, const std::string& destFilePath)
{
    return CopyFile(srcFilePath, destFilePath);
}

int32_t HiviewService::Move(const std::string& srcFilePath, const std::string& destFilePath)
{
    int copyResult = CopyFile(srcFilePath, destFilePath);
    if (copyResult != 0) {
        HIVIEW_LOGW("copy file failed, result: %{public}d", copyResult);
        return copyResult;
    }
    bool result = FileUtil::RemoveFile(srcFilePath);
    if (!result) {
        bool destResult = FileUtil::RemoveFile(destFilePath);
        HIVIEW_LOGI("failed to delete src, delete dest result: %{public}d", destResult);
        return ERR_DEFAULT;
    }
    return 0;
}

int32_t HiviewService::Remove(const std::string& filePath)
{
    if (!FileUtil::RemoveFile(filePath)) {
        HIVIEW_LOGW("failed to remove file");
        return ERR_DEFAULT;
    }
    return 0;
}

CollectResult<int32_t> HiviewService::OpenTrace(const std::vector<std::string> &tags,
    const UCollectClient::TraceParam &param, const std::vector<int32_t> &filterPids)
{
#ifndef UNIFIED_COLLECTOR_TRACE_ENABLE
    return {UcError::FEATURE_CLOSED};
#else
    Scenario commandScenario {
        .name = ScenarioName::COMMAND,
        .level = ScenarioLevel::COMMAND,
        .args = {
            .tags = tags,
            .clockType = param.clockType,
            .isOverWrite = param.isOverWrite,
            .bufferSize = param.bufferSize,
            .fileSizeLimit = param.fileSizeLimit,
            .totalSize = param.totalSize,
            .filterPids = filterPids
        }
    };
    TraceRet openRet = TraceStateMachine::GetInstance().OpenTrace(commandScenario);
    return {GetUcError(openRet)};
#endif
}

CollectResult<std::vector<std::string>> HiviewService::DumpSnapshotTrace(const std::string& callerName,
    bool isNeedFlowControl, const std::string& outputPath)
{
#ifndef UNIFIED_COLLECTOR_TRACE_ENABLE
    return {UcError::FEATURE_CLOSED};
#else
    return UCollectUtil::TraceCollector::Create()->DumpTrace(callerName, isNeedFlowControl, outputPath);
#endif
}

CollectResult<int32_t> HiviewService::RecordingTraceOn(const std::string& outputPath)
{
#ifndef UNIFIED_COLLECTOR_TRACE_ENABLE
    return {UcError::FEATURE_CLOSED};
#else
    TraceRet ret = TraceStateMachine::GetInstance().TraceDropOn(ScenarioName::COMMAND, outputPath);
    return {GetUcError(ret)};
#endif
}

CollectResult<std::vector<std::string>> HiviewService::RecordingTraceOff()
{
#ifndef UNIFIED_COLLECTOR_TRACE_ENABLE
    return {UcError::FEATURE_CLOSED};
#else
    TraceRetInfo traceRetInfo;
    TraceRet ret = TraceStateMachine::GetInstance().TraceDropOff(ScenarioName::COMMAND_DROP, traceRetInfo);
    CollectResult<std::vector<std::string>> result(GetUcError(ret));
    result.data = traceRetInfo.outputFiles;
    return result;
#endif
}

CollectResult<int32_t> HiviewService::CloseTrace()
{
#ifndef UNIFIED_COLLECTOR_TRACE_ENABLE
    return {UcError::FEATURE_CLOSED};
#else
    TraceRet ret = TraceStateMachine::GetInstance().CloseTrace(ScenarioName::COMMAND);
    return {GetUcError(ret)};
#endif
}

#ifdef UNIFIED_COLLECTOR_TRACE_ENABLE

bool HiviewService::InnerHasCallAppTrace(int32_t uid, int64_t happenTime)
{
    return TraceFlowController(FlowControlName::APP).HasCallOnceToday(uid, happenTime);
}

CollectResult<int32_t> HiviewService::InnerResponseStartAppTrace(const UCollectClient::AppCaller &appCaller)
{
    if (InnerHasCallAppTrace(appCaller.uid, TimeUtil::GetMilliseconds())) {
        HIVIEW_LOGW("deny: already capture trace uid=%{public}d pid=%{public}d", appCaller.uid, appCaller.pid);
        return {UCollect::UcError::HAD_CAPTURED_TRACE};
    }
    Scenario appInfo {
        .name = ScenarioName::APP_DYNAMIC,
        .level = ScenarioLevel::APP_DYNAMIC,
        .args = {
            .tags = {"graphic", "ace", "app"},
            .bufferSize = 10240,  // app trace buffer size
            .fileSizeLimit = 20, // app record trace file size
            .appPid = appCaller.pid
        },
    };
    TraceRet ret = TraceStateMachine::GetInstance().OpenTrace(appInfo);
    if (!ret.IsSuccess()) {
        return {GetUcError(ret)};
    }
    auto task = [] {
        auto ret = TraceStateMachine::GetInstance().CloseTrace(ScenarioName::APP_DYNAMIC);
        if (!ret.IsSuccess()) {
            HIVIEW_LOGW("CloseTrace app trace fail");
        }
    };
    ffrt::submit(task, {}, {}, ffrt::task_attr().name("app_trace_stop").delay(APP_TRACE_STOP_TIME));
    return {UCollect::UcError::SUCCESS};
}

CollectResult<int32_t> HiviewService::InnerResponseDumpAppTrace(const UCollectClient::AppCaller &appCaller)
{
    auto ret = UCollectUtil::TraceCollector::Create()->DumpAppTrace(appCaller);
    if (ret.retCode == UcError::SUCCESS) {
        ShareAppEvent(appCaller, ret.data);
        ReportMainThreadJankForTrace(appCaller, ret.retCode, ret.data);
    }
    return {ret.retCode};
}
#endif

CollectResult<int32_t> HiviewService::CaptureDurationTrace(UCollectClient::AppCaller &appCaller)
{
#ifndef UNIFIED_COLLECTOR_TRACE_ENABLE
    return {UcError::FEATURE_CLOSED};
#else
    if (appCaller.actionId == UCollectClient::ACTION_ID_START_TRACE) {
        return InnerResponseStartAppTrace(appCaller);
    }
    if (appCaller.actionId == UCollectClient::ACTION_ID_DUMP_TRACE) {
        return InnerResponseDumpAppTrace(appCaller);
    }
    HIVIEW_LOGE("invalid param %{public}d, can not capture trace for uid=%{public}d, pid=%{public}d",
        appCaller.actionId, appCaller.uid, appCaller.pid);
    return {UCollect::UcError::INVALID_ACTION_ID};
#endif
}

CollectResult<double> HiviewService::GetSysCpuUsage()
{
    CollectResult<double> cpuUsageRet = cpuCollector_->GetSysCpuUsage();
    if (cpuUsageRet.retCode != UCollect::UcError::SUCCESS) {
        HIVIEW_LOGE("failed to collect system cpu usage");
    }
    return cpuUsageRet;
}

CollectResult<int32_t> HiviewService::SetAppResourceLimit(UCollectClient::MemoryCaller& memoryCaller)
{
    std::string eventName = "APP_RESOURCE_LIMIT";
    SysEventCreator sysEventCreator("HIVIEWDFX", eventName, SysEventCreator::FAULT);
    sysEventCreator.SetKeyValue("PID", memoryCaller.pid);
    sysEventCreator.SetKeyValue("RESOURCE_TYPE", memoryCaller.resourceType);
    sysEventCreator.SetKeyValue("RESOURCE_LIMIT", memoryCaller.limitValue);
    sysEventCreator.SetKeyValue("RESOURCE_DEBUG_ENABLE", memoryCaller.enabledDebugLog ? "true" : "false");
    auto sysEvent = std::make_shared<SysEvent>(eventName, nullptr, sysEventCreator);
    std::shared_ptr<Event> event = std::dynamic_pointer_cast<Event>(sysEvent);
    HiviewPlatform::GetInstance().PostAsyncEventToTarget(nullptr, "LeakDetectors", event);
    return {UCollect::UcError::SUCCESS};
}

CollectResult<int32_t> HiviewService::SetSplitMemoryValue(std::vector<UCollectClient::MemoryCaller>& memList)
{
    std::vector<int32_t> pidList;
    std::vector<int32_t> resourceList;
    if (memList.size() < 1) {
        return {UCollect::UcError::SYSTEM_ERROR};
    }
    for (auto it : memList) {
        pidList.push_back(it.pid);
        resourceList.push_back(it.limitValue);
    }
    std::string eventName = memList[0].resourceType;
    SysEventCreator sysEventCreator("HIVIEWDFX", eventName, SysEventCreator::FAULT);
    sysEventCreator.SetKeyValue("PID_LIST", pidList);
    sysEventCreator.SetKeyValue("RESOURCE_LIST", resourceList);

    auto sysEvent = std::make_shared<SysEvent>(eventName, nullptr, sysEventCreator);
    auto event = std::dynamic_pointer_cast<Event>(sysEvent);
    HiviewPlatform::GetInstance().PostAsyncEventToTarget(nullptr, "LeakDetectors", event);
    return {UCollect::UcError::SUCCESS};
}

CollectResult<UCollectClient::GraphicUsage> HiviewService::GetGraphicUsage(int32_t pid)
{
    CollectResult<UCollectClient::GraphicUsage> result;
    result.retCode = UCollect::UcError::SUCCESS;
    CollectResult<int32_t> glRet = graphicMemoryCollector_->GetGraphicUsage(pid, GraphicType::GL, true);
    if (glRet.retCode != UCollect::UcError::SUCCESS) {
        result.retCode = glRet.retCode;
        return result;
    }
    CollectResult<int32_t> graphRet = graphicMemoryCollector_->GetGraphicUsage(pid, GraphicType::GRAPH, true);
    if (graphRet.retCode != UCollect::UcError::SUCCESS) {
        result.retCode = graphRet.retCode;
        return result;
    }
    result.data.gl = glRet.data;
    result.data.graph = graphRet.data;
    return result;
}

CollectResult<int32_t> HiviewService::SetForkDumpService(
    const std::string& packageName, int32_t mainProcPid, int32_t subProcPid)
{
    std::string eventName = "FORK_DUMP_SERVICE";
    SysEventCreator sysEventCreator("HIVIEWDFX", eventName, SysEventCreator::FAULT);
    sysEventCreator.SetKeyValue("MAIN_PID", mainProcPid);
    sysEventCreator.SetKeyValue("SUB_PID", subProcPid);
    auto sysEvent = std::make_shared<SysEvent>(eventName, nullptr, sysEventCreator);
    std::shared_ptr<Event> event = std::dynamic_pointer_cast<Event>(sysEvent);
    HiviewPlatform::GetInstance().PostAsyncEventToTarget(nullptr, "LeakDetectors", event);
    std::this_thread::sleep_for(std::chrono::milliseconds(OOM_FORK_SLEEP_TIME));
    return {UCollect::UcError::SUCCESS};
}

CollectResult<int32_t> HiviewService::RequestUiTree(int32_t pid, const sptr<IRequestUiTreeCallback> &callback)
{
    if (callback == nullptr) {
        return {UCollect::UcError::SYSTEM_ERROR};
    }
    SysEventCreator sysEventCreator("HIVIEWDFX", "UI_TREE", SysEventCreator::FAULT);
    sysEventCreator.SetKeyValue("UITREE_PID", pid);
    auto objSysEvent = std::make_shared<ObjSysEvent>("UI_TREE", nullptr, sysEventCreator);
    auto remoteObj = callback->AsObject();
    if (remoteObj == nullptr) {
        return {UCollect::UcError::SYSTEM_ERROR};
    }
    objSysEvent->SetEventObjValue(remoteObj);
    std::shared_ptr<Event> event = std::dynamic_pointer_cast<Event>(objSysEvent);
    HiviewPlatform::GetInstance().PostAsyncEventToTarget(nullptr, "LeakDetectors", event);
    return {UCollect::UcError::SUCCESS};
}

namespace {
// The quota config may arrive right after a hiview restart, while the platform is
// still initializing: PostAsyncEventToTarget silently drops events before the
// platform is ready. Retry on the shared work loop until delivery succeeds.
constexpr uint32_t QUOTA_POST_MAX_RETRY = 15; // 15 x 2s = 30s window
constexpr uint64_t QUOTA_POST_RETRY_INTERVAL_SEC = 2;

void PostQuotaEventWithRetry(const std::string& jsonData, uint32_t retryCount)
{
    auto& platform = HiviewPlatform::GetInstance();
    auto plugin = platform.GetPluginByName("LeakDetectors");
    if (plugin == nullptr || !platform.IsReady()) {
        if (retryCount >= QUOTA_POST_MAX_RETRY) {
            HIVIEW_LOGE("LeakDetectors not ready after %{public}u retries, drop quota update", retryCount);
            return;
        }
        auto workLoop = platform.GetSharedWorkLoop();
        if (workLoop == nullptr) {
            HIVIEW_LOGE("shared work loop unavailable, drop quota update");
            return;
        }
        HIVIEW_LOGI("platform not ready, defer quota update, retry: %{public}u", retryCount + 1);
        workLoop->AddTimerEvent(nullptr, nullptr,
            [jsonData, retryCount]() { PostQuotaEventWithRetry(jsonData, retryCount + 1); },
            QUOTA_POST_RETRY_INTERVAL_SEC, false);
        return;
    }
    std::string eventName = "UPDATE_QUOTA";
    SysEventCreator sysEventCreator("HIVIEWDFX", eventName, SysEventCreator::FAULT);
    sysEventCreator.SetKeyValue("QUOTA_DATA", jsonData);
    auto sysEvent = std::make_shared<SysEvent>(eventName, nullptr, sysEventCreator);
    std::shared_ptr<Event> event = std::dynamic_pointer_cast<Event>(sysEvent);
    platform.PostAsyncEventToTarget(nullptr, "LeakDetectors", event);
    HIVIEW_LOGI("posted UPDATE_QUOTA to LeakDetectors");
}
}

CollectResult<int32_t> HiviewService::UpdateLeakDetectorQuota(
    const std::vector<UCollectClient::LeakDetectorQuotaInfo>& quotaList)
{
    // Serialize the Parcelable list back to JSON for the plugin's existing cJSON parser.
    // The plugin's NativeLeakInfo::UpdateQuota / KernelLeakInfo::UpdateQuota expect a
    // JSON array string in the QUOTA_DATA field of the UPDATE_QUOTA SysEvent.
    std::string jsonData = "[";
    bool first = true;
    for (const auto& info : quotaList) {
        if (!first) {
            jsonData += ",";
        }
        first = false;
        jsonData += "{";
        jsonData += "\"processName\":\"" + info.processName + "\"";
        jsonData += ",\"resType\":\"" + info.resType + "\"";
        jsonData += ",\"resource\":" + std::to_string(info.resource);
        jsonData += ",\"duration\":" + std::to_string(info.duration);
        jsonData += ",\"action\":\"" + info.action + "\"";
        jsonData += ",\"preCleanProcess\":\"" + info.preCleanProcess + "\"";
        jsonData += ",\"condition\":[";
        for (size_t i = 0; i < info.condition.size(); i++) {
            if (i > 0) {
                jsonData += ",";
            }
            jsonData += std::to_string(info.condition[i]);
        }
        jsonData += "]}";
    }
    jsonData += "]";
    PostQuotaEventWithRetry(jsonData, 0);
    return {UCollect::UcError::SUCCESS};
}
}  // namespace HiviewDFX
}  // namespace OHOS
