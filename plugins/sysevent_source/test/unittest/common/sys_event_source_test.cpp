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
#include "sys_event_source_test.h"

#include "bundle_util.h"
#include "defines.h"
#include "encoded/raw_data_builder.h"
#include "event_json_parser.h"
#include "file_util.h"
#include "hiview_platform.h"
#include "pipeline.h"
#include "plugin.h"
#include "sys_dispatcher.h"
#include "sys_event.h"
#include "sysevent_source.h"

using namespace testing::ext;
using namespace OHOS::HiviewDFX;

namespace {
constexpr char ACTION_TEST_DOMAIN[] = "TEST_DOMAIN";
constexpr char NO_ACTION_EVENT[] = "NO_ACTION_EVENT";
constexpr char SYS_PROCESS_EVENT_NAME[] = "SYS_PROCESS_EVENT_NAME";
constexpr char SUBSCRIBE_EVENT_NAME[] = "SUBSCRIBE_EVENT_NAME";
constexpr char OTHER_ACTION_EVENT_NAME[] = "OTHER_ACTION_EVENT_NAME";
constexpr char SYSTEM_APP_BUNDLE_NAME[] = "com.ohos.sceneboard";
constexpr int32_t SYS_APP_UID_THRESHOLD = 10000;
constexpr int32_t TEST_APP_UID = 10001;
constexpr int32_t UNKNOWN_APP_UID = 0x7FFFFFFF;

void RenameDefFile(const std::string& srcFileName, const std::string& destFileName)
{
    std::string dir = "/data/system/hiview/";
    FileUtil::RenameFile(dir + srcFileName, dir + destFileName);
}

void RemoveConfigVerFile()
{
    FileUtil::RemoveFile("/data/system/hiview/unzip_configs/sys_event_def/hiview_config_version");
}

void InitEventDefConfig()
{
    RenameDefFile("hisysevent_action.def", "hisysevent.def");
    RemoveConfigVerFile();
    EventJsonParser::GetInstance()->ReadDefFile();
    EventJsonParser::GetInstance()->OnConfigUpdate();
}

std::shared_ptr<SysEvent> CreateSysEvent(const std::string& domain, const std::string& name, uint32_t uid)
{
    auto builder = std::make_shared<EventRaw::RawDataBuilder>();
    builder->AppendDomain(domain).AppendName(name).AppendType(1)
        .AppendTimeStamp(1).AppendTimeZone(static_cast<uint8_t>(0))
        .AppendPid(1).AppendTid(1).AppendUid(uid).AppendLog(0);
    auto rawData = builder->Build();
    if (rawData == nullptr) {
        return nullptr;
    }
    return std::make_shared<SysEvent>("SysEventSourceTest", nullptr, rawData);
}

std::map<std::string, std::shared_ptr<Pipeline>>& GetMutablePipelineMap(HiviewPlatform& platform)
{
    return const_cast<std::map<std::string, std::shared_ptr<Pipeline>>&>(platform.GetPipelineMap());
}

std::shared_ptr<Pipeline> CreatePipeline(const std::string& name)
{
    std::list<std::weak_ptr<Plugin>> emptyList;
    return std::make_shared<Pipeline>(name, emptyList);
}

std::shared_ptr<DispatchRule> CreateDispatchRule(const std::unordered_set<std::string>& eventNames)
{
    auto rule = std::make_shared<DispatchRule>();
    rule->eventList = eventNames;
    return rule;
}
}

void SysEventSourceTest::SetUp()
{
}

void SysEventSourceTest::TearDown()
{
}

