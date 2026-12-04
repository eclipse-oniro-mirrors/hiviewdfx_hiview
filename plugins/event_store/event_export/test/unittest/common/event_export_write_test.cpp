/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#include "event_export_write_test.h"

#include <memory>

#include "event_export_util.h"
#include "event_write_strategy_factory.h"
#include "export_event_packager.h"
#include "export_file_writer.h"
#include "export_json_file_builder.h"
#include "file_util.h"
#include "parameter.h"
#include "parameter_ex.h"

namespace OHOS {
namespace HiviewDFX {
namespace {
const std::string MODULE_NAME = "TEST_MODULE";
const std::string EXPORT_DIR = "/data/test/";
const std::string TEST_DOMAIN = "TEST_DOMAIN";
const std::string TEST_EVENT_NAME = "TEST_NAME";
const EventVersion EVENT_VER {
    "SV0.0.1",
    "PV0.0.2",
};
constexpr int64_t MAX_FILE_SIZE = 2000000;
constexpr int32_t UID = 100;
// 64-bit integers exceeding the 2^53 precision limit of double-based JSON parsers.
const std::string UINT64_MAX_STR = "18446744073709551615";
const std::string INT64_MIN_STR = "-9223372036854775808";
const std::string BIG_UINT_STR = "9007199254740993";

std::string BuildEventStr()
{
    return R"~({"domain_":"TEST_DOMAIN","name_":"TEST_NAME","type_":4,"time_":1746415896989,"tz_":"+0000",
        "pid_":1,"tid_":1,"uid_":0,"log_":0,"id_":"17708195254699639651","PARAM1":"teecd","PARAM2":2317,
        "period_seq_":"","level_":"CRITICAL","seq_":76258})~";
}

std::shared_ptr<CachedEvent> BuildCacheEvent()
{
    std::string eventStr = BuildEventStr();
    return std::make_shared<CachedEvent>(EVENT_VER, TEST_DOMAIN, TEST_EVENT_NAME, eventStr, UID);
}

WriteStrategyParam BuildWriteStrategyParam()
{
    return WriteStrategyParam {
        MODULE_NAME,
        EXPORT_DIR,
        EVENT_VER,
        UID,
    };
}

void BuildCachedEventMap(CachedEventMap& cachedEventMap)
{
    cachedEventMap.emplace(TEST_DOMAIN, std::vector<std::pair<std::string, std::string>> {
        std::make_pair(TEST_EVENT_NAME, BuildEventStr()),
    });
}

// Event string containing 64-bit integers that exceed the 2^53 precision limit of
// double-based JSON parsers. The original text must survive export verbatim.
std::string BuildBigIntEventStr()
{
    return R"~({"domain_":"TEST_DOMAIN","name_":"BIG_INT_EVENT","type_":4,"time_":1746415896989,)~"
        R"~("UINT64_MAX":)~" + UINT64_MAX_STR +
        R"~(,"INT64_MIN":)~" + INT64_MIN_STR +
        R"~(,"BIG_UINT":)~" + BIG_UINT_STR +
        R"~(,"UINT64_ARR":[)~" + UINT64_MAX_STR + "," + BIG_UINT_STR + "]}";
}

// Verifies the exported string is a syntactically valid JSON document without
// relying on cJSON numeric semantics (only structural validity is checked).
void AssertValidJson(const std::string& jsonStr)
{
    cJSON* root = cJSON_Parse(jsonStr.c_str());
    ASSERT_NE(root, nullptr);
    cJSON_Delete(root);
}

void AssertWroteFiles(const std::string& srcFile, const std::string& destFile)
{
    ASSERT_NE(srcFile.find("U100"), std::string::npos);
    ASSERT_NE(destFile.find("U100"), std::string::npos);
    ASSERT_EQ(FileUtil::ExtractFileName(srcFile).size(), FileUtil::ExtractFileName(destFile).size());
}

std::string GenerateDevId()
{
    constexpr int32_t idLen = 65;
    char id[idLen] = {0};
    if (GetDevUdid(id, idLen) == 0) {
        return std::string(id);
    }
    return "";
}
}

void EventExportWriteTest::SetUpTestCase()
{
}

void EventExportWriteTest::TearDownTestCase()
{
}

void EventExportWriteTest::SetUp()
{
}

