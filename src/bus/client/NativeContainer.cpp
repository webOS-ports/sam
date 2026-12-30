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

#include "NativeContainer.h"

#include "base/AppDescription.h"
#include "base/LunaTaskList.h"
#include "base/AppDescriptionList.h"
#include "base/RunningAppList.h"
#include "conf/SAMConf.h"
#include "conf/RuntimeInfo.h"

const string NativeContainer::KEY_NATIVE_RUNNING_APPS = "nativeRunningApps";
int NativeContainer::s_instanceCounter = 1;

void NativeContainer::onKillChildProcess(GPid pid, gint status, gpointer data)
{
    static string lastLogFile = "";

    Logger::info(getInstance().getClassName(), __FUNCTION__, Logger::format("Process(%d) was killed with status(%d)", pid, status));
    g_spawn_close_pid(pid);

    RunningAppPtr runningApp = RunningAppList::getInstance().getByPid(pid);
    if (runningApp && !runningApp->getLinuxProcess().getStdFile().empty()) {
        if (!lastLogFile.empty()) {
            File::deleteFile(lastLogFile);
        }
        lastLogFile = runningApp->getLinuxProcess().getStdFile();
    }
    const LunaTaskPtr lunaTask = LunaTaskList::getInstance().getByToken(pid);
    if (runningApp == nullptr) {
        Logger::error(getInstance().getClassName(), __FUNCTION__, "Cannot find RunningApp");
        return;
    }

    getInstance().removeItem(pid);
    RunningAppList::getInstance().removeByObject(std::move(runningApp));
    if (lunaTask) {
        lunaTask->success(lunaTask);
    }
}

NativeContainer::NativeContainer()
{
    setClassName("NativeContainer");
}

NativeContainer::~NativeContainer()
{

}

void NativeContainer::initialize()
{
    // Getting global environments
    gchar **variables = g_listenv();
    const gsize variableCount = variables ? g_strv_length(variables) : 0;
    for (gsize i = 0; i < variableCount; i++) {
    const gchar *value = g_getenv(variables[i]);
        if (value != NULL) {
            m_environments[variables[i]] = value;
        }
    }
    g_strfreev(variables);

    // Load already running native apps
    if (!RuntimeInfo::getInstance().getValue(KEY_NATIVE_RUNNING_APPS, m_nativeRunninApps)) {
        m_nativeRunninApps = pbnjson::Array();
        return;
    }
    const ssize_t runningCount = m_nativeRunninApps.arraySize();
    for (ssize_t i = runningCount - 1; i >= 0; --i) {
        RunningAppPtr runningApp = RunningAppList::getInstance().createByJson(m_nativeRunninApps[i]);
        if (runningApp == nullptr) {
            continue;
        }

        if (runningApp->getLinuxProcess().isRunning() == false) {
            m_nativeRunninApps.remove(i);
            continue;
        }

        // SAM doesn't know the proper status of already running native applications.
        // However, 'BACKGROUND' is reasonable status because 'FOREGROUND' event will be received from LSM
        runningApp->setLifeStatus(LifeStatus::LifeStatus_BACKGROUND);
        RunningAppList::getInstance().add(std::move(runningApp));
    }
    RuntimeInfo::getInstance().setValue(KEY_NATIVE_RUNNING_APPS, m_nativeRunninApps);
}

bool NativeContainer::getPdkMain(const string& folder, const string& absMain, string& main)
{
    string path = absMain;
    if (path.compare(0, 7, "file://") == 0)
        path = path.substr(7);
    if (folder.empty() || path.size() <= folder.size() + 1 ||
        path.compare(0, folder.size(), folder) != 0 || path[folder.size()] != '/')
        return false;
    const string rest = path.substr(folder.size() + 1);
    // Within the folder: no absolute path, and no ".." component.
    if (rest[0] == '/' || rest == ".." || rest.compare(0, 3, "../") == 0 ||
        rest.find("/../") != string::npos ||
        (rest.size() >= 3 && rest.compare(rest.size() - 3, 3, "/..") == 0))
        return false;
    main = rest;
    return true;
}

