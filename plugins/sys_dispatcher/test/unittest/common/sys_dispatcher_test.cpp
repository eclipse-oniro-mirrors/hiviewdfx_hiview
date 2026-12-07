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
#include "sys_dispatcher_test.h"

#include "encoded/raw_data_builder.h"
#include "event.h"
#include "plugin.h"
#include "sys_dispatcher.h"
#include "sys_event.h"

using namespace testing::ext;
using namespace OHOS::HiviewDFX;

namespace {
constexpr char TEST_DOMAIN[] = "TEST_DOMAIN";
constexpr char TEST_EVENT_NAME[] = "TEST_EVENT";

class TestCallbackPlugin : public Plugin {
public:
    TestCallbackPlugin()
    {
        SetName("TestCallbackPlugin");
    }
    ~TestCallbackPlugin() = default;

    void OnEventListeningCallback(const Event& msg) override
    {
        callbackCount++;
    }

    int callbackCount = 0;
};

class TestDispatchContext : public HiviewContext {
public:
    std::vector<std::weak_ptr<Plugin>> GetDisPatcherInfo(uint32_t type,
        const std::string& eventName, const std::string& tag,
        const std::string& domain) override
    {
        return dispatchList;
    }

    std::vector<std::weak_ptr<Plugin>> dispatchList;
};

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
    return std::make_shared<SysEvent>("SysDispatcherTest", nullptr, rawData);
}
}

void SysEventDispatcherTest::SetUp()
{
}

void SysEventDispatcherTest::TearDown()
{
}

/**
 * @tc.name: SysEventDispatcherTest001
 * @tc.desc: OnEvent with null event should return false (Convert2SysEvent event==nullptr)
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventDispatcherTest, SysEventDispatcherTest001, TestSize.Level0)
{
    SysEventDispatcher dispatcher;
    std::shared_ptr<Event> event = nullptr;
    ASSERT_FALSE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventDispatcherTest002
 * @tc.desc: OnEvent with non-SYS_EVENT type should return false (Convert2SysEvent messageType mismatch)
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventDispatcherTest, SysEventDispatcherTest002, TestSize.Level0)
{
    SysEventDispatcher dispatcher;
    auto event = std::make_shared<Event>("test");
    event->messageType_ = Event::MessageType::FAULT_EVENT;
    ASSERT_FALSE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventDispatcherTest003
 * @tc.desc: OnEvent with valid SysEvent and allowSubscribe_ false should skip dispatch and return true
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventDispatcherTest, SysEventDispatcherTest003, TestSize.Level0)
{
    SysEventDispatcher dispatcher;
    std::shared_ptr<Event> event = CreateSysEvent(TEST_DOMAIN, TEST_EVENT_NAME, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = false;
    ASSERT_TRUE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventDispatcherTest004
 * @tc.desc: OnEvent with allowSubscribe_ true and empty dispatchList should dispatch and return true
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventDispatcherTest, SysEventDispatcherTest004, TestSize.Level0)
{
    TestDispatchContext context;
    SysEventDispatcher dispatcher;
    dispatcher.SetHiviewContext(&context);
    std::shared_ptr<Event> event = CreateSysEvent(TEST_DOMAIN, TEST_EVENT_NAME, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    ASSERT_TRUE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventDispatcherTest005
 * @tc.desc: DispatchEvent with expired weak_ptr in dispatchList should skip callback
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventDispatcherTest, SysEventDispatcherTest005, TestSize.Level0)
{
    TestDispatchContext context;
    std::weak_ptr<Plugin> expiredWeak;
    {
        auto tempPlugin = std::make_shared<TestCallbackPlugin>();
        expiredWeak = tempPlugin;
    }
    context.dispatchList.push_back(expiredWeak);

    SysEventDispatcher dispatcher;
    dispatcher.SetHiviewContext(&context);
    std::shared_ptr<Event> event = CreateSysEvent(TEST_DOMAIN, TEST_EVENT_NAME, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    ASSERT_TRUE(dispatcher.OnEvent(event));
}

/**
 * @tc.name: SysEventDispatcherTest006
 * @tc.desc: DispatchEvent with valid Plugin in dispatchList should call OnEventListeningCallback
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventDispatcherTest, SysEventDispatcherTest006, TestSize.Level0)
{
    TestDispatchContext context;
    auto plugin = std::make_shared<TestCallbackPlugin>();
    ASSERT_EQ(plugin->callbackCount, 0);
    context.dispatchList.push_back(plugin);

    SysEventDispatcher dispatcher;
    dispatcher.SetHiviewContext(&context);
    std::shared_ptr<Event> event = CreateSysEvent(TEST_DOMAIN, TEST_EVENT_NAME, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    ASSERT_TRUE(dispatcher.OnEvent(event));
    ASSERT_EQ(plugin->callbackCount, 1);
}

/**
 * @tc.name: SysEventDispatcherTest007
 * @tc.desc: DispatchEvent with both expired and valid dispatchers should handle both cases
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(SysEventDispatcherTest, SysEventDispatcherTest007, TestSize.Level0)
{
    TestDispatchContext context;
    std::weak_ptr<Plugin> expiredWeak;
    {
        auto tempPlugin = std::make_shared<TestCallbackPlugin>();
        expiredWeak = tempPlugin;
    }
    auto validPlugin = std::make_shared<TestCallbackPlugin>();
    ASSERT_EQ(validPlugin->callbackCount, 0);
    context.dispatchList.push_back(expiredWeak);
    context.dispatchList.push_back(validPlugin);

    SysEventDispatcher dispatcher;
    dispatcher.SetHiviewContext(&context);
    std::shared_ptr<Event> event = CreateSysEvent(TEST_DOMAIN, TEST_EVENT_NAME, 0);
    ASSERT_NE(event, nullptr);
    event->allowSubscribe_ = true;
    ASSERT_TRUE(dispatcher.OnEvent(event));
    ASSERT_EQ(validPlugin->callbackCount, 1);
}
