/*
 * Copyright (c) 2026-2026 Huawei Device Co., Ltd.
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

#ifndef PERF_EVENT_PARSER_H
#define PERF_EVENT_PARSER_H

#include "xperf_event.h"

namespace OHOS {
namespace HiviewDFX {

OhosXperfEvent* ParserPerfUserAction(const std::string& msg);
OhosXperfEvent* ParserLoadComplete(const std::string& msg);
OhosXperfEvent* ParserComponentDetach(const std::string& msg);
OhosXperfEvent* ParserAppForeground(const std::string& msg);
OhosXperfEvent* ParserSplashExit(const std::string& msg);
OhosXperfEvent* ParserPassthroughEvent(const std::string& msg);
} // namespace HiviewDFX
} // namespace OHOS

#endif