bool NativeContainer::getLogPath(const string& appId, const string& user, int instance, string& path)
{
    const string name = user.empty() ? Logger::format("%s-%d", appId.c_str(), instance)
                                     : Logger::format("%s-%s-%d", appId.c_str(), user.c_str(), instance);
    if (appId.empty() || name.find('/') != string::npos || name.find("..") != string::npos)
        return false;
    path = File::join(PATH_NATIVE_LOG, name);
    return true;
}

void NativeContainer::launch(RunningAppPtr runningApp, LunaTaskPtr lunaTask)
{
    const AppType type = runningApp->getLaunchPoint()->getAppDesc()->getAppType();

    JValue params;
    if (AppType::AppType_Native_Qml == type) {
        params = pbnjson::Object();
        params.put("main", runningApp->getLaunchPoint()->getAppDesc()->getAbsMain());
        params.put("appId", runningApp->getLaunchPoint()->getAppDesc()->getAppId());
        params.put("params", lunaTask->getParams());
    } else {
        params = lunaTask->getParams();
        params.put("event", "launch");
        params.put("reason", lunaTask->getReason());
        params.put("appId", lunaTask->getAppId());
        params.put("nid", lunaTask->getAppId());
        params.put("@system_native_app", true);
    }

    if (!runningApp->getPreload().empty()) {
        params.put("preload", runningApp->getPreload());
    }

    const bool isNojailApp = SAMConf::getInstance().isNoJailApp(runningApp->getAppId());
    const AppType appType = runningApp->getLaunchPoint()->getAppDesc()->getAppType();
    string path = runningApp->getLaunchPoint()->getAppDesc()->getAbsMain();
    if (path.find("file://", 0) != string::npos)
        path = path.substr(7);

    switch (appType) {
    case AppType::AppType_Native_AppShell:
        runningApp->getLinuxProcess().setCommand(SAMConf::getInstance().getAppShellRunnerPath());
        runningApp->getLinuxProcess().addArgument("--appid", runningApp->getAppId());
        runningApp->getLinuxProcess().addArgument("--folder", runningApp->getLaunchPoint()->getAppDesc()->getFolderPath());
        runningApp->getLinuxProcess().addArgument("--params", params.stringify());
        Logger::info(getClassName(), __FUNCTION__, runningApp->getAppId(), "launch with appshell_runner");
        break;
    case AppType::AppType_Native_BrowserShell:
        runningApp->getLinuxProcess().setCommand(SAMConf::getInstance().getBrowserShellRunnerPath());
        runningApp->getLinuxProcess().addArgument("--appid", runningApp->getAppId());
        runningApp->getLinuxProcess().addArgument("--apppath", runningApp->getLaunchPoint()->getAppDesc()->getAbsMain());
        runningApp->getLinuxProcess().addArgument("--params", params.stringify());
        Logger::info(getClassName(), __FUNCTION__, runningApp->getAppId(), "launch with browsershell_runner");
        break;
    case AppType::AppType_Native_Qml:
        runningApp->getLinuxProcess().setCommand(SAMConf::getInstance().getQmlRunnerPath());
        runningApp->getLinuxProcess().addArgument("--appid", runningApp->getAppId());
        runningApp->getLinuxProcess().addArgument(params.stringify());
        Logger::info(getClassName(), __FUNCTION__, runningApp->getAppId(), "launch with qml_runner");
        break;

    case AppType::AppType_Native_Pdk: {
        const string& folder = runningApp->getLaunchPoint()->getAppDesc()->getFolderPath();
        string main;
        if (!getPdkMain(folder, path, main)) {
            Logger::error(getClassName(), __FUNCTION__, runningApp->getAppId(), "Refusing a PDK main outside the app folder");
            RunningAppList::getInstance().removeByObject(runningApp);
            lunaTask->setErrCodeAndText(ErrCode_LAUNCH, "Invalid main");
            lunaTask->error(lunaTask);
            return;
        }
        runningApp->getLinuxProcess().setWorkingDirectory(folder);
        runningApp->getLinuxProcess().setCommand(SAMConf::getInstance().getPdkRunnerPath());
        runningApp->getLinuxProcess().addArgument(folder);
        runningApp->getLinuxProcess().addArgument(main);
        runningApp->getLinuxProcess().addArgument(params.stringify());
        Logger::info(getClassName(), __FUNCTION__, runningApp->getAppId(), "launch with pdk runner");
        break;
    }

    default: // Native Apps
        if (SAMConf::getInstance().isJailerDisabled() || isNojailApp) {
            runningApp->getLinuxProcess().setWorkingDirectory(runningApp->getLaunchPoint()->getAppDesc()->getFolderPath());
            runningApp->getLinuxProcess().setCommand(path);
            runningApp->getLinuxProcess().addArgument(params.stringify());
            Logger::info(getClassName(), __FUNCTION__, runningApp->getAppId(), "launch with root");
        } else {
            const char* jailerType = "";
            if (AppLocation::AppLocation_Devmode == runningApp->getLaunchPoint()->getAppDesc()->getAppLocation()) {
                jailerType = "native_devmode";
            } else {
                switch (appType) {
                case AppType::AppType_Native: {
                    jailerType = "native";
                    break;
                }
                case AppType::AppType_Native_Builtin: {
                    jailerType = "native_builtin";
                    break;
                }
                case AppType::AppType_Native_Mvpd: {
                    jailerType = "native_mvpd";
                    break;
                }
                default:
                    jailerType = "default";
                    break;
                }
            }

            runningApp->getLinuxProcess().setCommand(SAMConf::getInstance().getJailerPath());
            runningApp->getLinuxProcess().addArgument("-t", jailerType);
            runningApp->getLinuxProcess().addArgument("-i", runningApp->getAppId());
            runningApp->getLinuxProcess().addArgument("-p", runningApp->getLaunchPoint()->getAppDesc()->getFolderPath());
            runningApp->getLinuxProcess().addArgument(path);
            runningApp->getLinuxProcess().addArgument(params.stringify());
            Logger::info(getClassName(), __FUNCTION__, runningApp->getAppId(), "launch with jail");
        }
    }

    runningApp->getLinuxProcess().addEnv(m_environments);
    runningApp->getLinuxProcess().addEnv("INSTANCE_ID", runningApp->getInstanceId());
    runningApp->getLinuxProcess().addEnv("LAUNCHPOINT_ID", runningApp->getLaunchPointId());
    runningApp->getLinuxProcess().addEnv("APP_ID", runningApp->getAppId());
    runningApp->getLinuxProcess().addEnv("DISPLAY_ID", std::to_string(runningApp->getDisplayId()));
    runningApp->getLinuxProcess().addEnv("LS2_NAME", Logger::format("%s-%d", runningApp->getAppId().c_str(), s_instanceCounter));
    // The webos waylandinputcontext plugin registers under both "wayland" and
    // "wayland-webos", but since Qt 6.10 only the latter reaches it: Qt
    // intercepts the literal "wayland" itself and builds a context only when the
    // compositor advertises text_input, which LSM does not. Asking for "wayland"
    // therefore leaves an app with no input context and no virtual keyboard.
    runningApp->getLinuxProcess().addEnv("QT_IM_MODULE", "wayland-webos");
    runningApp->getLinuxProcess().addEnv("QT_WAYLAND_SHELL_INTEGRATION", "webos");

    if (AppType::AppType_Native_Qml == type || AppType::AppType_Native == type) {
        if (runningApp->getLaunchPoint()->getAppDesc()->useLuneOSStyle())
            runningApp->getLinuxProcess().addEnv("QT_QUICK_CONTROLS_STYLE", "QtQuick.Controls.LuneOS");
    }

    if (AppType::AppType_Native == type) {
        Logger::info(getClassName(), __FUNCTION__, runningApp->getAppId(), "Adding LuneOS environment");
        runningApp->getLinuxProcess().addEnv("QT_QPA_PLATFORM", "wayland-egl");
    }

    runningApp->setLS2Name(Logger::format("%s-%d", runningApp->getAppId().c_str(), s_instanceCounter));
    string logPath;
    if (!getLogPath(runningApp->getAppId(), RuntimeInfo::getInstance().getUser(), s_instanceCounter++, logPath)) {
        Logger::error(getClassName(), __FUNCTION__, runningApp->getAppId(), "Refusing an unsafe app id");
        RunningAppList::getInstance().removeByObject(runningApp);
        lunaTask->setErrCodeAndText(ErrCode_LAUNCH, "Invalid app id");
        lunaTask->error(lunaTask);
        return;
    }
    runningApp->getLinuxProcess().openStdFile(logPath);

    runningApp->setLifeStatus(LifeStatus::LifeStatus_LAUNCHING);

    if (!runningApp->getLinuxProcess().run()) {
        RunningAppList::getInstance().removeByObject(runningApp);
        lunaTask->setErrCodeAndText(ErrCode_LAUNCH, "Failed to launch process");
        lunaTask->error(lunaTask);
        return;
    }

    // Its status was set before it had a process. A hidden app may never change it again.
    runningApp->updateOomScoreAdj();
    g_child_watch_add(runningApp->getLinuxProcess().getPid(), onKillChildProcess, nullptr);
    runningApp->getLinuxProcess().track();

    addItem(runningApp->getInstanceId(), runningApp->getLaunchPointId(), runningApp->getProcessId(), runningApp->getDisplayId());
    Logger::info(getClassName(), __FUNCTION__, runningApp->getAppId(), Logger::format("Launch Time: %lld ms", runningApp->getTimeStamp()));
    lunaTask->success(lunaTask);

    // This is just guessing of app status. We need to find better way
    if (runningApp->isFirstLaunch() && runningApp->isLaunchedHidden()) {
        runningApp->setLifeStatus(LifeStatus::LifeStatus_BACKGROUND);
    }
}

