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
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "crash_validator.h"
#include "event.h"
#include "hiview_logger.h"
#include "plugin.h"
#include "sys_event.h"

using namespace testing::ext;
using namespace OHOS::HiviewDFX;

namespace {
constexpr char RELIABILITY_DOMAIN[] = "RELIABILITY";
constexpr char CPP_CRASH_EXCEPTION_NAME[] = "CPP_CRASH_EXCEPTION";
constexpr char PROCESS_NAME_KEY[] = "PROCESS_NAME";
constexpr char PID_KEY[] = "PID";
constexpr char UID_KEY[] = "UID";
constexpr char HAPPEN_TIME_KEY[] = "HAPPEN_TIME";
constexpr char ERROR_CODE_KEY[] = "ERROR_CODE";
constexpr char ERROR_MSG_KEY[] = "ERROR_MSG";
constexpr int32_t CRASH_DUMP_LOCAL_REPORT = 206;
constexpr int32_t TEST_ERROR_CODE_OTHER = 201;
constexpr int32_t TEST_APP_UID = 21000;
constexpr int32_t TEST_PID = 100;
constexpr uint64_t TEST_HAPPEN_TIME = 1234567890;

class TestHiviewContext : public HiviewContext {
public:
    std::string GetHiViewDirectory(DirectoryType type) override
    {
        return "/data/test/hiview/crash_validator";
    }
};

std::shared_ptr<Event> CreateCrashExceptionEvent(const std::string& processName, int32_t errorCode)
{
    SysEventCreator sysEventCreator(RELIABILITY_DOMAIN, CPP_CRASH_EXCEPTION_NAME, SysEventCreator::FAULT);
    sysEventCreator.SetKeyValue(PROCESS_NAME_KEY, processName);
    sysEventCreator.SetKeyValue(PID_KEY, TEST_PID);
    sysEventCreator.SetKeyValue(UID_KEY, TEST_APP_UID);
    sysEventCreator.SetKeyValue(HAPPEN_TIME_KEY, TEST_HAPPEN_TIME);
    sysEventCreator.SetKeyValue(ERROR_CODE_KEY, errorCode);
    sysEventCreator.SetKeyValue(ERROR_MSG_KEY, std::string("SIGSEGV\nFault thread info"));
    return std::make_shared<SysEvent>("CrashValidatorTest", nullptr, sysEventCreator);
}

std::shared_ptr<CrashValidator> CreateLoadedCrashValidator()
{
    auto plugin = std::make_shared<CrashValidator>();
    plugin->SetName("CrashValidator");
    plugin->SetHandle(nullptr);
    static TestHiviewContext context;
    plugin->SetHiviewContext(&context);
    plugin->OnLoad();
    return plugin;
}
}

/**
 * @tc.name: CrashValidatorTest001
 * @tc.desc: local crash report sent by processdump itself should be accepted
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest001, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("processdump", CRASH_DUMP_LOCAL_REPORT);
    ASSERT_NE(event, nullptr);
    EXPECT_TRUE(plugin->OnEvent(event));
}

/**
 * @tc.name: CrashValidatorTest002
 * @tc.desc: local crash report sent by faultloggerd itself should be accepted
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest002, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("faultloggerd", CRASH_DUMP_LOCAL_REPORT);
    ASSERT_NE(event, nullptr);
    EXPECT_TRUE(plugin->OnEvent(event));
}

/**
 * @tc.name: CrashValidatorTest003
 * @tc.desc: local crash report with full path process name should be accepted
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest003, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("/system/bin/faultloggerd", CRASH_DUMP_LOCAL_REPORT);
    ASSERT_NE(event, nullptr);
    EXPECT_TRUE(plugin->OnEvent(event));
}

/**
 * @tc.name: CrashValidatorTest004
 * @tc.desc: local crash report with forged process name should be rejected
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest004, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("com.ohos.photos", CRASH_DUMP_LOCAL_REPORT);
    ASSERT_NE(event, nullptr);
    EXPECT_FALSE(plugin->OnEvent(event));
}

/**
 * @tc.name: CrashValidatorTest005
 * @tc.desc: local crash report with empty process name should be rejected
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest005, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("", CRASH_DUMP_LOCAL_REPORT);
    ASSERT_NE(event, nullptr);
    EXPECT_FALSE(plugin->OnEvent(event));
}

/**
 * @tc.name: CrashValidatorTest006
 * @tc.desc: local crash report with case mismatched process name should be rejected
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest006, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("Processdump", CRASH_DUMP_LOCAL_REPORT);
    ASSERT_NE(event, nullptr);
    EXPECT_FALSE(plugin->OnEvent(event));
}

/**
 * @tc.name: CrashValidatorTest007
 * @tc.desc: local crash report with path prefixed process name is matched by its base name
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest007, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("/data/local/tmp/processdump", CRASH_DUMP_LOCAL_REPORT);
    ASSERT_NE(event, nullptr);
    EXPECT_TRUE(plugin->OnEvent(event));
}

/**
 * @tc.name: CrashValidatorTest008
 * @tc.desc: local crash report with path prefix but mismatched base name should be rejected
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest008, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("/system/bin/appspawn", CRASH_DUMP_LOCAL_REPORT);
    ASSERT_NE(event, nullptr);
    EXPECT_FALSE(plugin->OnEvent(event));
}

/**
 * @tc.name: CrashValidatorTest009
 * @tc.desc: crash exception event with other error code should not be affected by the module check
 * @tc.type: FUNC
 */
HWTEST(CrashValidatorTest, CrashValidatorTest009, TestSize.Level1)
{
    auto plugin = CreateLoadedCrashValidator();
    auto event = CreateCrashExceptionEvent("com.ohos.photos", TEST_ERROR_CODE_OTHER);
    ASSERT_NE(event, nullptr);
    EXPECT_TRUE(plugin->OnEvent(event));
}
