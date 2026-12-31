// Copyright (c) 2019-2025 LG Electronics, Inc.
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

#include "RunningApp.h"

#include <fstream>

#include "base/RunningAppList.h"
#include "bus/client/AbsLifeHandler.h"
#include "bus/service/ApplicationManager.h"
#include "conf/SAMConf.h"

const string RunningApp::CLASS_NAME = "RunningApp";

const char* RunningApp::toString(LifeStatus status)
{
    switch (status) {
    case LifeStatus::LifeStatus_STOP:
        return "stop";

    case LifeStatus::LifeStatus_PRELOADING:
        return "preloading";

    case LifeStatus::LifeStatus_PRELOADED:
        return "preloaded";

    case LifeStatus::LifeStatus_SPLASHING:
        return "splashing";

    case LifeStatus::LifeStatus_SPLASHED:
        return "splashed";

    case LifeStatus::LifeStatus_LAUNCHING:
        return "launching";

    case LifeStatus::LifeStatus_RELAUNCHING:
        return "relaunching";

    case LifeStatus::LifeStatus_FOREGROUND:
        return "foreground";

    case LifeStatus::LifeStatus_BACKGROUND:
        return "background";

    case LifeStatus::LifeStatus_PAUSING:
        return "pausing";

    case LifeStatus::LifeStatus_PAUSED:
        return "paused";

    case LifeStatus::LifeStatus_CLOSING:
        return "closing";
    }
    return "unknown";
}

bool RunningApp::isTransition(LifeStatus status)
{
    switch (status) {
    case LifeStatus::LifeStatus_STOP:
        return false;

    case LifeStatus::LifeStatus_PRELOADING:
        return true;

    case LifeStatus::LifeStatus_PRELOADED:
        return false;

    case LifeStatus::LifeStatus_SPLASHING:
        return true;

    case LifeStatus::LifeStatus_SPLASHED:
        return false;

    case LifeStatus::LifeStatus_LAUNCHING:
        return true;

    case LifeStatus::LifeStatus_RELAUNCHING:
        return true;

    case LifeStatus::LifeStatus_FOREGROUND:
        return false;

    case LifeStatus::LifeStatus_BACKGROUND:
        return false;

    case LifeStatus::LifeStatus_PAUSING:
        return true;

    case LifeStatus::LifeStatus_PAUSED:
        return false;

    case LifeStatus::LifeStatus_CLOSING:
        return true;
    }
    return false;
}

string RunningApp::generateInstanceId(int displayId)
{
    string instanceId = Time::generateUid();
    instanceId += std::to_string(displayId);
    return instanceId;
}

int RunningApp::getDisplayId(const string& instanceId)
{
    if (instanceId.empty()) {
        return 0;
    }

    int displayId = instanceId.back() - '0';
    if (displayId < 0 || displayId > 10)
        displayId = 0;
    return displayId;
}

static string& procPath()
{
    static string path = "/proc";
    return path;
}

void RunningApp::setProcPath(const string& path)
{
    procPath() = path;
}

bool RunningApp::isPid(const string& pid)
{
    return pid.find_first_not_of("0123456789") == string::npos && pid.find_first_not_of('0') != string::npos;
}

bool RunningApp::isLaunchedWithProcess(LifeStatus status, pid_t pid, const string& webprocessid)
{
    return (status == LifeStatus::LifeStatus_LAUNCHING || status == LifeStatus::LifeStatus_RELAUNCHING)
        && (pid > 0 || isPid(webprocessid));
}

bool RunningApp::holdsRunningList(LifeStatus status, pid_t pid, const string& webprocessid)
{
    return isTransition(status) && !isLaunchedWithProcess(status, pid, webprocessid);
}

int RunningApp::getOomScoreAdj(LifeStatus status, const string& windowType, bool keptRunning, bool launchGraceOver)
{
    // The launcher and the system UI are part of the system. They cannot just
    // be left as they are: Chromium starts every renderer with 300, so theirs
    // would be the first to go, before any app in the background.
    if (windowType == "system_ui")
        return OOM_ADJ_SYSTEM;

    // Calls only ring while the Phone app runs, for one.
    if (keptRunning)
        return OOM_ADJ_SYSTEM;

    switch (status) {
    case LifeStatus::LifeStatus_SPLASHED:
    case LifeStatus::LifeStatus_LAUNCHING:
    case LifeStatus::LifeStatus_RELAUNCHING:
        // It only gets to the foreground once it is shown: launched with the
        // display off, it would keep the foreground's score for as long as it runs.
        return launchGraceOver ? OOM_ADJ_BACKGROUND : OOM_ADJ_FOREGROUND;

    case LifeStatus::LifeStatus_FOREGROUND:
        return OOM_ADJ_FOREGROUND;

    case LifeStatus::LifeStatus_PRELOADED:
    case LifeStatus::LifeStatus_BACKGROUND:
    case LifeStatus::LifeStatus_PAUSED:
        return OOM_ADJ_BACKGROUND;

    default:
        return OOM_ADJ_KEEP;
    }
}

