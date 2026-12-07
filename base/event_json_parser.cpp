/*
 * Copyright (c) 2021-2026 Huawei Device Co., Ltd.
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

#include "event_json_parser.h"

#include <cctype>
#include <cinttypes>
#include <fstream>
#include <map>

#include "hisysevent_util.h"
#include "hiview_config_util.h"
#include "hiview_logger.h"
#include "parameter_ex.h"
#include "privacy_manager.h"
#include "securec.h"
#include "version_config_parser.h"

namespace OHOS {
namespace HiviewDFX {
namespace {
DEFINE_LOG_TAG("Event-JsonParser");

constexpr char BASE[] = "__BASE";
constexpr char LEVEL[] = "level";
constexpr char TAG[] = "tag";
constexpr char TYPE[] = "type";
constexpr char PRIVACY[] = "privacy";
constexpr char PRESERVE[] = "preserve";
constexpr char COLLECT[] = "collect";
constexpr char REPORT_INTERVAL[] = "reportInterval";
constexpr char ACTION[] = "action";
const std::map<std::string, uint8_t> EVENT_TYPE_MAP = {
    {"FAULT", 0}, {"STATISTIC", 1}, {"SECURITY", 2}, {"BEHAVIOR", 3}
};
constexpr int16_t EXPORT_ALL_EVENT = -1; // equal with ALL_EVENT_TASK_TYPE definited in export_config_parser.h
constexpr char EVENT_COUNT_OVER_THRESHOLD[] = "EVENT_COUNT_OVER_THRESHOLD";
constexpr int16_t CACHE_SIZE_PRINT_INTERVAL = 200;

void AddEventToExportList(ExportEventList& list, const std::string& domain, const std::string& name,
    const BaseInfo& baseInfo, int16_t reportInterval)
{
    if (baseInfo.keyConfig.preserve != DEFAULT_PRESERVE_VAL || baseInfo.keyConfig.collect == DEFAULT_COLLECT_VAL) {
        return;
    }
    if (reportInterval != EXPORT_ALL_EVENT && baseInfo.reportInterval != reportInterval) {
        return;
    }
    auto foundRet = list.find(domain);
    if (foundRet == list.end()) {
        list.emplace(domain, std::vector<std::string> { name });
        return;
    }
    foundRet->second.emplace_back(name);
}

void SetTagOfBaseInfo(BaseInfo& baseInfo, const std::string& tag)
{
    if (tag.empty()) {
        HIVIEW_LOGW("tag is empty");
        return;
    }
    constexpr size_t maxTagLen = 100; // temporary value, needs to be adjusted to 17 later
    size_t tagLen = tag.length();
    if (tagLen >= maxTagLen) {
        HIVIEW_LOGW("tag len=%{public}zu is too long", tagLen);
        return;
    }
    baseInfo.tag = std::make_shared<std::string>(tag);
}

void WriteCountOverThresholdEvent(std::shared_ptr<DOMAIN_INFO_MAP>& sysEventDefMap)
{
    std::vector<std::pair<std::string, int>> domainEventVec;
    int totalEvent = 0;
    for (auto iter = sysEventDefMap->cbegin(); iter != sysEventDefMap->cend(); ++iter) {
        domainEventVec.push_back(std::pair<std::string, int>(iter->first, iter->second.size()));
        totalEvent += static_cast<int>(iter->second.size());
    }
    std::sort(domainEventVec.begin(), domainEventVec.end(),
        [](const std::pair<std::string, int>& a, const std::pair<std::string, int>& b) {
            return a.second > b.second;
        });
    
    const unsigned int topN = 5;
    if (domainEventVec.size() > topN) {
        domainEventVec.resize(topN);
    }
    std::vector<std::string> domainName;
    std::vector<int> eventNum;
    for (const auto& p : domainEventVec) {
        domainName.push_back(p.first);
        eventNum.push_back(p.second);
    }

    std::vector<char*> translatedDomainName;
    TranslateStrVector(domainName, translatedDomainName);
    HiSysEventParam params[] = {
        BUILD_ARRAY_PARAM("TOP5_DOMAIN_NAME", HISYSEVENT_STRING_ARRAY, char*, translatedDomainName),
        BUILD_ARRAY_PARAM("TOP5_DOMAIN_EVENT_NUM", HISYSEVENT_INT32_ARRAY, int32_t, eventNum),
        BUILD_PARAM("TOTAL_CACHED_EVENTS", HISYSEVENT_INT32, i32, totalEvent),
    };
    int ret = OH_HiSysEvent_Write(HiSysEvent::Domain::HIVIEWDFX, EVENT_COUNT_OVER_THRESHOLD,
        HISYSEVENT_STATISTIC, params, sizeof(params) / sizeof(HiSysEventParam));
    if (ret < 0) {
        HIVIEW_LOGW("failed to write over threshold event, ret is %{public}d", ret);
    }
}

bool GetEventInCache(std::shared_ptr<DOMAIN_INFO_MAP> sysEventDefMap, const std::string& domain,
    const std::string& name, std::optional<BaseInfo>& outBaseInfo)
{
    auto domainIter = sysEventDefMap->find(domain);
    if (domainIter == sysEventDefMap->end()) {
        return false;
    }
    auto domainNames = domainIter->second;
    auto nameIter = domainNames.find(name);
    if (nameIter == domainNames.end()) {
        return false;
    }
    outBaseInfo = nameIter->second;
    return true;
}

inline void ParseActionFromBaseInfo(KeyConfig& keyConfig, const Json::Value& baseJsonInfo)
{
    int action = baseJsonInfo[ACTION].asInt();
    if ((action < static_cast<int>(SYS_PROCESS_EVENT)) || (action > static_cast<int>(SUPPORT_SUBSCRIBE_EVENT))) {
        action = SUPPORT_SUBSCRIBE_EVENT;
    }
    keyConfig.action = static_cast<uint8_t>(action);
}
}

EventJsonParser::EventJsonParser(): sysEventDefMap_(std::make_shared<DOMAIN_INFO_MAP>()),
    domainJsonParser_(std::make_unique<DomainJsonParser>())
{
}

EventJsonParser::~EventJsonParser()
{
}

std::string EventJsonParser::GetTagByDomainAndName(const std::string& domain, const std::string& name)
{
    auto baseInfo = GetDefinedBaseInfoByDomainName(domain, name);
    return baseInfo.has_value() ? (baseInfo->tag == nullptr ? "" :  *(baseInfo->tag)) : "";
}

uint8_t EventJsonParser::GetTypeByDomainAndName(const std::string& domain, const std::string& name)
{
    auto baseInfo = GetDefinedBaseInfoByDomainName(domain, name);
    return baseInfo.has_value() ? baseInfo->keyConfig.GetType() : INVALID_EVENT_TYPE;
}

uint8_t EventJsonParser::GetActionByDomainAndName(const std::string& domain, const std::string& name)
{
    auto baseInfo = GetDefinedBaseInfoByDomainName(domain, name);
    return baseInfo.has_value() ? baseInfo->keyConfig.action : SUPPORT_SUBSCRIBE_EVENT;
}

bool EventJsonParser::GetPreserveByDomainAndName(const std::string& domain, const std::string& name)
{
    auto baseInfo = GetDefinedBaseInfoByDomainName(domain, name);
    return baseInfo.has_value() ? baseInfo->keyConfig.preserve : DEFAULT_PRESERVE_VAL;
}

std::optional<BaseInfo> EventJsonParser::GetDefinedBaseInfoByDomainName(const std::string& domain,
    const std::string& name)
{
    std::unique_lock<ffrt::mutex> uniqueLock(defMtx_);
    std::optional<BaseInfo> baseInfo;
    if (GetEventInCache(sysEventDefMap_, domain, name, baseInfo)) {
        return baseInfo;
    }

    Json::Value domainJson;
    if (!domainJsonParser_->ParseDomainJsonFromFile(domain, domainJson)) {
        return std::nullopt;
    }

    std::pair<std::string, std::optional<BaseInfo>> eventItem(name, std::nullopt);
    NAME_INFO_MAP allEvents = ParseEventNameConfig(domain, domainJson);
    auto eventIter = allEvents.find(name);
    if (eventIter != allEvents.end()) {
        eventItem.second = eventIter->second;
    }

    auto domainIter = sysEventDefMap_->find(domain);
    if (domainIter != sysEventDefMap_->end()) {
        domainIter->second.emplace(eventItem);
    } else {
        NAME_INFO_MAP eventsMap = {eventItem};
        sysEventDefMap_->emplace(domain, eventsMap);
    }
    
    sysEventDefMapCap_++;
    if (sysEventDefMapCap_ % CACHE_SIZE_PRINT_INTERVAL == 0) {
        HIVIEW_LOGI("add event in sysEventDefMap_, current size: %{public}d", sysEventDefMapCap_);
    }
    if (sysEventDefMapCap_ >= SYS_EVENT_DEF_MAP_MAX_SIZE) {
        HIVIEW_LOGW("sysEventDefMapCap_ is full, clear it, capSize: %{public}d", sysEventDefMapCap_);
        WriteCountOverThresholdEvent(sysEventDefMap_);
        sysEventDefMap_->clear();
        sysEventDefMapCap_ = 0;
    }
    return eventItem.second;
}

bool EventJsonParser::HasIntMember(const Json::Value& jsonObj, const std::string& name) const
{
    return jsonObj.isMember(name.c_str()) && jsonObj[name.c_str()].isInt();
}

bool EventJsonParser::HasUIntMember(const Json::Value& jsonObj, const std::string& name) const
{
    return jsonObj.isMember(name.c_str()) && jsonObj[name.c_str()].isUInt();
}

bool EventJsonParser::HasStringMember(const Json::Value& jsonObj, const std::string& name) const
{
    return jsonObj.isMember(name.c_str()) && jsonObj[name.c_str()].isString();
}

void EventJsonParser::InitEventInfoMapRef(const Json::Value& eventJson, JSON_VALUE_LOOP_HANDLER handler) const
{
    if (!eventJson.isObject()) {
        return;
    }
    auto attrList = eventJson.getMemberNames();
    for (auto it = attrList.cbegin(); it != attrList.cend(); it++) {
        std::string key = *it;
        if (key.empty()) {
            continue;
        }
        if (handler != nullptr) {
            handler(key, eventJson[key]);
        }
    }
}

BaseInfo EventJsonParser::ParseBaseConfig(const Json::Value& eventNameJson) const
{
    BaseInfo baseInfo;
    if (!eventNameJson.isObject() || !eventNameJson[BASE].isObject()) {
        HIVIEW_LOGD("__BASE definition is invalid.");
        return baseInfo;
    }
    Json::Value baseJsonInfo = eventNameJson[BASE];
    if (!baseJsonInfo.isObject() || !HasStringMember(baseJsonInfo, TYPE)) {
        HIVIEW_LOGD("type is not defined in __BASE.");
        return baseInfo;
    }
    std::string typeDes = baseJsonInfo[TYPE].asString();
    if (EVENT_TYPE_MAP.find(typeDes) == EVENT_TYPE_MAP.end()) {
        HIVIEW_LOGD("type is defined as %{public}s, but a valid type must be FAULT, STATISTIC, SECURITY, or BEHAVIOR",
            typeDes.c_str());
        return baseInfo;
    }
    baseInfo.keyConfig.type = EVENT_TYPE_MAP.at(typeDes);
    if (HasIntMember(baseJsonInfo, ACTION)) {
        ParseActionFromBaseInfo(baseInfo.keyConfig, baseJsonInfo);
    } else {
        baseInfo.keyConfig.action = SUPPORT_SUBSCRIBE_EVENT;
    }
    if (!HasStringMember(baseJsonInfo, LEVEL)) {
        HIVIEW_LOGD("level is not defined in __BASE.");
        return baseInfo;
    }
    baseInfo.keyConfig.level = baseJsonInfo[LEVEL].asString() == CRITICAL_LEVEL_STR ? CRITICAL_LEVEL_VAL
        : MINOR_LEVEL_VAL;
    if (HasStringMember(baseJsonInfo, TAG)) {
        SetTagOfBaseInfo(baseInfo, baseJsonInfo[TAG].asString());
    }
    if (HasIntMember(baseJsonInfo, REPORT_INTERVAL)) {
        baseInfo.reportInterval = static_cast<int16_t>(baseJsonInfo[REPORT_INTERVAL].asInt());
    }
    if (HasUIntMember(baseJsonInfo, PRIVACY)) {
        baseInfo.keyConfig.privacy = static_cast<uint8_t>(baseJsonInfo[PRIVACY].asUInt());
    }
    VersionConfigParser parser(baseJsonInfo);
    baseInfo.keyConfig.preserve = parser.ShouldPreserve();
    baseInfo.keyConfig.collect = parser.ShouldCollect();

    return baseInfo;
}

NAME_INFO_MAP EventJsonParser::ParseEventNameConfig(const std::string& domain, const Json::Value& domainJson) const
{
    NAME_INFO_MAP allNames;
    InitEventInfoMapRef(domainJson,
        [this, &domain, &allNames] (const std::string& eventName, const Json::Value& eventContent) {
        BaseInfo baseInfo = ParseBaseConfig(eventContent);
        if (PrivacyManager::IsAllowed(domain, baseInfo.keyConfig.GetType(), baseInfo.keyConfig.GetLevel(),
            baseInfo.keyConfig.privacy)) {
            baseInfo.disallowParams = ParseEventParamInfo(eventContent);
            allNames[eventName] = baseInfo;
        } else {
            HIVIEW_LOGD("not allowed event: %{public}s | %{public}s", domain.c_str(), eventName.c_str());
        }
    });
    return allNames;
}

PARAM_INFO_MAP_PTR EventJsonParser::ParseEventParamInfo(const Json::Value& eventContent) const
{
    PARAM_INFO_MAP_PTR paramMaps = nullptr;
    if (!eventContent.isObject()) {
        return paramMaps;
    }
    auto attrList = eventContent.getMemberNames();
    if (attrList.empty()) {
        return paramMaps;
    }
    for (const auto& paramName : attrList) {
        if (paramName.empty() || paramName == BASE) {
            // skip the definition of event, only care about the params
            continue;
        }
        Json::Value paramContent = eventContent[paramName];
        if (!paramContent.isObject()) {
            continue;
        }
        if (!HasUIntMember(paramContent, PRIVACY)) {
            // no privacy configured for this param, follow the event
            continue;
        }
        uint8_t privacy = static_cast<uint8_t>(paramContent[PRIVACY].asUInt());
        if (PrivacyManager::IsPrivacyAllowed(privacy)) {
            // the privacy level of param is ok, no need to be recorded
            continue;
        }
        if (paramMaps == nullptr) {
            // if all params meet the privacy, no need to create the param instance
            paramMaps = std::make_shared<std::map<std::string, std::shared_ptr<EventParamInfo>>>();
        }
        std::shared_ptr<EventParamInfo> paramInfo = nullptr;
        if (Parameter::IsOversea() &&
            HasStringMember(paramContent, "allowlist") && HasUIntMember(paramContent, "throwtype")) {
            std::string allowListFile = paramContent["allowlist"].asString();
            uint8_t throwType = static_cast<uint8_t>(paramContent["throwtype"].asUInt());
            paramInfo = std::make_shared<EventParamInfo>(allowListFile, throwType);
        }
        paramMaps->insert(std::make_pair(paramName, paramInfo));
    }
    return paramMaps;
}

void EventJsonParser::ReadDefFile()
{
    auto defFilePath = HiViewConfigUtil::GetConfigFilePath("hisysevent.zip", "sys_event_def", "hisysevent.def");
    HIVIEW_LOGI("read event def file path: %{public}s", defFilePath.c_str());
    domainJsonParser_->CacheDomainJsonLocation(defFilePath);

    std::unique_lock<ffrt::mutex> uniqueLock(defMtx_);
    sysEventDefMap_->clear();
}

void EventJsonParser::OnConfigUpdate()
{
    // update privacy at first, because event define file depends on privacy config
    PrivacyManager::OnConfigUpdate();
    ReadDefFile();
}

void EventJsonParser::GetAllCollectEvents(ExportEventList& list, int16_t reportInterval)
{
    std::shared_ptr<DOMAIN_LOCATION_MAP> domainLocationMap = domainJsonParser_->GetDomainLocationMap();
    if (domainLocationMap == nullptr) {
        HIVIEW_LOGE("invalid domain location map");
        return;
    }
    for (auto iter = domainLocationMap->cbegin(); iter != domainLocationMap->cend(); ++iter) {
        std::string domainName = iter->first;
        Json::Value domainJson;
        if (!domainJsonParser_->ParseDomainJsonFromFile(domainName, domainJson)) {
            HIVIEW_LOGE("ParseDomainJsonFromFile failed, domainName: %{public}s", domainName.c_str());
            continue;
        }
        NAME_INFO_MAP allEvents = ParseEventNameConfig(domainName, domainJson);
        for (auto it = allEvents.cbegin(); it != allEvents.cend(); it++) {
            std::string eventName = it->first;
            std::optional<BaseInfo> baseInfo = it->second;
            if (baseInfo.has_value()) {
                AddEventToExportList(list, domainName, eventName, baseInfo.value(), reportInterval);
            }
        }
    }
}
} // namespace HiviewDFX
} // namespace OHOS