void EventExportWriteTest::TearDown()
{
}

/**
 * @tc.name: EventExportWriteTest001
 * @tc.desc: Test apis of ExportEventPackager
 * @tc.type: FUNC
 * @tc.require: issueIC607P
 */
HWTEST_F(EventExportWriteTest, EventExportWriteTest001, testing::ext::TestSize.Level3)
{
    ExportEventPackager packager(MODULE_NAME, EXPORT_DIR, EVENT_VER, UID, MAX_FILE_SIZE);
    std::string eventStr = BuildEventStr();
    ASSERT_TRUE(packager.AppendEvent(TEST_DOMAIN, TEST_EVENT_NAME, eventStr));
    packager.ClearPackagedFiles();
    ASSERT_TRUE(packager.AppendEvent(TEST_DOMAIN, TEST_EVENT_NAME, eventStr));
    ASSERT_TRUE(packager.Package());
    packager.HandlePackagedFiles();
    ASSERT_TRUE(packager.Package());
}

/**
 * @tc.name: EventExportWriteTest002
 * @tc.desc: Test apis of EventWriteStrategyFactory & WriteZipFileStrategy
 * @tc.type: FUNC
 * @tc.require: issueIC607P
 */
HWTEST_F(EventExportWriteTest, EventExportWriteTest002, testing::ext::TestSize.Level3)
{
    auto strategy = EventWriteStrategyFactory::GetWriteStrategy(StrategyType::ZIP_JSON_FILE);
    ASSERT_NE(strategy, nullptr);
    ASSERT_EQ(strategy->GetPackagerKey(BuildCacheEvent()), "SV0.0.1_PV0.0.2_100");
    auto eventStr = BuildEventStr();
    ASSERT_FALSE(strategy->Write(eventStr, nullptr));

    auto strategyParam = BuildWriteStrategyParam();
    strategy->SetWriteStrategyParam(strategyParam);
    ASSERT_TRUE(strategy->Write(eventStr, [this] (const std::string& srcPath,
        const std::string& destPath) {
        AssertWroteFiles(srcPath, destPath);
    }));
}

/**
 * @tc.name: EventExportWriteTest003
 * @tc.desc: Test apis of ExportJsonFileBuilder
 * @tc.type: FUNC
 * @tc.require: issueIC607P
 */
HWTEST_F(EventExportWriteTest, EventExportWriteTest003, testing::ext::TestSize.Level3)
{
    std::shared_ptr<ExportFileBaseBuilder> builder = std::make_shared<ExportJsonFileBuilder>(EVENT_VER);
    ASSERT_NE(builder, nullptr);
    CachedEventMap events;
    BuildCachedEventMap(events);
    std::string buildStr;
    ASSERT_TRUE(builder->Build(events, buildStr));
    ASSERT_GT(buildStr.size(), 0);
}


/**
 * @tc.name: EventExportWriteTest004
 * @tc.desc: Test apis of ExportFileWriter
 * @tc.type: FUNC
 * @tc.require: issueIC607P
 */
HWTEST_F(EventExportWriteTest, EventExportWriteTest004, testing::ext::TestSize.Level3)
{
    ExportFileWriter fileWriter;
    fileWriter.SetExportFileWroteListener([this] (const std::string& srcPath,
        const std::string& destPath) {
        AssertWroteFiles(srcPath, destPath);
    });
    CachedEventMap events;
    BuildCachedEventMap(events);
    auto strategyParam = BuildWriteStrategyParam();
    ASSERT_FALSE(fileWriter.Write(nullptr, events, strategyParam));
    ASSERT_TRUE(fileWriter.Write(std::make_shared<ExportJsonFileBuilder>(EVENT_VER), events,
        strategyParam));
}

/**
 * @tc.name: EventExportWriteTest005
 * @tc.desc: Test apis of EventExportUtil
 * @tc.type: FUNC
 * @tc.require: issueIC607P
 */
HWTEST_F(EventExportWriteTest, EventExportWriteTest005, testing::ext::TestSize.Level3)
{
    auto deviceId = EventExportUtil::GetDeviceId();
    if (Parameter::GetUserType() == Parameter::USER_TYPE_OVERSEA_COMMERCIAL) {
        ASSERT_EQ(deviceId, Parameter::GetString("persist.hiviewdfx.priv.packid", ""));
    } else {
        ASSERT_EQ(deviceId, GenerateDevId());
    }
}

