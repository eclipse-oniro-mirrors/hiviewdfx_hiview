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

#include "zrhungioctl_fuzzer.h"

#include <fuzzer/FuzzedDataProvider.h>

#include <cstdint>
#include <cstring>
#include <vector>

namespace {

// Mirror of zrhung_ioctl.h commands (avoid kernel-only header dependency in userspace fuzzer)
#define HTRANSIO 0xAB
constexpr uint32_t LOGGER_SET_HCFG         = _IO(HTRANSIO, 3);
constexpr uint32_t LOGGER_GET_HCFG         = _IO(HTRANSIO, 4);
constexpr uint32_t LOGGER_SET_HCFG_FLAG    = _IO(HTRANSIO, 6);
constexpr uint32_t LOGGER_GET_HCFG_FLAG    = _IO(HTRANSIO, 7);
constexpr uint32_t LOGGER_SET_FEATURE      = _IO(HTRANSIO, 8);
constexpr uint32_t LOGGER_GET_STACK        = _IO(HTRANSIO, 9);
constexpr uint32_t LOGGER_GET_STACK_ARKTS  = _IO(HTRANSIO, 10);

// Commands handled in zrhung_ioctl switch
constexpr uint32_t ZRHUNG_CMD_LIST[] = {
    LOGGER_SET_HCFG,
    LOGGER_GET_HCFG,
    LOGGER_SET_HCFG_FLAG,
    LOGGER_GET_HCFG_FLAG,
    LOGGER_SET_FEATURE,
    LOGGER_GET_STACK,
    LOGGER_GET_STACK_ARKTS,
};
constexpr uint8_t ZRHUNG_CMD_COUNT = sizeof(ZRHUNG_CMD_LIST) / sizeof(ZRHUNG_CMD_LIST[0]);

constexpr const char* BBOX_PATH = "/dev/bbox";
constexpr uint32_t MAX_BUF_SIZE = 4096;

void FuzzZrhungIoctl(FuzzedDataProvider &fdp)
{
    int fd = open(BBOX_PATH, O_RDONLY);
    if (fd < 0) {
        return;
    }

    uint8_t cmdIdx = fdp.ConsumeIntegral<uint8_t>() % ZRHUNG_CMD_COUNT;
    uint32_t cmd = ZRHUNG_CMD_LIST[cmdIdx];

    uint32_t bufSize = fdp.ConsumeIntegralInRange<uint32_t>(1, MAX_BUF_SIZE);
    auto buf = fdp.ConsumeBytes<uint8_t>(bufSize);
    if (buf.empty()) {
        close(fd);
        return;
    }

    // zrhung_ioctl signature: long zrhung_ioctl(struct file *file, unsigned int cmd, uintptr_t arg)
    // In userspace we invoke ioctl(fd, cmd, arg) which routes into the kernel zrhung_ioctl handler.
    (void)ioctl(fd, cmd, buf.data());

    close(fd);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    FuzzZrhungIoctl(fdp);
    return 0;
}
