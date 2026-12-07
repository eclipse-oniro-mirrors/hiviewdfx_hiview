/*
 * Copyright (c) 2023-2026 Huawei Device Co., Ltd.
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
#include "event_json_parser_test.h"

#include "event_json_parser.h"
#include "file_util.h"

namespace OHOS {
namespace HiviewDFX {
namespace {
constexpr char FIRST_TEST_DOMAIN[] = "FIRST_TEST_DOMAIN";
constexpr char FIRST_TEST_NAME[] = "FIRST_TEST_NAME";
constexpr int FIRST_TEST_EVENT_TYPE = 4;
constexpr char SECOND_TEST_DOMAIN[] = "SECOND_TEST_DOMAIN";
constexpr char SECOND_TEST_NAME[] = "SECOND_TEST_NAME";
constexpr int SECOND_TEST_EVENT_TYPE = 1;
constexpr int PRIVACY_LEVEL_SECRET = 1;
constexpr int PRIVACY_LEVEL_SENSITIVE = 2;
constexpr char THIRD_TEST_NAME[] = "THIRD_TEST_NAME";
constexpr char FORTH_TEST_NAME[] = "FORTH_TEST_NAME";

void RenameDefFile(const std::string& srcFileName, const std::string& destFileName)
{
    std::string dir = "/data/system/hiview/";
    FileUtil::RenameFile(dir + srcFileName, dir + destFileName);
}

void RemoveConfigVerFile()
{
    FileUtil::RemoveFile("/data/system/hiview/unzip_configs/sys_event_def/hiview_config_version");
}

bool IsVectorContain(const std::vector<std::string>& list,
    const std::string& content)
{
    auto ret = std::find(list.begin(), list.end(), content);
    return ret != list.end();
}
}

void EventJsonParserTest::SetUpTestCase() {}

void EventJsonParserTest::TearDownTestCase() {}

void EventJsonParserTest::SetUp() {}

void EventJsonParserTest::TearDown() {}

/**
 * @tc.name: EventJsonParserInitTest001
 * @tc.desc: def file is not initialized
 * @tc.type: FUNC
 */
HWTEST_F(EventJsonParserTest, EventJsonParserInitTest001, testing::ext::TestSize.Level0)
{
    // must be the first test case.
    auto baseInfo = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(FIRST_TEST_DOMAIN,
        FIRST_TEST_NAME);
    ASSERT_FALSE(baseInfo.has_value());

    ExportEventList list;
    EventJsonParser::GetInstance()->GetAllCollectEvents(list, 0);
    ASSERT_EQ(list.size(), 0);
}

/**
 * @tc.name: EventJsonParserTest001
 * @tc.desc: use default value if event is not configured in hisysevent def file
 * @tc.type: FUNC
 * @tc.require: issueIAKF5E
 */
HWTEST_F(EventJsonParserTest, EventJsonParserTest001, testing::ext::TestSize.Level0)
{
    RenameDefFile("hisysevent_invalid.def", "hisysevent.def");
    RemoveConfigVerFile();
    EventJsonParser::GetInstance()->ReadDefFile(); // init to read def file

    EventJsonParser::GetInstance()->OnConfigUpdate();

    ASSERT_EQ(EventJsonParser::GetInstance()->GetTagByDomainAndName(FIRST_TEST_DOMAIN, FIRST_TEST_NAME), "");
    ASSERT_EQ(EventJsonParser::GetInstance()->GetTypeByDomainAndName(FIRST_TEST_DOMAIN, FIRST_TEST_NAME),
        INVALID_EVENT_TYPE);
    ASSERT_EQ(EventJsonParser::GetInstance()->GetPreserveByDomainAndName(FIRST_TEST_DOMAIN, FIRST_TEST_NAME), true);
    auto configBaseInfo = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(FIRST_TEST_DOMAIN,
        FIRST_TEST_NAME);
    ASSERT_FALSE(configBaseInfo.has_value());
}

