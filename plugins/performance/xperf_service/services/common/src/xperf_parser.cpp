/*
 * Copyright (c) 2025-2025 Huawei Device Co., Ltd.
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

#include <string>
#include <charconv>
#include "xperf_service_log.h"

namespace {
    constexpr size_t MAX_ALLOWED_LENGTH = 500;
}

namespace OHOS {
namespace HiviewDFX {

bool ExtractSubTag(const std::string& msg, std::string &value, const char* preTag)
{
    if (msg.empty() || preTag == nullptr || preTag[0] == '\0' || (msg.length() == strlen(preTag))) {
        return false;
    }

    size_t tagPos = msg.find(preTag);
    if (tagPos == std::string::npos) {
        return false;
    }

    size_t valueBegin = tagPos + strlen(preTag);
    size_t tagEnd = msg.find('#', valueBegin);
    size_t len = (tagEnd == std::string::npos) ? (msg.length() - valueBegin) : (tagEnd - valueBegin);
    if (len == 0 || len > MAX_ALLOWED_LENGTH) {
        return false;
    }
    value = msg.substr(valueBegin, len);
    return true;
}

void ExtractStrToLong(const std::string &msg, int64_t &result, const char* preTag, int64_t defaultValue)
{
    std::string value;
    if (ExtractSubTag(msg, value, preTag)) {
        long n = 0;
        auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), n);
        if (ec == std::errc{}) {
            result = n;
        } else {
            LOGD("ExtractStrToLong error, preTag:%{public}s", preTag);
            result = defaultValue;
        }
    } else {
        LOGD("ExtractStrToLong error, preTag:%{public}s", preTag);
        result = defaultValue;
    }
}

void ExtractStrToInt(const std::string &msg, int32_t &result, const char* preTag, int32_t defaultValue)
{
    std::string value;
    if (ExtractSubTag(msg, value, preTag)) {
        int n = 0;
        auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), n);
        if (ec == std::errc{}) {
            result = n;
        } else {
            LOGD("ExtractStrToInt error, preTag:%{public}s", preTag);
            result = defaultValue;
        }
    } else {
        LOGD("ExtractStrToInt error, preTag:%{public}s", preTag);
        result = defaultValue;
    }
}

void ExtractStrToInt16(const std::string& msg, int16_t& result, const char* preTag, int16_t defaultValue)
{
    std::string value;
    if (ExtractSubTag(msg, value, preTag)) {
        int16_t n = 0;
        auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), n);
        if (ec == std::errc{}) {
            result = n;
        } else {
            LOGD("ExtractStrToInt16 error, preTag:%{public}s", preTag);
            result = defaultValue;
        }
    } else {
        LOGD("ExtractStrToInt16 error, preTag:%{public}s", preTag);
        result = defaultValue;
    }
}

void ExtractStrToStr(const std::string &msg, std::string &result, const char* preTag, const std::string& defaultValue)
{
    if (!ExtractSubTag(msg, result, preTag)) {
        LOGD("ExtractStrToStr error, preTag:%{public}s", preTag);
        result = defaultValue;
    }
}
} // namespace HiviewDFX
} // namespace OHOS