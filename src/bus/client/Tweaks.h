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

#ifndef BUS_CLIENT_TWEAKS_H_
#define BUS_CLIENT_TWEAKS_H_

#include <luna-service2/lunaservice.hpp>
#include <boost/signals2.hpp>
#include <pbnjson.hpp>

#include "AbsLunaClient.h"
#include "interface/ISingleton.h"
#include "util/Logger.h"

using namespace std;
using namespace LS;
using namespace pbnjson;

/*
 * Watches the "unifiedSettingsApp" tweak (owner luna-next-cardshell) on
 * com.webos.service.tweaks.prefs and, from it, decides whether the Settings app
 * is shown as one unified app or as the separate per-category apps.
 *
 * SAM is where the launcher's app list is decided - LaunchPoint::isVisible()
 * feeds both listLaunchPoints and the launchPointChanges the launcher
 * subscribes to - so the choice belongs here, not in the legacy application
 * manager, which does not drive the launcher on this platform.
 *
 * The rule, isVisibleFor(): the unified app (UNIFIED_SETTINGS_APP_ID) shows only
 * while the tweak is on; a per-category app (SETTINGS_CATEGORY_PREFIX + name)
 * shows only while it is off; every other app is left untouched.
 */
class Tweaks : public ISingleton<Tweaks>,
               public AbsLunaClient {
friend class ISingleton<Tweaks>;
public:
    // The one unified app, and the prefix every per-category app shares. The
    // prefix keeps its trailing dot so the unified id is not taken for a
    // category, and "org.webosports.app.settingsfoo" matches neither.
    static const string UNIFIED_SETTINGS_APP_ID;
    static const string SETTINGS_CATEGORY_PREFIX;

    // appId is the unified app or one of the per-category apps.
    static bool isSettingsFamily(const string& appId);

    // Whether appId should be shown, given the tweak value. A non-settings app
    // is never hidden by this (returns true). Pure, so the rule can be tested
    // without the bus.
    static bool isVisibleFor(const string& appId, bool unifiedSettingsApp);

    virtual ~Tweaks() override;

    bool isUnifiedSettingsApp() const
    {
        return m_unifiedSettingsApp;
    }

    bool isSettingsAppVisible(const string& appId) const
    {
        return isVisibleFor(appId, m_unifiedSettingsApp);
    }

    // Fired when the tweak's value changes, including the first value that
    // differs from the default (off). ApplicationManager re-posts the Settings
    // launch points in response so the launcher updates live.
    boost::signals2::signal<void()> EventUnifiedSettingsChanged;

protected:
    // AbsLunaClient
    virtual void onInitialzed() override;
    virtual void onFinalized() override;
    virtual void onServerStatusChanged(bool isConnected) override;

private:
    static bool onGet(LSHandle* sh, LSMessage* message, void* context);

    Tweaks();

    bool m_unifiedSettingsApp;
    Call m_getCall;
};

#endif  // BUS_CLIENT_TWEAKS_H_
