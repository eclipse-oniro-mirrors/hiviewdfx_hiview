/*
 * Copyright (c) 2021-2023 Huawei Device Co., Ltd.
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
#include <cstddef>
#include <cstdint>
#include <list>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <fstream>
#include <gtest/gtest.h>
#include <regex>
#include "sys_event.h"
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <iostream>
#include <cctype>
#include <cstring>

#include "bundle_mgr_client.h"
#include "event.h"
#include "faultlogger.h"
#include "faultevent_listener.h"
#include "faultlog_info_ohos.h"
#include "faultlog_query_result_ohos.h"
#include "faultlogger_service_ohos.h"
#include "file_util.h"
#include "hisysevent_manager.h"
#include "hiview_global.h"
#include "hiview_logger.h"
#include "hiview_platform.h"
#include "ipc_skeleton.h"
#include "json/json.h"
#include "sys_event.h"
#include "sys_event_dao.h"
#include "page_history_manager.h"

using namespace testing::ext;
using namespace OHOS::HiviewDFX;
namespace OHOS {
namespace HiviewDFX {
DEFINE_LOG_LABEL(0xD002D11, "FaultloggerUT");
static std::shared_ptr<FaultEventListener> faultEventListener = nullptr;
static std::map<int, std::string> fileNames_ = {};

static HiviewContext& InitHiviewContext()
{
    OHOS::HiviewDFX::HiviewPlatform &platform = HiviewPlatform::GetInstance();
    bool result = platform.InitEnvironment("/data/test/test_faultlogger_data/hiview_platform_config");
    printf("InitHiviewContext result:%d\n", result);
    return platform;
}

static HiviewContext& GetHiviewContext()
{
    static HiviewContext& hiviewContext = InitHiviewContext();
    return hiviewContext;
}

static void StartHisyseventListen(std::string domain, std::string eventName)
{
    faultEventListener = std::make_shared<FaultEventListener>();
    ListenerRule tagRule(domain, eventName, RuleType::WHOLE_WORD);
    std::vector<ListenerRule> sysRules = {tagRule};
    HiSysEventManager::AddListener(faultEventListener, sysRules);
}

static std::shared_ptr<Faultlogger> InitFaultloggerInstance()
{
    auto plugin = std::make_shared<Faultlogger>();
    plugin->SetName("Faultlogger");
    plugin->SetHandle(nullptr);
    plugin->SetHiviewContext(&GetHiviewContext());
    plugin->OnLoad();
    return plugin;
}

static std::shared_ptr<Faultlogger> GetFaultloggerInstance()
{
    static std::shared_ptr<Faultlogger> faultloggerInstance = InitFaultloggerInstance();
    return faultloggerInstance;
}

namespace {
auto g_fdDeleter = [] (int32_t *ptr) {
    if (*ptr > 0) {
        close(*ptr);
    }
    delete ptr;
};
}

class FaultloggerUnittest : public testing::Test {
public:
    void SetUp()
    {
        sleep(1);
        GetHiviewContext();
    };
    void TearDown() {};

    static void CheckSumarryParseResult(std::string& info, int& matchCount)
    {
        Json::Reader reader;
        Json::Value appEvent;
        if (!(reader.parse(info, appEvent))) {
            matchCount--;
        }
        auto exception = appEvent["exception"];
        if (exception["name"] == "" || exception["name"] == "none") {
            matchCount--;
        }
        if (exception["message"] == "" || exception["message"] == "none") {
            matchCount--;
        }
        if (exception["stack"] == "" || exception["stack"] == "none") {
            matchCount--;
        }
    }

    static int CheckKeyWordsInFile(const std::string& filePath, std::string *keywords, int length, bool isJsError)
    {
        std::ifstream file;
        file.open(filePath.c_str(), std::ios::in);
        std::ostringstream infoStream;
        infoStream << file.rdbuf();
        std::string info = infoStream.str();
        if (info.length() == 0) {
            std::cout << "file is empty, file:" << filePath << std::endl;
            return 0;
        }
        int matchCount = 0;
        for (int index = 0; index < length; index++) {
            if (info.find(keywords[index]) != std::string::npos) {
                matchCount++;
            } else {
                std::cout << "can not find keyword:" << keywords[index] << std::endl;
            }
        }
        if (isJsError) {
            CheckSumarryParseResult(info, matchCount);
        }
        file.close();
        return matchCount;
    }

    static void ConstructJsErrorAppEventWithNoValue(std::string summmay, std::shared_ptr<Faultlogger> plugin)
    {
        SysEventCreator sysEventCreator("AAFWK", "JSERROR", SysEventCreator::FAULT);
        sysEventCreator.SetKeyValue("SUMMARY", summmay);
        sysEventCreator.SetKeyValue("name_", "JS_ERROR");
        sysEventCreator.SetKeyValue("happenTime_", 1670248360359); // 1670248360359 : Simulate happenTime_ value
        sysEventCreator.SetKeyValue("TYPE", 3); // 3 : Simulate TYPE value
        sysEventCreator.SetKeyValue("VERSION", "1.0.0");
        sysEventCreator.SetKeyValue("PROCESS_LIFETIME", "1s");

        auto sysEvent = std::make_shared<SysEvent>("test", nullptr, sysEventCreator);
        std::shared_ptr<Event> event = std::dynamic_pointer_cast<Event>(sysEvent);
        bool result = plugin->OnEvent(event);
        ASSERT_EQ(result, true);
    }
};

/**
 * @tc.name: DumpTest002
 * @tc.desc: dump with cmds, check the result
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, DumpTest002, testing::ext::TestSize.Level3)
{
    /**
     * @tc.steps: step1. add multiple cmds to faultlogger
     * @tc.expected: check the content size of the dump function
     */
    auto plugin = GetFaultloggerInstance();
    int fd = TEMP_FAILURE_RETRY(open("/data/test/testFile", O_CREAT | O_WRONLY | O_TRUNC, 770));
    bool isSuccess = fd >= 0;
    if (!isSuccess) {
        ASSERT_FALSE(isSuccess);
        printf("Fail to create test result file.\n");
    } else {
        std::vector<std::vector<std::string>> cmds = {
            {"-f", "1cppcrash-10-20201209103823"},
            {"-f", "1cppcrash-ModuleName-10-20201209103823"},
            {"-f", "cppcrash--10-20201209103823"},
            {"-f", "cppcrash-ModuleName-a10-20201209103823"}
        };

        for (auto& cmd : cmds) {
            plugin->Dump(fd, cmd);
        }

        close(fd);
        fd = -1;

        std::string result;
        if (FileUtil::LoadStringFromFile("/data/test/testFile", result)) {
            ASSERT_GT(result.length(), 0uL);
        } else {
            FAIL();
        }
    }
}

