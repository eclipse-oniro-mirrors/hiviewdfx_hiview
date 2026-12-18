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

#include "hiview_zip_util_test.h"

#include <climits>
#include <ctime>
#include <map>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <utime.h>

#include "file_util.h"
#include "hiview_zip_util.h"

namespace OHOS {
namespace HiviewDFX {
namespace {
constexpr char TEST_DIR[] = "/data/test/hiview_zip_util_test/";
constexpr char TEST_SRC_DIR[] = "/data/test/hiview_zip_util_test/src/event/";
constexpr char TEST_FILE1[] = "/data/test/hiview_zip_util_test/src/event/file1.txt";
constexpr char TEST_FILE2[] = "/data/test/hiview_zip_util_test/src/event/file2.txt";
constexpr char TEST_EMPTY_FILE[] = "/data/test/hiview_zip_util_test/src/event/empty.txt";
constexpr char TEST_CONTENT[] = "hiview zip util test content";
constexpr char EMPTY_STRING[] = "";
constexpr int32_t ERROR_GET_HANDLE = 1001; // same as the definition in hiview_zip_util.cpp
constexpr int32_t ERROR_CREATE_ZIP = 1005; // same as the definition in hiview_zip_util.cpp
constexpr int TM_YEAR_BASE = 1900; // tm_year of struct tm is years since 1900
constexpr int DOS_DATE_YEAR_BASE = 1980; // dos date counts years since 1980
constexpr uLong DOS_DATE_MON_OFFSET = 32; // month field starts at bit 5 of dos date
constexpr uLong DOS_DATE_YEAR_OFFSET = 512; // year field starts at bit 9 of dos date
constexpr uLong DOS_TIME_MIN_OFFSET = 32; // minute field starts at bit 5 of dos time
constexpr uLong DOS_TIME_HOUR_OFFSET = 2048; // hour field starts at bit 11 of dos time
constexpr int DOS_TIME_SEC_UNIT = 2; // dos time stores seconds in units of 2
constexpr int DOS_DATE_TIME_BITS = 16; // dos date in high 16 bits and time in low 16 bits
constexpr int TEST_MTIME_YEAR = 2026;
constexpr int TEST_MTIME_MON = 12;
constexpr int TEST_MTIME_DAY = 16;
constexpr int TEST_MTIME_HOUR = 12;
constexpr int TEST_MTIME_MIN = 34;
constexpr int TEST_MTIME_SEC = 56;

time_t GetTestMtime()
{
    struct tm targetTm {};
    targetTm.tm_year = TEST_MTIME_YEAR - TM_YEAR_BASE;
    targetTm.tm_mon = TEST_MTIME_MON - 1;
    targetTm.tm_mday = TEST_MTIME_DAY;
    targetTm.tm_hour = TEST_MTIME_HOUR;
    targetTm.tm_min = TEST_MTIME_MIN;
    targetTm.tm_sec = TEST_MTIME_SEC;
    targetTm.tm_isdst = -1;
    return mktime(&targetTm);
}

void SetPathMtime(const std::string& path, time_t mtime)
{
    struct utimbuf timeBuf = { mtime, mtime };
    utime(path.c_str(), &timeBuf);
}

// convert mtime to dos date, same as zip64local_TmzDateToDosDate in minizip zip.c
uLong ConvertMtimeToDosDate(time_t mtime)
{
    struct tm fileTm {};
    if (localtime_r(&mtime, &fileTm) == nullptr) {
        return 0;
    }
    uLong year = static_cast<uLong>(fileTm.tm_year + TM_YEAR_BASE);
    if (year < DOS_DATE_YEAR_BASE) {
        return 0;
    }
    uLong dosDate = static_cast<uLong>(fileTm.tm_mday) + (DOS_DATE_MON_OFFSET * (fileTm.tm_mon + 1))
        + (DOS_DATE_YEAR_OFFSET * (year - DOS_DATE_YEAR_BASE));
    uLong dosTime = static_cast<uLong>(fileTm.tm_sec / DOS_TIME_SEC_UNIT)
        + (DOS_TIME_MIN_OFFSET * fileTm.tm_min) + (DOS_TIME_HOUR_OFFSET * fileTm.tm_hour);
    return (dosDate << DOS_DATE_TIME_BITS) | dosTime;
}

std::map<std::string, uLong> GetZipEntryDosDates(const std::string& zipPath)
{
    std::map<std::string, uLong> entryDosDates;
    unzFile unzipFile = unzOpen(zipPath.c_str());
    if (unzipFile == nullptr) {
        return entryDosDates;
    }
    unz_global_info globalInfo;
    if (unzGetGlobalInfo(unzipFile, &globalInfo) != UNZ_OK) {
        unzClose(unzipFile);
        return entryDosDates;
    }
    for (uLong index = 0; index < globalInfo.number_entry; ++index) {
        unz_file_info fileInfo;
        char fileName[NAME_MAX] = { 0 };
        if (unzGetCurrentFileInfo(unzipFile, &fileInfo, fileName, sizeof(fileName), NULL, 0, NULL, 0)
            == UNZ_OK) {
            entryDosDates[std::string(fileName)] = fileInfo.dosDate;
        }
        if (unzGoToNextFile(unzipFile) != UNZ_OK) {
            break;
        }
    }
    unzClose(unzipFile);
    return entryDosDates;
}
}

void HiviewZipUtilTest::SetUpTestCase()
{
    FileUtil::ForceCreateDirectory(TEST_SRC_DIR);
    FileUtil::SaveStringToFile(TEST_FILE1, TEST_CONTENT);
    FileUtil::SaveStringToFile(TEST_FILE2, TEST_CONTENT);
    (void)FileUtil::CreateFile(TEST_EMPTY_FILE); // SaveStringToFile does not create file for empty content
    time_t mtime = GetTestMtime();
    SetPathMtime(TEST_FILE1, mtime);
    SetPathMtime(TEST_FILE2, mtime);
    SetPathMtime(TEST_EMPTY_FILE, mtime);
    SetPathMtime(TEST_SRC_DIR, mtime);
}

void HiviewZipUtilTest::TearDownTestCase()
{
    FileUtil::ForceRemoveDirectory(TEST_DIR);
}

void HiviewZipUtilTest::SetUp()
{
}

void HiviewZipUtilTest::TearDown()
{
}

/**
 * @tc.name: HiviewZipUtilTest001
 * @tc.desc: AddFileInZip with KEEP_NONE_PARENT_PATH, entry has no dir prefix and keeps file modify time
 * @tc.type: FUNC
 */
HWTEST_F(HiviewZipUtilTest, HiviewZipUtilTest001, testing::ext::TestSize.Level3)
{
    std::string zipPath = std::string(TEST_DIR) + "test001.zip";
    {
        HiviewZipUnit zipUnit(zipPath);
        ASSERT_TRUE(zipUnit.isValid());
        ASSERT_EQ(zipUnit.AddFileInZip(TEST_FILE1, ZipFileLevel::KEEP_NONE_PARENT_PATH), 0);
    } // zipUnit is destructed and zipClose writes central dir and EOCD into the zip file
    auto entryDosDates = GetZipEntryDosDates(zipPath);
    ASSERT_EQ(entryDosDates.size(), 1); // no dir entry when entry name has no dir prefix
    ASSERT_NE(entryDosDates.find("file1.txt"), entryDosDates.end());
    ASSERT_EQ(entryDosDates["file1.txt"], ConvertMtimeToDosDate(GetTestMtime()));
}

/**
 * @tc.name: HiviewZipUtilTest002
 * @tc.desc: AddFileInZip with KEEP_ONE_PARENT_PATH, dir entry is added and keeps dir modify time
 * @tc.type: FUNC
 */
HWTEST_F(HiviewZipUtilTest, HiviewZipUtilTest002, testing::ext::TestSize.Level3)
{
    std::string zipPath = std::string(TEST_DIR) + "test002.zip";
    {
        HiviewZipUnit zipUnit(zipPath);
        ASSERT_TRUE(zipUnit.isValid());
        ASSERT_EQ(zipUnit.AddFileInZip(TEST_FILE1, ZipFileLevel::KEEP_ONE_PARENT_PATH), 0);
    }
    auto entryDosDates = GetZipEntryDosDates(zipPath);
    ASSERT_EQ(entryDosDates.size(), 2); // one dir entry and one file entry
    ASSERT_NE(entryDosDates.find("event/"), entryDosDates.end());
    ASSERT_NE(entryDosDates.find("event/file1.txt"), entryDosDates.end());
    ASSERT_EQ(entryDosDates["event/"], ConvertMtimeToDosDate(GetTestMtime()));
    ASSERT_EQ(entryDosDates["event/file1.txt"], ConvertMtimeToDosDate(GetTestMtime()));
}

/**
 * @tc.name: HiviewZipUtilTest003
 * @tc.desc: AddFileInZip twice with files in the same dir, dir entry is added only once
 * @tc.type: FUNC
 */
HWTEST_F(HiviewZipUtilTest, HiviewZipUtilTest003, testing::ext::TestSize.Level3)
{
    std::string zipPath = std::string(TEST_DIR) + "test003.zip";
    {
        HiviewZipUnit zipUnit(zipPath);
        ASSERT_TRUE(zipUnit.isValid());
        ASSERT_EQ(zipUnit.AddFileInZip(TEST_FILE1, ZipFileLevel::KEEP_ONE_PARENT_PATH), 0);
        ASSERT_EQ(zipUnit.AddFileInZip(TEST_FILE2, ZipFileLevel::KEEP_ONE_PARENT_PATH), 0);
    }
    auto entryDosDates = GetZipEntryDosDates(zipPath);
    ASSERT_EQ(entryDosDates.size(), 3); // dir entry is deduplicated
    ASSERT_EQ(entryDosDates.count("event/"), 1);
    ASSERT_NE(entryDosDates.find("event/file1.txt"), entryDosDates.end());
    ASSERT_NE(entryDosDates.find("event/file2.txt"), entryDosDates.end());
}

/**
 * @tc.name: HiviewZipUtilTest004
 * @tc.desc: AddFileInZip with a file which does not exist
 * @tc.type: FUNC
 */
HWTEST_F(HiviewZipUtilTest, HiviewZipUtilTest004, testing::ext::TestSize.Level3)
{
    std::string zipPath = std::string(TEST_DIR) + "test004.zip";
    HiviewZipUnit zipUnit(zipPath);
    ASSERT_TRUE(zipUnit.isValid());
    std::string notExistFile = std::string(TEST_DIR) + "not_exist.txt";
    ASSERT_EQ(zipUnit.AddFileInZip(notExistFile, ZipFileLevel::KEEP_NONE_PARENT_PATH), ERROR_GET_HANDLE);
}

/**
 * @tc.name: HiviewZipUtilTest005
 * @tc.desc: AddFileInZip with an invalid zip path
 * @tc.type: FUNC
 */
HWTEST_F(HiviewZipUtilTest, HiviewZipUtilTest005, testing::ext::TestSize.Level3)
{
    HiviewZipUnit zipUnit(EMPTY_STRING);
    ASSERT_FALSE(zipUnit.isValid());
    ASSERT_EQ(zipUnit.AddFileInZip(TEST_FILE1, ZipFileLevel::KEEP_NONE_PARENT_PATH), ERROR_CREATE_ZIP);
}

/**
 * @tc.name: HiviewZipUtilTest006
 * @tc.desc: AddFileInZip with an empty file, entry is added with modify time
 * @tc.type: FUNC
 */
HWTEST_F(HiviewZipUtilTest, HiviewZipUtilTest006, testing::ext::TestSize.Level3)
{
    std::string zipPath = std::string(TEST_DIR) + "test006.zip";
    {
        HiviewZipUnit zipUnit(zipPath);
        ASSERT_TRUE(zipUnit.isValid());
        ASSERT_EQ(zipUnit.AddFileInZip(TEST_EMPTY_FILE, ZipFileLevel::KEEP_ONE_PARENT_PATH), 0);
    }
    auto entryDosDates = GetZipEntryDosDates(zipPath);
    ASSERT_EQ(entryDosDates.size(), 2);
    ASSERT_NE(entryDosDates.find("event/empty.txt"), entryDosDates.end());
    ASSERT_EQ(entryDosDates["event/empty.txt"], ConvertMtimeToDosDate(GetTestMtime()));
}

/**
 * @tc.name: HiviewZipUtilTest007
 * @tc.desc: UnzipFile with the zip which contains dir entries
 * @tc.type: FUNC
 */
HWTEST_F(HiviewZipUtilTest, HiviewZipUtilTest007, testing::ext::TestSize.Level3)
{
    std::string zipPath = std::string(TEST_DIR) + "test007.zip";
    {
        HiviewZipUnit zipUnit(zipPath);
        ASSERT_TRUE(zipUnit.isValid());
        ASSERT_EQ(zipUnit.AddFileInZip(TEST_FILE1, ZipFileLevel::KEEP_ONE_PARENT_PATH), 0);
        ASSERT_EQ(zipUnit.AddFileInZip(TEST_FILE2, ZipFileLevel::KEEP_ONE_PARENT_PATH), 0);
    }
    std::string unzipDir = std::string(TEST_DIR) + "unzip007/";
    FileUtil::ForceCreateDirectory(unzipDir);
    HiviewUnzipUnit unzipUnit(zipPath, unzipDir);
    ASSERT_TRUE(unzipUnit.UnzipFile());
    std::string content;
    ASSERT_TRUE(FileUtil::LoadStringFromFile(unzipDir + "event/file1.txt", content));
    ASSERT_EQ(content, TEST_CONTENT);
    ASSERT_TRUE(FileUtil::LoadStringFromFile(unzipDir + "event/file2.txt", content));
    ASSERT_EQ(content, TEST_CONTENT);
}
} // namespace HiviewDFX
} // namespace OHOS