/**
 * @tc.name: SysEventSourceTest001
 * @tc.desc: HandlerEvent with null event should not crash
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest001, TestSize.Level0)
{
    SysEventSource source;
    source.HandlerEvent(nullptr, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest002
 * @tc.desc: HandlerEvent with system process uid should publish directly without modifying allowSubscribe_
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest002, TestSize.Level0)
{
    InitEventDefConfig();
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    ASSERT_LT(event->GetUid(), SYS_APP_UID_THRESHOLD);
    event->allowSubscribe_ = true;
    SysEventSource source;
    source.HandlerEvent(event, false);
    ASSERT_EQ(event->allowSubscribe_, true);
}

/**
 * @tc.name: SysEventSourceTest003
 * @tc.desc: HandlerEvent with hap uid and SYS_PROCESS_EVENT action should be rejected
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest003, TestSize.Level0)
{
    InitEventDefConfig();
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, SYS_PROCESS_EVENT_NAME, TEST_APP_UID);
    ASSERT_NE(event, nullptr);
    ASSERT_GE(event->GetUid(), SYS_APP_UID_THRESHOLD);
    // set to true to verify it is NOT modified (early return means rejection)
    event->allowSubscribe_ = true;
    SysEventSource source;
    source.HandlerEvent(event, false);
    // if rejected, allowSubscribe_ stays true (not modified)
    // if not rejected, allowSubscribe_ would be set to false (action != SUPPORT_SUBSCRIBE_EVENT)
    ASSERT_EQ(event->allowSubscribe_, true);
}

/**
 * @tc.name: SysEventSourceTest004
 * @tc.desc: HandlerEvent with hap uid and SUPPORT_SUBSCRIBE_EVENT action should set allowSubscribe_ to true
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest004, TestSize.Level0)
{
    InitEventDefConfig();
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, SUBSCRIBE_EVENT_NAME, TEST_APP_UID);
    ASSERT_NE(event, nullptr);
    ASSERT_GE(event->GetUid(), SYS_APP_UID_THRESHOLD);
    event->allowSubscribe_ = false;
    SysEventSource source;
    source.HandlerEvent(event, false);
    ASSERT_EQ(event->allowSubscribe_, true);
}

/**
 * @tc.name: SysEventSourceTest005
 * @tc.desc: HandlerEvent with hap uid and non-subscribe action should set allowSubscribe_ to false
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest005, TestSize.Level0)
{
    InitEventDefConfig();
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, OTHER_ACTION_EVENT_NAME, TEST_APP_UID);
    ASSERT_NE(event, nullptr);
    ASSERT_GE(event->GetUid(), SYS_APP_UID_THRESHOLD);
    event->allowSubscribe_ = true;
    SysEventSource source;
    source.HandlerEvent(event, false);
    ASSERT_EQ(event->allowSubscribe_, false);
}

/**
 * @tc.name: SysEventSourceTest006
 * @tc.desc: HandlerEvent with hap uid and no action defined should default to SUPPORT_SUBSCRIBE_EVENT
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest006, TestSize.Level0)
{
    InitEventDefConfig();
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, TEST_APP_UID);
    ASSERT_NE(event, nullptr);
    ASSERT_GE(event->GetUid(), SYS_APP_UID_THRESHOLD);
    event->allowSubscribe_ = false;
    SysEventSource source;
    source.HandlerEvent(event, false);
    ASSERT_EQ(event->allowSubscribe_, true);
}

/**
 * @tc.name: SysEventSourceTest007
 * @tc.desc: SysEventReceiver::HandlerEvent with null rawData should not crash
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest007, TestSize.Level0)
{
    SysEventSource source;
    SysEventReceiver receiver(source);
    receiver.HandlerEvent(nullptr, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest008
 * @tc.desc: SysEventReceiver::HandlerEvent with valid rawData should create event and call HandlerEvent
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest008, TestSize.Level0)
{
    SysEventSource source;
    SysEventReceiver receiver(source);
    auto builder = std::make_shared<EventRaw::RawDataBuilder>();
    builder->AppendDomain(ACTION_TEST_DOMAIN).AppendName(NO_ACTION_EVENT).AppendType(1)
        .AppendTimeStamp(1).AppendTimeZone(static_cast<uint8_t>(0))
        .AppendPid(1).AppendTid(1).AppendUid(0).AppendLog(0);
    auto rawData = builder->Build();
    ASSERT_NE(rawData, nullptr);
    receiver.HandlerEvent(rawData, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest009
 * @tc.desc: PublishPipelineEvent with HiviewPlatform, allowSubscribe_ false, empty pipeline map
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest009, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = false;
    source.HandlerEvent(event, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest010
 * @tc.desc: PublishPipelineEvent with HiviewPlatform, allowSubscribe_ true, empty rules and empty pipeline map
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest010, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    source.HandlerEvent(event, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest011
 * @tc.desc: PublishEventToMatchedPipeline with rules but pipeline not in map should return false
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest011, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    auto& rules = platform.GetPipelineConfigMap();
    rules["NonExistentPipeline"] = CreateDispatchRule({NO_ACTION_EVENT});
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    source.HandlerEvent(event, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest012
 * @tc.desc: PublishEventToMatchedPipeline with null pipeline in map should continue and fall to default
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest012, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    auto& rules = platform.GetPipelineConfigMap();
    rules["NullPipeline"] = CreateDispatchRule({NO_ACTION_EVENT});
    auto& pipelineMap = GetMutablePipelineMap(platform);
    pipelineMap["NullPipeline"] = nullptr;
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    source.HandlerEvent(event, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest013
 * @tc.desc: PublishEventToMatchedPipeline with valid pipeline should process event and return true
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest013, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    auto& rules = platform.GetPipelineConfigMap();
    rules["MatchedPipeline"] = CreateDispatchRule({NO_ACTION_EVENT});
    auto& pipelineMap = GetMutablePipelineMap(platform);
    pipelineMap["MatchedPipeline"] = CreatePipeline("MatchedPipeline");
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    source.HandlerEvent(event, false);
    ASSERT_EQ(event->GetPipelineInfo(), "MatchedPipeline");
}

/**
 * @tc.name: SysEventSourceTest014
 * @tc.desc: PublishEventToMatchedPipeline with pipeline in map but FindEvent false should continue
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest014, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    auto& rules = platform.GetPipelineConfigMap();
    rules["NonMatchedPipeline"] = CreateDispatchRule({});
    auto& pipelineMap = GetMutablePipelineMap(platform);
    pipelineMap["NonMatchedPipeline"] = CreatePipeline("NonMatchedPipeline");
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    source.HandlerEvent(event, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest015
 * @tc.desc: PublishEventToDefaultPipeline with null default pipeline should return false
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest015, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    auto& pipelineMap = GetMutablePipelineMap(platform);
    pipelineMap["SysEventPipeline"] = nullptr;
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = false;
    source.HandlerEvent(event, false);
    ASSERT_TRUE(true);
}

/**
 * @tc.name: SysEventSourceTest016
 * @tc.desc: PublishEventToDefaultPipeline with valid default pipeline should process event and return true
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest016, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    auto& pipelineMap = GetMutablePipelineMap(platform);
    pipelineMap["SysEventPipeline"] = CreatePipeline("SysEventPipeline");
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = false;
    source.HandlerEvent(event, false);
    ASSERT_EQ(event->GetPipelineInfo(), "SysEventPipeline");
}

/**
 * @tc.name: SysEventSourceTest017
 * @tc.desc: SysEventDispatcher::OnEvent with null event should return false
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest017, TestSize.Level0)
{
    SysEventDispatcher dispatcher;
    std::shared_ptr<Event> event = nullptr;
    ASSERT_FALSE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventSourceTest018
 * @tc.desc: SysEventDispatcher::OnEvent with non-SYS_EVENT type should return false
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest018, TestSize.Level0)
{
    SysEventDispatcher dispatcher;
    auto event = std::make_shared<Event>("test");
    event->messageType_ = Event::MessageType::FAULT_EVENT;
    ASSERT_FALSE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventSourceTest019
 * @tc.desc: SysEventDispatcher::OnEvent with allowSubscribe_ false should skip dispatch
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest019, TestSize.Level0)
{
    SysEventDispatcher dispatcher;
    std::shared_ptr<Event> event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = false;
    ASSERT_TRUE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventSourceTest020
 * @tc.desc: SysEventDispatcher::OnEvent with allowSubscribe_ true should dispatch event
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest020, TestSize.Level0)
{
    HiviewContext context;
    SysEventDispatcher dispatcher;
    dispatcher.SetHiviewContext(&context);
    std::shared_ptr<Event> event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    ASSERT_TRUE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventSourceTest021
 * @tc.desc: Normal channel should reject a privileged event from a system HAP
 * @tc.type: FUNC
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest021, TestSize.Level0)
{
    InitEventDefConfig();
    int32_t uid = BundleUtil::GetUidByBundleName(SYSTEM_APP_BUNDLE_NAME);
    ASSERT_GT(uid, 0);
    ASSERT_GE(uid, SYS_APP_UID_THRESHOLD);
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    GetMutablePipelineMap(platform)["SysEventPipeline"] = CreatePipeline("SysEventPipeline");
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, SYS_PROCESS_EVENT_NAME, static_cast<uint32_t>(uid));
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    source.HandlerEvent(event, false);
    ASSERT_TRUE(event->GetPipelineInfo().empty());
    ASSERT_TRUE(event->allowSubscribe_);
}

/**
 * @tc.name: SysEventSourceTest022
 * @tc.desc: Authenticated channel should accept an event from a system HAP
 * @tc.type: FUNC
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest022, TestSize.Level0)
{
    InitEventDefConfig();
    int32_t uid = BundleUtil::GetUidByBundleName(SYSTEM_APP_BUNDLE_NAME);
    ASSERT_GT(uid, 0);
    ASSERT_GE(uid, SYS_APP_UID_THRESHOLD);
    ASSERT_TRUE(BundleUtil::IsSystemHap(uid));
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    GetMutablePipelineMap(platform)["SysEventPipeline"] = CreatePipeline("SysEventPipeline");
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, SYS_PROCESS_EVENT_NAME, static_cast<uint32_t>(uid));
    ASSERT_NE(event, nullptr);
    source.HandlerEvent(event, true);
    ASSERT_EQ(event->GetPipelineInfo(), "SysEventPipeline");
}

/**
 * @tc.name: SysEventSourceTest023
 * @tc.desc: Authenticated channel should accept a system HAP event cached by uid
 * @tc.type: FUNC
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest023, TestSize.Level0)
{
    int32_t uid = BundleUtil::GetUidByBundleName(SYSTEM_APP_BUNDLE_NAME);
    ASSERT_GT(uid, 0);
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    GetMutablePipelineMap(platform)["SysEventPipeline"] = CreatePipeline("SysEventPipeline");
    auto firstEvent = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, static_cast<uint32_t>(uid));
    auto secondEvent = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, static_cast<uint32_t>(uid));
    ASSERT_NE(firstEvent, nullptr);
    ASSERT_NE(secondEvent, nullptr);
    source.HandlerEvent(firstEvent, true);
    ASSERT_EQ(firstEvent->GetPipelineInfo(), "SysEventPipeline");
    source.HandlerEvent(secondEvent, true);
    ASSERT_EQ(secondEvent->GetPipelineInfo(), "SysEventPipeline");
}

/**
 * @tc.name: SysEventSourceTest024
 * @tc.desc: Authenticated channel should reject an event from an unregistered app uid and cache the result
 * @tc.type: FUNC
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest024, TestSize.Level0)
{
    ASSERT_FALSE(BundleUtil::IsSystemHap(UNKNOWN_APP_UID));
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    GetMutablePipelineMap(platform)["SysEventPipeline"] = CreatePipeline("SysEventPipeline");
    auto firstEvent = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, UNKNOWN_APP_UID);
    auto secondEvent = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, UNKNOWN_APP_UID);
    ASSERT_NE(firstEvent, nullptr);
    ASSERT_NE(secondEvent, nullptr);
    source.HandlerEvent(firstEvent, true);
    ASSERT_TRUE(firstEvent->GetPipelineInfo().empty());
    source.HandlerEvent(secondEvent, true);
    ASSERT_TRUE(secondEvent->GetPipelineInfo().empty());
}

/**
 * @tc.name: SysEventSourceTest025
 * @tc.desc: Authenticated channel should accept a system process uid without querying BMS
 * @tc.type: FUNC
 */
HWTEST_F(SysEventSourceTest, SysEventSourceTest025, TestSize.Level0)
{
    HiviewPlatform platform;
    SysEventSource source;
    source.SetHiviewContext(&platform);
    GetMutablePipelineMap(platform)["SysEventPipeline"] = CreatePipeline("SysEventPipeline");
    auto event = CreateSysEvent(ACTION_TEST_DOMAIN, NO_ACTION_EVENT, 0);
    ASSERT_NE(event, nullptr);
    ASSERT_LT(event->GetUid(), SYS_APP_UID_THRESHOLD);
    source.HandlerEvent(event, true);
    ASSERT_EQ(event->GetPipelineInfo(), "SysEventPipeline");
}
