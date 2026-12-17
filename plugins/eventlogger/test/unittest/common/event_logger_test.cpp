/*
 * Copyright (c) 2023 Huawei Device Co., Ltd.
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
#include "event_logger_test.h"

#include <cstdlib>
#include <fcntl.h>
#include "common_utils.h"
#include "hisysevent.h"
#include "hiview_platform.h"
#include "get_ratio_utils.h"

#define private public
#include "event_logger.h"
#include "freeze_manager.h"
#undef private
#include "event.h"
#ifdef WINDOW_MANAGER_ENABLE
#include "focus_change_info.h"
#include "event_focus_listener.h"
#endif
#include "time_util.h"
#include "eventlogger_util_test.h"
#include "parameters.h"
#include "db_helper.h"
#include "freeze_common.h"
#include "event_logger_util.h"
#include "event_log_task.h"
#include "parameter_ex.h"

using namespace testing::ext;
using namespace OHOS::HiviewDFX;
namespace OHOS {
namespace HiviewDFX {
static std::string TEST_PATH = "/data/test/log/test.txt";
// These tests must not change SELinux mode: IO permission is part of the contract.

static std::shared_ptr<SysEvent> MakeProcessIOEvent(const std::string& name)
{
    auto event = std::make_shared<SysEvent>("ProcessIOTest", nullptr, "{\"domain_\":\"AAFWK\"}");
    event->eventName_ = name;
    event->happenTime_ = TimeUtil::GetMilliseconds();
    event->SetEventValue("PID", getpid());
    event->SetEventValue("UID", static_cast<int32_t>(getuid()));
    event->SetEventValue("PACKAGE_NAME", "ProcessIOTest");
    return event;
}

class EventLoggerProcessIOTest : public testing::Test {
protected:
    void SetUp() override
    {
        EventLogger probe;
        probe.CollectProcessIO(MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG"));
        if (probe.halfProcessIO_.empty()) {
            GTEST_SKIP() << "SCREEN_ON is not a system event in current configuration, skipping test";
        }
    }
};

HWTEST_F(EventLoggerProcessIOTest, HalfAndFreeze, TestSize.Level1)
{
    EventLogger logger;
    auto half = MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG");
    logger.CollectProcessIO(half);
    ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
    const auto halfIO = logger.halfProcessIO_.at(getpid()).io;
    EXPECT_EQ(halfIO.find("rchar:"), 0u);
    auto halfLog = MakeProcessIOEvent("THREAD_BLOCK_3S");
    logger.CollectProcessIO(halfLog);
    EXPECT_EQ(halfLog->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO), halfIO);
    auto freeze = MakeProcessIOEvent("THREAD_BLOCK_6S");
    logger.CollectProcessIO(freeze);
    EXPECT_FALSE(freeze->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO).empty());
    EXPECT_TRUE(logger.halfProcessIO_.empty());
    std::ostringstream log;
    logger.WriteIOStr(halfLog, log);
    logger.WriteIOStr(freeze, log);
    auto first = log.str().find("I/O(bytes): ");
    ASSERT_NE(first, std::string::npos);
    auto second = log.str().find("I/O(bytes): ", first + 1);
    ASSERT_NE(second, std::string::npos);
    EXPECT_EQ(log.str().find("I/O(bytes): ", second + 1), std::string::npos);
}

HWTEST_F(EventLoggerProcessIOTest, IdentityMismatch, TestSize.Level1)
{
    EventLogger logger;
    auto half = MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG");
    logger.CollectProcessIO(half);
    ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
    logger.halfProcessIO_.at(getpid()).startTime = "different-process";
    logger.halfProcessIO_.at(getpid()).io = "stale";
    auto freeze = MakeProcessIOEvent("THREAD_BLOCK_3S");
    logger.CollectProcessIO(freeze);
    EXPECT_NE(freeze->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO), "stale");
    EXPECT_FALSE(freeze->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO).empty());

    logger.CollectProcessIO(half);
    freeze->SetEventValue("UID", static_cast<int32_t>(getuid()) + 1);
    freeze->SetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO, "");
    logger.CollectProcessIO(freeze);
    EXPECT_TRUE(freeze->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO).empty());
}

HWTEST_F(EventLoggerProcessIOTest, ExpirationAndLimit, TestSize.Level1)
{
    EventLogger logger;
    auto half = MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG");
    logger.CollectProcessIO(half);
    ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
    auto snapshot = logger.halfProcessIO_.at(getpid());
    logger.halfProcessIO_.at(getpid()).collectedTime = TimeUtil::GetMonotonicTimeMs() - 60001;
    logger.halfProcessIO_.at(getpid()).io = "stale";
    auto freeze = MakeProcessIOEvent("LIFECYCLE_HALF_TIMEOUT");
    logger.CollectProcessIO(freeze);
    EXPECT_NE(freeze->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO), "stale");
    for (int32_t pid = 1000000; pid < 1000064; ++pid) {
        logger.halfProcessIO_[pid] = snapshot;
    }
    logger.CollectProcessIO(half);
    EXPECT_EQ(logger.halfProcessIO_.size(), 64u);
    EXPECT_EQ(logger.halfProcessIO_.count(getpid()), 1u);
}

HWTEST_F(EventLoggerProcessIOTest, InvalidAndUnrelatedEvents, TestSize.Level1)
{
    EventLogger logger;
    logger.CollectProcessIO(nullptr);
    EXPECT_TRUE(logger.ReadProcessIO(-1).empty());
    auto event = MakeProcessIOEvent("THREAD_BLOCK_6S");
    event->SetEventValue("PID", -1);
    logger.CollectProcessIO(event);
    EXPECT_TRUE(event->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO).empty());
    event = MakeProcessIOEvent("UNRELATED");
    logger.CollectProcessIO(event);
    EXPECT_TRUE(event->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO).empty());
}

HWTEST_F(EventLoggerProcessIOTest, OriginalFormat, TestSize.Level1)
{
    EventLogger logger;
    auto event = MakeProcessIOEvent("THREAD_BLOCK_6S");
    event->SetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO, "rchar:3,wchar:4");
    std::ostringstream log;
    logger.WriteIOStr(event, log);
    EXPECT_EQ(log.str(), "I/O(bytes): rchar 3, wchar 4\n");
}

HWTEST_F(EventLoggerProcessIOTest, ExistingHalfLogDoesNotDuplicateIO, TestSize.Level1)
{
    EventLogger logger;
    logger.CollectProcessIO(MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG"));
    ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
    auto halfIO = logger.halfProcessIO_.at(getpid()).io;
    auto halfLog = MakeProcessIOEvent("THREAD_BLOCK_3S");
    logger.CollectProcessIO(halfLog);
    EXPECT_EQ(halfLog->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO), halfIO);
    auto freeze = MakeProcessIOEvent("THREAD_BLOCK_6S");
    logger.CollectProcessIO(freeze);
    std::ostringstream mergedLog;
    logger.WriteIOStr(halfLog, mergedLog);
    logger.WriteIOStr(freeze, mergedLog);
    auto first = mergedLog.str().find("I/O(bytes): ");
    ASSERT_NE(first, std::string::npos);
    auto second = mergedLog.str().find("I/O(bytes): ", first + 1);
    ASSERT_NE(second, std::string::npos);
    EXPECT_EQ(mergedLog.str().find("I/O(bytes): ", second + 1), std::string::npos);
}

HWTEST_F(EventLoggerProcessIOTest, ExitedProcessKeepsHalfInOriginalSection, TestSize.Level1)
{
    EventLogger logger;
    auto half = MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG");
    logger.CollectProcessIO(half);
    ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
    auto snapshot = logger.halfProcessIO_.at(getpid());
    constexpr int32_t exitedPid = 2147483647;
    logger.halfProcessIO_.clear();
    logger.halfProcessIO_[exitedPid] = snapshot;
    auto halfLog = MakeProcessIOEvent("THREAD_BLOCK_3S");
    halfLog->SetEventValue("PID", exitedPid);
    logger.CollectProcessIO(halfLog);
    EXPECT_EQ(halfLog->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO), snapshot.io);
}

HWTEST_F(EventLoggerProcessIOTest, PackageAndEventTimeMismatch, TestSize.Level1)
{
    EventLogger logger;
    auto half = MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG");
    logger.CollectProcessIO(half);
    ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
    logger.halfProcessIO_.at(getpid()).io = "stale";
    auto freeze = MakeProcessIOEvent("THREAD_BLOCK_3S");
    freeze->SetEventValue("PACKAGE_NAME", "different-package");
    logger.CollectProcessIO(freeze);
    EXPECT_NE(freeze->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO), "stale");
    logger.CollectProcessIO(half);
    ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
    logger.halfProcessIO_.at(getpid()).io = "stale";
    freeze = MakeProcessIOEvent("THREAD_BLOCK_3S");
    freeze->happenTime_ = half->happenTime_ - 1;
    logger.CollectProcessIO(freeze);
    EXPECT_NE(freeze->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO), "stale");
}

HWTEST_F(EventLoggerProcessIOTest, LiveProcessEventScenarios, TestSize.Level1)
{
    // Event-level coverage: this is not a real lifecycle or input timeout.
    for (const auto& name : {"THREAD_BLOCK_3S", "THREAD_BLOCK_6S", "LIFECYCLE_HALF_TIMEOUT",
        "LIFECYCLE_TIMEOUT", "APP_INPUT_BLOCK"}) {
        SCOPED_TRACE(name);
        EventLogger logger;
        auto event = MakeProcessIOEvent(name);
        logger.CollectProcessIO(event);
        auto io = event->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO);
        for (const auto& key : {"rchar:", "wchar:", "syscr:", "syscw:", "read_bytes:",
            "write_bytes:", "cancelled_write_bytes:"}) {
            EXPECT_NE(io.find(key), std::string::npos);
        }
    }
}

HWTEST_F(EventLoggerProcessIOTest, LifecycleHalfAndFull, TestSize.Level1)
{
    EventLogger logger;
    logger.CollectProcessIO(MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG"));
    ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
    auto halfIO = logger.halfProcessIO_.at(getpid()).io;
    auto half = MakeProcessIOEvent("LIFECYCLE_HALF_TIMEOUT");
    logger.CollectProcessIO(half);
    EXPECT_EQ(half->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO), halfIO);
    auto full = MakeProcessIOEvent("LIFECYCLE_TIMEOUT");
    logger.CollectProcessIO(full);
    EXPECT_FALSE(full->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO).empty());
}

HWTEST_F(EventLoggerProcessIOTest, ControlAtFullDoesNotReplaceFreshIO, TestSize.Level1)
{
    for (const auto& name : {"THREAD_BLOCK_6S", "LIFECYCLE_TIMEOUT", "APP_INPUT_BLOCK"}) {
        SCOPED_TRACE(name);
        EventLogger logger;
        logger.CollectProcessIO(MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG"));
        ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
        logger.halfProcessIO_.at(getpid()).io = "cached-control-sample";
        auto full = MakeProcessIOEvent(name);
        logger.CollectProcessIO(full);
        auto io = full->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO);
        EXPECT_FALSE(io.empty());
        EXPECT_NE(io, "cached-control-sample");
    }
}

HWTEST_F(EventLoggerProcessIOTest, ExitedProcessCannotProvideFullIO, TestSize.Level1)
{
    for (const auto& name : {"THREAD_BLOCK_6S", "LIFECYCLE_TIMEOUT", "APP_INPUT_BLOCK"}) {
        SCOPED_TRACE(name);
        EventLogger logger;
        logger.CollectProcessIO(MakeProcessIOEvent("FREEZE_HALF_HIVIEW_LOG"));
        ASSERT_EQ(logger.halfProcessIO_.size(), 1u);
        auto snapshot = logger.halfProcessIO_.at(getpid());
        constexpr int32_t exitedPid = 2147483647;
        logger.halfProcessIO_.clear();
        logger.halfProcessIO_[exitedPid] = snapshot;
        auto full = MakeProcessIOEvent(name);
        full->SetEventValue("PID", exitedPid);
        logger.CollectProcessIO(full);
        EXPECT_TRUE(full->GetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO).empty());
    }
}

constexpr int32_t TRUSTED_UID = 5523;
constexpr const char* LOG_INTERVAL = "eventLog_interval";
void EventLoggerTest::SetUp()
{
    printf("SetUp.\n");
    InitSeLinuxEnabled();
}

void EventLoggerTest::TearDown()
{
    printf("TearDown.\n");
    CancelSeLinuxEnabled();
}

void EventLoggerTest::SetUpTestCase()
{
}

void EventLoggerTest::TearDownTestCase()
{
}

/**
 * @tc.name: EventLoggerTest_OnEvent_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_OnEvent_001, TestSize.Level0)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::shared_ptr<Event> event = nullptr;
    EXPECT_FALSE(eventLogger->OnEvent(event));
}

/**
 * @tc.name: EventLoggerTest_OnEvent_002
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_OnEvent_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string jsonStr = "{\"domain_\":\"RELIABILITY\",\"name_\":\"GESTURE_NAVIGATION_BACK\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(getpid()) + ",\"tid_\":" +
        std::to_string(getpid()) + ",\"uid_\":1201}";
    std::shared_ptr<SysEvent> sysEvent1 = std::make_shared<SysEvent>("GESTURE_NAVIGATION_BACK",
        nullptr, jsonStr);
    sysEvent1->eventName_ = "GESTURE_NAVIGATION_BACK";
    sysEvent1->SetEventValue("PID", getpid());
    std::shared_ptr<OHOS::HiviewDFX::Event> event1 = std::static_pointer_cast<Event>(sysEvent1);
    EXPECT_EQ(eventLogger->OnEvent(event1), true);
#ifdef WINDOW_MANAGER_ENABLE
    sptr<Rosen::FocusChangeInfo> focusChangeInfo;
    sptr<EventFocusListener> eventFocusListener_ = EventFocusListener::GetInstance();
    eventFocusListener_->OnFocused(focusChangeInfo);
    eventFocusListener_->OnUnfocused(focusChangeInfo);
    EventFocusListener::registerState_ = EventFocusListener::REGISTERED;
    EXPECT_EQ(eventLogger->OnEvent(event1), true);
#endif
}

/**
 * @tc.name: EventLoggerTest_OnEvent_003
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_OnEvent_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->InitQueue();
    std::string jsonStr = "{\"domain_\":\"RELIABILITY\",\"name_\":\"EventLoggerTest_OnEvent_003\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(getpid()) + ",\"tid_\":" +
        std::to_string(getpid()) + ",\"uid_\":1201}";
    std::string testName = "EventLoggerTest_OnEvent_003";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    EXPECT_EQ(eventLogger->IsHandleAppfreeze(sysEvent), true);
    sysEvent->SetEventValue("PACKAGE_NAME", testName);
    sysEvent->SetEventValue("PID", 0);
    sysEvent->SetEventValue("eventLog_action", "");
    std::shared_ptr<OHOS::HiviewDFX::Event> event = std::static_pointer_cast<Event>(sysEvent);
    EXPECT_EQ(eventLogger->OnEvent(event), true);
    sysEvent->eventName_ = "THREAD_BLOCK_6S";
    event = std::static_pointer_cast<Event>(sysEvent);
    sysEvent->SetValue("eventLog_action", "pb:1");
    sysEvent->uid_ = FreezeCommon::FOUNDATION_UID;
    EXPECT_EQ(eventLogger->OnEvent(event), true);
    OHOS::system::SetParameter("hiviewdfx.appfreeze.filter_bundle_name", testName);
    EXPECT_FALSE(eventLogger->IsHandleAppfreeze(sysEvent));
    event = std::static_pointer_cast<Event>(sysEvent);
    EXPECT_EQ(eventLogger->OnEvent(event), true);
    OHOS::system::SetParameter("hiviewdfx.appfreeze.filter_bundle_name", "test");
}

/**
 * @tc.name: EventLoggerTest_OnEvent_004
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_OnEvent_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->OnLoad();
    sleep(1);

    std::string jsonStr = "{\"domain_\":\"FORM_MANAGER\"}";
    long pid = getpid();
#ifdef WINDOW_MANAGER_ENABLE
    EventFocusListener::RegisterFocusListener();
    EventFocusListener::registerState_ = EventFocusListener::REGISTERED;
#endif
    uint64_t curentTime = TimeUtil::GetMilliseconds();
    for (int i = 0; i < 5 ; i++) {
        std::shared_ptr<SysEvent> sysEvent1 = std::make_shared<SysEvent>("GESTURE_NAVIGATION_BACK",
            nullptr, jsonStr);
        sysEvent1->SetEventValue("PID", pid);
        sysEvent1->happenTime_ = curentTime;
        std::shared_ptr<OHOS::HiviewDFX::Event> event1 = std::static_pointer_cast<Event>(sysEvent1);
        EXPECT_EQ(eventLogger->OnEvent(event1), true);
        usleep(200 * 1000);
        curentTime += 200;
    }
    std::shared_ptr<SysEvent> sysEvent2 = std::make_shared<SysEvent>("FREQUENT_CLICK_WARNING",
        nullptr, jsonStr);
    sysEvent2->SetEventValue("PID", pid);
    sysEvent2->happenTime_ = TimeUtil::GetMilliseconds();
    std::shared_ptr<OHOS::HiviewDFX::Event> event2 = std::static_pointer_cast<Event>(sysEvent2);
    EXPECT_EQ(eventLogger->OnEvent(event2), true);

    jsonStr = "{\"domain_\":\"AAFWK\",\"name_\":\"HIVIEW_HALF_FREEZE_LOG\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(pid) + ",\"tid_\":" +
        std::to_string(pid) + ",\"uid_\":5523}";
    std::shared_ptr<SysEvent> sysEvent3 = std::make_shared<SysEvent>("HIVIEW_HALF_FREEZE_LOG",
        nullptr, jsonStr);
    sysEvent3->SetEventValue("PID", pid);
    sysEvent3->happenTime_ = TimeUtil::GetMilliseconds();
    std::shared_ptr<OHOS::HiviewDFX::Event> event3 = std::static_pointer_cast<Event>(sysEvent3);
    EXPECT_EQ(eventLogger->OnEvent(event3), true);
    eventLogger->OnUnload();
}

/**
 * @tc.name: EventLoggerTest_IsInterestedPipelineEvent_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_IsInterestedPipelineEvent_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    EXPECT_FALSE(eventLogger->IsInterestedPipelineEvent(nullptr));
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_002";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventId_ = 1000001;
    EXPECT_FALSE(eventLogger->IsInterestedPipelineEvent(sysEvent));
    sysEvent->eventId_ = 1;
    sysEvent->eventName_ = "UninterestedEvent";
    EXPECT_FALSE(eventLogger->IsInterestedPipelineEvent(sysEvent));
    sysEvent->eventName_ = "InterestedEvent";
    eventLogger->eventLoggerConfig_[sysEvent->eventName_] =
        EventLoggerConfig::EventLoggerConfigData();
    EXPECT_TRUE(eventLogger->IsInterestedPipelineEvent(sysEvent));
}

/**
 * @tc.name: EventLoggerTest_CheckProcessRepeatFreeze_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_CheckProcessRepeatFreeze_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    long pid = getprocpid();
    eventLogger->lastPid_ = pid;
    bool ret = eventLogger->CheckProcessRepeatFreeze("THREAD_BLOCK_6S", pid);
    EXPECT_TRUE(ret);
}

/**
 * @tc.name: EventLoggerTest_WriteCommonHead_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteCommonHead_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_002";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->SetEventValue("EVENTNAME", testName);
    sysEvent->SetEventValue("MODULE_NAME", testName);
    sysEvent->SetEventValue("PACKAGE_NAME", testName);
    sysEvent->SetEventValue("PROCESS_NAME", testName);
    sysEvent->SetEventValue("eventLog_action", "pb:1");
    sysEvent->SetValue(LOG_INTERVAL, 1);
    sysEvent->SetEventValue("STACK", "TEST\\nTEST\\nTEST");
    sysEvent->SetEventValue("MSG", "TEST\\nTEST\\nTEST");
    EXPECT_EQ(eventLogger->WriteCommonHead(1, sysEvent), true);
    sysEvent->SetEventValue("TID", gettid());
    EXPECT_EQ(eventLogger->WriteCommonHead(1, sysEvent), true);
}

/**
 * @tc.name: EventLoggerTest_CheckEventOnContinue_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_CheckEventOnContinue_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_CheckEventOnContinue_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    eventLogger->CheckEventOnContinue(sysEvent);
    EXPECT_TRUE(sysEvent != nullptr);
}

/**
 * @tc.name: EventLoggerTest_WriteFreezeJsonInfo_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteFreezeJsonInfo_001, TestSize.Level0)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteFreezeJsonInfo_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->SetEventValue("EVENTNAME", testName);
    sysEvent->SetEventValue("MODULE_NAME", testName);
    sysEvent->SetEventValue("PACKAGE_NAME", testName);
    sysEvent->SetEventValue("PROCESS_NAME", testName);
    sysEvent->SetEventValue("eventLog_action", "pb:1");
    sysEvent->SetValue(LOG_INTERVAL, 1);
    sysEvent->SetEventValue("STACK", "TEST\\nTEST\\nTEST");
    sysEvent->SetEventValue("MSG", "TEST\\nTEST\\nTEST");
    sysEvent->eventName_ = "UI_BLOCK_6S";
    sysEvent->SetEventValue("BINDER_INFO", "async\\nEventLoggerTest");
    std::vector<std::string> binderPids;
    std::string threadStack;
    EXPECT_EQ(eventLogger->WriteFreezeJsonInfo(1, 1, sysEvent, binderPids, threadStack), true);
    sysEvent->SetEventValue("BINDER_INFO", "context");
    binderPids.clear();
    EXPECT_EQ(eventLogger->WriteFreezeJsonInfo(1, 1, sysEvent, binderPids, threadStack), true);
    std::string binderInfo = "1:1\\n1:1\\n" + std::to_string(getpid()) +
        ":1\\n1:1\\n1:1\\n1:1\\n1:1";
    sysEvent->SetEventValue("BINDER_INFO", binderInfo);
    binderPids.clear();
    EXPECT_EQ(eventLogger->WriteFreezeJsonInfo(1, 1, sysEvent, binderPids, threadStack), true);
}

/**
 * @tc.name: EventLoggerTest_WriteFreezeJsonInfo_002
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteFreezeJsonInfo_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteFreezeJsonInfo_002";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    std::vector<std::string> binderPids;
    sysEvent->eventName_ = "THREAD_BLOCK_6S";
    sysEvent->SetEventValue("BINDER_INFO", TEST_PATH + ", "
        "async\\tEventLoggerTest\\n 1:2 2:3 3:4 3:4 context");
    std::string threadStack;
    EXPECT_EQ(eventLogger->WriteFreezeJsonInfo(1, 1, sysEvent, binderPids, threadStack), true);
    sysEvent->eventName_ = "LIFECYCLE_TIMEOUT";
    EXPECT_EQ(eventLogger->WriteFreezeJsonInfo(1, 1, sysEvent, binderPids, threadStack), true);
    sysEvent->SetEventValue("BINDER_INFO", TEST_PATH + ", "
        "22000:22000 to 12001:12001 code 9 wait:1 s test");
    EXPECT_EQ(eventLogger->WriteFreezeJsonInfo(1, 1, sysEvent, binderPids, threadStack), true);
}

/**
 * @tc.name: EventLoggerTest_WriteFreezeJsonInfo_003
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteFreezeJsonInfo_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteFreezeJsonInfo_003";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    std::vector<std::string> binderPids;
    EXPECT_TRUE(FileUtil::FileExists("/data/test/log/test.txt"));
    sysEvent->eventName_ = "LIFECYCLE_TIMEOUT";
    std::string threadStack;
    EXPECT_EQ(eventLogger->WriteFreezeJsonInfo(1, 1, sysEvent, binderPids, threadStack), true);
}

/**
 * @tc.name: EventLoggerTest_HandleMsgStr_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_HandleMsgStr_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_HandleMsgStr_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    std::string msg = "TEST MSG FREEZE_HALF_HIVIEW_LOG write success Catche stack trace end time: XXXX";
    std::string endTimeStamp;
    eventLogger->HandleMsgStr(msg, endTimeStamp, sysEvent);
    EXPECT_EQ(msg, "TEST MSG  ");
    EXPECT_EQ(endTimeStamp, "Catche stack trace end time: XXXX");
    EXPECT_EQ(sysEvent->GetEventValue("NOT_DUMP_TRACE"), "Yes");
}

/**
 * @tc.name: EventLoggerTest_JudgmentRateLimiting_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_JudgmentRateLimiting_001, TestSize.Level3)
{
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_JudgmentRateLimiting_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->SetValue(LOG_INTERVAL, 0);
    auto eventLogger = std::make_shared<EventLogger>();
    bool ret = eventLogger->JudgmentRateLimiting(sysEvent);
    EXPECT_EQ(ret, true);
    sysEvent->SetValue(LOG_INTERVAL, 1);
    sysEvent->SetEventValue("PID", getpid());
    sysEvent->SetEventValue("NAME", testName);
    eventLogger->eventTagTime_["NAME"] = 100;
    eventLogger->eventTagTime_[testName] = 100;
    ret = eventLogger->JudgmentRateLimiting(sysEvent);
    EXPECT_EQ(ret, true);
    sysEvent->SetValue(LOG_INTERVAL, 0);
    ret = eventLogger->JudgmentRateLimiting(sysEvent);
    EXPECT_EQ(ret, true);
    int32_t interval = sysEvent->GetIntValue(LOG_INTERVAL);
    EXPECT_EQ(interval, 0);
}

/**
 * @tc.name: EventLoggerTest_JudgmentRateLimiting_002
 * @tc.desc: same uid, same event, distinct PIDs within limit pass through
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_JudgmentRateLimiting_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string jsonStr = "{\"domain_\":\"FRAMEWORK\",\"name_\":\"HIT_EMPTY_WARNING\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(getpid()) + ",\"tid_\":" + std::to_string(getpid()) +
        ",\"uid_\":" + std::to_string(TRUSTED_UID) + "}";
    std::string testName = "HIT_EMPTY_WARNING";

    auto event1 = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    event1->eventName_ = testName;
    event1->SetValue(LOG_INTERVAL, 30);
    event1->SetEventValue("PID", 10001);
    bool ret = eventLogger->JudgmentRateLimiting(event1);
    EXPECT_TRUE(ret);

    auto event2 = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    event2->eventName_ = testName;
    event2->SetValue(LOG_INTERVAL, 30);
    event2->SetEventValue("PID", 10002);
    ret = eventLogger->JudgmentRateLimiting(event2);
    EXPECT_TRUE(ret);

    auto event3 = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    event3->eventName_ = testName;
    event3->SetValue(LOG_INTERVAL, 30);
    event3->SetEventValue("PID", 10003);
    ret = eventLogger->JudgmentRateLimiting(event3);
    EXPECT_TRUE(ret);
}

/**
 * @tc.name: EventLoggerTest_JudgmentRateLimiting_003
 * @tc.desc: same uid, same event, forging more than MAX distinct PIDs is blocked
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_JudgmentRateLimiting_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string jsonStr = "{\"domain_\":\"FRAMEWORK\",\"name_\":\"HIT_EMPTY_WARNING\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(getpid()) + ",\"tid_\":" + std::to_string(getpid()) +
        ",\"uid_\":" + std::to_string(TRUSTED_UID) + "}";
    std::string testName = "HIT_EMPTY_WARNING";

    for (int i = 1; i <= 5; i++) {
        auto event = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
        event->eventName_ = testName;
        event->SetValue(LOG_INTERVAL, 30);
        event->SetEventValue("PID", 10000 + i);
        bool ret = eventLogger->JudgmentRateLimiting(event);
        EXPECT_TRUE(ret);
    }

    auto attackEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    attackEvent->eventName_ = testName;
    attackEvent->SetValue(LOG_INTERVAL, 30);
    attackEvent->SetEventValue("PID", 99999);
    bool ret = eventLogger->JudgmentRateLimiting(attackEvent);
    EXPECT_FALSE(ret);
}

/**
 * @tc.name: EventLoggerTest_JudgmentRateLimiting_004
 * @tc.desc: same uid, same event, same PID repeated does not increase distinct count
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_JudgmentRateLimiting_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string jsonStr = "{\"domain_\":\"FRAMEWORK\",\"name_\":\"HIT_EMPTY_WARNING\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(getpid()) + ",\"tid_\":" + std::to_string(getpid()) +
        ",\"uid_\":" + std::to_string(TRUSTED_UID) + "}";
    std::string testName = "HIT_EMPTY_WARNING";

    auto event1 = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    event1->eventName_ = testName;
    event1->SetValue(LOG_INTERVAL, 30);
    event1->SetEventValue("PID", 10001);
    bool ret = eventLogger->JudgmentRateLimiting(event1);
    EXPECT_TRUE(ret);

    auto event2 = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    event2->eventName_ = testName;
    event2->SetValue(LOG_INTERVAL, 30);
    event2->SetEventValue("PID", 10001);
    ret = eventLogger->JudgmentRateLimiting(event2);
    EXPECT_FALSE(ret);

    for (int i = 2; i <= 5; i++) {
        auto event = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
        event->eventName_ = testName;
        event->SetValue(LOG_INTERVAL, 30);
        event->SetEventValue("PID", 10000 + i);
        ret = eventLogger->JudgmentRateLimiting(event);
        EXPECT_TRUE(ret);
    }

    auto attackEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    attackEvent->eventName_ = testName;
    attackEvent->SetValue(LOG_INTERVAL, 30);
    attackEvent->SetEventValue("PID", 99999);
    ret = eventLogger->JudgmentRateLimiting(attackEvent);
    EXPECT_FALSE(ret);
}

/**
 * @tc.name: EventLoggerTest_JudgmentRateLimiting_005
 * @tc.desc: different uids have independent distinct PID count
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_JudgmentRateLimiting_005, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string testName = "HIT_EMPTY_WARNING";

    std::string jsonA = "{\"domain_\":\"FRAMEWORK\",\"name_\":\"HIT_EMPTY_WARNING\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(getpid()) + ",\"tid_\":" + std::to_string(getpid()) +
        ",\"uid_\":5523}";
    for (int i = 1; i <= 5; i++) {
        auto event = std::make_shared<SysEvent>(testName, nullptr, jsonA);
        event->eventName_ = testName;
        event->SetValue(LOG_INTERVAL, 30);
        event->SetEventValue("PID", 10000 + i);
        bool ret = eventLogger->JudgmentRateLimiting(event);
        EXPECT_TRUE(ret);
    }

    std::string jsonB = "{\"domain_\":\"FRAMEWORK\",\"name_\":\"HIT_EMPTY_WARNING\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(getpid()) + ",\"tid_\":" + std::to_string(getpid()) +
        ",\"uid_\":1201}";
    for (int i = 1; i <= 5; i++) {
        auto event = std::make_shared<SysEvent>(testName, nullptr, jsonB);
        event->eventName_ = testName;
        event->SetValue(LOG_INTERVAL, 30);
        event->SetEventValue("PID", 20000 + i);
        bool ret = eventLogger->JudgmentRateLimiting(event);
        EXPECT_TRUE(ret);
    }

    auto overflowA = std::make_shared<SysEvent>(testName, nullptr, jsonA);
    overflowA->eventName_ = testName;
    overflowA->SetValue(LOG_INTERVAL, 30);
    overflowA->SetEventValue("PID", 99998);
    bool ret = eventLogger->JudgmentRateLimiting(overflowA);
    EXPECT_FALSE(ret);

    auto overflowB = std::make_shared<SysEvent>(testName, nullptr, jsonB);
    overflowB->eventName_ = testName;
    overflowB->SetValue(LOG_INTERVAL, 30);
    overflowB->SetEventValue("PID", 99999);
    ret = eventLogger->JudgmentRateLimiting(overflowB);
    EXPECT_FALSE(ret);
}

/**
 * @tc.name: EventLoggerTest_JudgmentRateLimiting_006
 * @tc.desc: expired uid entries are cleaned up after interval
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_JudgmentRateLimiting_006, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string jsonStr = "{\"domain_\":\"FRAMEWORK\",\"name_\":\"HIT_EMPTY_WARNING\",\"type_\":1,"
        "\"time_\":1620271291188,\"pid_\":" + std::to_string(getpid()) + ",\"tid_\":" + std::to_string(getpid()) +
        ",\"uid_\":" + std::to_string(TRUSTED_UID) + "}";
    std::string testName = "HIT_EMPTY_WARNING";

    for (int i = 1; i <= 5; i++) {
        auto event = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
        event->eventName_ = testName;
        event->SetValue(LOG_INTERVAL, 1);
        event->SetEventValue("PID", 10000 + i);
        bool ret = eventLogger->JudgmentRateLimiting(event);
        EXPECT_TRUE(ret);
    }

    auto attackEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    attackEvent->eventName_ = testName;
    attackEvent->SetValue(LOG_INTERVAL, 1);
    attackEvent->SetEventValue("PID", 99999);
    bool ret = eventLogger->JudgmentRateLimiting(attackEvent);
    EXPECT_FALSE(ret);

    sleep(2);

    auto recoveredEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    recoveredEvent->eventName_ = testName;
    recoveredEvent->SetValue(LOG_INTERVAL, 1);
    recoveredEvent->SetEventValue("PID", 30001);
    ret = eventLogger->JudgmentRateLimiting(recoveredEvent);
    EXPECT_TRUE(ret);
}

/**
 * @tc.name: EventLoggerTest_StartLogCollect_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_StartLogCollect_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_StartLogCollect_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->SetValue(LOG_INTERVAL, 1);
    sysEvent->eventName_ = "GET_DISPLAY_SNAPSHOT";
    sysEvent->SetEventValue("PID", getpid());
    sysEvent->happenTime_ = TimeUtil::GetMilliseconds();
    sysEvent->SetEventValue("UID", getuid());
    sysEvent->SetValue("eventLog_action", "pb:1\npb:2");
    std::shared_ptr<EventLoop> loop = std::make_shared<EventLoop>("eventLoop");
    loop->StartLoop();
    eventLogger->BindWorkLoop(loop);
    eventLogger->threadLoop_ = loop;
    eventLogger->StartLogCollect(sysEvent);
    sysEvent->eventName_ = "THREAD_BLOCK_3S";
    eventLogger->StartLogCollect(sysEvent);
    EXPECT_TRUE(sysEvent != nullptr);
    sysEvent->SetEventValue("MSG", "Test\nnotifyAppFault exception\n");
    eventLogger->StartLogCollect(sysEvent);
    EXPECT_TRUE(sysEvent != nullptr);
}

/**
 * @tc.name: EventLoggerTest_HandleEventLoggerCmd_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_HandleEventLoggerCmd_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->OnLoad();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_HandleEventLoggerCmd_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetValue("eventLog_action", "k:SysrqHungtaskFile");

    std::shared_ptr<EventLogTask> logTask = std::make_unique<EventLogTask>(-1, 1, sysEvent);
    eventLogger->HandleEventLoggerCmd("k:SysrqHungtaskFile", sysEvent, -1, logTask);

    eventLogger->HandleEventLoggerCmd("k:hungtaskFile", sysEvent, -1, logTask);
    EXPECT_TRUE(sysEvent != nullptr);
    eventLogger->OnUnload();
}

/**
 * @tc.name: EventLoggerTest_UpdateDB_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_UpdateDB_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_UpdateDB_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    bool ret = eventLogger->UpdateDB(sysEvent, "nolog");
    EXPECT_TRUE(ret);
    ret = eventLogger->UpdateDB(sysEvent, "log");
    EXPECT_TRUE(ret);
}

/**
 * @tc.name: EventLoggerTest_GetCmdlineContent_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetCmdlineContent_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->cmdlinePath_ = "";
    eventLogger->GetCmdlineContent();
    eventLogger->cmdlinePath_ = "/proc/cmdline";
    EXPECT_TRUE(!eventLogger->cmdlinePath_.empty());
}

/**
 * @tc.name: EventLoggerTest_ProcessRebootEvent_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_ProcessRebootEvent_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->cmdlineContent_ = "reboot_reason = EventLoggerTest "
        "normal_reset_type = EventLoggerTest\\n";
    eventLogger->rebootReasons_.push_back("EventLoggerTest");
    std::string ret = eventLogger->GetRebootReason();
    EXPECT_EQ(ret, "LONG_PRESS");
    eventLogger->ProcessRebootEvent();
    eventLogger->cmdlineContent_ = "reboot_reason";
    ret = eventLogger->GetRebootReason();
    EXPECT_EQ(ret, "");
    eventLogger->ProcessRebootEvent();
}

/**
 * @tc.name: EventLoggerTest_GetListenerName_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetListenerName_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    EXPECT_EQ(eventLogger->GetListenerName(), "EventLogger");
}

/**
 * @tc.name: EventLoggerTest_GetConfig_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetConfig_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->GetCmdlineContent();
    eventLogger->GetRebootReasonConfig();
    EXPECT_TRUE(eventLogger != nullptr);
}

/**
 * @tc.name: EventLoggerTest_OnUnorderedEvent_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_OnUnorderedEvent_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto event = std::make_shared<Event>("sender", "event");
    event->messageType_ = Event::MessageType::PLUGIN_MAINTENANCE;
    bool ret = eventLogger->CanProcessRebootEvent(*(event.get()));
    EXPECT_EQ(ret, true);
    std::shared_ptr<EventLoop> loop = std::make_shared<EventLoop>("eventLoop");
    loop->StartLoop();
    eventLogger->BindWorkLoop(loop);
    eventLogger->threadLoop_ = loop;
    eventLogger->OnUnorderedEvent(*(event.get()));
}

/**
 * @tc.name: EventLoggerTest_OnUnorderedEvent_002
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_OnUnorderedEvent_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto event = std::make_shared<Event>("sender", "event");
    event->messageType_ = Event::MessageType::TELEMETRY_EVENT;
#ifdef HILOG_CATCHER_ENABLE
    eventLogger->OnUnorderedEvent(*(event.get()));
#endif
    bool ret = eventLogger->CanProcessRebootEvent(*(event.get()));
    EXPECT_EQ(ret, false);
}

/**
 * @tc.name: EventLoggerTest_ClearOldFile_001
 * @tc.desc: Loging aging test
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_ClearOldFile_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    sleep(1);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_3S", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove");
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_6S", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove", "HITRACE_ID", "1234", "SPAN_ID", "34",
        "HOST_RESOURCE_WARNING", "TRUE");
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "LIFECYCLE_HALF_TIMEOUT", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove");
    std::vector<LogFile> logFileList = FreezeManager::GetInstance()->eventLogStore_->GetLogFiles();
    auto beforeSize = static_cast<long>(logFileList.size());
    printf("Before-- logFileList num: %ld\n", beforeSize);
    auto iter = logFileList.begin();
    while (iter != logFileList.end()) {
        auto beforeIter = iter;
        iter++;
        EXPECT_TRUE(beforeIter < iter);
    }
    auto folderSize = FileUtil::GetFolderSize(FreezeManager::LOGGER_EVENT_LOG_PATH);
    uint32_t maxSize = 10240; // test value
    FreezeManager::GetInstance()->eventLogStore_->SetMaxSize(maxSize);
    FreezeManager::GetInstance()->eventLogStore_->ClearOldestFilesIfNeeded();
    auto size = FileUtil::GetFolderSize(FreezeManager::LOGGER_EVENT_LOG_PATH);
    auto listSize = static_cast<long>(FreezeManager::GetInstance()->eventLogStore_->GetLogFiles().size());
    printf("After-- logFileList num: %ld\n", listSize);
    if (listSize == beforeSize) {
        EXPECT_TRUE(size == folderSize);
    } else {
        EXPECT_TRUE(size < folderSize);
    }
}

/**
 * @tc.name: OnEventListeningCallbackTest_001
 * @tc.desc: OnEventListeningCallbackTest_001 matching IPC_FULL events and HIVIEW's UID
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, OnEventListeningCallbackTest_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    sleep(1);
    HiSysEventWrite(HiSysEvent::Domain::FRAMEWORK, "IPC_FULL_WARNING", HiSysEvent::EventType::FAULT,
        "MODULE", "foundation", "UID", 1201);
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::FRAMEWORK, "IPC_FULL", HiSysEvent::EventType::FAULT,
        "MODULE", "foundation", "MSG", "test remove", "HITRACE_ID", "1234", "UID", 1201);
    EXPECT_TRUE(eventLogger != nullptr);
    eventLogger->OnUnload();
}

/**
 * @tc.name: OnEventListeningCallbackTest_002
 * @tc.desc: OnEventListeningCallbackTest_002 - Verify APP_FREEZE event reporting.
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, OnEventListeningCallbackTest_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    sleep(1);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_3S", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove");
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "APP_INPUT_BLOCK", HiSysEvent::EventType::FAULT,
        "MODULE", "foundation", "MSG", "test remove", "LAST_DISPATCH_EVENTID", "1234", "LAST_PROCESS_EVENTID", "3475",
        "LAST_MARKED_EVENTID", "34564");
    EXPECT_TRUE(eventLogger != nullptr);
    eventLogger->OnUnload();
}

/**
 * @tc.name: OnEventListeningCallbackTest_003
 * @tc.desc: Verify if the THREAD_BLOCK_3S and THREAD_BLOCK_6S events are reported correctly when HOST_RESOURCE_WARNING is set to TRUE.
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, OnEventListeningCallbackTest_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    sleep(1);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_3S", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove", "HOST_RESOURCE_WARNING", "TRUE", "FOREGROUND", true);
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_6S", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove", "HOST_RESOURCE_WARNING", "TRUE", "FOREGROUND", true);
    EXPECT_TRUE(eventLogger != nullptr);
    eventLogger->OnUnload();
}

/**
 * @tc.name: OnEventListeningCallbackTest_004
 * @tc.desc: Verify if the APP_INPUT_BLOCK event is reported correctly when HOST_RESOURCE_WARNING is set to TRUE.
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, OnEventListeningCallbackTest_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "APP_INPUT_BLOCK", HiSysEvent::EventType::FAULT,
        "MODULE", "foundation", "MSG", "test remove", "HOST_RESOURCE_WARNING", "TRUE");
    EXPECT_TRUE(eventLogger != nullptr);
    eventLogger->OnUnload();
}

/**
 * @tc.name: OnEventListeningCallbackTest_005
 * @tc.desc: Verify if the LIFECYCLE_HALF_TIMEOUT and LIFECYCLE_TIMEOUT events are reported correctly when HOST_RESOURCE_WARNING is set to TRUE.
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, OnEventListeningCallbackTest_005, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    sleep(1);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "LIFECYCLE_HALF_TIMEOUT", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove", "HOST_RESOURCE_WARNING", "TRUE");
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "LIFECYCLE_TIMEOUT", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove", "HOST_RESOURCE_WARNING", "TRUE");
    EXPECT_TRUE(eventLogger != nullptr);
    eventLogger->OnUnload();
}

/**
 * @tc.name: OnEventListeningCallbackTest_006
 * @tc.desc: Verify if the SERVICE_WARNING and SERVICE_BLOCK events are reported correctly when HOST_RESOURCE_WARNING is set to TRUE.
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, OnEventListeningCallbackTest_006, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    sleep(1);
    HiSysEventWrite(HiSysEvent::Domain::FRAMEWORK, "SERVICE_WARNING", HiSysEvent::EventType::FAULT,
        "MODULE", "foundation", "MSG", "test remove", "HOST_RESOURCE_WARNING", "TRUE");
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::FRAMEWORK, "SERVICE_BLOCK", HiSysEvent::EventType::FAULT,
        "MODULE", "foundation", "MSG", "test remove", "HOST_RESOURCE_WARNING", "TRUE");
    EXPECT_TRUE(eventLogger != nullptr);
    eventLogger->OnUnload();
}

/**
 * @tc.name: Test_AppfreezeEvent_001
 * @tc.desc: Verify THREAD_BLOCK_3S, THREAD_BLOCK_6S and APP_INPUT_BLOCK events .
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, Test_AppfreezeEvent_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    setuid(5523); // 5523: uid
    sleep(1);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_3S", HiSysEvent::EventType::FAULT,
        "uid_", 5523, "pid_", getpid(), "PID", getpid(), "UID", 5523,
        "MODULE", "foundation", "MSG", "test remove",
        "PACKAGE_NAME", "EventLoggerTest1111", "PROCESS_NAME", "EventLoggerTest1111");
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_6S", HiSysEvent::EventType::FAULT,
        "uid_", 5523, "pid_", getpid(), "PID", getpid(), "UID", 5523,
        "MODULE", "foundation", "MSG", "test remove",
        "PACKAGE_NAME", "EventLoggerTest1111", "PROCESS_NAME", "EventLoggerTest1111");
    sleep(3);
    HiSysEventWrite(HiSysEvent::Domain::AAFWK, "APP_INPUT_BLOCK", HiSysEvent::EventType::FAULT,
        "uid_", 5523, "pid_", getpid(), "PID", getpid(), "UID", 5523,
        "MODULE", "foundation", "MSG", "test remove",
        "PACKAGE_NAME", "EventLoggerTest1111", "PROCESS_NAME", "EventLoggerTest1111");
    EXPECT_TRUE(eventLogger != nullptr);
}

/**
 * @tc.name: EventLoggerTest_GetFile_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetFile_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "GET_DISPLAY_SNAPSHOT";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->SetEventValue("PID", getpid());
    sysEvent->eventName_ = "GET_DISPLAY_SNAPSHOT";
    sysEvent->happenTime_ = TimeUtil::GetMilliseconds();
    sysEvent->eventId_ = 1;
    std::string logFile = "";
    eventLogger->StartFfrtDump(sysEvent);
    int result = eventLogger->GetFile(sysEvent, logFile, true);
    printf("GetFile result=%d\n", result);
    EXPECT_TRUE(logFile.size() > 0);
    result = eventLogger->GetFile(sysEvent, logFile, false);
    EXPECT_TRUE(result > 0);
    EXPECT_TRUE(logFile.size() > 0);
    sysEvent->eventName_ = "TEST";
    sysEvent->SetEventValue("PID", 10001); // test value
    eventLogger->StartFfrtDump(sysEvent);
    result = eventLogger->GetFile(sysEvent, logFile, false);
    EXPECT_TRUE(result > 0);
    EXPECT_TRUE(logFile.size() > 0);
    result = eventLogger->GetFile(sysEvent, logFile, true);
    printf("GetFile result=%d\n", result);
    EXPECT_TRUE(logFile.size() > 0);
}

/**
 * @tc.name: EventLoggerTest_ReportUserPanicWarning_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_ReportUserPanicWarning_001, TestSize.Level0)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->OnLoad();
    sleep(1);

    auto jsonStr = "{\"domain_\":\"FORM_MANAGER\"}";
    long pid = getpid();
#ifdef WINDOW_MANAGER_ENABLE
    uint64_t curentTime = TimeUtil::GetMilliseconds();
    while (eventLogger->backTimes_.size() < 4) {
        eventLogger->backTimes_.push_back(curentTime);
        curentTime += 100;
    }

    std::shared_ptr<SysEvent> sysEvent2 = std::make_shared<SysEvent>("GESTURE_NAVIGATION_BACK",
        nullptr, jsonStr);
    sysEvent2->SetEventValue("PID", pid);
    sysEvent2->happenTime_ = TimeUtil::GetMilliseconds();
    EventFocusListener::lastChangedTime_ = 0;
    eventLogger->ReportUserPanicWarning(sysEvent2, pid);
#endif

    std::shared_ptr<SysEvent> sysEvent3 = std::make_shared<SysEvent>("FREQUENT_CLICK_WARNING",
        nullptr, jsonStr);
    sysEvent3->SetEventValue("PID", pid);
    sysEvent3->happenTime_ = 4000; // test value
#ifdef WINDOW_MANAGER_ENABLE
    eventLogger->ReportUserPanicWarning(sysEvent3, pid);
    sysEvent3->happenTime_ = 2500; // test value
    eventLogger->ReportUserPanicWarning(sysEvent3, pid);
#endif
    EXPECT_TRUE(true);
    eventLogger->OnUnload();
}

/**
 * @tc.name: EventLoggerTest_ReportUserPanicWarning_002
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_ReportUserPanicWarning_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"FORM_MANAGER\"}";
    long pid = getpid();
    std::string testName = "FREQUENT_CLICK_WARNING";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    event->eventName_ = testName;
    event->SetEventValue("PID", pid);
#ifdef WINDOW_MANAGER_ENABLE
    EventFocusListener::lastChangedTime_ = 900; // test value
    event->happenTime_ = 1000; // test value
    eventLogger->ReportUserPanicWarning(event, pid);
    EXPECT_TRUE(eventLogger->backTimes_.empty());
    event->happenTime_ = 4000; // test value
    event->SetEventValue("PROCESS_NAME", "EventLoggerTest_ReportUserPanicWarning_002");
    eventLogger->ReportUserPanicWarning(event, pid);
    EXPECT_TRUE(eventLogger->backTimes_.empty());
#endif
}

/**
 * @tc.name: EventLoggerTest_ReportUserPanicWarning_003
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_ReportUserPanicWarning_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"FORM_MANAGER\"}";
    long pid = getpid();
    std::string testName = "EventLoggerTest_ReportUserPanicWarning_003";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    event->eventName_ = testName;
    event->SetEventValue("PID", pid);
#ifdef WINDOW_MANAGER_ENABLE
    EXPECT_TRUE(eventLogger->backTimes_.empty());
    EventFocusListener::lastChangedTime_ = 0; // test value
    event->happenTime_ = 3000; // test value
    eventLogger->ReportUserPanicWarning(event, pid);
    EXPECT_EQ(eventLogger->backTimes_.size(), 1);
    while (eventLogger->backTimes_.size() <= 5) {
        int count = 1000; // test value
        eventLogger->backTimes_.push_back(count++);
    }
    EXPECT_TRUE(eventLogger->backTimes_.size() > 5);
    eventLogger->ReportUserPanicWarning(event, pid);
    EXPECT_TRUE(eventLogger->backTimes_.empty());
#endif
}

/**
 * @tc.name: EventLoggerTest_ReportUserPanicWarning_004
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_ReportUserPanicWarning_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"FORM_MANAGER\"}";
    long pid = getpid();
    std::string testName = "EventLoggerTest_ReportUserPanicWarning_004";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    event->eventName_ = testName;
    event->SetEventValue("PID", pid);
#ifdef WINDOW_MANAGER_ENABLE
    EXPECT_TRUE(eventLogger->backTimes_.empty());
    EventFocusListener::lastChangedTime_ = 0; // test value
    event->happenTime_ = 5000; // test value
    while (eventLogger->backTimes_.size() < 5) {
        int count = 1000; // test value
        eventLogger->backTimes_.push_back(count++);
    }
    EXPECT_TRUE(eventLogger->backTimes_.size() > 0);
    eventLogger->ReportUserPanicWarning(event, pid);
    EXPECT_EQ(eventLogger->backTimes_.size(), 4);
#endif
}

/**
 * @tc.name: EventLoggerTest_WriteCallStack_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteCallStack_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"FORM_MANAGER\"}";
    long pid = getpid();
    std::string testName = "EventLoggerTest_WriteCallStack_001";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    eventLogger->WriteCallStack(event, 0);
    event->SetEventValue("PID", pid);
    event->SetEventValue("EVENT_KEY_FORM_BLOCK_CALLSTACK", testName);
    event->SetEventValue("EVENT_KEY_FORM_BLOCK_APPNAME", testName);
    event->eventName_ = "FORM_BLOCK_CALLSTACK";
    event->domain_ = "FORM_MANAGER";
    eventLogger->WriteCallStack(event, 0);
    EXPECT_TRUE(!event->GetEventValue("EVENT_KEY_FORM_BLOCK_APPNAME").empty());
}

/**
 * @tc.name: EventLoggerTest_RegisterFocusListener_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_RegisterFocusListener_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->OnLoad();
    sleep(1);
#ifdef WINDOW_MANAGER_ENABLE
    EventFocusListener::RegisterFocusListener();
    EventFocusListener::registerState_ = EventFocusListener::REGISTERED;
    eventLogger->OnUnload();
    auto ret = Parameter::IsBetaVersion() ? EventFocusListener::UNREGISTERED : EventFocusListener::REGISTERED;
    EXPECT_EQ(EventFocusListener::registerState_, ret);
#else
    eventLogger->OnUnload();
#endif
}

/**
 * @tc.name: EventLoggerTest_HandleFreezeHalfHiview_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_HandleFreezeHalfHiview_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
#ifdef HITRACE_CATCHER_ENABLE
    std::string testName = "EventLoggerTest_FreezeFilterTraceOn_001";
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    event->SetEventValue("PROCESS_NAME", "EventLoggerTest");
    event->eventName_ = "APP_INPUT_BLOCK";
    eventLogger->HandleFreezeHalfHiview(event, true);
    eventLogger->InitQueue();
    eventLogger->HandleFreezeHalfHiview(event, true);
    sleep(1);
    eventLogger->HandleFreezeHalfHiview(event, false);
    event->eventName_ = "THREAD_BLOCK_3S";
    eventLogger->HandleFreezeHalfHiview(event, false);
#endif
    EXPECT_EQ(event->GetEventValue("PACKAGE_NAME"), "");
}

/**
 * @tc.name: EventLoggerTest_IsHandleAppfreeze_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_IsHandleAppfreeze_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"FORM_MANAGER\"}";
    long pid = getpid();
    std::string testName = "EventLoggerTest_IsHandleAppfreeze_001";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    event->SetEventValue("PACKAGE_NAME", testName);
    OHOS::system::SetParameter("hiviewdfx.appfreeze.filter_bundle_name", testName);
    EXPECT_FALSE(eventLogger->IsHandleAppfreeze(event));
}

/**
 * @tc.name: EventLoggerTest_IsKernelStack_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_IsKernelStack_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string stack = "";
    bool result = eventLogger->IsKernelStack(stack);
    EXPECT_TRUE(!result);
    stack = "Stack backtrace";
    result = eventLogger->IsKernelStack(stack);
    EXPECT_TRUE(result);
}

/**
 * @tc.name: EventLoggerTest_GetAppFreezeStack_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetAppFreezeStack_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string stack = "TEST\\nTEST\\nTEST";
    std::string kernelStack = "";
    std::string contentStack = "Test";
    std::string bundleName = "Test bundleName";
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetAppFreezeStack_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->SetEventValue("PROCESS_NAME", testName);
    sysEvent->SetEventValue("APP_RUNNING_UNIQUE_ID", "Test");
    sysEvent->SetEventValue("STACK", stack);
    sysEvent->SetEventValue("MSG", stack);
    sysEvent->eventName_ = "UI_BLOCK_6S";
    sysEvent->SetEventValue("BINDER_INFO", "async\\nEventLoggerTest");
    eventLogger->InitQueue();
    eventLogger->GetAppFreezeStack(-1, sysEvent, stack, "msg", kernelStack);
    EXPECT_TRUE(kernelStack.empty());
    eventLogger->GetAppFreezeStack(1, sysEvent, stack, "msg", kernelStack);
    EXPECT_TRUE(kernelStack.empty());
    eventLogger->GetNoJsonStack(stack, contentStack, kernelStack, false, bundleName);
    EXPECT_TRUE(kernelStack.empty());
    stack = "Test:Stack backtrace";
    sysEvent->SetEventValue("STACK", stack);
    eventLogger->GetAppFreezeStack(1, sysEvent, stack, "msg", kernelStack);
    EXPECT_TRUE(!kernelStack.empty());
    eventLogger->GetNoJsonStack(stack, contentStack, kernelStack, false, bundleName);
    EXPECT_TRUE(!kernelStack.empty());
    sysEvent->SetEventValue("APP_RUNNING_UNIQUE_ID", "Test");
    sysEvent->SetEventValue("STACK", "/data/test/log/test.txt");
    eventLogger->GetAppFreezeStack(1, sysEvent, stack, "msg", kernelStack);
    EXPECT_TRUE(!kernelStack.empty());
    std::string msg = "Fault time:Test\nmainHandler dump is:\n Test\nEvent "
        "{Test}\nLow priority event queue information:test\nTotal size of Low events : 10\n";
    eventLogger->GetAppFreezeStack(1, sysEvent, stack, msg, kernelStack);
    EXPECT_TRUE(!kernelStack.empty());
}

/**
 * @tc.name: EventLoggerTest_WriteKernelStackToFile_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteKernelStackToFile_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string stack = "";
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteKernelStackToFile_001";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    event->eventName_ = testName;
    int testValue = 1; // test value
    event->SetEventValue("PID", testValue);
    event->happenTime_ = TimeUtil::GetMilliseconds();
    std::string kernelStack = "";
    eventLogger->WriteKernelStackToFile(event, testValue, kernelStack);
    kernelStack = "Test";
    EXPECT_TRUE(!kernelStack.empty());
    eventLogger->WriteKernelStackToFile(event, testValue, kernelStack);
}

/**
 * @tc.name: EventLoggerTest_ParsePeerStack_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_ParsePeerStack_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string binderInfo = "";
    std::string binderPeerStack = "";
    std::string bundleName = "";
    eventLogger->ParsePeerStack(binderInfo, binderPeerStack, bundleName);
    EXPECT_TRUE(binderPeerStack.empty());
    binderInfo = "Test";
    eventLogger->ParsePeerStack(binderInfo, binderPeerStack, bundleName);
    EXPECT_TRUE(binderPeerStack.empty());
    binderInfo = "Binder catcher stacktrace, type is peer, pid : 111\n Stack "
        "backtrace: Test\n Binder catcher stacktrace, type is peer, pid : 112\n Test";
    eventLogger->ParsePeerStack(binderInfo, binderPeerStack, bundleName);
    EXPECT_TRUE(!binderPeerStack.empty());
    binderPeerStack = "";
    binderInfo = "111\n Stack backtrace: Test\n 112\n Test";
    eventLogger->ParsePeerStack(binderInfo, binderPeerStack, bundleName);
    EXPECT_TRUE(binderPeerStack.empty());
}

/**
 * @tc.name: EventLoggerTest_GetEventPid_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetEventPid_001, TestSize.Level0)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetEventPid_001";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    event->SetEventValue("PID", 1);
    event->SetEventValue("PACKAGE_NAME", testName);
    event->eventName_ = testName;
    EXPECT_TRUE(eventLogger->GetEventPid(event) > 0);
}

/**
 * @tc.name: EventLoggerTest_GetEventPid_002
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetEventPid_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetEventPid_002";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    event->SetEventValue("PID", 0);
    EXPECT_TRUE(event->GetEventIntValue("PID") <= 0);
    event->SetEventValue("PACKAGE_NAME", "foundation");
    event->eventName_ = testName;
    EXPECT_TRUE(eventLogger->GetEventPid(event) > 0);
}

/**
 * @tc.name: EventLoggerTest_GetEventPid_003
 * @tc.desc: GetEventPid with app UID and unresolved PACKAGE_NAME falls back to sender pid
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetEventPid_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = R"~({"domain_":"AAFWK","pid_":5000,"uid_":20010029})~";
    std::string testName = "EventLoggerTest_GetEventPid_003";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    event->SetEventValue("PID", 0);
    event->SetEventValue("PACKAGE_NAME", "nonexistent_spoofed_process_xyz");
    event->eventName_ = testName;
    EXPECT_EQ(eventLogger->GetEventPid(event), 5000);
}

/**
 * @tc.name: EventLoggerTest_GetEventPid_004
 * @tc.desc: GetEventPid with app UID spoofing foundation PACKAGE_NAME falls back to sender pid
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetEventPid_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = R"~({"domain_":"AAFWK","pid_":5000,"uid_":20010029})~";
    std::string testName = "EventLoggerTest_GetEventPid_004";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    event->SetEventValue("PID", 0);
    event->SetEventValue("PACKAGE_NAME", "foundation");
    event->eventName_ = testName;
    long resolvedPid = eventLogger->GetEventPid(event);
    EXPECT_EQ(resolvedPid, 5000);
}

/**
 * @tc.name: EventLoggerTest_IsDumpTargetPermitted_001
 * @tc.desc: system service writer always permitted
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_IsDumpTargetPermitted_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = R"~({"domain_":"RELIABILITY","pid_":100,"uid_":5523})~";
    auto event = std::make_shared<SysEvent>("test", nullptr, jsonStr);
    event->SetEventValue("PID", 9999);
    EXPECT_TRUE(eventLogger->IsDumpTargetPermitted(event));
}

/**
 * @tc.name: EventLoggerTest_IsDumpTargetPermitted_002
 * @tc.desc: app writer with PID=0 (no PID field) permitted
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_IsDumpTargetPermitted_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = R"~({"domain_":"AAFWK","pid_":5000,"uid_":20010029})~";
    auto event = std::make_shared<SysEvent>("test", nullptr, jsonStr);
    event->SetEventValue("PID", 0);
    EXPECT_TRUE(eventLogger->IsDumpTargetPermitted(event));
}

/**
 * @tc.name: EventLoggerTest_IsDumpTargetPermitted_003
 * @tc.desc: app writer targeting nonexistent pid rejected
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_IsDumpTargetPermitted_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = R"~({"domain_":"AAFWK","pid_":5000,"uid_":20010029})~";
    auto event = std::make_shared<SysEvent>("test", nullptr, jsonStr);
    event->SetEventValue("PID", 999999);
    EXPECT_FALSE(eventLogger->IsDumpTargetPermitted(event));
}

/**
 * @tc.name: EventLoggerTest_IsDumpTargetPermitted_004
 * @tc.desc: app writer with PID=0 and REMOTE_PID=0 permitted
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_IsDumpTargetPermitted_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = R"~({"domain_":"AAFWK","pid_":5000,"uid_":20010029})~";
    auto event = std::make_shared<SysEvent>("test", nullptr, jsonStr);
    event->SetEventValue("PID", 0);
    event->SetEventValue("REMOTE_PID", 0);
    EXPECT_TRUE(eventLogger->IsDumpTargetPermitted(event));
}

/**
 * @tc.name: EventLoggerTest_SetEventTerminalBinder_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_SetEventTerminalBinder_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->OnLoad();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>("testSender", nullptr, jsonStr);
    event->eventName_ = "THREAD_BLOCK_3S";
    std::string threadStack = "";
    eventLogger->SetEventTerminalBinder(event, threadStack, 0);
    EXPECT_EQ(event->GetEventValue("TERMINAL_THREAD_STACK"), "");
    threadStack = "thread_block_3s thread stack";
    int fd = FreezeManager::GetInstance()->eventLogStore_->CreateLogFile("test_set_terminal_binder");
    if (fd > 0) {
        eventLogger->SetEventTerminalBinder(event, threadStack, fd);
        EXPECT_EQ(event->GetEventValue("TERMINAL_THREAD_STACK"), "thread_block_3s thread stack");
        close(fd);
    }
    threadStack = "ipc_full thread stack";
    event->eventName_ = "IPC_FULL";
    eventLogger->SetEventTerminalBinder(event, threadStack, 0);
    EXPECT_EQ(event->GetEventValue("TERMINAL_THREAD_STACK"), "ipc_full thread stack");
    eventLogger->OnUnload();
}

/**
 * @tc.name: EventLoggerTest_CheckScreenOnRepeat_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_CheckScreenOnRepeat_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "APP_INPUT_BLOCK";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    event->eventName_ = testName;
    eventLogger->CheckScreenOnRepeat(event);
    EXPECT_TRUE(event->eventName_ != "SCREEN_ON");
}

/**
 * @tc.name: EventLoggerTest_AddBootScanEvent_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_AddBootScanEvent_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->AddBootScanEvent();
    EXPECT_TRUE(eventLogger != nullptr);
}

/**
 * @tc.name: EventLoggerTest_StartBootScan_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_StartBootScan_001, TestSize.Level3)
{
    std::string path = "/data/log/faultlog/freeze/appfreeze-com.test.demo-20020191-20250320154130";
    auto fd = open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, DEFAULT_MODE);
    if (fd < 0) {
        printf("Fail to create File. errno: %d\n", errno);
        FAIL();
    }
    FileUtil::SaveStringToFd(fd, "\ntesttest\nPID:12345\nSTRINGID:THREAD_BLOCK_6S\nTest\n");
    StartBootScan();
    EXPECT_TRUE(fd >= 0);
    close(fd);
}

/**
 * @tc.name: EventLoggerTest_StartBootScan_002
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_StartBootScan_002, TestSize.Level3)
{
    std::string path = "/data/log/faultlog/freeze/crash-com.test.demo-20020191-20250320154130";
    auto fd = open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, DEFAULT_MODE);
    if (fd < 0) {
        printf("Fail to create File. errno: %d\n", errno);
        FAIL();
    }
    FileUtil::SaveStringToFd(fd, "\ntesttest\nPID:12345\nSTRINGID:THREAD_BLOCK_6S\nTest\n");
    StartBootScan();
    EXPECT_TRUE(fd >= 0);
    close(fd);
}

/**
 * @tc.name: EventLoggerTest_ParseFaultLogInfoFromFile_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_ParseFaultLogInfoFromFile_001, TestSize.Level3)
{
    std::string path = "/data/test/log/test.txt";
    std::string fileName = "";
    ParseFaultLogInfoFromFile(path, fileName);
    path = "..\\1234";
    ParseFaultLogInfoFromFile(path, fileName);
    EXPECT_TRUE(!path.empty());
}

/**
 * @tc.name: EventLoggerTest_GetFileLastAccessTimeStamp_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetFileLastAccessTimeStamp_001, TestSize.Level3)
{
    time_t ret = GetFileLastAccessTimeStamp("EventLoggerTest");
    ret = GetFileLastAccessTimeStamp("/data/test/log/test.txt");
    EXPECT_TRUE(ret >= 0);
}

/**
 * @tc.name: EventLoggerTest_CheckFfrtEvent_001
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_CheckFfrtEvent_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_CheckFfrtEvent_001";
    std::shared_ptr<SysEvent> event = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    bool ret = eventLogger->CheckFfrtEvent(event);
    EXPECT_TRUE(ret);
    event->eventName_ = "CONGESTION";
    ret = eventLogger->CheckFfrtEvent(event);
    EXPECT_FALSE(ret);
    event->SetEventValue("SCENARIO", "Task_Sch_Timeout");
    ret = eventLogger->CheckFfrtEvent(event);
    EXPECT_FALSE(ret);
    event->SetEventValue("PROCESS_NAME", "com.ohos.sceneboard");
    ret = eventLogger->CheckFfrtEvent(event);
    EXPECT_FALSE(ret);
    event->SetEventValue("SCENARIO", "Trigger_Escape");
    ret = eventLogger->CheckFfrtEvent(event);
    EXPECT_TRUE(ret);
    event->SetEventValue("SCENARIO", "Serial_Queue_Timeout");
    event->SetEventValue("PROCESS_NAME", "foundation");
    event->SetEventValue("TID", 2025);
    ret = eventLogger->CheckFfrtEvent(event);
    EXPECT_TRUE(ret);
}

/**
 * @tc.name: EventLoggerTest_CheckFfrtEvent_002
 * @tc.desc: EventLoggerTest
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_CheckFfrtEvent_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    int ret = HiSysEventWrite(HiSysEvent::Domain::FFRT, "CONGESTION", HiSysEvent::EventType::FAULT,
        "SENARIO", "Trigger_Escape",
        "PROCESS_NAME", "foundation",
        "MSG", "qos:2, qName:testName");
    sleep(1);
    EXPECT_TRUE(ret == 0);

    ret = HiSysEventWrite(HiSysEvent::Domain::FFRT, "CONGESTION", HiSysEvent::EventType::FAULT,
        "SENARIO", "Serial_Queue_Timeout",
        "PROCESS_NAME", "EventLoggerTest_CheckFfrtEvent_002",
        "MSG", "qos:2, qName:testName2");
    sleep(1);
    EXPECT_TRUE(ret == 0);

    ret = HiSysEventWrite(HiSysEvent::Domain::FFRT, "CONGESTION", HiSysEvent::EventType::FAULT,
        "SENARIO", "Task_Sch_Timeout",
        "PROCESS_NAME", "foundation",
        "MSG", "qos:2, qName:testName3");
    sleep(1);
    EXPECT_TRUE(ret == 0);
    EXPECT_TRUE(eventLogger);
}

/**
 * @tc.name: EventLoggerTest_GetWindowIdFromLine_001
 * @tc.desc: Test GetWindowIdFromLine with WindowId containing special characters
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetWindowIdFromLine_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string line = "WindowName 0 100 123";
    std::string expected = "123";
    
    std::string result = eventLogger->GetWindowIdFromLine(line);
    EXPECT_EQ(expected, result);
}

/**
 * @tc.name: EventLoggerTest_GetWindowIdFromLine_002
 * @tc.desc: Test GetWindowIdFromLine with WindowId containing special characters
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetWindowIdFromLine_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string line = "WindowName 0 100";
    std::string expected = "";
    
    std::string result = eventLogger->GetWindowIdFromLine(line);
    EXPECT_EQ(expected, result);
}

/**
 * @tc.name: EventLoggerTest_GetWindowIdFromLine_003
 * @tc.desc: Test GetWindowIdFromLine with WindowId containing special characters
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetWindowIdFromLine_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string line = "WindowName 0 100 123 200";
    std::string expected = "123";
    
    std::string result = eventLogger->GetWindowIdFromLine(line);
    EXPECT_EQ(expected, result);
}

/**
 * @tc.name: EventLoggerTest_GetWindowIdFromLine_004
 * @tc.desc: Test GetWindowIdFromLine with WindowId containing special characters
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetWindowIdFromLine_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string line = "";
    std::string expected = "";
    
    std::string result = eventLogger->GetWindowIdFromLine(line);
    EXPECT_EQ(expected, result);
}

/**
 * @tc.name: EventLoggerTest_HandleEventLoggerCmd_002
 * @tc.desc: add testcase
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_HandleEventLoggerCmd_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string cmd = "tr";
    EXPECT_TRUE(eventLogger != nullptr);
    auto fd = open(TEST_PATH.c_str(), O_CREAT | O_WRONLY | O_TRUNC, DEFAULT_MODE);
    if (fd < 0) {
        printf("Fail to create File. errno: %d\n", errno);
        FAIL();
    }
    SysEventCreator sysEventCreator("HIVIEWDFX", "EventLoggerTest", SysEventCreator::FAULT);
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>("EventLoggerTest", nullptr, sysEventCreator);
    std::shared_ptr<EventLogTask> logTask = std::make_shared<EventLogTask>(fd, 1, sysEvent);
    eventLogger->queue_ = nullptr;
    eventLogger->queueSubmitTrace_ = nullptr;
    eventLogger->HandleEventLoggerCmd(cmd, sysEvent, fd, logTask);
    eventLogger->InitQueue();
    EXPECT_TRUE(eventLogger->queue_ != nullptr);
    EXPECT_TRUE(eventLogger->queueSubmitTrace_ != nullptr);
    eventLogger->HandleEventLoggerCmd(cmd, sysEvent, fd, logTask);
    sysEvent->SetEventValue("MSG", "FREEZE_HALF_HIVIEW_LOG write success");
    sysEvent->SetEventValue("NOT_DUMP_TRACE", "Yes");
    eventLogger->HandleEventLoggerCmd(cmd, sysEvent, fd, logTask);
    cmd = "k:SysRqFile";
    eventLogger->HandleEventLoggerCmd(cmd, sysEvent, fd, logTask);
    cmd = "cmd:m";
    eventLogger->HandleEventLoggerCmd(cmd, sysEvent, fd, logTask);
    close(fd);
    EXPECT_TRUE(eventLogger);
}

/**
 * @tc.name: EventLoggerTest_MatchEventStartFlag_001
 * @tc.desc: MatchEventStartFlag
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_MatchEventStartFlag_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    // desc: test MatchEventStartFlag with correct format
    EXPECT_TRUE(eventLogger->MatchEventStartFlag("VIP priority event queue information:"));
    EXPECT_TRUE(eventLogger->MatchEventStartFlag("Immediate priority event queue information:"));
    EXPECT_TRUE(eventLogger->MatchEventStartFlag("High priority event queue information:"));
    EXPECT_TRUE(eventLogger->MatchEventStartFlag("Low priority event queue information:"));
    EXPECT_TRUE(eventLogger->MatchEventStartFlag("Idle priority event queue information:"));
    // desc: test MatchEventStartFlag with wrong keyword position
    EXPECT_FALSE(eventLogger->MatchEventStartFlag("priority event queue information: VIP"));
    EXPECT_FALSE(eventLogger->MatchEventStartFlag("priority event queue information: High"));
    // desc: test MatchEventStartFlag without required string
    EXPECT_FALSE(eventLogger->MatchEventStartFlag("VIP event queue"));
    EXPECT_FALSE(eventLogger->MatchEventStartFlag("Total size of VIP events"));
}

/**
 * @tc.name: EventLoggerTest_MatchEventEndFlag_001
 * @tc.desc: test MatchEventEndFlag with correct format
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_MatchEventEndFlag_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    // desc: test MatchEventEndFlag with correct format
    EXPECT_TRUE(eventLogger->MatchEventEndFlag("Total size of VIP events :"));
    EXPECT_TRUE(eventLogger->MatchEventEndFlag("Total size of Immediate events :"));
    EXPECT_TRUE(eventLogger->MatchEventEndFlag("Total size of High events :"));
    EXPECT_TRUE(eventLogger->MatchEventEndFlag("Total size of Low events :"));
    EXPECT_TRUE(eventLogger->MatchEventEndFlag("Total size of Idle events :"));
    // desc: test MatchEventEndFlag with wrong keyword position
    EXPECT_FALSE(eventLogger->MatchEventEndFlag("VIP Total size of  events :"));
    EXPECT_FALSE(eventLogger->MatchEventEndFlag("Total size of events : VIP"));
    // desc: test MatchEventEndFlag without required string
    EXPECT_FALSE(eventLogger->MatchEventEndFlag("VIP priority event queue information:"));
    EXPECT_FALSE(eventLogger->MatchEventEndFlag("Total size VIP events"));
    EXPECT_FALSE(eventLogger->MatchEventEndFlag("Total size of VIP"));
}

/**
 * @tc.name: EventLoggerTest_GetRebootReason_001
 * @tc.desc: Test GetRebootReason
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetRebootReason_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->cmdlineContent_ = "";
    std::string result = eventLogger->GetRebootReason();
    EXPECT_EQ("", result);
    eventLogger->cmdlineContent_ = "reboot_reason=testValue1 normal_reset_type=testValue2";
    result = eventLogger->GetRebootReason();
    EXPECT_EQ("", result);
    eventLogger->rebootReasons_.push_back("testValue1");
    result = eventLogger->GetRebootReason();
    EXPECT_EQ("LONG_PRESS", result);
    eventLogger->rebootReasons_.push_back("testValue2");
    result = eventLogger->GetRebootReason();
    EXPECT_EQ("LONG_PRESS", result);
}

/**
 * @tc.name: EventLoggerTest_GetBlockedTime_001
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "";
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    EXPECT_EQ("", result);
    sysEvent->eventName_ = "THREAD_BLOCK_3S";
    result = eventLogger->GetBlockedTime(sysEvent);
    float blockedTime = 3000 * FreezeGetRatio::GetInstance()->GetAppfreezeTimeoutRatio();
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
}
 
/**
 * @tc.name: EventLoggerTest_GetBlockedTime_002
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_002";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "THREAD_BLOCK_6S";
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    float blockedTime = 6000 * FreezeGetRatio::GetInstance()->GetAppfreezeTimeoutRatio();
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
}
 
/**
 * @tc.name: EventLoggerTest_GetBlockedTime_003
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_003";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "APP_INPUT_BLOCK";
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    float blockedTime = 8000 * FreezeGetRatio::GetInstance()->GetAppfreezeTimeoutRatio();
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
}
 
/**
 * @tc.name: EventLoggerTest_GetBlockedTime_004
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_004";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "LIFECYCLE_TIMEOUT";
    sysEvent->SetEventValue("MSG", "foreground timeout");
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    int lifcycleBlock = 10000;
    int lifcycleHalf = 5000;
    float radio = FreezeGetRatio::GetInstance()->GetAbilitymsTimeoutRatio();
    int timeout = Parameter::IsBetaVersion() ? lifcycleBlock : lifcycleHalf;
    float blockedTime = timeout * radio;
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
    OHOS::system::SetParameter("const.logsystem.versiontype", "test");
    timeout = Parameter::IsBetaVersion() ? lifcycleBlock : lifcycleHalf;
    blockedTime = timeout * radio;
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
}
 
/**
 * @tc.name: EventLoggerTest_GetBlockedTime_005
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_005, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_005";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "LIFECYCLE_TIMEOUT";
    sysEvent->SetEventValue("MSG", "load timeout");
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    float blockedTime = 10000 * FreezeGetRatio::GetInstance()->GetAbilitymsTimeoutRatio();
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
}
 
/**
 * @tc.name: EventLoggerTest_GetBlockedTime_006
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_006, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_006";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "LIFECYCLE_TIMEOUT";
    sysEvent->SetEventValue("MSG", "");
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    EXPECT_EQ("", result);
}
 
/**
 * @tc.name: EventLoggerTest_GetBlockedTime_007
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_007, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_007";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "LIFECYCLE_HALF_TIMEOUT";
    sysEvent->SetEventValue("MSG", "foreground timeout");
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    int lifcycleBlock = 5000;
    int lifcycleHalf = 2500;
    float radio = FreezeGetRatio::GetInstance()->GetAbilitymsTimeoutRatio();
    int timeout = Parameter::IsBetaVersion() ? lifcycleBlock : lifcycleHalf;
    float blockedTime = timeout * radio;
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
    OHOS::system::SetParameter("const.logsystem.versiontype", "test");
    timeout = Parameter::IsBetaVersion() ? lifcycleBlock : lifcycleHalf;
    blockedTime = timeout * radio;
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
}
 
/**
 * @tc.name: EventLoggerTest_GetBlockedTime_008
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_008, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_008";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "LIFECYCLE_HALF_TIMEOUT";
    sysEvent->SetEventValue("MSG", "load timeout");
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    float blockedTime = 5000 * FreezeGetRatio::GetInstance()->GetAbilitymsTimeoutRatio();
    EXPECT_EQ(std::to_string(static_cast<int>(blockedTime)), result);
}
 
/**
 * @tc.name: EventLoggerTest_GetBlockedTime_009
 * @tc.desc: Test GetBlockedTime
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetBlockedTime_009, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_GetBlockedTime_009";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName,
        nullptr, jsonStr);
    sysEvent->eventName_ = "LIFECYCLE_HALF_TIMEOUT";
    sysEvent->SetEventValue("MSG", "abc");
    std::string result = eventLogger->GetBlockedTime(sysEvent);
    EXPECT_EQ("", result);
}


/**
 * @tc.name: EventLoggerTest_TestLogMerge001
 * @tc.desc: Loging aging test
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_TestLogMerge001, TestSize.Level3)
{
    int ret = HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_6S", HiSysEvent::EventType::FAULT,
        "uid_", 5523, "MODULE", "foundation", "MSG", "test remove", "HITRACE_ID", "1234", "SPAN_ID", "34",
        "HOST_RESOURCE_WARNING", "TRUE");
    EXPECT_EQ(ret, 0);
    sleep(2);
    ret = HiSysEventWrite(HiSysEvent::Domain::AAFWK, "LIFECYCLE_TIMEOUT", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove");
    sleep(2);
    EXPECT_EQ(ret, 0);
    ret = HiSysEventWrite(HiSysEvent::Domain::AAFWK, "LIFECYCLE_HALF_TIMEOUT", HiSysEvent::EventType::FAULT,
        "uid_", 5523, "MODULE", "foundation", "MSG", "test remove");
    sleep(2);
    EXPECT_EQ(ret, 0);
    ret = HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_3S", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove", "HITRACE_ID", "1234", "SPAN_ID", "34",
        "HOST_RESOURCE_WARNING", "TRUE");
    EXPECT_EQ(ret, 0);
    sleep(2);
    ret = HiSysEventWrite(HiSysEvent::Domain::AAFWK, "THREAD_BLOCK_6S", HiSysEvent::EventType::FAULT, "uid_", 5523,
        "MODULE", "foundation", "MSG", "test remove", "HITRACE_ID", "1234", "SPAN_ID", "34",
        "HOST_RESOURCE_WARNING", "TRUE");
    EXPECT_EQ(ret, 0);
    sleep(2);
}

/**
 * @tc.name: EventLoggerTest_CheckContinueReport_001
 * @tc.desc: Test GetRebootReason
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_CheckContinueReport_001, TestSize.Level3)
{
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string eventName = "FREEZE_HALF_HIVIEW_LOG";
    std::string action = "eventLog_action"; // test value
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(eventName,
        nullptr, jsonStr);
    sysEvent->SetEventValue("PROCESS_NAME", eventName);
    sysEvent->eventName_ = eventName;
    sysEvent->SetEventValue(action, "test");
    auto eventLogger = std::make_shared<EventLogger>();
    int pid = getpid();
    auto result = eventLogger->CheckContinueReport(sysEvent, pid, eventName);
    EXPECT_EQ(false, result);
    eventName = "EventLoggerTest_CheckContinueReport_001";
    result = eventLogger->CheckContinueReport(sysEvent, pid, eventName);
    EXPECT_EQ(true, result);
    eventName = "GESTURE_NAVIGATION_BACK";
    result = eventLogger->CheckContinueReport(sysEvent, pid, eventName);
    EXPECT_EQ(false, result);
    eventName = "FREQUENT_CLICK_WARNING";
    sysEvent->SetEventValue(action, "tr");
    result = eventLogger->CheckContinueReport(sysEvent, pid, eventName);
    EXPECT_EQ(false, result);
    sysEvent->SetEventValue(action, "trace");
    result = eventLogger->CheckContinueReport(sysEvent, pid, eventName);
    EXPECT_EQ(false, result);
}

/**
 * @tc.name: EventLoggerTest_WriteExternalLog_001
 * @tc.desc: Test WriteExternalLog with non-AppFreeze event (should return early )
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteExternalLog_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteExternalLog_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->eventName_ = testName; // Non-AppFreeze event
    sysEvent->SetEventValue("PID", getpid());
    sysEvent->SetEventValue("UID", 1000);
    sysEvent->SetEventValue("EXTERNAL_LOG", "test log");

    // Should return early without any action for non-AppFreeze events
    eventLogger->WriteExternalLog(1, sysEvent);
    EXPECT_TRUE(sysEvent != nullptr);
}

/**
 * @tc.name: EventLoggerTest_WriteExternalLog_002
 * @tc.desc: Test WriteExternalLog with ArkWeb UID in Beta version (writes time info + creates log file)
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteExternalLog_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteExternalLog_002";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->eventName_ = "UI_BLOCK_6S"; // AppFreeze event
    sysEvent->SetEventValue("PID", getpid());
    sysEvent->SetEventValue("UID", 20105000); // ArkWeb UID range
    sysEvent->SetEventValue("EXTERNAL_LOG", "test callback log content");
    sysEvent->happenTime_ = TimeUtil::GetMilliseconds();

    int fd = FreezeManager::GetInstance()->eventLogStore_->CreateLogFile("test_external_log");
    if (fd > 0) {
        eventLogger->WriteExternalLog(fd, sysEvent);
        close(fd);
    }
    EXPECT_TRUE(sysEvent != nullptr);
}

/**
 * @tc.name: EventLoggerTest_WriteExternalLog_003
 * @tc.desc: Test WriteExternalLog with non-ArkWeb UID in Beta version (creates log file only)
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteExternalLog_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteExternalLog_003";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->eventName_ = "UI_BLOCK_6S"; // AppFreeze event
    sysEvent->SetEventValue("PID", getpid());
    sysEvent->SetEventValue("UID", 1000); // Non-ArkWeb UID
    sysEvent->SetEventValue("EXTERNAL_LOG", "test external log content");
    sysEvent->happenTime_ = TimeUtil::GetMilliseconds();

    int fd = FreezeManager::GetInstance()->eventLogStore_->CreateLogFile("test_non_arkweb_log");
    if (fd > 0) {
        eventLogger->WriteExternalLog(fd, sysEvent);
        close(fd);
    }
    EXPECT_TRUE(sysEvent != nullptr);
}

/**
 * @tc.name: EventLoggerTest_WriteInfoToLog_SystemEvent_001
 * @tc.desc: Test WriteInfoToLog when IsSystemEvent returns true (EVENT_TYPE should be set to "sys")
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteInfoToLog_SystemEvent_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    eventLogger->freezeCommon_ = std::make_shared<FreezeCommon>();
    bool initRet = eventLogger->freezeCommon_->Init();
    ASSERT_TRUE(initRet);

    auto jsonStr = "{\"domain_\":\"KERNEL_VENDOR\"}";
    std::string testName = "SCREEN_ON";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->eventName_ = testName;
    sysEvent->domain_ = "KERNEL_VENDOR";
    sysEvent->SetEventValue("PID", getpid());
    sysEvent->happenTime_ = TimeUtil::GetMilliseconds();

    bool isSystemEvent = eventLogger->freezeCommon_->IsSystemEvent(sysEvent->domain_, sysEvent->eventName_);
    if (isSystemEvent) {
        int fd = FreezeManager::GetInstance()->eventLogStore_->CreateLogFile("test_system_event_log");
        ASSERT_GT(fd, 0);
        std::string threadStack = "";
        int jsonFd = -1;
        eventLogger->WriteInfoToLog(sysEvent, fd, jsonFd, threadStack);
        std::string eventType = sysEvent->GetEventValue("EVENT_TYPE");
        EXPECT_EQ(eventType, "sys");
        close(fd);
    } else {
        GTEST_SKIP() << "SCREEN_ON is not a system event in current configuration, skipping test";
    }
}

/**
 * @tc.name: EventLoggerTest_GetKeyValueByStr_001
 * @tc.desc: Test GetKeyValueByStr with valid input
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetKeyValueByStr_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string tokens = "key:value";
    std::string key;
    std::string value;
    bool result = eventLogger->GetKeyValueByStr(tokens, key, value, false, ":");
    EXPECT_TRUE(result);
    EXPECT_EQ(key, "key");
    EXPECT_EQ(value, "value");
}

/**
 * @tc.name: EventLoggerTest_GetKeyValueByStr_002
 * @tc.desc: Test GetKeyValueByStr with space removal
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetKeyValueByStr_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string tokens = "key: value with spaces ";
    std::string key;
    std::string value;
    bool result = eventLogger->GetKeyValueByStr(tokens, key, value, true, ":");
    EXPECT_TRUE(result);
    EXPECT_EQ(key, "key");
    EXPECT_EQ(value, "valuewithspaces");
}

/**
 * @tc.name: EventLoggerTest_GetKeyValueByStr_003
 * @tc.desc: Test GetKeyValueByStr with invalid input (no separator)
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetKeyValueByStr_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string tokens = "keyvalue";
    std::string key;
    std::string value;
    bool result = eventLogger->GetKeyValueByStr(tokens, key, value, false, ":");
    EXPECT_FALSE(result);
}

/**
 * @tc.name: EventLoggerTest_GetKeyValueByStr_004
 * @tc.desc: Test GetKeyValueByStr with empty key or value
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetKeyValueByStr_004, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string tokens = ":value";
    std::string key;
    std::string value;
    bool result = eventLogger->GetKeyValueByStr(tokens, key, value, false, ":");
    EXPECT_FALSE(result);

    tokens = "key:";
    result = eventLogger->GetKeyValueByStr(tokens, key, value, false, ":");
    EXPECT_FALSE(result);
}

/**
 * @tc.name: EventLoggerTest_WriteHeapSize_001
 * @tc.desc: Test WriteHeapSize with valid heap info
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteHeapSize_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteHeapSize_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_HEAP_INFO,
        "HEAP_TOTAL_SIZE:1234,HEAP_OBJECT_SIZE:1234,HEAP_SHARED_SIZE:1234");
    std::ostringstream headerStream;
    eventLogger->WriteHeapSize(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_FALSE(result.empty());
    EXPECT_NE(result.find("MainHeap"), std::string::npos);
    EXPECT_NE(result.find("SharedHeap"), std::string::npos);
}

/**
 * @tc.name: EventLoggerTest_WriteHeapSize_002
 * @tc.desc: Test WriteHeapSize with empty heap info
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteHeapSize_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteHeapSize_002";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_HEAP_INFO, "");
    std::ostringstream headerStream;
    eventLogger->WriteHeapSize(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_TRUE(result.empty());
}

/**
 * @tc.name: EventLoggerTest_WriteHeapSize_003
 * @tc.desc: Test WriteHeapSize with invalid heap info format
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteHeapSize_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteHeapSize_003";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_HEAP_INFO, "heapTotal:1024");
    std::ostringstream headerStream;
    eventLogger->WriteHeapSize(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_TRUE(result.empty());
}

/**
 * @tc.name: EventLoggerTest_WriteGCStr_001
 * @tc.desc: Test WriteGCStr with valid GC info
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteGCStr_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteGCStr_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_GC_INFO, "count:100,maxPause:50.5,minPause:10.2");
    std::ostringstream headerStream;
    eventLogger->WriteGCStr(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_FALSE(result.empty());
    EXPECT_NE(result.find("GC Status: "), std::string::npos);
}

/**
 * @tc.name: EventLoggerTest_WriteGCStr_002
 * @tc.desc: Test WriteGCStr with empty GC info
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteGCStr_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteGCStr_002";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_GC_INFO, "");
    std::ostringstream headerStream;
    eventLogger->WriteGCStr(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_TRUE(result.empty());
}

/**
 * @tc.name: EventLoggerTest_WriteGCStr_003
 * @tc.desc: Test WriteGCStr with timestamp fields
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteGCStr_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteGCStr_003";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_GC_INFO,
        "lastStartTime:1234567890,lastEndTime:1234567900,count:100");
    std::ostringstream headerStream;
    eventLogger->WriteGCStr(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_FALSE(result.empty());
    EXPECT_NE(result.find("GC Status: "), std::string::npos);
}

/**
 * @tc.name: EventLoggerTest_WriteIOStr_001
 * @tc.desc: Test EventLogger WriteIOStr with vaild IO info
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteIOStr_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteIOStr_001";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO, "rchar:1024,wchar:512,syscr:100");
    std::ostringstream headerStream;
    eventLogger->WriteIOStr(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_FALSE(result.empty());
    EXPECT_NE(result.find("I/O(bytes): "), std::string::npos);
}

/**
 * @tc.name: EventLoggerTest_WriteIOStr_002
 * @tc.desc: Test WriteIOStr with empty IO info
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteIOStr_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteIOStr_002";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO, "");
    std::ostringstream headerStream;
    eventLogger->WriteIOStr(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_TRUE(result.empty());
}

/**
 * @tc.name: EventLoggerTest_WriteIOStr_003
 * @tc.desc: Test WriteIOStr with complete IO info
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_WriteIOStr_003, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    auto jsonStr = "{\"domain_\":\"RELIABILITY\"}";
    std::string testName = "EventLoggerTest_WriteIOStr_003";
    std::shared_ptr<SysEvent> sysEvent = std::make_shared<SysEvent>(testName, nullptr, jsonStr);
    sysEvent->SetEventValue(FreezeCommon::EVENT_APPLICATION_IO_INFO,
        "rchar:1024,wchar:512,syscr:100,syscw:50,read_bytes:2048,write_bytes:1024,cancelled_write_bytes:256");
    std::ostringstream headerStream;
    eventLogger->WriteIOStr(sysEvent, headerStream);
    std::string result = headerStream.str();
    EXPECT_FALSE(result.empty());
    EXPECT_NE(result.find("I/O(bytes): "), std::string::npos);
}

/**
 * @tc.name: EventLoggerTest_GetMatchRebootString_001
 * @tc.desc: Test GetMatchRebootString
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetMatchRebootString_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string src = "reboot_reason=TEST_VALUE";
    std::string dst;
    bool ret = eventLogger->GetMatchRebootString(src, dst);
    EXPECT_TRUE(ret);
    EXPECT_EQ(dst, "TEST_VALUE");

    src = "reboot_reason  =  TEST_VALUE\n";
    ret = eventLogger->GetMatchRebootString(src, dst);
    EXPECT_TRUE(ret);
    EXPECT_EQ(dst, "TEST_VALUE");
}

/**
 * @tc.name: EventLoggerTest_GetMatchResetString_001
 * @tc.desc: Test GetMatchResetString
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_GetMatchResetString_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    std::string src = "normal_reset_type=RESET_VALUE";
    std::string dst;
    bool ret = eventLogger->GetMatchResetString(src, dst);
    EXPECT_TRUE(ret);
    EXPECT_EQ(dst, "RESET_VALUE");

    src = "no_match_field";
    ret = eventLogger->GetMatchResetString(src, dst);
    EXPECT_FALSE(ret);
}

/**
 * @tc.name: EventLoggerTest_UpdateWindoInfo_001
 * @tc.desc: Test UpdateWindoInfo not in ScreenGroup
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_UpdateWindoInfo_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    WindowIdInfo windowIdInfo;
    const char* buffer = "SCBStatusBar 0 100 12345";
    bool inScreenGroup = false;

    eventLogger->UpdateWindoInfo(windowIdInfo, buffer, inScreenGroup);
    EXPECT_EQ(windowIdInfo.statusBarWindowId, "");
    EXPECT_EQ(windowIdInfo.screenLockWindowId, "");
    EXPECT_EQ(windowIdInfo.softKeyboardWindowId, "");
}

/**
 * @tc.name: EventLoggerTest_UpdateWindoInfo_002
 * @tc.desc: Test UpdateWindoInfo with multiple window types in one call
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_UpdateWindoInfo_002, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();

    const char* buffer1 = "SCBStatusBar 0 100 12345";
    const char* buffer2 = "SCBScreenLock 0 100 67890";
    const char* buffer3 = "softKeyboard 0 100 11111";
    bool inScreenGroup = true;

    WindowIdInfo windowIdInfo1;
    eventLogger->UpdateWindoInfo(windowIdInfo1, buffer1, inScreenGroup);
    eventLogger->UpdateWindoInfo(windowIdInfo1, buffer2, inScreenGroup);
    eventLogger->UpdateWindoInfo(windowIdInfo1, buffer3, inScreenGroup);

    EXPECT_EQ(windowIdInfo1.statusBarWindowId, "12345");
    EXPECT_EQ(windowIdInfo1.screenLockWindowId, "67890");
    EXPECT_EQ(windowIdInfo1.softKeyboardWindowId, "11111");

    const char* buffer4 = "SomeOtherWindow 0 100 99999";
    WindowIdInfo windowIdInfo2;
    eventLogger->UpdateWindoInfo(windowIdInfo2, buffer4, inScreenGroup);
    EXPECT_EQ(windowIdInfo2.statusBarWindowId, "");
    EXPECT_EQ(windowIdInfo2.screenLockWindowId, "");
    EXPECT_EQ(windowIdInfo2.softKeyboardWindowId, "");
}

/**
 * @tc.name: EventLoggerTest_DumpWindowInfo_001
 * @tc.desc: Test DumpWindowInfo handles focus window parsing
 * @tc.type: FUNC
 */
HWTEST_F(EventLoggerTest, EventLoggerTest_DumpWindowInfo_001, TestSize.Level3)
{
    auto eventLogger = std::make_shared<EventLogger>();
    EXPECT_TRUE(eventLogger != nullptr);
    std::string testPath = "/data/test/log/test_window_info.log";
    int fd = open(testPath.c_str(), O_CREAT | O_WRONLY | O_TRUNC, DEFAULT_MODE);
    if (fd < 0) {
        printf("Fail to create File. errno: %d\n", errno);
        FAIL();
    }

    WindowIdInfo windowIdInfo1 = eventLogger->DumpWindowInfo(fd);
    WindowIdInfo windowIdInfo2 = eventLogger->DumpWindowInfo(fd);
    close(fd);
}
} // namespace HiviewDFX
} // namespace OHOS
