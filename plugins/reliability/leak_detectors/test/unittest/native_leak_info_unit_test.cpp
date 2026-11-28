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

#include <gtest/gtest.h>

#include <climits>
#include <string>
#include <vector>

#include "fault_common.h"
#include "fault_info_base.h"
#include "native_leak_info.h"

using namespace testing::ext;
using namespace std;

namespace OHOS {
namespace HiviewDFX {

// Dynamic baseline delivery: UpdateQuota() replaces the per-process baseline table and
// advances the version counter. The assertions read the static tables that UpdateQuota()
// actually writes, so they do not depend on constructing a NativeLeakInfo: building one
// initialises the AppMgrClient singleton, which has no samgr in a unittest process and
// makes the instance state unreliable.
class NativeLeakInfoQuotaTest : public testing::Test {
public:
    void SetUp() override {}
    void TearDown() override {}
};

namespace {
// resource is in KB: 1048576 KB = 1 GB.
constexpr int QUOTA_1G = 1048576;
constexpr int QUOTA_2G = 2097152;
constexpr int QUOTA_3G = 3145728;
constexpr int QUOTA_4G = 4194304;

string BuildQuotaEntry(const string &processName, const string &action, int resource)
{
    return "{\"processName\":\"" + processName + "\",\"resType\":\"mem\",\"action\":\"" + action +
        "\",\"resource\":" + to_string(resource) + "}";
}

string BuildQuota(const vector<string> &entries)
{
    string quotaData = "[";
    for (size_t i = 0; i < entries.size(); i++) {
        if (i > 0) {
            quotaData += ",";
        }
        quotaData += entries[i];
    }
    quotaData += "]";
    return quotaData;
}

// Use find() instead of operator[] so a missing entry does not default-construct a
// sentinel Quota into the static table and pollute later assertions.
uint32_t GetActionBitmap(const string &processName)
{
    auto it = NativeLeakInfo::processActionList_.find(processName);
    return it == NativeLeakInfo::processActionList_.end() ? static_cast<uint32_t>(NO_ACTION) : it->second;
}

int GetBaseline(const string &processName, QuotaAction action)
{
    auto processIt = NativeLeakInfo::localThresholds_.find(processName);
    if (processIt == NativeLeakInfo::localThresholds_.end()) {
        return INT_MAX;
    }
    auto quotaIt = processIt->second.find(action);
    return quotaIt == processIt->second.end() ? INT_MAX : quotaIt->second.value;
}
}

/**
 * @tc.name  : UpdateQuota_ShouldApplyAllProcesses_WhenBootFullSetDelivered
 * @tc.number: UpdateQuota_001
 * @tc.desc  : A single payload carrying several processes with their full action set is
 *             applied per process: each process gets its own action bitmap and baseline
 */
HWTEST_F(NativeLeakInfoQuotaTest, UpdateQuota_001, TestSize.Level1)
{
    const string processA = "quota_test_boot_proc_a";
    const string processB = "quota_test_boot_proc_b";
    const string quotaData = BuildQuota({
        BuildQuotaEntry(processA, "warning", QUOTA_1G),
        BuildQuotaEntry(processA, "softKill", QUOTA_1G + 1),
        BuildQuotaEntry(processA, "kill", QUOTA_1G + 2),
        BuildQuotaEntry(processB, "warning", QUOTA_2G),
        BuildQuotaEntry(processB, "softKill", QUOTA_2G + 1),
        BuildQuotaEntry(processB, "kill", QUOTA_2G + 2),
    });

    NativeLeakInfo::UpdateQuota(quotaData);

    const uint32_t fullActions = static_cast<uint32_t>(ACTION_WARNING | ACTION_SOFT_KILL | ACTION_KILL);
    EXPECT_EQ(GetActionBitmap(processA), fullActions);
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processA, ACTION_SOFT_KILL), QUOTA_1G + 1);
    EXPECT_EQ(GetBaseline(processA, ACTION_KILL), QUOTA_1G + 2);

    EXPECT_EQ(GetActionBitmap(processB), fullActions);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);
    EXPECT_EQ(GetBaseline(processB, ACTION_SOFT_KILL), QUOTA_2G + 1);
    EXPECT_EQ(GetBaseline(processB, ACTION_KILL), QUOTA_2G + 2);
}

/**
 * @tc.name  : UpdateQuota_ShouldTakeEffect_WhenOneBaselineUpdated
 * @tc.number: UpdateQuota_002
 * @tc.desc  : Updating process A replaces A's baseline and action set: the new value is
 *             stored and the action no longer delivered is dropped
 */
