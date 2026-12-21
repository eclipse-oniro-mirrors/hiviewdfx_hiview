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
#include "faultlog_sanitizer.h"

#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>

#include "constants.h"
#include "dfx_symbols.h"
#include "elf_factory.h"
#include "event_publish.h"
#include "faultlog_bundle_util.h"
#include "faultlog_util.h"
#include "ffrt.h"
#include "file_util.h"
#include "hisysevent.h"
#include "hiview_logger.h"
#include "json/json.h"
#include "log_analyzer.h"
#include "parameter_ex.h"
#include "smart_parser.h"
#include "string_util.h"
#include "tbox.h"
#include "parameters.h"
#include "unwinder_config.h"

namespace OHOS {
namespace HiviewDFX {
DEFINE_LOG_LABEL(0xD002D11, "Faultlogger");
#undef LOG_DOMAIN
#define LOG_DOMAIN 0xD002D11
#define FDSAN_TAG_A 1

namespace {
constexpr uintptr_t OFFSET_HEAD = 0x4;                          // head offset
constexpr mode_t DEFAULT_LOG_FILE_MODE = 0664;                  // parse arkts info temp file mode
constexpr uint64_t ARKTS_STACK_MAX_FILE_SIZE = 1024 * 1024 * 5; // 5MB
constexpr int WAIT_CHILD_PROCESS_INTERVAL = 5 * 1000;           // 5ms
constexpr int MAX_RETRY_COUNT = 4000;
constexpr int MIN_HEX_STR_SIZE = 2;
constexpr unsigned FIRST_FRAME_IDX = 0;
constexpr unsigned SECOND_FRAME_IDX = 1;
constexpr unsigned LAST_FRAME_IDX = 2;
constexpr size_t MAX_TOP_STACK_FRAMES = 3;
const char *const APP_SANDBOX_PREFIX = "/data/storage/el1/bundle/";
const char *const CONVERT_APP_SANBOPX_PREFIX = "/data/app/el1/bundle/public/";
const char *const SUBMITTER_STACK_HEADER = "========SubmitterStacktrace========";
const char *const GWPASAN_ASYNC_MARKER = " 0xffffffff ";
const char *const XSAN_ASYNC_MARKER = " 0xfffffffb ";
}

// Only support stack parsing for these 5 type formats
bool FaultLogSanitizer::ShouldParseSandBoxPath(const std::string& line)
{
    return line.find(".hap+") != std::string::npos ||
           line.find(".hsp+") != std::string::npos ||
           line.find(".hqf+") != std::string::npos ||
           line.find(".abc+") != std::string::npos ||
           line.find("[anon:ArkTS Code:/") != std::string::npos;
}

bool FaultLogSanitizer::IsAsyncMarker(const std::string& line)
{
    bool isAsyncMarker =
        line.find(GWPASAN_ASYNC_MARKER) != std::string::npos ||
        line.find(XSAN_ASYNC_MARKER) != std::string::npos;
    return isAsyncMarker;
}
 
bool FaultLogSanitizer::IsStackFrameLine(const std::string& line)
{
    size_t firstNonSpace = line.find_first_not_of(" \t");
    if (firstNonSpace == std::string::npos || line[firstNonSpace] != '#') {
        return false;
    }
    return firstNonSpace + 1 < line.size() &&
           std::isdigit(static_cast<unsigned char>(line[firstNonSpace + 1]));
}
 
std::string RenumberStackFrame(const std::string& line, unsigned frameIdx)
{
    size_t hashPos = line.find('#');
    if (hashPos == std::string::npos) {
        return line;
    }
    size_t idxEnd = hashPos + 1;
    while (idxEnd < line.size() && std::isdigit(static_cast<unsigned char>(line[idxEnd]))) {
        idxEnd++;
    }
    return line.substr(0, hashPos + 1) + std::to_string(frameIdx) + line.substr(idxEnd);
}

bool FaultLogSanitizer::ConvertPathFromOriginLine(const std::string& line, std::string& pathPrefix,
                                                  const std::string& bundleName)
{
    // #xx pc  (pathPrefix+relativePc)
    size_t leftParentPos = line.find('(');
    if (leftParentPos == std::string::npos) {
        return false;
    }
    size_t plusPos = line.find('+', leftParentPos);
    if (plusPos == std::string::npos) {
        return false;
    }
    if (plusPos <= leftParentPos + 1) {
        return false;
    }

    std::string fullPath = line.substr(leftParentPos + 1, plusPos - leftParentPos - 1);
    size_t lastSlashPos = fullPath.rfind('/');
    if (lastSlashPos == std::string::npos) {
        return false;
    }

    pathPrefix = FileUtil::ExtractFilePath(fullPath);
    std::string fileName = FileUtil::ExtractFileName(fullPath);

    // pathPrefix mean full sandbox path
    if (pathPrefix.find(APP_SANDBOX_PREFIX) != std::string::npos) {
        if (StringUtil::ContainsPathTraversal(bundleName)) {
            HIVIEW_LOGE("bundleName contains path traversal sequence: %{public}s", bundleName.c_str());
            return false;
        }
        pathPrefix = CONVERT_APP_SANBOPX_PREFIX + bundleName + "/" + fileName;
    } else {
        pathPrefix = fullPath;
    }
    HIVIEW_LOGI("line: %{public}s, pathPrefix: %{public}s", line.c_str(), pathPrefix.c_str());
    return true;
}

bool IsHexString(const std::string& s)
{
    if (s.size() <= MIN_HEX_STR_SIZE) {
        return false;
    }
    if (!(s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))) {
        return false;
    }
    for (size_t i = MIN_HEX_STR_SIZE; i < s.size(); ++i) {
        char c = s[i];
        if (!std::isxdigit(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    return true;
}

bool FaultLogSanitizer::SafeStoull(const std::string& str, uint64_t& value, int base)
{
    if (str.empty()) {
        HIVIEW_LOGE("str is empty.");
        return false;
    }

    char* pEnd = nullptr;
    errno = 0;
    value = strtoull(str.c_str(), &pEnd, base);

    if (errno == ERANGE) {
        HIVIEW_LOGE("out of range, str: %{public}s", str.c_str());
        return false;
    }

    if (pEnd == str.c_str() || *pEnd != '\0') {
        HIVIEW_LOGE("conversion failed, str: %{public}s", str.c_str());
        return false;
    }

    HIVIEW_LOGD("success, str: %{public}s, result: %{public}" PRIu64, str.c_str(), value);
    return true;
}

bool FaultLogSanitizer::ExtractLoadInfo(const std::string& line, const std::vector<MapInfo>& maps,
    const std::string& bundleName, LoadInfo& info)
{
    // #idx pc  (filePath+relativePc)
    if (line.find('#') == std::string::npos) {
        return false;
    }
    std::istringstream iss(line);
    std::string idx;
    std::string pcStr;
    if (!(iss >> idx >> pcStr)) {
        return false;
    }
    if (!IsHexString(pcStr)) {
        return false;
    }
    // filePath may contain ' '
    std::string fileOffset;
    std::getline(iss, fileOffset);
    if (fileOffset.empty()) {
        return false;
    }
    fileOffset.erase(0, fileOffset.find_first_not_of(' '));

    size_t plusPos = fileOffset.rfind('+');
    if (plusPos == std::string::npos) {
        return false;
    }
    std::string relStr = fileOffset.substr(plusPos + 1);
    if (!relStr.empty() && relStr.back() == ')') {
        relStr.pop_back();
    }
    if (!IsHexString(relStr)) {
        return false;
    }
    if (!ConvertPathFromOriginLine(line, info.fullPath, bundleName)) {
        return false;
    }

    if (!SafeStoull(pcStr, info.pc, FaultLogger::HEX_BASE)) {
        HIVIEW_LOGE("failed to parse pc, pcStr: %{public}s", pcStr.c_str());
        return false;
    }
    if (!SafeStoull(relStr, info.relativePc, FaultLogger::HEX_BASE)) {
        HIVIEW_LOGE("failed to parse relativePc, relStr: %{public}s", relStr.c_str());
        return false;
    }

    for (const auto& m : maps) {
        if (info.pc >= m.start && info.pc < m.end) {
            info.mapBase = m.start;
            break;
        }
    }
    return true;
}

bool FaultLogSanitizer::NeedTranslate(const std::string& packageName) const
{
    if (!Parameter::IsDeveloperMode()) {
        return false;
    }
    DfxBundleInfo bundleInfo;
    if (GetDfxBundleInfo(packageName, bundleInfo)) {
        return bundleInfo.releaseType == "debug";
    }
    return false;
}

int FaultLogSanitizer::ParseArkFile(const LoadInfo& info, bool needTranslate,
                                    std::uintptr_t arkExtractorPtr, JsFunction& jsFunc) const
{
    if (info.fullPath.find("anon:ArkTS Code") == std::string::npos &&
        info.fullPath.find(".abc") == std::string::npos) {
        return DfxArk::Instance().ParseArkFileInfo(
            static_cast<uintptr_t>(info.pc - info.mapBase + OFFSET_HEAD), 0,
            static_cast<uintptr_t>(info.relativePc - (info.pc - info.mapBase)),
            info.fullPath.c_str(), arkExtractorPtr, &jsFunc, needTranslate);
    }
    return DfxArk::Instance().ParseArkFileInfo(
        static_cast<uintptr_t>(info.relativePc + OFFSET_HEAD), 0, 0,
        info.fullPath.c_str(), arkExtractorPtr, &jsFunc, needTranslate);
}

std::string FaultLogSanitizer::FormatResult(const std::string& line, const JsFunction& jsFunc) const
{
    size_t hashPos = line.find('#');
    size_t stackFrameEnd = line.find(' ', hashPos);
    std::string result = line.substr(0, stackFrameEnd);
    if (jsFunc.functionName[0] != '\0') {
        result += " " + std::string(jsFunc.functionName);
    }
    if (jsFunc.packageName[0] != '\0') {
        result += " " + std::string(jsFunc.packageName);
    }
    result += " (" + std::string(jsFunc.url) + ":" + std::to_string(jsFunc.line) +
              ":" + std::to_string(jsFunc.column) + ")";
    return result;
}

std::string FaultLogSanitizer::ProcessArkTsLine(const std::string& line, const std::string& packageName,
                                                const std::vector<MapInfo>& maps, bool needTranslate)
{
    LoadInfo info = {0, 0, 0, ""};
    if (!ExtractLoadInfo(line, maps, packageName, info)) {
        return line;
    }
    std::uintptr_t arkExtractorPtr = 0;
    int ret = DfxArk::Instance().ArkCreateJsSymbolExtractor(&arkExtractorPtr);
    if (ret < 0 || arkExtractorPtr == 0) {
        HIVIEW_LOGE("Failed to create Ark JS symbol extractor, ret: %{public}d", ret);
        return line;
    }
    JsFunction jsFunc;
    ret = ParseArkFile(info, needTranslate, arkExtractorPtr, jsFunc);
    DfxArk::Instance().ArkDestoryJsSymbolExtractor(arkExtractorPtr);
    if (ret == -1) {
        HIVIEW_LOGE("original line: %{public}s", line.c_str());
        return line;
    }
    return FormatResult(line, jsFunc);
}

std::vector<MapInfo> FaultLogSanitizer::LoadMaps(std::ifstream& file)
{
    // format line: 0xmapbaseStart-0xmapbaseStartend	xxx need to save maps
    std::vector<MapInfo> maps;
    std::string line;
    bool inMapSection = false;

    while (std::getline(file, line)) {
        if (line.find("Process memory map follows") != std::string::npos) {
            inMapSection = true;
            continue;
        }
        if (!inMapSection) {
            continue;
        }
        if (line.find(".hap") == std::string::npos && line.find(".hsp") == std::string::npos &&
            line.find(".hqf") == std::string::npos) {
            continue;
        }
        std::istringstream iss(line);
        std::string range;
        std::string fileName;
        if (!(iss >> range >> fileName)) {
            continue;
        }

        auto dashPos = range.find('-');
        if (dashPos == std::string::npos) {
            continue;
        }

        MapInfo info{
            std::strtoull(range.substr(0, dashPos).c_str(), nullptr, FaultLogger::HEX_BASE),
            std::strtoull(range.substr(dashPos + 1).c_str(), nullptr, FaultLogger::HEX_BASE),
            fileName
        };
        maps.push_back(info);
    }
    return maps;
}

bool FaultLogSanitizer::OpenTempFile(const std::string& tempPath, FILE*& fp, int& tempFileFd)
{
    uint64_t newTag = (static_cast<uint64_t>(LOG_DOMAIN) << 32) | FDSAN_TAG_A;
    int fd = open(tempPath.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_NOFOLLOW, DEFAULT_LOG_FILE_MODE);
    if (fd < 0) {
        HIVIEW_LOGE("Failed to open temp file: %{public}s, err: %{public}s", tempPath.c_str(), strerror(errno));
        return false;
    }
    fdsan_exchange_owner_tag(fd, 0, newTag);
    fp = fdopen(fd, "w");
    if (fp == nullptr) {
        HIVIEW_LOGE("Failed to fdopen temp file: %{public}s, err: %{public}s", tempPath.c_str(), strerror(errno));
        fdsan_close_with_tag(fd, newTag);
        return false;
    }
    tempFileFd = fd;
    return true;
}

void FaultLogSanitizer::ExtractStackInfo(const std::string& logPath, std::string& errType,
                                         std::vector<std::string>& topStacks)
{
    std::map<std::string, std::string> eventInfos;
    eventInfos = SmartParser::Analysis(logPath, SMART_PARSER_PATH, "ADDR_SANITIZER");
    if (eventInfos.empty()) {
        return;
    }
    Tbox::FilterTrace(eventInfos, "ADDR_SANITIZER");
    errType = eventInfos["Reason"];
    std::vector<std::string> frames;
    std::string line;
    std::istringstream iss(eventInfos["END_STACK"]);
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (line.find("ARRAY :") == 0) {
            line = line.substr(strlen("ARRAY :"));
        }
        if (line.empty()) {
            continue;
        }
        frames.push_back(line);
    }
    std::reverse(frames.begin(), frames.end());
    if (frames.size() >= MAX_TOP_STACK_FRAMES) {
        topStacks[FIRST_FRAME_IDX] = frames[FIRST_FRAME_IDX];
        topStacks[SECOND_FRAME_IDX] = frames[SECOND_FRAME_IDX];
        topStacks[LAST_FRAME_IDX] = frames[LAST_FRAME_IDX];
    } else if (frames.size() == SECOND_FRAME_IDX + 1) {
        topStacks[FIRST_FRAME_IDX] = frames[FIRST_FRAME_IDX];
        topStacks[SECOND_FRAME_IDX] = frames[SECOND_FRAME_IDX];
    } else if (frames.size() == FIRST_FRAME_IDX + 1) {
        topStacks[FIRST_FRAME_IDX] = frames[FIRST_FRAME_IDX];
    }
}

bool ExtractNativeSoInfo(const std::string& line, std::string& soPath, uint64_t& relPc, size_t& insertPos)
{
    size_t firstParen = line.find('(');
    if (firstParen == std::string::npos) {
        return false;
    }
    size_t plusPos = line.find('+', firstParen);
    if (plusPos == std::string::npos) {
        return false;
    }
    size_t endParen = line.find(')', plusPos);
    if (endParen == std::string::npos) {
        return false;
    }
    soPath = line.substr(firstParen + 1, plusPos - firstParen - 1);
    std::string relStr = line.substr(plusPos + 1, endParen - plusPos - 1);
    if (relStr.size() <= MIN_HEX_STR_SIZE || relStr[0] != '0' || (relStr[1] != 'x' && relStr[1] != 'X')) {
        return false;
    }
    char* pEnd = nullptr;
    errno = 0;
    uint64_t parsedRelPc = std::strtoull(relStr.c_str(), &pEnd, FaultLogger::HEX_BASE);
    if (errno != 0 || pEnd == relStr.c_str()) {
        return false;
    }
    relPc = parsedRelPc;
    insertPos = endParen + 1;
    return true;
}
 
std::string FormatNativeLine(const std::string& origLine, size_t insertPos,
                             const std::string& funcName, uint64_t funcOffset)
{
    if (funcName.empty()) {
        return origLine;
    }
    std::string insert = "(" + funcName + "+" + std::to_string(funcOffset) + ")";
    return origLine.substr(0, insertPos) + insert + origLine.substr(insertPos);
}
 
std::string FaultLogSanitizer::ProcessNativeLine(const std::string& line, const std::string& bundleName)
{
    std::string soPath;
    uint64_t relPc = 0;
    size_t insertPos = 0;
    if (!ExtractNativeSoInfo(line, soPath, relPc, insertPos)) {
        return line;
    }
    // Sandbox so path → real filesystem path (consistent with DfxOfflineParser::GetBundlePath).
    std::string realPath = soPath;
    if (soPath.find(APP_SANDBOX_PREFIX) == 0) {
        if (StringUtil::ContainsPathTraversal(bundleName)) {
            HIVIEW_LOGE("bundleName contains path traversal sequence: %{public}s", bundleName.c_str());
            return line;
        }
        realPath = CONVERT_APP_SANBOPX_PREFIX + bundleName + "/" + soPath.substr(strlen(APP_SANDBOX_PREFIX));
    }
    // ELF cache: load each so at most once across all native lines.
    auto it = elfCache_.find(realPath);
    if (it == elfCache_.end()) {
        RegularElfFactory factory(realPath);
        auto elf = factory.Create();
        if (elf == nullptr || !elf->IsValid()) {
            elfCache_[realPath] = nullptr; // cache failure to avoid retrying
            return line;
        }
        it = elfCache_.emplace(realPath, std::move(elf)).first;
    }
    auto& elf = it->second;
    if (elf == nullptr) {
        return line;
    }
    std::string funcName;
    uint64_t funcOffset = 0;
    if (!DfxSymbols::GetFuncNameAndOffsetByPc(relPc, elf, funcName, funcOffset)) {
        HIVIEW_LOGW("GetFuncNameAndOffsetByPc failed");
        return line;
    }
    return FormatNativeLine(line, insertPos, funcName, funcOffset);
}

bool FaultLogSanitizer::WriteStackInfo(const WriteStackInfoParams& params)
{
    // First traversal to read maps intervals, find address intervals corresponding to .hap and other formats
    std::vector<MapInfo> maps = LoadMaps(params.srcLogFile);
    std::string line;
    bool inSubmitterStack = false;
    unsigned submitterFrameIdx = 0;

    params.srcLogFile.clear();
    params.srcLogFile.seekg(0, std::ios::beg);

    // Second traversal is to read .hap and other stacks from stack frames, and directly replace them after parsing
    while (std::getline(params.srcLogFile, line)) {
        if (params.srcLogFile.eof()) {
            break;
        }
        if (!params.srcLogFile.good()) {
            break;
        }
        if (IsAsyncMarker(line)) {
            line = SUBMITTER_STACK_HEADER;
            inSubmitterStack = true;
            submitterFrameIdx = 0;
        } else if (inSubmitterStack) {
            if (IsStackFrameLine(line)) {
                line = RenumberStackFrame(line, submitterFrameIdx++);
            } else {
                inSubmitterStack = false;
            }
        }
        if (ShouldParseSandBoxPath(line)) {
            line = ProcessArkTsLine(line, params.moduleName, maps, params.needTranslate);
        } else if (IsStackFrameLine(line)) {
            line = ProcessNativeLine(line, params.moduleName);
        }
        FileUtil::SaveStringToFd(params.tempFileFd, line);
        FileUtil::SaveStringToFd(params.tempFileFd, "\n");
    }
    params.srcLogFile.close();
    if (fsync(params.tempFileFd) != 0) {
        HIVIEW_LOGE("Failed to sync temp file: %{public}s, err: %{public}s", params.tempPath.c_str(), strerror(errno));
        return false;
    }
    return true;
}

bool FaultLogSanitizer::ParseSanitizerStackInfo(const std::string& moduleName,
    const std::string& path, bool needTranslate)
{
    std::string realPath;
    if (!FileUtil::PathToRealPath(path, realPath)) {
        HIVIEW_LOGE("Failed to get real path: %{public}s, err: %{public}s", path.c_str(), strerror(errno));
        return false;
    }
    // If the file size is too large, stack unwinding during faultlog processing may encounter issues
    auto fileSize = FileUtil::GetFileSize(realPath);
    if (fileSize > ARKTS_STACK_MAX_FILE_SIZE) {
        HIVIEW_LOGE("File size exceeds limit, path: %{public}s, size: %{public}" PRIu64,
                    realPath.c_str(), fileSize);
        return false;
    }
    std::ifstream srcLogFile(realPath);
    if (!srcLogFile.is_open()) {
        HIVIEW_LOGE("Failed to open src file: %{public}s", realPath.c_str());
        return false;
    }
    std::string tempPath = realPath + ".tmp";
    FILE* fp = nullptr;
    int tempFileFd = -1;
    if (!OpenTempFile(tempPath, fp, tempFileFd)) {
        srcLogFile.close();
        return false;
    }
    WriteStackInfoParams params = {moduleName, realPath, tempPath, srcLogFile, tempFileFd, needTranslate};
    if (!WriteStackInfo(params)) {
        (void)fclose(fp);
        return false;
    }
    (void)fclose(fp);
    return FileUtil::RenameFile(tempPath.c_str(), realPath.c_str());
}

bool FaultLogSanitizer::ForkProcessParseStackInfo(const std::string& moduleName, const std::string& path)
{
    if (moduleName.empty() || path.empty()) {
        return false;
    }
    bool needTranslate = NeedTranslate(moduleName);
    pid_t childPid = fork();
    if (childPid < 0) {
        HIVIEW_LOGE("failed to fork process, err: %{public}s", strerror(errno));
        return false;
    }
    if (childPid == 0) {
        UnwinderConfig::SetEnableMiniDebugInfo(true);
        bool ret = ParseSanitizerStackInfo(moduleName, path, needTranslate);
        if (!ret) {
            HIVIEW_LOGE("moduleName: %{public}s, err: %{public}s", moduleName.c_str(), strerror(errno));
            _exit(-1);
        }
        _exit(0);
    } else {
        int count = MAX_RETRY_COUNT;
        int ret = waitpid(childPid, nullptr, WNOHANG);
        while (count > 0 && (ret == 0)) {
            usleep(WAIT_CHILD_PROCESS_INTERVAL);
            count--;
            ret = waitpid(childPid, nullptr, WNOHANG);
        }

        if (ret == childPid) {
            return true;
        }
        if (ret < 0) {
            return false;
        }

        HIVIEW_LOGW("waitpid timeout, kill child process: %{public}d", childPid);
        kill(childPid, SIGKILL);
        int retryCount = MAX_RETRY_COUNT;
        while (retryCount > 0 && waitpid(childPid, nullptr, WNOHANG) == 0) {
            usleep(WAIT_CHILD_PROCESS_INTERVAL);
            retryCount--;
        }
        return false;
    }
    return true;
}

void FaultLogSanitizer::ReportSanitizerToAppEvent(std::shared_ptr<SysEvent> sysEvent)
{
    std::string summary = StringUtil::UnescapeJsonStringValue(sysEvent->GetEventValue(FaultKey::SUMMARY));
    HIVIEW_LOGD("ReportSanitizerAppEvent:summary:%{public}s.", summary.c_str());

    Json::Value params;
    params["time"] = sysEvent->happenTime_;
    auto reason = sysEvent->GetEventValue(FaultKey::REASON);
    params["type"] = reason;
    if (reason.find("FDSAN") != std::string::npos) {
        params["type"] = "FDSAN";
        HIVIEW_LOGI("info reason: %{public}s, set sysEvent reason FDSAN", reason.c_str());
    } else if (reason.find("ARKTS_ENVSAN") != std::string::npos) {
        params["type"] = "ARKTS_ENVSAN";
        HIVIEW_LOGI("info reason: %{public}s, set sysEvent reason ARKTS_ENVSAN", reason.c_str());
    }
    Json::Value externalLog(Json::arrayValue);
    std::string logPath = sysEvent->GetEventValue(FaultKey::LOG_PATH);
    if (!logPath.empty()) {
        externalLog.append(logPath);
    }
    params["external_log"] = externalLog;
    params["bundle_version"] = sysEvent->GetEventValue(FaultKey::MODULE_VERSION);
    params["bundle_name"] = sysEvent->GetEventValue(FaultKey::MODULE_NAME);
    params["pid"] = sysEvent->GetPid();
    params["uid"] = sysEvent->GetUid();
    params["app_running_unique_id"] = sysEvent->GetEventValue("APP_RUNNING_UNIQUE_ID");
    std::string paramsStr = Json::FastWriter().write(params);
    HIVIEW_LOGD("ReportSanitizerAppEvent: uid:%{public}d, json:%{public}s.",
        sysEvent->GetUid(), paramsStr.c_str());
    EventPublish::GetInstance().PushEvent(sysEvent->GetUid(), "ADDRESS_SANITIZER",
        HiSysEvent::EventType::FAULT, paramsStr);
}

bool FaultLogSanitizer::ReportToAppEvent(std::shared_ptr<SysEvent> sysEvent) const
{
    if (!info_.reportToAppEvent || !sysEvent) {
        return false;
    }
    auto task = [sysEvent] {
        ReportSanitizerToAppEvent(sysEvent);
    };
    constexpr uint64_t delayTime = 2 * 1000 * 1000; // Delay for 2 seconds to wait for ffrt log generation
    ffrt::submit(task, ffrt::task_attr().name("sanitizer_wait_ffrt").delay(delayTime));
    return true;
}

FaultLogSanitizer::FaultLogSanitizer()
{
    faultType_ = FaultLogType::ADDR_SANITIZER;
}

std::string FaultLogSanitizer::GetFaultModule(SysEvent& sysEvent) const
{
    return sysEvent.GetEventValue(FaultKey::MODULE_NAME);
}

void FaultLogSanitizer::ParseSanitizerEasyEvent(SysEvent& sysEvent)
{
    std::string data = sysEvent.GetEventValue("DATA");
    if (data.empty()) {
        HIVIEW_LOGW("Sanitizer receive empty hiSysEventEasy");
        return;
    }
    size_t start = 0;
    while (start < data.size()) {
        size_t end = data.find(';', start);
        if (end == std::string::npos) {
            end = data.size();
        }
        size_t pos = data.find(':', start);
        if (pos != std::string::npos && pos > start && pos < end) {
            std::string key = data.substr(start, pos - start);
            if (key == "SUMMARY") {
                std::string value = data.substr(pos + 1);
                sysEvent.SetEventValue(key, value);
                break;
            }
            std::string value = data.substr(pos + 1, end - pos - 1);
            sysEvent.SetEventValue(key, value);
        }
        start = end + 1;
    }
    sysEvent.SetEventValue("DATA", "");
}

bool FaultLogSanitizer::IsValidSanitizerEvent(SysEvent& sysEvent)
{
    const std::string reason = sysEvent.GetEventValue(FaultKey::REASON);
    if (reason.find("DEBUG SIGNAL") != std::string::npos) {
        const int64_t uid = static_cast<int64_t>(sysEvent.GetUid());
        const int64_t eventUid = sysEvent.GetEventIntValue(FaultKey::MODULE_UID);
        const int64_t eventPid = sysEvent.GetEventIntValue(FaultKey::MODULE_PID);
        if (uid != eventUid) {
            HIVIEW_LOGE("Invalid sanitizer event, uid is mismatch");
            return false;
        }

        FaultLogInfo info;
        info.pid = eventPid;
        info.time = sysEvent.GetEventIntValue(FaultKey::HAPPEN_TIME);
        const std::string logPath = GetDebugSignalTempLogName(info);
        if (!FileUtil::FileExists(logPath)) {
            HIVIEW_LOGE(
                "Invalid debug signal event, processdump log does not exist, path=%{public}s", logPath.c_str());
            return false;
        }
    }
    return true;
}

bool FaultLogSanitizer::AddFaultLog(std::shared_ptr<Event>& event)
{
    if (event == nullptr) {
        HIVIEW_LOGE("Sanitizer event is null");
        return false;
    }
    auto sysEvent = std::static_pointer_cast<SysEvent>(event);
    if (!IsValidSanitizerEvent(*sysEvent)) {
        HIVIEW_LOGE("Reject invalid sanitizer event");
        return false;
    }
    return FaultLogEventPipeline::AddFaultLog(event);
}

FaultLogInfo FaultLogSanitizer::FillFaultLogInfo(SysEvent& sysEvent)
{
    auto info = FaultLogEventPipeline::FillFaultLogInfo(sysEvent);
    if (info.reason.find("FDSAN") != std::string::npos) {
        info.pid = sysEvent.GetEventIntValue("PID");
        info.time = sysEvent.GetEventIntValue("HAPPEN_TIME");
        info.logPath = GetDebugSignalTempLogName(info);
        info.summary = "";
        info.sanitizerType = "FDSAN";
    } else if (info.reason.find("ARKTS_ENVSAN") != std::string::npos) {
        info.pid = sysEvent.GetEventIntValue("PID");
        info.time = sysEvent.GetEventIntValue("HAPPEN_TIME");
        info.logPath = GetDebugSignalTempLogName(info);
        info.summary = "";
        info.sanitizerType = "ARKTS_ENVSAN";
    } else if (info.reason.find("DEBUG SIGNAL") != std::string::npos) {
        info.pid = sysEvent.GetEventIntValue(FaultKey::MODULE_PID);
        info.time = sysEvent.GetEventIntValue(FaultKey::HAPPEN_TIME);
        info.reportToAppEvent = false;
        info.dumpLogToFaultlogger = false;
        info.logPath = GetDebugSignalTempLogName(info);
    } else {
        std::vector<std::string> topStacks {"/", "/", "/"};
        ParseSanitizerEasyEvent(sysEvent);
        info.module = sysEvent.GetEventValue(FaultKey::MODULE_NAME);
        info.sanitizerType = sysEvent.GetEventValue(FaultKey::FAULT_TYPE);
        info.logPath = GetSanitizerTempLogName(sysEvent.GetPid(), sysEvent.GetEventValue(FaultKey::HAPPEN_TIME));
        ExtractStackInfo(info.logPath, info.reason, topStacks);
        info.reason = info.reason == "" ? sysEvent.GetEventValue(FaultKey::FAULT_TYPE) : info.reason;
        info.sectionMap[FaultKey::APP_RUNNING_UNIQUE_ID] = sysEvent.GetEventValue("APP_RUNNING_UNIQUE_ID");
        info.summary = "";
        std::string telemetryId = OHOS::system::GetParameter("persist.hiviewdfx.priv.diagnosis.time.taskId", "");
        sysEvent.SetEventValue(FaultKey::FIRST_FRAME, topStacks[FIRST_FRAME_IDX]);
        sysEvent.SetEventValue(FaultKey::SECOND_FRAME, topStacks[SECOND_FRAME_IDX]);
        sysEvent.SetEventValue(FaultKey::LAST_FRAME, topStacks[LAST_FRAME_IDX]);
        sysEvent.SetEventValue(FaultKey::REASON, info.reason);
        sysEvent.SetEventValue(FaultKey::TELEMETRY_ID, telemetryId);
        std::string fingerPrint = OHOS::HiviewDFX::Tbox::CalcFingerPrint(
            sysEvent.GetEventValue(FaultKey::FIRST_FRAME) + info.reason + info.module,
            0,
            OHOS::HiviewDFX::FingerPrintMode::FP_BUFFER);
        sysEvent.SetEventValue(FaultKey::FINGERPRINT, fingerPrint);
    }
    return info;
}

void FaultLogSanitizer::UpdateFaultLogInfo()
{
    if (info_.reason.find("FDSAN") != std::string::npos
        || info_.reason.find("ARKTS_ENVSAN") != std::string::npos) {
        info_.sectionMap["APPEND_ORIGIN_LOG"] = info_.logPath;
        info_.logPath = "";
    }
}

void FaultLogSanitizer::UpdateSysEvent(SysEvent& sysEvent)
{
    // DEBUG SIGNAL does not need to update HAPPEN_TIME
    if (info_.reason.find("DEBUG SIGNAL") == std::string::npos) {
        ForkProcessParseStackInfo(info_.module, info_.logPath);
        sysEvent.SetEventValue(FaultKey::HAPPEN_TIME, sysEvent.happenTime_);
    }
    FaultLogEventPipeline::UpdateSysEvent(sysEvent);
}
} // namespace HiviewDFX
} // namespace OHOS