/**
 * @tc.name: EventJsonParserTest002
 * @tc.desc: hisysevent def file been updated
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(EventJsonParserTest, EventJsonParserTest002, testing::ext::TestSize.Level0)
{
    RenameDefFile("hisysevent_normal.def", "hisysevent.def");
    RemoveConfigVerFile();
    EventJsonParser::GetInstance()->ReadDefFile(); // init to read def file

    EventJsonParser::GetInstance()->OnConfigUpdate();

    auto configBaseInfo = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(FIRST_TEST_DOMAIN,
        FIRST_TEST_NAME);
    ASSERT_TRUE(configBaseInfo.has_value());
    ASSERT_EQ(configBaseInfo->keyConfig.privacy, PRIVACY_LEVEL_SECRET);

    ASSERT_EQ(EventJsonParser::GetInstance()->GetTagByDomainAndName(FIRST_TEST_DOMAIN, FIRST_TEST_NAME),
        "FIRST_TEST_CASE");
    ASSERT_EQ(EventJsonParser::GetInstance()->GetTypeByDomainAndName(FIRST_TEST_DOMAIN, FIRST_TEST_NAME),
        FIRST_TEST_EVENT_TYPE);
    ASSERT_EQ(EventJsonParser::GetInstance()->GetPreserveByDomainAndName(FIRST_TEST_DOMAIN, FIRST_TEST_NAME), false);
    configBaseInfo = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(FIRST_TEST_DOMAIN,
        FIRST_TEST_NAME);
    ASSERT_TRUE(configBaseInfo.has_value());
    ASSERT_FALSE(configBaseInfo->keyConfig.preserve);
    ASSERT_EQ(configBaseInfo->keyConfig.privacy, PRIVACY_LEVEL_SECRET);

    ASSERT_EQ(EventJsonParser::GetInstance()->GetTagByDomainAndName(SECOND_TEST_DOMAIN, SECOND_TEST_NAME),
        "SECOND_TEST_CASE");
    ASSERT_EQ(EventJsonParser::GetInstance()->GetTypeByDomainAndName(SECOND_TEST_DOMAIN, SECOND_TEST_NAME),
        SECOND_TEST_EVENT_TYPE);
    ASSERT_EQ(EventJsonParser::GetInstance()->GetPreserveByDomainAndName(SECOND_TEST_DOMAIN, SECOND_TEST_NAME), true);
    configBaseInfo = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(SECOND_TEST_DOMAIN,
        SECOND_TEST_NAME);
    ASSERT_TRUE(configBaseInfo.has_value());
    ASSERT_TRUE(configBaseInfo->keyConfig.preserve);
    ASSERT_EQ(configBaseInfo->keyConfig.privacy, DEFAULT_PRIVACY);

    // valid domain, invalid name
    configBaseInfo = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(FIRST_TEST_DOMAIN, "INVALID_NAME");
    ASSERT_FALSE(configBaseInfo.has_value());

    RenameDefFile("hisysevent_update.def", "hisysevent.def");
    RemoveConfigVerFile();
    EventJsonParser::GetInstance()->OnConfigUpdate();

    auto firstEventUpdated = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(FIRST_TEST_DOMAIN,
        FIRST_TEST_NAME);
    ASSERT_TRUE(firstEventUpdated.has_value());
    ASSERT_EQ(firstEventUpdated->keyConfig.privacy, PRIVACY_LEVEL_SENSITIVE);
    auto thirdEventUpdated = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName("THIRD_TEST_DOMAIN",
        "THIRD_TEST_NAME");
    ASSERT_TRUE(thirdEventUpdated.has_value());
    ASSERT_EQ(thirdEventUpdated->keyConfig.privacy, PRIVACY_LEVEL_SECRET);
}

/**
 * @tc.name: EventJsonParserTest003
 * @tc.desc: get all export events which is configured to export from def from by calling GetAllCollectEvents
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(EventJsonParserTest, EventJsonParserTest003, testing::ext::TestSize.Level0)
{
    RenameDefFile("hisysevent_with_collect.def", "hisysevent.def");
    RemoveConfigVerFile();
    EventJsonParser::GetInstance()->ReadDefFile(); // init to read def file

    EventJsonParser::GetInstance()->OnConfigUpdate();

    ExportEventList list;
    EventJsonParser::GetInstance()->GetAllCollectEvents(list, -1); // -1 means no filter
    ASSERT_EQ(list.size(), 2); // 2 is the expected length

    auto firstDomainDef = list.find(FIRST_TEST_DOMAIN);
    ASSERT_NE(firstDomainDef, list.end());
    ASSERT_FALSE(IsVectorContain(firstDomainDef->second, FIRST_TEST_NAME));
    ASSERT_TRUE(IsVectorContain(firstDomainDef->second, SECOND_TEST_NAME));
    ASSERT_TRUE(IsVectorContain(firstDomainDef->second, THIRD_TEST_NAME));
    ASSERT_FALSE(IsVectorContain(firstDomainDef->second, FORTH_TEST_NAME));

    auto secondDomainDef = list.find(SECOND_TEST_DOMAIN);
    ASSERT_NE(secondDomainDef, list.end());
    ASSERT_TRUE(IsVectorContain(secondDomainDef->second, FIRST_TEST_NAME));
    ASSERT_TRUE(IsVectorContain(secondDomainDef->second, SECOND_TEST_NAME));
    ASSERT_TRUE(IsVectorContain(secondDomainDef->second, THIRD_TEST_NAME));
    ASSERT_FALSE(IsVectorContain(secondDomainDef->second, FORTH_TEST_NAME));

    ExportEventList list2;
    EventJsonParser::GetInstance()->GetAllCollectEvents(list2, 180); // filt event whose report interval is 180
    ASSERT_FALSE(list2.empty());

    ExportEventList list3;
    EventJsonParser::GetInstance()->GetAllCollectEvents(list3, 0); // filt event whose report interval is 0
    ASSERT_EQ(list3.size(), 2); // 2 is the expected length

    ExportEventList list4;
    EventJsonParser::GetInstance()->GetAllCollectEvents(list4, 1821); // filt event whose report interval is 1821
    ASSERT_TRUE(list4.empty());
}

/**
 * @tc.name: EventJsonParserTest004
 * @tc.desc: parse def file which contains a non-object event content, verify no crash and valid events still parsed
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(EventJsonParserTest, EventJsonParserTest004, testing::ext::TestSize.Level0)
{
    RenameDefFile("hisysevent_non_object_event.def", "hisysevent.def");
    RemoveConfigVerFile();
    EventJsonParser::GetInstance()->ReadDefFile(); // init to read def file

    EventJsonParser::GetInstance()->OnConfigUpdate();

    // the valid event in the same domain should be parsed correctly
    auto validBaseInfo = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(
        "NON_OBJECT_EVENT_DOMAIN", "VALID_EVENT");
    ASSERT_TRUE(validBaseInfo.has_value());
    ASSERT_EQ(EventJsonParser::GetInstance()->GetTypeByDomainAndName("NON_OBJECT_EVENT_DOMAIN", "VALID_EVENT"),
        FIRST_TEST_EVENT_TYPE);
    ASSERT_EQ(EventJsonParser::GetInstance()->GetTagByDomainAndName("NON_OBJECT_EVENT_DOMAIN", "VALID_EVENT"),
        "NON_OBJECT_TEST_CASE");
    // the non-object event should be handled gracefully without crash, getting default empty tag
    auto invalidBaseInfo = EventJsonParser::GetInstance()->GetDefinedBaseInfoByDomainName(
        "NON_OBJECT_EVENT_DOMAIN", "INVALID_NON_OBJECT_EVENT");
    ASSERT_TRUE(invalidBaseInfo.has_value());
    ASSERT_EQ(EventJsonParser::GetInstance()->GetTagByDomainAndName("NON_OBJECT_EVENT_DOMAIN",
        "INVALID_NON_OBJECT_EVENT"), "");
}

/**
 * @tc.name: EventJsonParserTest005
 * @tc.desc: parse action from def
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(EventJsonParserTest, EventJsonParserTest005, testing::ext::TestSize.Level0)
{
    RenameDefFile("hisysevent_action.def", "hisysevent.def");
    RemoveConfigVerFile();
    EventJsonParser::GetInstance()->ReadDefFile(); // init to read def file

    EventJsonParser::GetInstance()->OnConfigUpdate();

    // the valid event in the same domain should be parsed correctly
    auto action = EventJsonParser::GetInstance()->GetActionByDomainAndName(FIRST_TEST_DOMAIN, FIRST_TEST_NAME);
    ASSERT_EQ(action, SUPPORT_SUBSCRIBE_EVENT);
    action = EventJsonParser::GetInstance()->GetActionByDomainAndName(FIRST_TEST_DOMAIN, SECOND_TEST_NAME);
    ASSERT_EQ(action, SYS_PROCESS_EVENT);
    action = EventJsonParser::GetInstance()->GetActionByDomainAndName(SECOND_TEST_DOMAIN, FIRST_TEST_NAME);
    ASSERT_EQ(action, SUPPORT_SUBSCRIBE_EVENT);
    action = EventJsonParser::GetInstance()->GetActionByDomainAndName(SECOND_TEST_DOMAIN, SECOND_TEST_NAME);
    ASSERT_EQ(action, SUPPORT_SUBSCRIBE_EVENT);
}

/**
 * @tc.name: EventJsonParserTest006
 * @tc.desc: parse action boundary values from def
 * @tc.type: FUNC
 * @tc.require: IBIY90
 */