int RunningApp::getOomScoreAdj() const
{
    return getOomScoreAdj(m_lifeStatus, m_launchPoint->getAppDesc()->getDefaultWindowType(),
                          SAMConf::isKeptRunning(getAppId()), m_launchGraceOver);
}

int RunningApp::lowerOomScoreAdj(int a, int b)
{
    if (a == OOM_ADJ_KEEP)
        return b;
    if (b == OOM_ADJ_KEEP)
        return a;
    return (a < b) ? a : b;
}

bool RunningApp::writeOomScoreAdj(const string& procPath, const string& pid, int adj)
{
    if (!isPid(pid))
        return false;

    std::ofstream file(procPath + "/" + pid + "/oom_score_adj");
    file << adj << std::flush;
    return static_cast<bool>(file);
}

void RunningApp::updateOomScoreAdj() const
{
    int adj = getOomScoreAdj();
    string pid;
    if (m_launchPoint->getAppDesc()->getAppType() == AppType::AppType_Web) {
        // The renderer, never getProcessId(): that is WebAppMgr itself.
        pid = m_webprocessid;
        // Web apps can share a renderer. The one that is to be spared most decides.
        if (isPid(pid))
            adj = RunningAppList::getInstance().getOomScoreAdjOfWebprocess(pid, adj);
    } else if (getProcessId() > 0) {
        pid = std::to_string(getProcessId());
    }
    if (adj == OOM_ADJ_KEEP || !isPid(pid))
        return;

    if (!writeOomScoreAdj(procPath(), pid, adj))
        Logger::warning(CLASS_NAME, __FUNCTION__, m_instanceId, "Failed to set oom_score_adj of " + pid);
}

void RunningApp::setWebprocid(const string& webprocid)
{
    if (m_webprocessid == webprocid)
        return;
    m_webprocessid = webprocid;
    updateOomScoreAdj();
}

RunningApp::RunningApp(LaunchPointPtr launchPoint)
    : m_launchPoint(std::move(launchPoint)),
      m_instanceId(""),
      m_displayId(-1),
      m_webprocessid(""),
      m_isFullWindow(true),
      m_lifeStatus(LifeStatus::LifeStatus_STOP),
      m_isFirstLaunch(true),
      m_killingTimer(0),
      m_launchGraceTimer(0),
      m_launchGraceOver(false),
      m_keepAlive(false),
      m_noSplash(true),
      m_spinner(true),
      m_launchedHidden(false),
      m_token(0),
      m_context(0),
      m_ls2name(""),
      m_isRegistered(false)
{
    m_startTime = Time::getCurrentTime();
}

RunningApp::~RunningApp()
{
    stopKillingTimer();
    stopLaunchGrace();
}

void RunningApp::registerApp(LunaTaskPtr lunaTask)
{
    if (m_isRegistered) {
        lunaTask->setErrCodeAndText(ErrCode_GENERAL, "The app is already registered");
        lunaTask->error(lunaTask);
        LunaTaskList::getInstance().removeAfterReply(std::move(lunaTask));
        return;
    }

    m_registeredApp = lunaTask->getRequest();
    m_isRegistered = true;

    JValue payload = pbnjson::Object();
    payload.put("event", "registered");
    payload.put("subscribed", true);

    if (!sendEvent(payload)) {
        lunaTask->setErrCodeAndText(ErrCode_GENERAL, "Failed to register application");
        lunaTask->error(lunaTask);
        m_isRegistered = false;
        return;
    }
    Logger::info(CLASS_NAME, __FUNCTION__, m_instanceId, "Application is registered");
}

bool RunningApp::sendEvent(JValue& responsePayload)
{
    if (!m_isRegistered) {
        Logger::warning(CLASS_NAME, __FUNCTION__, m_instanceId, "RunningApp is not registered");
        return false;
    }

    responsePayload.put("returnValue", true);
    Logger::logAPIResponse(CLASS_NAME, __FUNCTION__, m_registeredApp, responsePayload);
    m_registeredApp.respond(responsePayload.stringify().c_str());
    return true;
}

