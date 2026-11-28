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

#ifndef PERF_SPLASH_EXIT_EVENT_H
#define PERF_SPLASH_EXIT_EVENT_H

#include "xperf_event.h"

namespace OHOS {
namespace HiviewDFX {

// PerfSplashExitEvent: xperf_service parser/monitor operate on this struct
// (xperf_service does not include perfmonitor headers, so the struct is
// defined here directly rather than mirrored from perfmonitor).
struct PerfSplashExitEvent : public OhosXperfEvent {
    int64_t splashExitTime{0};
};

} // namespace HiviewDFX
} // namespace OHOS

#endif