HWTEST_F(EventJsonParserTest, EventJsonParserTest006, testing::ext::TestSize.Level0)
{
    RenameDefFile("hisysevent_action.def", "hisysevent.def");
    RemoveConfigVerFile();
    EventJsonParser::GetInstance()->ReadDefFile(); // init to read def file

    EventJsonParser::GetInstance()->OnConfigUpdate();

    // action=0 is below SYS_PROCESS_EVENT, should be clamped to SUPPORT_SUBSCRIBE_EVENT
    auto action = EventJsonParser::GetInstance()->GetActionByDomainAndName("THIRD_TEST_DOMAIN", THIRD_TEST_NAME);
    ASSERT_EQ(action, SUPPORT_SUBSCRIBE_EVENT);
    // action=2 is within valid range [1, 3], should be kept as-is
    action = EventJsonParser::GetInstance()->GetActionByDomainAndName("THIRD_TEST_DOMAIN", FORTH_TEST_NAME);
    ASSERT_EQ(action, static_cast<uint8_t>(2));
    // action=3 equals SUPPORT_SUBSCRIBE_EVENT, should be kept as-is
    action = EventJsonParser::GetInstance()->GetActionByDomainAndName("THIRD_TEST_DOMAIN", "FIFTH_TEST_NAME");
    ASSERT_EQ(action, SUPPORT_SUBSCRIBE_EVENT);
    // non-existent domain should return default SUPPORT_SUBSCRIBE_EVENT
    action = EventJsonParser::GetInstance()->GetActionByDomainAndName("NON_EXISTENT_DOMAIN", "NON_EXISTENT_NAME");
    ASSERT_EQ(action, SUPPORT_SUBSCRIBE_EVENT);
    // non-existent name in valid domain should return default SUPPORT_SUBSCRIBE_EVENT
    action = EventJsonParser::GetInstance()->GetActionByDomainAndName("THIRD_TEST_DOMAIN", "NON_EXISTENT_NAME");
    ASSERT_EQ(action, SUPPORT_SUBSCRIBE_EVENT);
}
} // namespace HiviewDFX
} // namespace OHOS