void RunningApp::setLifeStatus(LifeStatus lifeStatus)
{
    if (m_lifeStatus == lifeStatus) {
        return;
    }

    // CLOSING is special transition. It should be allowed all cases
    if (isTransition(m_lifeStatus) && isTransition(lifeStatus) && lifeStatus != LifeStatus::LifeStatus_CLOSING) {
        Logger::warning(CLASS_NAME, __FUNCTION__, m_instanceId,
                        Logger::format("Warning: %s (%s ==> %s)", getAppId().c_str(), toString(m_lifeStatus), toString(lifeStatus)));
        return;
    }

    // First launching is completed
    if (lifeStatus == LifeStatus::LifeStatus_FOREGROUND ||
        lifeStatus == LifeStatus::LifeStatus_BACKGROUND ||
        lifeStatus == LifeStatus::LifeStatus_PAUSED ||
        lifeStatus == LifeStatus::LifeStatus_PRELOADED)
        m_isFirstLaunch = false;

    switch (lifeStatus) {
    case LifeStatus::LifeStatus_STOP:
        // LifeStatus_STOP should not be set directly. Only RunningAppList can set this status.
        if (m_lifeStatus == LifeStatus::LifeStatus_CLOSING)
            Logger::info(CLASS_NAME, __FUNCTION__, m_instanceId, "Closed by SAM");
        else
            Logger::info(CLASS_NAME, __FUNCTION__, m_instanceId, "Closed by Itself");
        break;

    case LifeStatus::LifeStatus_LAUNCHING:
        if (m_lifeStatus == LifeStatus::LifeStatus_FOREGROUND) {
            Logger::info(CLASS_NAME, __FUNCTION__, m_instanceId,
                         Logger::format("Changed: %s (%s ==> %s)", getAppId().c_str(), toString(m_lifeStatus), toString(LifeStatus::LifeStatus_RELAUNCHING)));
            m_lifeStatus = LifeStatus::LifeStatus_RELAUNCHING;
            ApplicationManager::getInstance().postGetAppLifeStatus(*this);
            lifeStatus = LifeStatus::LifeStatus_FOREGROUND;
        } else if (m_lifeStatus == LifeStatus::LifeStatus_BACKGROUND ||
                   m_lifeStatus == LifeStatus::LifeStatus_PAUSED ||
                   m_lifeStatus == LifeStatus::LifeStatus_PRELOADED) {
            lifeStatus = LifeStatus::LifeStatus_RELAUNCHING;
        }
        break;

    default:
        break;
    }

    Logger::info(CLASS_NAME, __FUNCTION__, m_instanceId,
                 Logger::format("Changed: %s (%s ==> %s)", getAppId().c_str(), toString(m_lifeStatus), toString(lifeStatus)));
    m_lifeStatus = lifeStatus;
    if (m_lifeStatus == LifeStatus::LifeStatus_SPLASHED ||
        m_lifeStatus == LifeStatus::LifeStatus_LAUNCHING ||
        m_lifeStatus == LifeStatus::LifeStatus_RELAUNCHING)
        startLaunchGrace();
    else
        stopLaunchGrace();
    updateOomScoreAdj();

    // Normally, transition should be completed within timeout sec
    // However, sometimes, it takes more than 10 seconds to launch the target app.
    // For example, youtube app can be foreground after 30 seconds at boottime
    // See more info here PLAT-101882.
    if (isTransition(m_lifeStatus)) {
        if (m_lifeStatus == LifeStatus::LifeStatus_LAUNCHING || m_lifeStatus == LifeStatus::LifeStatus_RELAUNCHING) {
            // Do not start the killing timer while (re)launching
        } else if (m_lifeStatus == LifeStatus::LifeStatus_CLOSING) {
            // App should be closed within 1 second
            startKillingTimer(TIMEOUT_CLOSE);
        } else {
            startKillingTimer(TIMEOUT_TRANSITION);
        }
    } else {
        stopKillingTimer();
    }

    ApplicationManager::getInstance().postGetAppLifeStatus(*this);
    ApplicationManager::getInstance().postGetAppLifeEvents(*this);
}

gboolean RunningApp::onKillingTimer(gpointer context)
{
    RunningApp const* self = static_cast<RunningApp*>(context);
    if (self == nullptr) {
        return G_SOURCE_REMOVE;
    }
    const RunningAppPtr runningApp = RunningAppList::getInstance().getByInstanceId(self->getInstanceId());
    if (runningApp == nullptr) {
        return G_SOURCE_REMOVE;
    }
    Logger::warning(CLASS_NAME, __FUNCTION__, self->m_instanceId, "Transition is timeout");

    AbsLifeHandler::getLifeHandler(runningApp).kill(runningApp);

    // It tries to kill the app continually
    return G_SOURCE_CONTINUE;
}

gboolean RunningApp::onLaunchGraceOver(gpointer context)
{
    // The destructor removes the timer, so the app is still there.
    RunningApp* self = static_cast<RunningApp*>(context);
    self->m_launchGraceTimer = 0;
    self->m_launchGraceOver = true;
    self->updateOomScoreAdj();
    return G_SOURCE_REMOVE;
}

void RunningApp::startLaunchGrace()
{
    stopLaunchGrace();
    m_launchGraceTimer = g_timeout_add(OOM_LAUNCH_GRACE, onLaunchGraceOver, this);
}

void RunningApp::stopLaunchGrace()
{
    if (m_launchGraceTimer > 0) {
        g_source_remove(m_launchGraceTimer);
        m_launchGraceTimer = 0;
    }
    m_launchGraceOver = false;
}

void RunningApp::startKillingTimer(guint timeout)
{
    stopKillingTimer();
    m_killingTimer = g_timeout_add(timeout, onKillingTimer, this);
}

void RunningApp::stopKillingTimer()
{
    if (m_killingTimer > 0) {
        g_source_remove(m_killingTimer);
        m_killingTimer = 0;
    }
}