/**
 * @tc.name: EventExportWriteTest006
 * @tc.desc: Test ExportJsonFileBuilder keeps uint64/int64 precision beyond 2^53
 * @tc.type: FUNC
 */
HWTEST_F(EventExportWriteTest, EventExportWriteTest006, testing::ext::TestSize.Level3)
{
    CachedEventMap events;
    events.emplace(TEST_DOMAIN, std::vector<std::pair<std::string, std::string>> {
        std::make_pair("BIG_INT_EVENT", BuildBigIntEventStr()),
    });
    ExportJsonFileBuilder builder(EVENT_VER);
    std::string buildStr;
    ASSERT_TRUE(builder.Build(events, buildStr));

    // Original integer literals must be preserved verbatim.
    ASSERT_NE(buildStr.find(UINT64_MAX_STR), std::string::npos);
    ASSERT_NE(buildStr.find(INT64_MIN_STR), std::string::npos);
    ASSERT_NE(buildStr.find(BIG_UINT_STR), std::string::npos);
    ASSERT_NE(buildStr.find("[" + UINT64_MAX_STR + "," + BIG_UINT_STR + "]"), std::string::npos);

    // Whole document must still be valid JSON.
    AssertValidJson(buildStr);
}

/**
 * @tc.name: EventExportWriteTest007
 * @tc.desc: Test ExportJsonFileBuilder with multiple events and multiple domains
 * @tc.type: FUNC
 */
HWTEST_F(EventExportWriteTest, EventExportWriteTest007, testing::ext::TestSize.Level3)
{
    CachedEventMap events;
    events.emplace(TEST_DOMAIN, std::vector<std::pair<std::string, std::string>> {
        std::make_pair(TEST_EVENT_NAME, BuildEventStr()),
        std::make_pair("BIG_INT_EVENT", BuildBigIntEventStr()),
    });
    events.emplace("TEST_DOMAIN_2", std::vector<std::pair<std::string, std::string>> {
        std::make_pair(TEST_EVENT_NAME, BuildEventStr()),
    });
    ExportJsonFileBuilder builder(EVENT_VER);
    std::string buildStr;
    ASSERT_TRUE(builder.Build(events, buildStr));

    // Both domains are exported.
    ASSERT_NE(buildStr.find("\"NAME\":\"TEST_DOMAIN\""), std::string::npos);
    ASSERT_NE(buildStr.find("\"NAME\":\"TEST_DOMAIN_2\""), std::string::npos);

    // Large integers from the multi-event domain remain intact.
    ASSERT_NE(buildStr.find(UINT64_MAX_STR), std::string::npos);
    ASSERT_NE(buildStr.find(INT64_MIN_STR), std::string::npos);
    ASSERT_NE(buildStr.find(BIG_UINT_STR), std::string::npos);

    AssertValidJson(buildStr);
}

/**
 * @tc.name: EventExportWriteTest008
 * @tc.desc: Test ExportJsonFileBuilder with empty event vectors and empty map
 * @tc.type: FUNC
 */
HWTEST_F(EventExportWriteTest, EventExportWriteTest008, testing::ext::TestSize.Level3)
{
    // Domain with an empty events vector must be skipped, leaving DOMAINS empty.
    CachedEventMap emptyEventsMap;
    emptyEventsMap.emplace(TEST_DOMAIN, std::vector<std::pair<std::string, std::string>> {});
    ExportJsonFileBuilder builder(EVENT_VER);
    std::string buildStr;
    ASSERT_TRUE(builder.Build(emptyEventsMap, buildStr));
    ASSERT_NE(buildStr.find("\"DOMAINS\":[]"), std::string::npos);
    AssertValidJson(buildStr);

    // Completely empty CachedEventMap must also succeed with an empty DOMAINS array.
    CachedEventMap emptyMap;
    std::string emptyBuildStr;
    ASSERT_TRUE(builder.Build(emptyMap, emptyBuildStr));
    ASSERT_NE(emptyBuildStr.find("\"DOMAINS\":[]"), std::string::npos);
    AssertValidJson(emptyBuildStr);
}
} // namespace HiviewDFX
} // namespace OHOS