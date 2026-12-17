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

#include <gtest/gtest.h>
#include <map>

#include "file_util.h"
#include "time_util.h"
#include "log_store_ex.h"
#include "log_file.h"
#include "event_field_validator.h"

#define private public
#include "freeze_manager.h"
#undef private


using namespace testing::ext;
namespace OHOS {
namespace HiviewDFX {
const char LOG_FILE_PATH[] = "/data/log/hiview/log_store_test/";
class FreezeManagerTest : public testing::Test {
public:
    std::shared_ptr<FreezeManager> freezeManager = nullptr;

    FreezeManagerTest()
    {}
    ~FreezeManagerTest()
    {}
    static void SetUpTestCase(void);
    static void TearDownTestCase(void);
    void SetUp();
    void TearDown();
};

void FreezeManagerTest::SetUpTestCase(void)
{}

void FreezeManagerTest::TearDownTestCase(void)
{}

void FreezeManagerTest::SetUp(void)
{
    freezeManager = FreezeManager::GetInstance();
}

void FreezeManagerTest::TearDown(void)
{}

/**
 * @tc.name: CreateLogFileFilter_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, CreateLogFileFilter_001, TestSize.Level0)
{
    LogStoreEx::LogFileFilter filter1 = freezeManager->CreateLogFileFilter(0, "FreezeManagerTest");
    EXPECT_TRUE(filter1 != nullptr);
    LogStoreEx::LogFileFilter filter2 = freezeManager->CreateLogFileFilter(0, "111");
    EXPECT_TRUE(filter2 != nullptr);
    int32_t id = freezeManager->GetUidFromFileName("com.ohos.sceneboard");
    EXPECT_TRUE(id >= 0);
}

/**
 * @tc.name: InitLogStore_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, InitLogStore_001, TestSize.Level0)
{
    freezeManager->InitLogStore();
    EXPECT_TRUE(freezeManager->eventLogStore_ != nullptr);
    EXPECT_TRUE(freezeManager->freezeExtLogStore_ != nullptr);
    EXPECT_TRUE(freezeManager->freezeDetectorLogStore_ != nullptr);
}

/**
 * @tc.name: GetFreezeLogFd_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, GetFreezeLogFd_001, TestSize.Level0)
{
    std::string fileName = "/data/log/test";
    int ret = freezeManager->GetFreezeLogFd(FreezeLogType::EVENTLOG, fileName);
    EXPECT_EQ(ret, -1);
}

/**
 * @tc.name: GetFreezeLogFd_002
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, GetFreezeLogFd_002, TestSize.Level0)
{
    std::string fileName = "/data/log/test";
    int ret = freezeManager->GetFreezeLogFd(FreezeLogType::FREEZE_DETECTOR, fileName);
    EXPECT_EQ(ret, -1);
}

/**
 * @tc.name: GetFreezeLogFd_003
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, GetFreezeLogFd_003, TestSize.Level0)
{
    std::string fileName = "/data/log/test";
    int ret = freezeManager->GetFreezeLogFd(FreezeLogType::FREEZE_EXT, fileName);
    EXPECT_EQ(ret, -1);
}

/**
 * @tc.name: GetAppFreezeFile_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, GetAppFreezeFile_001, TestSize.Level3)
{
    std::string testFile = "/data/test/log/testFile";
    auto ret = freezeManager->GetAppFreezeFile(testFile);
    EXPECT_TRUE(ret.empty());
}

/**
 * @tc.name: GetAppFreezeFile_002
 * @tc.desc: verify GetAppFreezeFile returns empty when file read fails
 */
HWTEST_F(FreezeManagerTest, GetAppFreezeFile_002, TestSize.Level3)
{
    // accepted read path prefix but file does not exist -> LoadStringFromFile fails
    std::string nonExistFile = "/data/log/hiview_nonexistent_read_test.log";
    auto ret = freezeManager->GetAppFreezeFile(nonExistFile);
    EXPECT_TRUE(ret.empty());
}

/**
 * @tc.name: SaveFreezeExtInfoToFile_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, SaveFreezeExtInfoToFile_001, TestSize.Level3)
{
    long uid = getuid();
    std::string bundleName = "FreezeManagerTest";
    std::string stackFile = "FreezeManagerTest";
    std::string cpuFile = "FreezeManagerTest";
    auto ret = freezeManager->SaveFreezeExtInfoToFile(uid, bundleName,
        stackFile, cpuFile);
    EXPECT_TRUE(ret.empty());
}

/**
 * @tc.name: SaveFreezeExtInfoToFile_002
 * @tc.desc: verify SaveFreezeExtInfoToFile rejects bundleName with path traversal
 */
HWTEST_F(FreezeManagerTest, SaveFreezeExtInfoToFile_002, TestSize.Level3)
{
    long uid = getuid();
    // bundleName starting with '/' should be rejected
    std::string ret = freezeManager->SaveFreezeExtInfoToFile(uid, "/evil", "", "");
    EXPECT_TRUE(ret.empty());
    // bundleName that is an absolute path should be rejected
    ret = freezeManager->SaveFreezeExtInfoToFile(uid, "/../etc", "", "");
    EXPECT_TRUE(ret.empty());
    // bundleName containing path traversal should still be rejected
    ret = freezeManager->SaveFreezeExtInfoToFile(uid, "../etc", "", "");
    EXPECT_TRUE(ret.empty());
    // bundleName with backslash should still be rejected
    ret = freezeManager->SaveFreezeExtInfoToFile(uid, "test\\path", "", "");
    EXPECT_TRUE(ret.empty());
}

/**
 * @tc.name: ReduceLogFileListSize_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, ReduceLogFileListSize_001, TestSize.Level3)
{
    std::vector<LogFile> fileList;
    int32_t maxNum = -1;
    freezeManager->ReduceLogFileListSize(fileList, maxNum);
    EXPECT_EQ(fileList.size(), 0);
}

/**
 * @tc.name: ReduceLogFileListSize_002
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, ReduceLogFileListSize_002, TestSize.Level3)
{
    std::vector<LogFile> fileList;
    int32_t maxNum = 1;
    freezeManager->ReduceLogFileListSize(fileList, maxNum);
    EXPECT_EQ(fileList.size(), 0);
}

/**
 * @tc.name: ReduceLogFileListSize_003
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, ReduceLogFileListSize_003, TestSize.Level3)
{
    std::vector<LogFile> fileList;
    const std::string testLogDir = std::string(LOG_FILE_PATH);
    FileUtil::ForceRemoveDirectory(testLogDir);
    fileList.push_back(LogFile(testLogDir));
    int32_t maxNum = 0;
    freezeManager->ReduceLogFileListSize(fileList, maxNum);
    EXPECT_EQ(fileList.size(), 1);
}

/**
 * @tc.name: ClearFreezeExt_Test_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, ClearFreezeExt_Test_001, TestSize.Level3)
{
    freezeManager->freezeExtLogStore_ = nullptr;
    int32_t maxNum = 10; // test value
    freezeManager->ClearFreezeExtIfNeed(maxNum);
    freezeManager->ClearSameFreezeExtIfNeed(getuid(), maxNum);
    freezeManager->InitFreezeExtLogStore();
    EXPECT_TRUE(freezeManager->freezeExtLogStore_ != nullptr);
}

/**
 * @tc.name: ClearSameFreezeExtIfNeed_Test_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, ClearSameFreezeExtIfNeed_Test_001, TestSize.Level3)
{
    if (!freezeManager->freezeExtLogStore_) {
        freezeManager->InitFreezeExtLogStore();
    }
    int32_t maxNum = 10; // test value
    freezeManager->ClearSameFreezeExtIfNeed(getuid(), maxNum);
    EXPECT_TRUE(freezeManager != nullptr);
}

/**
 * @tc.name: ClearFreezeExtIfNeed_Test_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, ClearFreezeExtIfNeed_Test_001, TestSize.Level3)
{
    if (!freezeManager->freezeExtLogStore_) {
        freezeManager->InitFreezeExtLogStore();
    }
    int32_t maxNum = 10; // test value
    freezeManager->ClearFreezeExtIfNeed(maxNum);
    EXPECT_TRUE(freezeManager != nullptr);
}

/**
 * @tc.name: ParseLogEntry_001
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, ParseLogEntry_001, TestSize.Level3)
{
    EXPECT_TRUE(freezeManager != nullptr);
    std::string testValue = "";
    std::map<std::string, std::string> sectionMaps;
    freezeManager->ParseLogEntry(testValue, sectionMaps);
    testValue = "ParseLogEntry:001,ParseLogEntry123:1234";
    freezeManager->ParseLogEntry(testValue, sectionMaps);
    EXPECT_TRUE(sectionMaps.size() > 0);
}

/**
 * @tc.name: ParseLogEntry_002
 * @tc.desc: Test ParseLogEntry with empty input does not modify sectionMaps
 */
HWTEST_F(FreezeManagerTest, ParseLogEntry_002, TestSize.Level3)
{
    EXPECT_TRUE(freezeManager != nullptr);
    std::map<std::string, std::string> sectionMaps;
    sectionMaps["existing_key"] = "existing_value";
    freezeManager->ParseLogEntry("", sectionMaps);
    EXPECT_EQ(sectionMaps.size(), static_cast<size_t>(1));
    EXPECT_EQ(sectionMaps["existing_key"], "existing_value");
}

/**
 * @tc.name: FillProcMemory Test
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, FillProcMemory_Test_001, TestSize.Level3)
{
    std::string procStatm;
    int pid = getpid();
    std::map<std::string, std::string> sectionMaps;
    freezeManager->FillProcMemory(procStatm, -1, sectionMaps);
    freezeManager->FillProcMemory(procStatm, pid, sectionMaps);
    EXPECT_TRUE(sectionMaps.size() > 0);
    freezeManager->FillProcMemory(procStatm, 1, sectionMaps);
    EXPECT_TRUE(sectionMaps.size() > 0);
    procStatm = "925867 206755 78784 17 0 193490 0";
    freezeManager->FillProcMemory(procStatm, pid, sectionMaps);
    EXPECT_TRUE(sectionMaps.size() > 0);
}

/**
 * @tc.name: GetDightStrArr Test
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, GetDightStrArr_Test_001, TestSize.Level3)
{
    std::string target = "test arr";
    auto numStrArr = freezeManager->GetDightStrArr(target);
    EXPECT_TRUE(numStrArr.size() > 0);
    target = "abc abc 123";
    numStrArr = freezeManager->GetDightStrArr(target);
    EXPECT_TRUE(numStrArr.size() > 0);
    target = "0 0 123 123";
    numStrArr = freezeManager->GetDightStrArr(target);
    EXPECT_TRUE(numStrArr.size() > 0);
}

/**
 * @tc.name: InsertTraceName and GetTraceName test
 * @tc.desc: FreezeManager
 */
HWTEST_F(FreezeManagerTest, FreezeManagerTest_001, TestSize.Level3)
{
    int64_t execCapacity = 7;
    std::string traceName = "traceName_";
    for (int64_t i = 0; i < execCapacity; i++) {
        FreezeManager::GetInstance()->InsertTraceName(i, traceName + std::to_string(i));
        if (i == execCapacity - 2) {
            FreezeManager::GetInstance()->InsertTraceName(i, traceName + std::to_string(i));
        }
    }
    EXPECT_EQ(FreezeManager::GetInstance()->GetTraceName(0), "Trace not needed, already dumping, or not found");
    EXPECT_EQ(FreezeManager::GetInstance()->GetTraceName(6), "traceName_6");
}

/**
 * @tc.name: ContainPathTraversal_001
 * @tc.desc: EventFieldValidator
 */
HWTEST_F(FreezeManagerTest, ContainPathTraversal_001, TestSize.Level3)
{
    EXPECT_TRUE(EventFieldValidator::ContainPathTraversal("../etc/passwd"));
    EXPECT_TRUE(EventFieldValidator::ContainPathTraversal("/data/log/../etc"));
    EXPECT_FALSE(EventFieldValidator::ContainPathTraversal("test\\path"));
    EXPECT_TRUE(EventFieldValidator::ContainPathTraversal(std::string("test\0path", 9)));
    EXPECT_FALSE(EventFieldValidator::ContainPathTraversal("/data/log/eventlog"));
    EXPECT_FALSE(EventFieldValidator::ContainPathTraversal("normal_path"));
    EXPECT_FALSE(EventFieldValidator::ContainPathTraversal(""));
}

/**
 * @tc.name: IsValidDumpTarget_001
 * @tc.desc: targetPid < 0 rejected
 */
HWTEST_F(FreezeManagerTest, IsValidDumpTarget_001, TestSize.Level3)
{
    EXPECT_FALSE(FreezeManager::IsValidDumpTarget(-1, 20010029));
    EXPECT_FALSE(FreezeManager::IsValidDumpTarget(-100, 5523));
}

/**
 * @tc.name: IsValidDumpTarget_002
 * @tc.desc: targetPid == 0 allowed (hisysevent events without PID field)
 */
HWTEST_F(FreezeManagerTest, IsValidDumpTarget_002, TestSize.Level3)
{
    EXPECT_TRUE(FreezeManager::IsValidDumpTarget(0, 20010029));
    EXPECT_TRUE(FreezeManager::IsValidDumpTarget(0, 5523));
    EXPECT_TRUE(FreezeManager::IsValidDumpTarget(0, 0));
}

/**
 * @tc.name: IsValidDumpTarget_003
 * @tc.desc: system service writer (uid < MIN_APP_UID) can target any pid
 */
HWTEST_F(FreezeManagerTest, IsValidDumpTarget_003, TestSize.Level3)
{
    EXPECT_TRUE(FreezeManager::IsValidDumpTarget(100, 5523));
    EXPECT_TRUE(FreezeManager::IsValidDumpTarget(5000, 1201));
    EXPECT_TRUE(FreezeManager::IsValidDumpTarget(9999, 0));
}

/**
 * @tc.name: IsValidDumpTarget_004
 * @tc.desc: app writer targeting nonexistent pid rejected (GetUidByPid returns -1)
 */
HWTEST_F(FreezeManagerTest, IsValidDumpTarget_004, TestSize.Level3)
{
    EXPECT_FALSE(FreezeManager::IsValidDumpTarget(999999, 20010029));
}
}
}
