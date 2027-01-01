// Copyright (c) 2012-2020 LG Electronics, Inc.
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

#ifndef BUS_CLIENT_WAM_H_
#define BUS_CLIENT_WAM_H_

#include <luna-service2/lunaservice.hpp>
#include <boost/signals2.hpp>
#include <pbnjson.hpp>

#include "AbsLunaClient.h"
#include "AbsLifeHandler.h"
#include "base/LunaTask.h"
#include "interface/ISingleton.h"
#include "interface/IClassName.h"
#include "util/Logger.h"

using namespace LS;
using namespace pbnjson;

class WAM : public ISingleton<WAM>,
            public AbsLunaClient,
            public AbsLifeHandler {
friend class ISingleton<WAM>;
public:
    virtual ~WAM() override;

    // AbsLifeHandler
    void launch(RunningAppPtr runningApp, LunaTaskPtr lunaTask) override;
    void pause(RunningAppPtr runningApp, LunaTaskPtr lunaTask) override;
    void close(RunningAppPtr runningApp, LunaTaskPtr lunaTask) override;
    void kill(RunningAppPtr runningApp) override;

    void killApp(RunningAppPtr runningApp, LunaTaskPtr lunaTask = nullptr);

    // Whether an app of WAM's "running" list has no renderer pid yet.
    static bool hasMissingPid(const JValue& running);
    // One app of that list: its instance id and its renderer's pid, once it has one.
    static bool getRefreshedPid(const JValue& app, string& instanceId, string& webprocessid);

protected:
    // AbsLunaClient
    virtual void onInitialzed() override;
    virtual void onFinalized() override;
    virtual void onServerStatusChanged(bool isConnected) override;

private:
    static const int CONTEXT_STOP = 0;
    static const int CONTEXT_RUNNING = 1;

    static bool onListRunningApps(LSHandle* sh, LSMessage* message, void* context);
    // WAM reports an app before its renderer runs, with "0" for its pid, and does
    // not post the list again once it does: ask for it.
    void refreshIfPidIsMissing(const JValue& running);
    static gboolean onRefreshRunningApps(gpointer context);
    static bool onRefreshedRunningApps(LSHandle* sh, LSMessage* message, void* context);
    static const guint REFRESH_INTERVAL = 1000;
    static const int REFRESH_LIMIT = 30;

    static bool onDiscardCodeCache(LSHandle* sh, LSMessage* message, void* context);
    static bool onLaunchApp(LSHandle* sh, LSMessage* message, void* context);
    static bool onPauseApp(LSHandle* sh, LSMessage* message, void* context);
    static bool onKillApp(LSHandle* sh, LSMessage* message, void* context);

    WAM();

    Call m_listRunningAppsCall;
    Call m_discardCodeCacheCall;
    guint m_refreshTimer;
    int m_refreshCount;

};

#endif /* BUS_CLIENT_WAM_H_ */
