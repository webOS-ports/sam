/* @@@LICENSE
 *
 * Copyright (c) 2020-2025 LG Electronics, Inc.
 *
 * Confidential computer software. Valid license from LG required for
 * possession, use or copying. Consistent with FAR 12.211 and 12.212,
 * Commercial Computer Software, Computer Software Documentation, and
 * Technical Data for Commercial Items are licensed to the U.S. Government
 * under vendor's standard commercial license.
 *
 * LICENSE@@@
 */

#include <fcntl.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "util/NativeProcess.h"

#include "util/SignalHandler.h"
#include "util/Logger.h"

const string NativeProcess::CLASS_NAME = "NativeProcess";

void NativeProcess::convertEnvToStr(const map<string, string>& src, vector<string>& dest)
{
    for (auto it = src.begin(); it != src.end(); ++it) {
        dest.push_back(it->first + "=" + it->second);
    }
}

void NativeProcess::prepareSpawn(gpointer user_data)
{
    // This function is called in child context.
    // SAM blocks the signals it reads through its signalfd, and a signal mask
    // survives exec - so without this every application SAM launches would
    // inherit SIGTERM blocked and could not be shut down by it.
    SignalHandler::resetForChild();

    // setpgid is needed to kill all processes which are created by application at once
    const int result = setpgid(getpid(), 0);
    if (result == -1) {
        Logger::error(CLASS_NAME, __FUNCTION__, strerror(errno));
    }

    // SAM runs with -1000, "never kill", and children inherit that. An app has
    // to be killable, or the kernel picks a system service instead.
    const int fd = ::open("/proc/self/oom_score_adj", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        if (write(fd, "0", 1) != 1) { /* it stays as it is */ }
        close(fd);
    }
}

NativeProcess::NativeProcess()
    : m_workingDirectory("/"),
      m_command(""),
      m_pid(-1),
      m_stdFd(-1),
      m_isTracked(false)
{

}

NativeProcess::~NativeProcess()
{

}

void NativeProcess::addArgument(const string& argument)
{
    m_arguments.push_back(argument);
}

void NativeProcess::addArgument(const string& option, const string& value)
{
    m_arguments.push_back(option);
    m_arguments.push_back(value);
}

void NativeProcess::addEnv(const map<string, string>& environments)
{
    for (auto it = environments.begin(); it != environments.end(); ++it) {
        m_environments[it->first] = it->second;
    }
}

void NativeProcess::addEnv(const string& variable, const string& value)
{
    m_environments[variable] = value;
}

void NativeProcess::openStdFile(const string& stdFile)
{
    closeStdFd();
    m_stdFile = stdFile;
    // SAM is root: never follow a symlink planted at the log name. O_CLOEXEC
    // keeps it out of other children; g_spawn dup2()s it onto the app's own
    // stdout and stderr, which clears the flag there.
    m_stdFd = ::open(stdFile.c_str(), O_CREAT | O_RDWR | O_TRUNC | O_NOFOLLOW | O_CLOEXEC | O_NOCTTY, 0644);
    if (m_stdFd < 0)
        Logger::warning(CLASS_NAME, __FUNCTION__, stdFile, "Failed to open the log file", strerror(errno));
}

void NativeProcess::closeStdFd()
{
    if (m_stdFd >= 0)
        close(m_stdFd);
    m_stdFd = -1;
}

bool NativeProcess::run()
{
    char* argv[MAX_ARGS] = { 0, };
    char* envp[MAX_ENVP] = { 0, };
    string params = "";
    unsigned int index = 0;

    GError* gerr = NULL;
    argv[0] = strdup(m_command.c_str());
    index = 1;
    for (auto it = m_arguments.begin(); it != m_arguments.end() && index < MAX_ARGS; ++it) {
        params += *it + " ";
        argv[index++] = strdup(it->c_str());
    }

    vector<string> finalEnvironments;
    convertEnvToStr(m_environments, finalEnvironments);
    index = 0;
    for (auto it = finalEnvironments.begin(); it != finalEnvironments.end() && index < MAX_ENVP; ++it) {
        envp[index++] = strdup(it->c_str());
    }

    Logger::info(CLASS_NAME, __FUNCTION__, m_command, params);
    const gboolean result = g_spawn_async_with_fds(
        m_workingDirectory.c_str(),
        argv,
        envp,
        G_SPAWN_DO_NOT_REAP_CHILD,
        prepareSpawn,
        this,
        &m_pid,
        -1,
        m_stdFd,
        m_stdFd,
        &gerr
    );
    // The child has its own copy now (or will never need it).
    closeStdFd();
    for (char* argument : argv)
        free(argument);
    for (char* variable : envp)
        free(variable);
    if (gerr) {
        Logger::error(CLASS_NAME, __FUNCTION__, gerr->message);
        g_error_free(gerr);
        gerr = NULL;
        return false;
    }
    if (!result || m_pid <= 0) {
        Logger::error(CLASS_NAME, __FUNCTION__, "Failed to folk child process");
        return false;
    }
    return true;
}

bool NativeProcess::term()
{
    if (m_pid <= 0) {
        Logger::error(CLASS_NAME, __FUNCTION__, "Process is not running");
        return false;
    }
    const int result = killpg(m_pid, SIGTERM);
    if (result == -1) {
        Logger::error(CLASS_NAME, __FUNCTION__, strerror(errno));
        return false;
    }
    return true;
}

bool NativeProcess::kill()
{
    if (m_pid <= 0) {
        Logger::error(CLASS_NAME, __FUNCTION__, "Process is not running");
        return false;
    }
    const int result = killpg(m_pid, SIGKILL);
    if (result == -1) {
        Logger::error(CLASS_NAME, __FUNCTION__, strerror(errno));
        return false;
    }
    return true;
}