void NativeContainer::pause(RunningAppPtr runningApp, LunaTaskPtr lunaTask)
{
    close(std::move(runningApp), std::move(lunaTask));
}

void NativeContainer::close(RunningAppPtr runningApp, LunaTaskPtr lunaTask)
{
    runningApp->setLifeStatus(LifeStatus::LifeStatus_CLOSING);
    if (!runningApp->getLinuxProcess().term()) {
        kill(runningApp);
        lunaTask->success(lunaTask);
        return;
    }
    runningApp->setToken(runningApp->getProcessId());
    lunaTask->setToken(runningApp->getProcessId());

    if (!runningApp->getLinuxProcess().isTracked()) {
        NativeContainer::onKillChildProcess(runningApp->getProcessId(), 0, NULL);
        lunaTask->success(lunaTask);
    }
}

void NativeContainer::kill(RunningAppPtr runningApp)
{
    runningApp->setLifeStatus(LifeStatus::LifeStatus_CLOSING);
    if (!runningApp->getLinuxProcess().kill()) {
        RunningAppList::getInstance().removeByObject(runningApp);
    }
    runningApp->setToken(runningApp->getProcessId());
}

void NativeContainer::removeItem(GPid pid)
{
    const ssize_t size = getInstance().m_nativeRunninApps.arraySize();
    for (ssize_t i = 0; i < size; ++i) {
        if (m_nativeRunninApps[i]["processId"].asNumber<int>() == pid) {
            m_nativeRunninApps.remove(i);
            RuntimeInfo::getInstance().setValue(KEY_NATIVE_RUNNING_APPS, m_nativeRunninApps);
            break;
        }
    }
}

void NativeContainer::addItem(const string& instanceId, const string& launchPointId, const int processId, const int displayId)
{
    JValue item = pbnjson::Object();
    item.put("instanceId", instanceId);
    item.put("launchPointId", launchPointId);
    item.put("processId", processId);
    item.put("displayId", displayId);
    m_nativeRunninApps.append(item);
    RuntimeInfo::getInstance().setValue(KEY_NATIVE_RUNNING_APPS, m_nativeRunninApps);
}