HWTEST_F(NativeLeakInfoQuotaTest, UpdateQuota_002, TestSize.Level1)
{
    const string processA = "quota_test_effect_proc_a";

    // Boot: A has warning + kill.
    NativeLeakInfo::UpdateQuota(BuildQuota({
        BuildQuotaEntry(processA, "warning", QUOTA_1G),
        BuildQuotaEntry(processA, "kill", QUOTA_1G + 1),
    }));
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processA, ACTION_KILL), QUOTA_1G + 1);
    EXPECT_EQ(GetActionBitmap(processA), static_cast<uint32_t>(ACTION_WARNING | ACTION_KILL));

    // Update A with warning only: the new baseline takes effect and kill is replaced away.
    NativeLeakInfo::UpdateQuota(BuildQuota({
        BuildQuotaEntry(processA, "warning", QUOTA_3G),
    }));
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_3G);
    EXPECT_EQ(GetBaseline(processA, ACTION_KILL), INT_MAX);
    EXPECT_EQ(GetActionBitmap(processA), static_cast<uint32_t>(ACTION_WARNING));
}

/**
 * @tc.name  : UpdateQuota_ShouldNotAffectOtherProcess_WhenOneBaselineUpdated
 * @tc.number: UpdateQuota_003
 * @tc.desc  : Updating process A leaves B untouched, and updating B afterwards leaves A
 *             untouched (per-process baseline isolation)
 */
HWTEST_F(NativeLeakInfoQuotaTest, UpdateQuota_003, TestSize.Level1)
{
    const string processA = "quota_test_isolation_proc_a";
    const string processB = "quota_test_isolation_proc_b";

    // Boot: both processes have warning + kill.
    NativeLeakInfo::UpdateQuota(BuildQuota({
        BuildQuotaEntry(processA, "warning", QUOTA_1G),
        BuildQuotaEntry(processA, "kill", QUOTA_1G + 1),
        BuildQuotaEntry(processB, "warning", QUOTA_2G),
        BuildQuotaEntry(processB, "kill", QUOTA_2G + 1),
    }));
    const uint32_t warningAndKill = static_cast<uint32_t>(ACTION_WARNING | ACTION_KILL);
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);
    EXPECT_EQ(GetActionBitmap(processA), warningAndKill);
    EXPECT_EQ(GetActionBitmap(processB), warningAndKill);

    // Update A only: B must stay exactly the same.
    NativeLeakInfo::UpdateQuota(BuildQuota({
        BuildQuotaEntry(processA, "warning", QUOTA_3G),
    }));
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);
    EXPECT_EQ(GetBaseline(processB, ACTION_KILL), QUOTA_2G + 1);
    EXPECT_EQ(GetActionBitmap(processB), warningAndKill);

    // Update B only: A must stay at the value set above.
    NativeLeakInfo::UpdateQuota(BuildQuota({
        BuildQuotaEntry(processB, "warning", QUOTA_4G),
    }));
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_3G);
    EXPECT_EQ(GetActionBitmap(processA), static_cast<uint32_t>(ACTION_WARNING));
}

/**
 * @tc.name  : UpdateQuota_ShouldKeepAllBaselines_WhenErrorQuotaDelivered
 * @tc.number: UpdateQuota_004
 * @tc.desc  : Malformed JSON, invalid resource, missing required fields, unknown action and
 *             non-mem resType are all rejected without touching any existing baseline
 */
HWTEST_F(NativeLeakInfoQuotaTest, UpdateQuota_004, TestSize.Level1)
{
    const string processA = "quota_test_error_proc_a";
    const string processB = "quota_test_error_proc_b";

    NativeLeakInfo::UpdateQuota(BuildQuota({
        BuildQuotaEntry(processA, "warning", QUOTA_1G),
        BuildQuotaEntry(processB, "warning", QUOTA_2G),
    }));
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);

    // Not a JSON array.
    NativeLeakInfo::UpdateQuota("not a json");
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);

    // Invalid resource for A.
    NativeLeakInfo::UpdateQuota(BuildQuota({
        BuildQuotaEntry(processA, "warning", -1),
    }));
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);

    // Missing processName.
    NativeLeakInfo::UpdateQuota("[{\"resType\":\"mem\",\"action\":\"warning\",\"resource\":1048576}]");
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);

    // Missing action.
    NativeLeakInfo::UpdateQuota("[{\"processName\":\"" + processA +
        "\",\"resType\":\"mem\",\"resource\":1048576}]");
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);

    // Unknown action.
    NativeLeakInfo::UpdateQuota(BuildQuota({
        BuildQuotaEntry(processA, "unknown", QUOTA_3G),
    }));
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);

    // Non-mem resType.
    NativeLeakInfo::UpdateQuota("[{\"processName\":\"" + processA +
        "\",\"resType\":\"kernel\",\"action\":\"warning\",\"resource\":1048576}]");
    EXPECT_EQ(GetBaseline(processA, ACTION_WARNING), QUOTA_1G);
    EXPECT_EQ(GetBaseline(processB, ACTION_WARNING), QUOTA_2G);
}

} // namespace HiviewDFX
} // namespace OHOS