/**
 * @tc.name: IsInterestedPipelineEvent
 * @tc.desc: Test calling IsInterestedPipelineEvent Func
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, IsInterestedPipelineEvent, testing::ext::TestSize.Level3)
{
    auto testPlugin = GetFaultloggerInstance();
    std::shared_ptr<Event> event = std::make_shared<Event>("test");
    event->SetEventName("PROCESS_EXIT");
    EXPECT_FALSE(testPlugin->IsInterestedPipelineEvent(event));
    event->SetEventName("JS_ERROR");
    EXPECT_TRUE(testPlugin->IsInterestedPipelineEvent(event));
    event->SetEventName("RUST_PANIC");
    EXPECT_TRUE(testPlugin->IsInterestedPipelineEvent(event));
    event->SetEventName("ADDR_SANITIZER");
    EXPECT_TRUE(testPlugin->IsInterestedPipelineEvent(event));
    event->SetEventName("FILE_DELETED");
    EXPECT_TRUE(testPlugin->IsInterestedPipelineEvent(event));
    event->SetEventName("OTHERS");
    EXPECT_FALSE(testPlugin->IsInterestedPipelineEvent(event));
};

/**
 * @tc.name: CanProcessEvent
 * @tc.desc: Test calling CanProcessEvent Func
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, CanProcessEvent, testing::ext::TestSize.Level3)
{
    auto testPlugin = GetFaultloggerInstance();
    std::shared_ptr<Event> event = std::make_shared<Event>("test");
    ASSERT_TRUE(testPlugin->CanProcessEvent(event));
};

/**
 * @tc.name: ReadyToLoad
 * @tc.desc: Test calling ReadyToLoad Func
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, ReadyToLoad, testing::ext::TestSize.Level3)
{
    auto testPlugin = GetFaultloggerInstance();
    ASSERT_TRUE(testPlugin->ReadyToLoad());
};

/**
 * @tc.name: FaultloggerAdapter.StartService
 * @tc.desc: Test calling FaultloggerAdapter.StartService Func
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultloggerAdapterTest001, testing::ext::TestSize.Level3)
{
    FaultloggerServiceOhos servicOhos;
    std::vector<std::u16string> args;
    args.emplace_back(u"-c _test.c");
    auto ret = servicOhos.Dump(0, args);
    ASSERT_EQ(ret, 0);

    args.emplace_back(u",");
    ret = servicOhos.Dump(0, args);
    ASSERT_EQ(ret, -1);

    FaultLogInfoOhos info;
    // Cover GetOrSetFaultlogger return nullptr
    servicOhos.AddFaultLog(info);

    const int32_t faultType = -1;
    const int32_t maxNum = 10;
    ASSERT_EQ(servicOhos.QuerySelfFaultLog(faultType, maxNum), nullptr);
    servicOhos.Destroy();
}

class TestFaultLogQueryResultStub : public FaultLogQueryResultStub {
public:
    TestFaultLogQueryResultStub() {}
    virtual ~TestFaultLogQueryResultStub() {}

    bool HasNext()
    {
        return false;
    }

    sptr<FaultLogInfoOhos> GetNext()
    {
        return nullptr;
    }

public:
    enum Code {
        DEFAULT = -1,
        HASNEXT = 0,
        GETNEXT,
    };
};

/**
 * @tc.name: FaultLogQueryResultStubTest001
 * @tc.desc: test OnRemoteRequest
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultLogQueryResultStubTest001, testing::ext::TestSize.Level3)
{
    TestFaultLogQueryResultStub faultLogQueryResultStub;
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    int ret = faultLogQueryResultStub.OnRemoteRequest(TestFaultLogQueryResultStub::Code::HASNEXT, data, reply, option);
    ASSERT_EQ(ret, -1);
    data.WriteInterfaceToken(FaultLogQueryResultStub::GetDescriptor());
    ret = faultLogQueryResultStub.OnRemoteRequest(TestFaultLogQueryResultStub::Code::HASNEXT, data, reply, option);
    ASSERT_EQ(ret, 0);
    data.WriteInterfaceToken(FaultLogQueryResultStub::GetDescriptor());
    ret = faultLogQueryResultStub.OnRemoteRequest(TestFaultLogQueryResultStub::Code::GETNEXT, data, reply, option);
    ASSERT_EQ(ret, -1);
    data.WriteInterfaceToken(FaultLogQueryResultStub::GetDescriptor());
    ret = faultLogQueryResultStub.OnRemoteRequest(TestFaultLogQueryResultStub::Code::DEFAULT, data, reply, option);
    ASSERT_EQ(ret, 305); // 305 : method not exist
}

static void ConsumeFaultLogConcurrently(FaultLogQueryResultInner *innerPtr,
    std::vector<int32_t> *collectedPtr, std::mutex *collectMutexPtr)
{
    while (innerPtr->HasNext()) {
        auto info = innerPtr->GetNext();
        if (info == nullptr) {
            continue;
        }
        std::lock_guard<std::mutex> lock(*collectMutexPtr);
        collectedPtr->push_back(info->pid);
    }
}

/**
 * @tc.name: FaultLogQueryResultInnerConcurrentTest001
 * @tc.desc: GetNext/HasNext must be safe under concurrent access; every item consumed exactly once
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultLogQueryResultInnerConcurrentTest001, testing::ext::TestSize.Level3)
{
    constexpr int32_t total = 500;
    constexpr int32_t threadCount = 8;
    std::list<FaultLogInfo> faultLogList;
    for (int32_t i = 0; i < total; ++i) {
        FaultLogInfo info;
        info.pid = i;
        faultLogList.push_back(info);
    }
    FaultLogQueryResultInner inner(faultLogList);

    std::vector<int32_t> collected;
    collected.reserve(total);
    std::mutex collectMutex;
    FaultLogQueryResultInner *innerPtr = &inner;
    std::vector<int32_t> *collectedPtr = &collected;
    std::mutex *collectMutexPtr = &collectMutex;
    std::vector<std::thread> workers;
    workers.reserve(threadCount);
    for (int32_t t = 0; t < threadCount; ++t) {
        workers.emplace_back([innerPtr, collectedPtr, collectMutexPtr]() {
            ConsumeFaultLogConcurrently(innerPtr, collectedPtr, collectMutexPtr);
        });
    }
    for (auto &worker : workers) {
        worker.join();
    }
    EXPECT_EQ(collected.size(), static_cast<size_t>(total));
    std::set<int32_t> uniqueIds(collected.begin(), collected.end());
    EXPECT_EQ(uniqueIds.size(), static_cast<size_t>(total));
}

class TestFaultLoggerServiceStub : public FaultLoggerServiceStub {
public:
    TestFaultLoggerServiceStub() {}
    virtual ~TestFaultLoggerServiceStub() {}

    int32_t lastPipeFd {-2};
    void AddFaultLog(const FaultLogInfoOhos& info)
    {
        lastPipeFd = info.pipeFd;
    }

    sptr<IRemoteObject> QuerySelfFaultLog(int32_t faultType, int32_t maxNum)
    {
        return nullptr;
    }

    bool EnableGwpAsanGrayscale(bool alwaysEnabled, double sampleRate,
        double maxSimutaneousAllocations, int32_t duration, bool isRecover)
    {
        return false;
    }

    void DisableGwpAsanGrayscale()
    {
    }

    uint32_t GetGwpAsanGrayscaleState()
    {
        return 0;
    }

    void Destroy()
    {
    }

    bool EnableGwpAsanInner(const std::string& processName, bool alwaysEnabled, double sampleRate,
        double maxSimutaneousAllocations, int32_t duration)
    {
        return false;
    }

public:
    enum Code {
        DEFAULT = -1,
        ADD_FAULTLOG = 0,
        QUERY_SELF_FAULTLOG,
        ENABLE_GWP_ASAN_GRAYSALE,
        DISABLE_GWP_ASAN_GRAYSALE,
        GET_GWP_ASAN_GRAYSALE,
        DESTROY,
        ENABLE_GWP_ASAN_INNER,
    };
};

/**
 * @tc.name: FaultLoggerServiceStubTest001
 * @tc.desc: test OnRemoteRequest
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultLoggerServiceStubTest001, testing::ext::TestSize.Level3)
{
    TestFaultLoggerServiceStub faultLoggerServiceStub;
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    int ret = faultLoggerServiceStub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::ADD_FAULTLOG,
        data, reply, option);
    ASSERT_EQ(ret, -1);
    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    ret = faultLoggerServiceStub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::ADD_FAULTLOG,
        data, reply, option);
    ASSERT_EQ(ret, 3); // 3 : ERR_FLATTEN_OBJECT
    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    ret = faultLoggerServiceStub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::QUERY_SELF_FAULTLOG,
        data, reply, option);
    ASSERT_EQ(ret, -1);
    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    ret = faultLoggerServiceStub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::DESTROY,
        data, reply, option);
    ASSERT_EQ(ret, 0);
    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    ret = faultLoggerServiceStub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::DEFAULT,
        data, reply, option);
    ASSERT_EQ(ret, 305); // 305 : method not exist
}

/**
 * @tc.name: FaultloggerServiceOhosUnittest001
 * @tc.desc: test RunSanitizerd
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultloggerServiceOhosUnittest001, testing::ext::TestSize.Level3)
{
    FaultloggerServiceOhos faultloggerServiceOhos;
    std::vector<std::u16string> args;
    args.push_back(u"*m");
    int32_t result = faultloggerServiceOhos.Dump(1, args);
    ASSERT_EQ(result, -1);
    faultloggerServiceOhos.Destroy();
}

bool CheckProcessName(const std::string &dirName, const std::string &procName)
{
    std::string path = "/proc/" + dirName + "/comm";
    std::ifstream file(path);
    if (!file.is_open()) {
        return false;
    }

    std::string comm;
    std::getline(file, comm);
    file.close();

    return comm == procName;
}

pid_t GetPidByProcessName(const std::string &procName)
{
    DIR *procDir = opendir("/proc");
    if (procDir == nullptr) {
        perror("opendir /proc");
        return -1;
    }

    pid_t pid = -1;
    struct dirent *entry;
    while ((entry = readdir(procDir)) != nullptr) {
        if (entry->d_type != DT_DIR) {
            continue;
        }

        std::string dirName(entry->d_name);
        if (!std::all_of(dirName.begin(), dirName.end(), ::isdigit)) {
            continue;
        }

        if (CheckProcessName(dirName, procName)) {
            pid = std::stoi(dirName);
            break;
        }
    }

    closedir(procDir);
    return pid;
}

/**
 * @tc.name: GetFaultloggerInstance001
 * @tc.desc: Test onEvent and IsInterestedPipelineEvent
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, GetFaultloggerInstance001, testing::ext::TestSize.Level3)
{
    auto plugin = GetFaultloggerInstance();
    std::shared_ptr<Event> event = nullptr;
    bool ret = plugin->OnEvent(event);
    ASSERT_EQ(ret, false);
    ret = plugin->IsInterestedPipelineEvent(event);
    ASSERT_EQ(ret, false);
}

/**
 * @tc.name: GetFormatedTimeHHMMSS001
 * @tc.desc: Test format time string
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, GetFormatedTimeHHMMSS001, testing::ext::TestSize.Level3)
{
    uint64_t ts = 1755067031234;
    auto timeStr = PageTraceNode::GetFormatedTimeHHMMSS(ts, true);
    std::string msStr = "14:37:11.234";
    ASSERT_EQ(timeStr, msStr);
}

/**
 * @tc.name: GetFormatedTimeHHMMSS002
 * @tc.desc: Test format time string
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, GetFormatedTimeHHMMSS002, testing::ext::TestSize.Level3)
{
    uint64_t ts = 1755067031;
    auto timeStr = PageTraceNode::GetFormatedTimeHHMMSS(ts, false);
    std::string msStr = "14:37:11";
    ASSERT_EQ(timeStr, msStr);
}

/**
 * @tc.name: GetFormatedTimeHHMMSS003
 * @tc.desc: Test format time string
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, GetFormatedTimeHHMMSS003, testing::ext::TestSize.Level3)
{
    uint64_t ts = 1755067031004;
    auto timeStr = PageTraceNode::GetFormatedTimeHHMMSS(ts, true);
    std::string msStr = "14:37:11.004";
    ASSERT_EQ(timeStr, msStr);
}

/**
 * @tc.name: PageTraceNode001
 * @tc.desc: Test PageTraceNode ToString
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, PageTraceNode001, testing::ext::TestSize.Level3)
{
    PageTraceNode node1(123, 1755067031234, "/test/pageUrl", "testName");
    std::string timeStr1 = "14:37:11.234 /test/pageUrl:testName";
    ASSERT_EQ(node1.ToString(), timeStr1);

    PageTraceNode node2(123, 1755067031234, "/test/pageUrl", "");
    std::string timeStr2 = "14:37:11.234 /test/pageUrl";
    ASSERT_EQ(node2.ToString(), timeStr2);

    PageTraceNode node3(123, 1755067031234, "", "testName");
    std::string timeStr3 = "14:37:11.234 :testName";
    ASSERT_EQ(node3.ToString(), timeStr3);
}

/**
 * @tc.name: PageTrace001
 * @tc.desc: Test PageTrace
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, PageTrace001, testing::ext::TestSize.Level3)
{
    PagesTrace pageTrace;
    pageTrace.AddPageTrace(PageTraceNode(123, 1755067031234, "/test/pageUrl", "testName"));
    ASSERT_EQ(pageTrace.pages_.size(), 1);
    ASSERT_TRUE(pageTrace.ToString(1).empty());
    ASSERT_FALSE(pageTrace.ToString(123).empty());
    std::string timeStr = "  14:37:11.234 /test/pageUrl:testName\n";
    ASSERT_EQ(pageTrace.ToString(123), timeStr);

    pageTrace.AddPageTrace(PageTraceNode(124, 1755067031234, "/test/pageUrl", "testName"));
    ASSERT_EQ(pageTrace.pages_.size(), 2);
    ASSERT_TRUE(pageTrace.ToString(1).empty());
    ASSERT_FALSE(pageTrace.ToString(123).empty());
    ASSERT_EQ(pageTrace.ToString(123), timeStr);

    pageTrace.AddPageTrace(PageTraceNode(123, 1755067031234, "", "enters foreground"));
    ASSERT_EQ(pageTrace.pages_.size(), 3);
    ASSERT_TRUE(pageTrace.ToString(1).empty());
    ASSERT_FALSE(pageTrace.ToString(123).empty());
    timeStr = "  14:37:11.234 :enters foreground\n" + timeStr;
    ASSERT_EQ(pageTrace.ToString(123), timeStr);

    pageTrace.AddPageTrace(PageTraceNode(123, 1755067031234, "", "leaves foreground"));
    ASSERT_EQ(pageTrace.pages_.size(), 4);
    ASSERT_TRUE(pageTrace.ToString(1).empty());
    ASSERT_FALSE(pageTrace.ToString(123).empty());
    timeStr = "  14:37:11.234 :leaves foreground\n" + timeStr;
    ASSERT_EQ(pageTrace.ToString(123), timeStr);

    for (size_t i = 0; i < pageTrace.MAX_PAGES_NUM; i++) {
        pageTrace.AddPageTrace(PageTraceNode(124, 1755067031234, "/test/pageUrl", "testName"));
    }
    ASSERT_EQ(pageTrace.pages_.size(), pageTrace.MAX_PAGES_NUM);
    ASSERT_TRUE(pageTrace.ToString(1).empty());
}

static constexpr int32_t MOCK_HIVIEW_PID = 888;

static void ClearPageHistoryRecorder(PageHistoryManager& manager)
{
    manager.recorder_.pagesList_.clear();
    manager.recorder_.lruCache_.clear();
}

static std::shared_ptr<SysEvent> CreateInteractionJankEvent(const std::string& bundleName)
{
    constexpr int64_t happenTime = 1755067031234;
    SysEventCreator sysEventCreator("PERFORMANCE", "INTERACTION_JANK", SysEventCreator::BEHAVIOR);
    sysEventCreator.SetKeyValue("BUNDLE_NAME", bundleName);
    auto sysEvent = std::make_shared<SysEvent>("test", nullptr, sysEventCreator);
    sysEvent->pid_ = MOCK_HIVIEW_PID;
    sysEvent->happenTime_ = happenTime;
    sysEvent->uid_ = getuid();
    sysEvent->SetEventValue("SCENE_ID", "ABILITY_OR_PAGE_SWITCH");
    sysEvent->SetEventValue("PAGE_URL", "/test/testPageUrl");
    sysEvent->SetEventValue("PAGE_NAME", "testPageName");
    return sysEvent;
}

/**
 * @tc.name: PageHistoryManager001
 * @tc.desc: Test page history recording with ability foreground and background events
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, PageHistoryManager001, testing::ext::TestSize.Level3)
{
    auto& manager = PageHistoryManager::GetInstance();
    ClearPageHistoryRecorder(manager);
    SysEventCreator sysEventCreator("AAFWK", "ABILITY_ONFOREGROUND", SysEventCreator::FAULT);
    sysEventCreator.SetKeyValue("BUNDLE_NAME", "process_1");
    sysEventCreator.SetKeyValue("name_", "ABILITY_ONFOREGROUND");
    auto sysEvent = std::make_shared<SysEvent>("test", nullptr, sysEventCreator);
    sysEvent->pid_ = 1234;
    sysEvent->happenTime_ = 1755067031234;

    manager.HandleEvent(*sysEvent);
    std::string timeStr = "  14:37:11.234 :enters foreground\n";
    ASSERT_TRUE(manager.GetPageHistory("process_1", 1).empty());
    ASSERT_EQ(manager.GetPageHistory("process_1", 1234), timeStr);

    sysEvent->eventName_ = "ABILITY_ONBACKGROUND";
    manager.HandleEvent(*sysEvent);
    timeStr = "  14:37:11.234 :leaves foreground\n" + timeStr;
    ASSERT_TRUE(manager.GetPageHistory("process_1", 1).empty());
    ASSERT_EQ(manager.GetPageHistory("process_1", 1234), timeStr);
}

/**
 * @tc.name: PageHistoryManager002
 * @tc.desc: Test INTERACTION_JANK event is rejected when reporter is not hiview process
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, PageHistoryManager002, testing::ext::TestSize.Level3)
{
    auto& manager = PageHistoryManager::GetInstance();
    ClearPageHistoryRecorder(manager);
    auto sysEvent = CreateInteractionJankEvent("process_1");
    sysEvent->SetEventValue("APP_PID", static_cast<int64_t>(1234));

    sysEvent->uid_ = getuid() + 1;
    manager.HandleEvent(*sysEvent);
    ASSERT_TRUE(manager.GetPageHistory("process_1", 1234).empty());

    sysEvent->uid_ = getuid();
    manager.HandleEvent(*sysEvent);
    ASSERT_FALSE(manager.GetPageHistory("process_1", 1234).empty());
}

/**
 * @tc.name: PageHistoryManager003
 * @tc.desc: Test INTERACTION_JANK event records page history under pid parsed from APP_PID
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, PageHistoryManager003, testing::ext::TestSize.Level3)
{
    auto& manager = PageHistoryManager::GetInstance();
    ClearPageHistoryRecorder(manager);
    auto sysEvent = CreateInteractionJankEvent("process_1");

    manager.HandleEvent(*sysEvent);
    ASSERT_TRUE(manager.GetPageHistory("process_1", 1234).empty());
    ASSERT_TRUE(manager.GetPageHistory("process_1", MOCK_HIVIEW_PID).empty());

    sysEvent->SetEventValue("APP_PID", static_cast<int64_t>(1234));
    manager.HandleEvent(*sysEvent);
    ASSERT_EQ(manager.GetPageHistory("process_1", 1234), "  14:37:11.234 /test/testPageUrl:testPageName\n");
    ASSERT_TRUE(manager.GetPageHistory("process_1", MOCK_HIVIEW_PID).empty());
}

/**
 * @tc.name: PageHistoryManager004
 * @tc.desc: Test page trace timestamp uses STARTTIME and falls back to happenTime when invalid
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, PageHistoryManager004, testing::ext::TestSize.Level3)
{
    auto& manager = PageHistoryManager::GetInstance();
    ClearPageHistoryRecorder(manager);
    auto sysEvent = CreateInteractionJankEvent("process_1");
    sysEvent->SetEventValue("APP_PID", static_cast<int64_t>(1234));

    manager.HandleEvent(*sysEvent);
    std::string timeStr = "  14:37:11.234 /test/testPageUrl:testPageName\n";
    ASSERT_EQ(manager.GetPageHistory("process_1", 1234), timeStr);

    sysEvent->SetEventValue("STARTTIME", static_cast<uint64_t>(1755067030000));
    manager.HandleEvent(*sysEvent);
    timeStr = "  14:37:10.000 /test/testPageUrl:testPageName\n" + timeStr;
    ASSERT_EQ(manager.GetPageHistory("process_1", 1234), timeStr);

    sysEvent->SetEventValue("STARTTIME", static_cast<uint64_t>(32503680000000));
    manager.HandleEvent(*sysEvent);
    timeStr = "  14:37:11.234 /test/testPageUrl:testPageName\n" + timeStr;
    ASSERT_EQ(manager.GetPageHistory("process_1", 1234), timeStr);
}

/**
 * @tc.name: PageHistoryManager005
 * @tc.desc: Test page history recorder evicts the least recently used process when exceeding limit
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, PageHistoryManager005, testing::ext::TestSize.Level3)
{
    auto& manager = PageHistoryManager::GetInstance();
    ClearPageHistoryRecorder(manager);
    SysEventCreator sysEventCreator("AAFWK", "ABILITY_ONFOREGROUND", SysEventCreator::FAULT);
    sysEventCreator.SetKeyValue("BUNDLE_NAME", "process_1");
    sysEventCreator.SetKeyValue("name_", "ABILITY_ONFOREGROUND");
    auto sysEvent = std::make_shared<SysEvent>("test", nullptr, sysEventCreator);
    sysEvent->pid_ = 1234;

    for (size_t i = 1; i <= manager.recorder_.MAX_RECORDED_PROCESS_NUM + 1; i++) {
        std::string process = "test_process_" + std::to_string(i);
        sysEvent->SetEventValue("BUNDLE_NAME", process);
        manager.HandleEvent(*sysEvent);
    }
    ASSERT_EQ(manager.recorder_.MAX_RECORDED_PROCESS_NUM, manager.recorder_.pagesList_.size());
    ASSERT_EQ(manager.recorder_.MAX_RECORDED_PROCESS_NUM, manager.recorder_.lruCache_.size());
    ASSERT_TRUE(manager.GetPageHistory("test_process_1", 1234).empty());
    ASSERT_FALSE(manager.GetPageHistory("test_process_21", 1234).empty());
}

/**
 * @tc.name: FaultLoggerServiceStubTest002
 * @tc.desc: Test HandleEnableGwpAsanInner with invalid parameters
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultLoggerServiceStubTest002, testing::ext::TestSize.Level3)
{
    TestFaultLoggerServiceStub faultLoggerServiceStub;
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;

    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    data.WriteString("test_process");
    data.WriteBool(true);
    data.WriteDouble(0);
    data.WriteDouble(1000);
    data.WriteInt32(5);
    int ret = faultLoggerServiceStub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::ENABLE_GWP_ASAN_INNER,
        data, reply, option);
    ASSERT_EQ(ret, 3);
}

/**
 * @tc.name: FaultLoggerServiceStubFdValidation001
 * @tc.desc: test ValidatePipeFd with valid fd from faultlog temp directory
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultLoggerServiceStubFdValidation001, testing::ext::TestSize.Level3)
{
    std::string tempPath = "/data/log/faultlog/temp/test_validate_fd_001";
    int createFd = open(tempPath.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
    ASSERT_GE(createFd, 0);
    close(createFd);
    int fd = open(tempPath.c_str(), O_RDONLY);
    ASSERT_GE(fd, 0);

    FaultLogInfoOhos info;
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    info.Marshalling(data);
    data.WriteFileDescriptor(fd);

    TestFaultLoggerServiceStub stub;
    int ret = stub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::ADD_FAULTLOG, data, reply, option);
    ASSERT_EQ(ret, 0);
    ASSERT_GE(stub.lastPipeFd, 0);
    if (stub.lastPipeFd >= 0 && stub.lastPipeFd != fd) {
        close(stub.lastPipeFd);
    }
    if (fcntl(fd, F_GETFD) != -1) {
        close(fd);
    }
    unlink(tempPath.c_str());
}

/**
 * @tc.name: FaultLoggerServiceStubFdValidation002
 * @tc.desc: test ValidatePipeFd with pipe fd (should be rejected)
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultLoggerServiceStubFdValidation002, testing::ext::TestSize.Level3)
{
    int pipeFd[2] = {-1, -1};
    ASSERT_EQ(pipe(pipeFd), 0);

    FaultLogInfoOhos info;
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    info.Marshalling(data);
    data.WriteFileDescriptor(pipeFd[0]);

    TestFaultLoggerServiceStub stub;
    int ret = stub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::ADD_FAULTLOG, data, reply, option);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(stub.lastPipeFd, -1);
    if (pipeFd[0] >= 0 && fcntl(pipeFd[0], F_GETFD) != -1) {
        close(pipeFd[0]);
    }
    if (pipeFd[1] >= 0) {
        close(pipeFd[1]);
    }
}

/**
 * @tc.name: FaultLoggerServiceStubFdValidation003
 * @tc.desc: test ValidatePipeFd with file outside faultlog temp (should be rejected)
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultLoggerServiceStubFdValidation003, testing::ext::TestSize.Level3)
{
    std::string testPath = "/data/test/test_validate_fd_003";
    int createFd = open(testPath.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
    ASSERT_GE(createFd, 0);
    close(createFd);
    int fd = open(testPath.c_str(), O_RDONLY);
    ASSERT_GE(fd, 0);

    FaultLogInfoOhos info;
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    info.Marshalling(data);
    data.WriteFileDescriptor(fd);

    TestFaultLoggerServiceStub stub;
    int ret = stub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::ADD_FAULTLOG, data, reply, option);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(stub.lastPipeFd, -1);
    if (fcntl(fd, F_GETFD) != -1) {
        close(fd);
    }
    unlink(testPath.c_str());
}

/**
 * @tc.name: FaultLoggerServiceStubFdValidation004
 * @tc.desc: test ValidatePipeFd without file descriptor
 * @tc.type: FUNC
 */
HWTEST_F(FaultloggerUnittest, FaultLoggerServiceStubFdValidation004, testing::ext::TestSize.Level3)
{
    FaultLogInfoOhos info;
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    data.WriteInterfaceToken(FaultLoggerServiceStub::GetDescriptor());
    info.Marshalling(data);

    TestFaultLoggerServiceStub stub;
    int ret = stub.OnRemoteRequest(TestFaultLoggerServiceStub::Code::ADD_FAULTLOG, data, reply, option);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(stub.lastPipeFd, -1);
}
} // namespace HiviewDFX
} // namespace OHOS
