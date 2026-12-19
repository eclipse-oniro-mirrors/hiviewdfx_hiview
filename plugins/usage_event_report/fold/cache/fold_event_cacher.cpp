/*
 * Copyright (c) 2024-2025 Huawei Device Co., Ltd.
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

#include "fold_event_cacher.h"

#include "fold_common_utils.h"
#include "hiview_logger.h"
#include "string_util.h"
#include "time_util.h"
#include "usage_event_common.h"

namespace OHOS {
namespace HiviewDFX {
DEFINE_LOG_TAG("FoldEventCacher");
namespace {
using namespace OHOS::HiviewDFX::FoldStatusBase;
using namespace OHOS::HiviewDFX::FoldStateChangeEventSpace;
using namespace OHOS::HiviewDFX::MultiWindowMode;

constexpr int8_t UNKNOWN_STATUS = 9;
constexpr uint32_t MILLISEC_TO_MICROSEC = 1000;
constexpr int8_t THE_TENS_DIGIT = 10;
#if FOLD_PC_COUNT_DURATION_ENABLE
constexpr int8_t MAGNETIC = 4;
constexpr int8_t FOLD_DISPLAY_MODE_UNKNOWN = 0;
constexpr int8_t FOLD_DISPLAY_MODE_MAIN = 2;
constexpr int8_t FOLD_DISPLAY_MODE_COORDINATION = 4;
constexpr int8_t FOLD_PC_INVALID_MODE_FIVE = 5;
constexpr int8_t FOLD_PC_INVALID_MODE_SIX = 6;
constexpr int8_t FOLD_PC_INVALID_MODE_SEVEN = 7;
constexpr int8_t FOLD_PC_INVALID_MODE_EIGHT = 8;
#endif // FOLD_PC_COUNT_DURATION_ENABLE

int8_t ConvertFoldStatus(int32_t foldStatus, bool isTent)
{
#if FOLD_PC_COUNT_DURATION_ENABLE
    switch (foldStatus) {
        case SuperFoldState::FOLD_STATE_FOLDED:
        case SuperFoldState::FOLD_STATE_HALF_FOLDED:
            return FOLD;
        case SuperFoldState::FOLD_STATE_EXPANDED:
            return EXPAND;
        case SuperFoldState::FOLD_STATE_KEYBOARD:
            return MAGNETIC;
        default:
            return UNKNOWN_STATUS;
    }
#else
    if (isTent) {
        return TENT;
    }
    switch (foldStatus) {
        case DISPLAY_MODE_EXPAND:
            return EXPAND;
        case DISPLAY_MODE_FOLD:
            return FOLD;
        case DISPLAY_MODE_G:
            return G;
        case DISPLAY_MODE_N:
            return N;
        case DISPLAY_MODE_LM:
            return LM;
        default:
            return UNKNOWN_STATUS;
    }
#endif // FOLD_PC_COUNT_DURATION_ENABLE
}

int8_t ConvertVhMode(int32_t vhMode)
{
    switch (vhMode) {
        case VhModeChangeEventSpace::VH_MODE_PORTRAIT:
            return PORTRAIT;
        case VhModeChangeEventSpace::VH_MODE_LANDSCAPE:
            return LANDSCAPE;
        default:
            return UNKNOWN_STATUS;
    }
}

int8_t ConvertWindowMode(int32_t windowMode)
{
    switch (windowMode) {
        case WINDOW_MODE_FULL:
            return FULL;
        case WINDOW_MODE_FLOATING:
            return FLOATING;
        case WINDOW_MODE_SPLIT_PRIMARY:
        case WINDOW_MODE_SPLIT_SECONDARY:
            return SPLIT;
        case WINDOW_MODE_MIDSCENE:
            return MIDSCENE;
        default:
            return UNKNOWN_STATUS;
    }
}

int GetScreenFoldStatus(int32_t foldStatus, bool isTent, int32_t vhMode, int32_t windowMode)
{
    int8_t combineFoldStatus = ConvertFoldStatus(foldStatus, isTent);
    int8_t combineVhMode = combineFoldStatus == TENT ? LANDSCAPE : ConvertVhMode(vhMode);
    int8_t combineWindowMode = ConvertWindowMode(windowMode);
    // for example ScreenFoldStatus = 110 means foldStatus = 1, vhMode = 1 and windowMode = 0
    return ((combineFoldStatus * THE_TENS_DIGIT) + combineVhMode) * THE_TENS_DIGIT + combineWindowMode;
}
} // namespace

FoldEventCacher::FoldEventCacher(const std::string& workPath)
{
    timelyStart_ = TimeUtil::GetBootTimeMs();
    dbHelper_ = std::make_unique<FoldAppUsageDbHelper>(workPath);
#if FOLD_PC_COUNT_DURATION_ENABLE
    foldStatus_ = FoldCommonUtils::GetFoldStatus();
    displayMode_ = FoldCommonUtils::GetFoldDisplayMode();
    predisplayMode_ = displayMode_;
#else
    foldStatus_ = FoldCommonUtils::GetFoldDisplayMode();
#endif // FOLD_PC_COUNT_DURATION_ENABLE
    vhMode_ = FoldCommonUtils::GetVhMode();
    FoldCommonUtils::GetFocusedAppAndWindowInfos(focusedAppPair_, multiWindowInfos_);
    HIVIEW_LOGI("foldStatus=%{public}d, vhMode=%{public}d, focusedApp=[%{public}s, %{public}d], "
        "multiWindowInfos=%{public}zu", foldStatus_, vhMode_, focusedAppPair_.first.c_str(),
        focusedAppPair_.second, multiWindowInfos_.size());
}

void FoldEventCacher::ProcessEvent(std::shared_ptr<SysEvent> event)
{
    if (dbHelper_ == nullptr) {
        HIVIEW_LOGI("dbHelper is nullptr");
        return;
    }
    std::string eventName = event->eventName_;
#if FOLD_PC_COUNT_DURATION_ENABLE
    if (eventName == FoldDisplayModeChangeEventSpace::EVENT_NAME) {
        ProcessDisplayModeChangedEvent(event);
    }
#endif // FOLD_PC_COUNT_DURATION_ENABLE
    if (eventName == AppEventSpace::FOCUS_WINDOW) {
        ProcessFocusWindowEvent(event);
    }
    if ((eventName == FoldStateChangeEventSpace::EVENT_NAME) || (eventName == VhModeChangeEventSpace::EVENT_NAME) ||
        (eventName == MultiWindowChangeEventSpace::EVENT_NAME) || (eventName == FoldTentModeEventSpace::EVENT_NAME)) {
        ProcessSceenStatusChangedEvent(event);
    }
}

#if FOLD_PC_COUNT_DURATION_ENABLE
void FoldEventCacher::ProcessDisplayModeChangedEvent(std::shared_ptr<SysEvent> event)
{
    int32_t displayMode =
        static_cast<int32_t>(event->GetEventIntValue(FoldDisplayModeChangeEventSpace::KEY_OF_NEXT_STATUS));
    if (displayMode == 0) {
        HIVIEW_LOGE("return, displayMode is invalid");
        return;
    }
    predisplayMode_ = displayMode_;
    UpdateDisplayMode(displayMode);
    AppEventRecord appEventRecord;
    appEventRecord.ts = static_cast<int64_t>(TimeUtil::GetBootTimeMs());
    appEventRecord.bundleName = focusedAppPair_.first;
    appEventRecord.preDisplayMode = predisplayMode_;
    appEventRecord.displayMode = displayMode_;
    appEventRecord.happenTime = static_cast<int64_t>(event->happenTime_);
    if (predisplayMode_ != FOLD_DISPLAY_MODE_COORDINATION && displayMode_ == FOLD_DISPLAY_MODE_COORDINATION) {
        appEventRecord.rawid = FoldEventId::EVENT_ENTER_COORDINATION_MODE;
        dbHelper_->AddAppEvent(appEventRecord);
        coordinationAppName_ = appEventRecord.bundleName;
    } else if (predisplayMode_ == FOLD_DISPLAY_MODE_COORDINATION && displayMode_ != FOLD_DISPLAY_MODE_COORDINATION) {
        appEventRecord.rawid = FoldEventId::EVENT_EXIT_COORDINATION_MODE;
        appEventRecord.bundleName = coordinationAppName_;
        dbHelper_->AddAppEvent(appEventRecord);
        CountCoordinationDuration(appEventRecord);
    }
}
 
void FoldEventCacher::CountCoordinationDuration(AppEventRecord& appEventRecord)
{
    int startIndex = GetCoordinationStartIndex(coordinationAppName_);
    int64_t dayStartTime = TimeUtil::Get0ClockStampMs();
    std::vector<AppEventRecord> records;
    dbHelper_->QueryDisplayModeEventRecords(startIndex, dayStartTime, coordinationAppName_, records);
    std::map<int, uint64_t> durations;
    CalculateCoordinationDuration(dayStartTime, records, durations);
    AppEventRecord newRecord;
    newRecord.rawid = FoldEventId::EVENT_COUNT_COORDINATION_DURATION;
    newRecord.ts = static_cast<int64_t>(TimeUtil::GetBootTimeMs());
    newRecord.preDisplayMode = predisplayMode_;
    newRecord.displayMode = displayMode_;
    newRecord.bundleName = coordinationAppName_;
    newRecord.happenTime = static_cast<int64_t>(TimeUtil::GenerateTimestamp()) / MILLISEC_TO_MICROSEC;
    dbHelper_->AddAppEvent(newRecord, durations);
}
 
void FoldEventCacher::CalculateCoordinationDuration(uint64_t dayStartTime,
    std::vector<AppEventRecord>& records, std::map<int, uint64_t>& durations)
{
    if (records.empty()) {
        return;
    }
    auto it = records.begin();
    if (it->rawid == FoldEventId::EVENT_EXIT_COORDINATION_MODE) {
        Accumulative(FOLD_DISPLAY_MODE_COORDINATION, (it->happenTime - dayStartTime), durations);
    }
    auto preIt = it;
    it++;
    for (; it != records.end(); it++) {
        if (it->rawid == FoldEventId::EVENT_EXIT_COORDINATION_MODE &&
            preIt->rawid == FoldEventId::EVENT_ENTER_COORDINATION_MODE) {
            uint64_t duration = (it->ts > preIt->ts) ? static_cast<uint64_t>(it->ts - preIt->ts) : 0;
            if (predisplayMode_ == FOLD_DISPLAY_MODE_COORDINATION) {
                Accumulative(FOLD_DISPLAY_MODE_COORDINATION, duration, durations);
            }
        }
        preIt = it;
    }
}
#endif // FOLD_PC_COUNT_DURATION_ENABLE

int FoldEventCacher::AdjustFoldStatusByDisplayMode(int originalFoldStatus) const
{
#if FOLD_PC_COUNT_DURATION_ENABLE
    if (FoldCommonUtils::GetFoldDisplayMode() == FOLD_DISPLAY_MODE_MAIN) {
        return ScreenFoldStatus::FOLD_LANDSCAPE_FULL_STATUS;
    }
#endif // FOLD_PC_COUNT_DURATION_ENABLE
    return originalFoldStatus;
}

void FoldEventCacher::ProcessFocusWindowEvent(std::shared_ptr<SysEvent> event)
{
    if (focusedAppPair_.second) {
        ProcessBackgroundEvent(event);
    }
    bool shouldCount = (event->GetEventIntValue(AppEventSpace::KEY_OF_WINDOW_TYPE)
        < FoldCommonUtils::SYSTEM_WINDOW_BASE);
    std::string bundleName = event->GetEventValue(AppEventSpace::KEY_OF_BUNDLE_NAME);
    focusedAppPair_ = std::make_pair(bundleName, shouldCount);
    if (shouldCount) {
        ProcessForegroundEvent(event);
    }
}

void FoldEventCacher::ProcessForegroundEvent(std::shared_ptr<SysEvent> event)
{
    AppEventRecord appEventRecord;
    appEventRecord.rawid = FoldEventId::EVENT_APP_START;
    appEventRecord.ts = static_cast<int64_t>(TimeUtil::GetBootTimeMs());
    appEventRecord.bundleName = focusedAppPair_.first;
    int combineScreenStatus = GetScreenFoldStatus(foldStatus_, isTentStatus_, vhMode_, GetWindowModeOfFocusedApp());
    appEventRecord.preFoldStatus = combineScreenStatus;
    appEventRecord.foldStatus = AdjustFoldStatusByDisplayMode(combineScreenStatus);
    appEventRecord.happenTime = static_cast<int64_t>(event->happenTime_);
#if FOLD_PC_COUNT_DURATION_ENABLE
    appEventRecord.preDisplayMode = predisplayMode_;
    appEventRecord.displayMode= displayMode_;
#endif // FOLD_PC_COUNT_DURATION_ENABLE

    dbHelper_->AddAppEvent(appEventRecord);
}

void FoldEventCacher::ProcessBackgroundEvent(std::shared_ptr<SysEvent> event)
{
    AppEventRecord appEventRecord;
    appEventRecord.rawid = FoldEventId::EVENT_APP_EXIT;
    appEventRecord.ts = static_cast<int64_t>(TimeUtil::GetBootTimeMs());
    appEventRecord.bundleName = focusedAppPair_.first;
    int combineScreenStatus = GetScreenFoldStatus(foldStatus_, isTentStatus_, vhMode_, GetWindowModeOfFocusedApp());
    appEventRecord.preFoldStatus = combineScreenStatus;
    appEventRecord.foldStatus = AdjustFoldStatusByDisplayMode(combineScreenStatus);
    appEventRecord.happenTime = static_cast<int64_t>(event->happenTime_);

    dbHelper_->AddAppEvent(appEventRecord);
    CountLifeCycleDuration(appEventRecord);
}

void FoldEventCacher::ProcessSceenStatusChangedEvent(std::shared_ptr<SysEvent> event)
{
    int preFoldStatus = GetScreenFoldStatus(foldStatus_, isTentStatus_, vhMode_, GetWindowModeOfFocusedApp());
    std::string eventName = event->eventName_;
    if (eventName == FoldStateChangeEventSpace::EVENT_NAME) {
        if (!event->IsParamExist(KEY_OF_NEXT_STATUS)) {
            HIVIEW_LOGI("invalid event.");
            return;
        }
        int32_t nextState =
            static_cast<int32_t>(event->GetEventIntValue(FoldStateChangeEventSpace::KEY_OF_NEXT_STATUS));
#if FOLD_PC_COUNT_DURATION_ENABLE
        if (nextState == FOLD_PC_INVALID_MODE_FIVE || nextState == FOLD_PC_INVALID_MODE_SIX ||
            nextState == FOLD_PC_INVALID_MODE_SEVEN || nextState == FOLD_PC_INVALID_MODE_EIGHT) {
            HIVIEW_LOGI("no valid fold status, dont update fold status");
            return;
        }
#endif // FOLD_PC_COUNT_DURATION_ENABLE
        UpdateFoldStatus(nextState);
    } else if (eventName == FoldTentModeEventSpace::EVENT_NAME) {
        int32_t tentValue = static_cast<int32_t>(event->GetEventIntValue(FoldTentModeEventSpace::KEY_OF_TENT_STATUS));
        isTentStatus_ = (tentValue == FoldTentModeEventSpace::TENT_MODE);
    } else if (eventName == VhModeChangeEventSpace::EVENT_NAME) {
        UpdateVhMode(static_cast<int32_t>(event->GetEventIntValue(VhModeChangeEventSpace::KEY_OF_MODE)));
    } else {
        UpdateMultiWindowInfos(
            static_cast<uint8_t>(event->GetEventIntValue(MultiWindowChangeEventSpace::KEY_OF_MULTI_NUM)),
            event->GetEventValue(MultiWindowChangeEventSpace::KEY_OF_MULTI_WINDOW));
    }
    if (!focusedAppPair_.second) {
        return;
    }
    AppEventRecord appEventRecord;
    appEventRecord.rawid = FoldEventId::EVENT_SCREEN_STATUS_CHANGED;
    appEventRecord.ts = static_cast<int64_t>(TimeUtil::GetBootTimeMs());
    appEventRecord.bundleName = focusedAppPair_.first;
    appEventRecord.preFoldStatus = preFoldStatus;
    int rawStatus = GetScreenFoldStatus(foldStatus_, isTentStatus_, vhMode_, GetWindowModeOfFocusedApp());
    appEventRecord.foldStatus = AdjustFoldStatusByDisplayMode(rawStatus);
    appEventRecord.happenTime = static_cast<int64_t>(event->happenTime_);
    if (appEventRecord.preFoldStatus != appEventRecord.foldStatus) {
        dbHelper_->AddAppEvent(appEventRecord);
    }
}

void FoldEventCacher::ProcessCountDurationEvent(AppEventRecord& appEventRecord, std::map<int, uint64_t>& durations)
{
    AppEventRecord newRecord;
    newRecord.rawid = FoldEventId::EVENT_COUNT_DURATION;
    newRecord.ts = static_cast<int64_t>(TimeUtil::GetBootTimeMs());
    newRecord.bundleName = appEventRecord.bundleName;
    newRecord.preFoldStatus = appEventRecord.preFoldStatus;
    newRecord.foldStatus = AdjustFoldStatusByDisplayMode(appEventRecord.foldStatus);
    newRecord.happenTime = static_cast<int64_t>(TimeUtil::GenerateTimestamp()) / MILLISEC_TO_MICROSEC;
    dbHelper_->AddAppEvent(newRecord, durations);
}

void FoldEventCacher::CountLifeCycleDuration(AppEventRecord& appEventRecord)
{
    std::string bundleName = appEventRecord.bundleName;
    int startIndex = GetStartIndex(bundleName);
    int64_t dayStartTime = TimeUtil::Get0ClockStampMs();
    std::vector<AppEventRecord> records;
    dbHelper_->QueryAppEventRecords(startIndex, dayStartTime, bundleName, records);
    std::map<int, uint64_t> durations;
    CalCulateDuration(dayStartTime, records, durations);
    ProcessCountDurationEvent(appEventRecord, durations);
}

void FoldEventCacher::CalCulateDuration(uint64_t dayStartTime, std::vector<AppEventRecord>& records,
    std::map<int, uint64_t>& durations)
{
    if (records.empty()) {
        return;
    }
    auto it = records.begin();
    // app cross 0 clock
    if (it->rawid == FoldEventId::EVENT_APP_EXIT || it->rawid == FoldEventId::EVENT_SCREEN_STATUS_CHANGED) {
        int foldStatus = (it->rawid == FoldEventId::EVENT_APP_EXIT) ? it->foldStatus : it->preFoldStatus;
        Accumulative(foldStatus, (it->happenTime - dayStartTime), durations);
    }
    auto preIt = it;
    // app running from 0 clock to current time, calculate durations
    it++;
    for (; it != records.end(); it++) {
        if (CanCalcDuration(preIt->rawid, it->rawid)) {
            uint64_t duration = (it->ts > preIt->ts) ? static_cast<uint64_t>(it->ts - preIt->ts) : 0;
            Accumulative(preIt->foldStatus, duration, durations);
        }
        preIt = it;
    }
}

bool FoldEventCacher::CanCalcDuration(uint32_t preId, uint32_t id)
{
    if (id == FoldEventId::EVENT_APP_EXIT && preId == FoldEventId::EVENT_APP_START) {
        return true;
    }
    if (id == FoldEventId::EVENT_SCREEN_STATUS_CHANGED && preId == FoldEventId::EVENT_APP_START) {
        return true;
    }
    if (id == FoldEventId::EVENT_SCREEN_STATUS_CHANGED && preId == FoldEventId::EVENT_SCREEN_STATUS_CHANGED) {
        return true;
    }
    if (id == FoldEventId::EVENT_APP_EXIT && preId == FoldEventId::EVENT_SCREEN_STATUS_CHANGED) {
        return true;
    }
    return false;
}

void FoldEventCacher::Accumulative(int foldStatus, uint64_t duration, std::map<int, uint64_t>& durations)
{
    if (durations.find(foldStatus) == durations.end()) {
        durations[foldStatus] = duration;
    } else {
        durations[foldStatus] += duration;
    }
}

int FoldEventCacher::GetStartIndex(const std::string& bundleName)
{
    return dbHelper_->QueryRawEventIndex(bundleName, FoldEventId::EVENT_APP_START);
}

#if FOLD_PC_COUNT_DURATION_ENABLE
int FoldEventCacher::GetCoordinationStartIndex(const std::string& bundleName)
{
    return dbHelper_->QueryRawEventIndex(bundleName, FoldEventId::EVENT_ENTER_COORDINATION_MODE);
}

void FoldEventCacher::UpdateDisplayMode(int32_t displayMode)
{
    displayMode_ = displayMode;
}
#endif // FOLD_PC_COUNT_DURATION_ENABLE

void FoldEventCacher::UpdateFoldStatus(int32_t status)
{
    foldStatus_ = status;
}

void FoldEventCacher::UpdateVhMode(int32_t mode)
{
#if FOLD_PC_COUNT_DURATION_ENABLE
    int32_t actual = FoldCommonUtils::GetVhMode();
    if (actual != mode) {
        HIVIEW_LOGI("vhMode event=%{public}d mismatch actual=%{public}d, ignore event", mode, actual);
        return;
    }
    vhMode_ = mode;
#else
    vhMode_ = mode;
#endif // FOLD_PC_COUNT_DURATION_ENABLE
}

void FoldEventCacher::UpdateMultiWindowInfos(uint8_t multiNum, const std::string& multiWindow)
{
    std::vector<std::string> infos;
    // for example multiWindow = "PKG: test_bundle, MODE: 1; PKG: test_bundle1, MODE: 2"
    StringUtil::SplitStr(multiWindow, ";", infos);
    if (infos.size() != multiNum) {
        HIVIEW_LOGE("invalid multiWindowInfo multiNum=%{public}u, size=%{public}zu", multiNum, infos.size());
        return;
    }
    multiWindowInfos_.clear();
    for (const auto& info : infos) {
        std::string bundleName = StringUtil::TrimStr(StringUtil::GetMidSubstr(info, "PKG:", ","));
        std::string modeStr = StringUtil::TrimStr(StringUtil::GetRightSubstr(info, "MODE:"));
        int32_t mode = 0;
        StringUtil::ConvertStringTo<int32_t>(modeStr, mode);
        if (!bundleName.empty() && mode > 0) {
            multiWindowInfos_[bundleName] = mode;
        } else {
            HIVIEW_LOGE("invalid windowInfo mode=%{public}d", mode);
        }
    }
}

int32_t FoldEventCacher::GetWindowModeOfFocusedApp()
{
    std::string bundleName = focusedAppPair_.first;
    if (multiWindowInfos_.find(bundleName) != multiWindowInfos_.end()) {
        return multiWindowInfos_[bundleName];
    }
    // if not in the multiple window informations, return full screen.
    return WINDOW_MODE_FULL;
}
} // namespace HiviewDFX
} // namespace OHOS
