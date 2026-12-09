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

#include "dfrutilsendleakcmdinfo_fuzzer.h"

#include <fuzzer/FuzzedDataProvider.h>

#include <cstdint>

#include "dfr_util.h"
#include "fault_common.h"

namespace OHOS {
namespace HiviewDFX {

namespace {
constexpr uint8_t TARGET_SIZE = 1;
constexpr pid_t MAX_PID = 100000;

void FuzzSendLeakCmdInfo(FuzzedDataProvider &fdp)
{
    pid_t pid = fdp.ConsumeIntegralInRange<pid_t>(0, MAX_PID);
    uint8_t cmdTypeRaw = fdp.ConsumeIntegral<uint8_t>();
    uint32_t cmdType = static_cast<uint32_t>(cmdTypeRaw % CMD_MAX);
    uint32_t infoType = fdp.ConsumeIntegral<uint32_t>();
    uint32_t dfxLimit = fdp.ConsumeIntegral<uint32_t>();
    uint32_t appKillHardThreshold = fdp.ConsumeIntegral<uint32_t>();
    DfrUtil::GetInstance().SendLeakCmdInfo(pid, cmdType, infoType, dfxLimit, appKillHardThreshold);
}
} // namespace

} // namespace HiviewDFX
} // namespace OHOS

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    uint8_t tarPos = fdp.ConsumeIntegral<uint8_t>() % OHOS::HiviewDFX::TARGET_SIZE;
    switch (tarPos) {
        case 0:
            OHOS::HiviewDFX::FuzzSendLeakCmdInfo(fdp);
            break;
        default:
            return -1;
    }
    return 0;
}
