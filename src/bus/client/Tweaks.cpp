// Copyright (c) 2026 LG Electronics, Inc.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// SPDX-License-Identifier: Apache-2.0

#include "Tweaks.h"

const string Tweaks::UNIFIED_SETTINGS_APP_ID = "org.webosports.app.settings";
const string Tweaks::SETTINGS_CATEGORY_PREFIX = "org.webosports.app.settings.";

bool Tweaks::isSettingsFamily(const string& appId)
{
    if (appId == UNIFIED_SETTINGS_APP_ID)
        return true;
    return appId.compare(0, SETTINGS_CATEGORY_PREFIX.length(), SETTINGS_CATEGORY_PREFIX) == 0;
}

bool Tweaks::isVisibleFor(const string& appId, bool unifiedSettingsApp)
{
    if (appId == UNIFIED_SETTINGS_APP_ID)
        return unifiedSettingsApp;
    if (appId.compare(0, SETTINGS_CATEGORY_PREFIX.length(), SETTINGS_CATEGORY_PREFIX) == 0)
        return !unifiedSettingsApp;
    return true;
}

Tweaks::Tweaks()
    : AbsLunaClient("com.webos.service.tweaks.prefs")
    , m_unifiedSettingsApp(false)
{
    setClassName("Tweaks");
}

Tweaks::~Tweaks()
{
}

void Tweaks::onInitialzed()
{
}

void Tweaks::onFinalized()
{
    releaseCall(m_getCall);
}

void Tweaks::onServerStatusChanged(bool isConnected)
{
    static const string method = string("luna://") + getName() + string("/get");

    if (isConnected) {
        JValue requestPayload = pbnjson::Object();
        requestPayload.put("owner", "luna-next-cardshell");
        JValue keys = pbnjson::Array();
        keys.append("unifiedSettingsApp");
        requestPayload.put("keys", keys);
        requestPayload.put("subscribe", true);

        m_getCall = ApplicationManager::getInstance().callMultiReply(
            method.c_str(),
            requestPayload.stringify().c_str(),
            onGet,
            nullptr
        );
    } else {
        m_getCall.cancel();
    }
}

bool Tweaks::onGet(LSHandle* sh, LSMessage* message, void* context)
{
    Message response(message);
    JValue payload = JDomParser::fromString(response.getPayload());
    Logger::logSubscriptionResponse(getInstance().getClassName(), __FUNCTION__, response, payload);

    if (payload.isNull())
        return false;

    // The tweaks service answers get() with the key beside returnValue, e.g.
    // {"returnValue":true,"unifiedSettingsApp":false}. A reply without the key
    // (a bare ACK, or an error) leaves the cached value as it is.
    bool value = false;
    if (!JValueUtil::getValue(payload, "unifiedSettingsApp", value))
        return true;

    Tweaks& self = Tweaks::getInstance();
    if (value == self.m_unifiedSettingsApp)
        return true;

    self.m_unifiedSettingsApp = value;
    self.EventUnifiedSettingsChanged();
    return true;
}
