// Copyright (c) 2026 LG Electronics, Inc.
//
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <memory>
#include <sys/wait.h>

#include "TempTree.h"
#include "base/AppDescription.h"
#include "base/LaunchPoint.h"
#include "base/RunningApp.h"
#include "conf/SAMConf.h"
#include "util/File.h"
#include "util/NativeProcess.h"

// Background apps have to go before the one on the screen, and system services
// (0 and below) after both.
TEST(OomScoreAdj, BackgroundGoesBeforeForeground)
{
    const int foreground = RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_FOREGROUND, "card", false);
    const int background = RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_BACKGROUND, "card", false);
    EXPECT_GE(foreground, 0);
    EXPECT_GT(background, foreground);
    EXPECT_EQ(background, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_PAUSED, "card", false));
    EXPECT_EQ(foreground, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_LAUNCHING, "", false));
}

// The launcher and the system UI are web apps, and Chromium starts every
// renderer with 300. Left as they are they would go before any app.
TEST(OomScoreAdj, SystemUiIsSparedLikeAService)
{
    const int foreground = RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_FOREGROUND, "card", false);
    for (auto status : { LifeStatus::LifeStatus_LAUNCHING, LifeStatus::LifeStatus_FOREGROUND, LifeStatus::LifeStatus_BACKGROUND }) {
        EXPECT_EQ(-500, RunningApp::getOomScoreAdj(status, "system_ui", false));
        EXPECT_LT(RunningApp::getOomScoreAdj(status, "system_ui", false), foreground);
    }
}

// An app only gets to the foreground once it is shown. Launched while the
// display is off it stays "launching", and kept the foreground's score for as
// long as it ran.
TEST(OomScoreAdj, AnAppThatIsNotShownAfterItsLaunchIsInTheBackground)
{
    const int foreground = RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_FOREGROUND, "card", false);
    const int background = RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_BACKGROUND, "card", false);
    for (auto status : { LifeStatus::LifeStatus_SPLASHED, LifeStatus::LifeStatus_LAUNCHING, LifeStatus::LifeStatus_RELAUNCHING }) {
        EXPECT_EQ(foreground, RunningApp::getOomScoreAdj(status, "card", false, false)) << RunningApp::toString(status);
        EXPECT_EQ(background, RunningApp::getOomScoreAdj(status, "card", false, true)) << RunningApp::toString(status);
    }
    // Once shown it is the one on the screen, however long that took.
    EXPECT_EQ(foreground, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_FOREGROUND, "card", false, true));
    // And what is spared like a service stays so.
    EXPECT_EQ(-500, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_LAUNCHING, "system_ui", false, true));
    EXPECT_EQ(-500, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_LAUNCHING, "card", true, true));
}

TEST(OomScoreAdj, AClosingAppIsLeftAlone)
{
    const int keep = RunningApp::OOM_ADJ_KEEP;
    EXPECT_EQ(keep, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_CLOSING, "card", false));
    EXPECT_EQ(keep, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_STOP, "card", false));
}

TEST(OomScoreAdj, AnAppThatHasToKeepRunningIsSparedLikeAService)
{
    for (auto status : { LifeStatus::LifeStatus_LAUNCHING, LifeStatus::LifeStatus_FOREGROUND, LifeStatus::LifeStatus_BACKGROUND })
        EXPECT_EQ(-500, RunningApp::getOomScoreAdj(status, "card", true));
}

// Web apps can share a renderer, which then gets what spares it most.
TEST(OomScoreAdj, OfTwoAppsInOneRendererTheMoreSparedDecides)
{
    const int keep = RunningApp::OOM_ADJ_KEEP;
    EXPECT_EQ(0, RunningApp::lowerOomScoreAdj(0, 200));
    EXPECT_EQ(0, RunningApp::lowerOomScoreAdj(200, 0));
    EXPECT_EQ(-500, RunningApp::lowerOomScoreAdj(200, -500));
    // An app that is closing has no say, in either place.
    EXPECT_EQ(200, RunningApp::lowerOomScoreAdj(keep, 200));
    EXPECT_EQ(200, RunningApp::lowerOomScoreAdj(200, keep));
    EXPECT_EQ(keep, RunningApp::lowerOomScoreAdj(keep, keep));
}

// SAM writes these as root, to a path it builds from what WAM said the pid is.
TEST(OomScoreAdjWriteTest, WritesTheScoreOfAProcess)
{
    const TempTree proc;
    proc.mkdirs("4321");

    EXPECT_TRUE(RunningApp::writeOomScoreAdj(proc.root(), "4321", 200));
    EXPECT_EQ("200", File::readFile(proc.path("4321/oom_score_adj")));
    EXPECT_TRUE(RunningApp::writeOomScoreAdj(proc.root(), "4321", -500));
    EXPECT_EQ("-500", File::readFile(proc.path("4321/oom_score_adj")));
}

TEST(OomScoreAdjWriteTest, RefusesWhatIsNoPid)
{
    const TempTree proc;
    proc.mkdirs("proc/0");
    proc.mkdirs("proc/self");
    proc.mkdirs("4321");

    for (const string pid : { "", "0", "00", "self", "12a", "-1", "../4321", "4321/../4321", " 4321" })
        EXPECT_FALSE(RunningApp::writeOomScoreAdj(proc.path("proc"), pid, 200)) << pid;
    EXPECT_FALSE(File::isFile(proc.path("proc/0/oom_score_adj")));
    EXPECT_FALSE(File::isFile(proc.path("proc/self/oom_score_adj")));
    EXPECT_FALSE(File::isFile(proc.path("4321/oom_score_adj")));
}

TEST(OomScoreAdjWriteTest, FailsForAProcessThatIsGone)
{
    const TempTree proc;
    EXPECT_FALSE(RunningApp::writeOomScoreAdj(proc.root(), "4321", 200));
}

// updateOomScoreAdj() itself, on apps that get a score whatever their status
// is: a test cannot set a status, which is posted on the bus.
class RunningAppOomTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        // Keep SAMConf's read-write config inside the temp tree.
        m_previousHome = getenv("HOME") ? getenv("HOME") : "";
        setenv("HOME", m_tree.root().c_str(), 1);
        m_tree.mkdirs("proc/4321");
        RunningApp::setProcPath(m_tree.path("proc"));
    }

    void TearDown() override
    {
        RunningApp::setProcPath("/proc");
        if (m_previousHome.empty())
            unsetenv("HOME");
        else
            setenv("HOME", m_previousHome.c_str(), 1);
    }

    std::shared_ptr<RunningApp> makeApp(const string& appId, const string& type, const string& windowType)
    {
        m_tree.write(appId + "/appinfo.json",
            R"({"id":")" + appId + R"(","title":"App","main":"index.html","icon":"icon.png","type":")" + type +
            R"(","defaultWindowType":")" + windowType + R"(","version":"1.0.0"})");
        const AppDescriptionPtr appDesc = std::make_shared<AppDescription>(appId);
        appDesc->scan(m_tree.path(appId), AppLocation::AppLocation_System_ReadOnly);
        EXPECT_TRUE(appDesc->isScanned());
        return std::make_shared<RunningApp>(std::make_shared<LaunchPoint>(appDesc, appId + "_default"));
    }

    string score() const
    {
        return File::readFile(m_tree.path("proc/4321/oom_score_adj"));
    }

    TempTree m_tree;
    string m_previousHome;
};

TEST_F(RunningAppOomTest, ASystemUiWebAppsRendererIsSparedOnceItHasAPid)
{
    const auto app = makeApp("com.example.systemui", "web", "system_ui");

    // WAM first reports "0".
    app->setWebprocid("0");
    EXPECT_EQ("", score());
    EXPECT_FALSE(File::isFile(m_tree.path("proc/0/oom_score_adj")));

    app->setWebprocid("4321");
    EXPECT_EQ("-500", score());
}

TEST_F(RunningAppOomTest, TheSamePidAgainIsNotWrittenAgain)
{
    const auto app = makeApp("com.example.systemui", "web", "system_ui");
    app->setWebprocid("4321");
    ASSERT_EQ("-500", score());

    ASSERT_EQ(0, unlink(m_tree.path("proc/4321/oom_score_adj").c_str()));
    app->setWebprocid("4321");
    EXPECT_FALSE(File::isFile(m_tree.path("proc/4321/oom_score_adj")));
}

TEST_F(RunningAppOomTest, AWebAppsOwnPidIsWebAppMgrAndIsLeftAlone)
{
    const auto app = makeApp("com.example.systemui", "web", "system_ui");
    app->setProcessId(4321);
    app->updateOomScoreAdj();
    EXPECT_FALSE(File::isFile(m_tree.path("proc/4321/oom_score_adj")));
}

TEST_F(RunningAppOomTest, ASystemUiNativeAppIsSparedToo)
{
    const auto app = makeApp("com.example.nativeui", "native", "system_ui");

    app->updateOomScoreAdj();
    EXPECT_EQ("", score()) << "it has no process yet";

    app->setProcessId(4321);
    app->updateOomScoreAdj();
    EXPECT_EQ("-500", score());
}

// It is logged and that is all: an app may go at any time.
TEST_F(RunningAppOomTest, ARendererThatIsGoneChangesNothing)
{
    const auto app = makeApp("com.example.systemui", "web", "system_ui");
    app->setWebprocid("9999");
    EXPECT_EQ("9999", app->getWebprocessid());
    EXPECT_FALSE(File::isDirectory(m_tree.path("proc/9999")));
    EXPECT_EQ("", score());
}

TEST_F(RunningAppOomTest, AnAppThatDoesNotRunIsLeftAlone)
{
    const auto app = makeApp("com.example.card", "web", "card");
    app->setWebprocid("4321");
    EXPECT_FALSE(File::isFile(m_tree.path("proc/4321/oom_score_adj")));
}

// Which apps LunaAppManager keeps running, read the way it reads them.
TEST(KeptRunningTest, ReadsTheKeepAliveApplications)
{
    const TempTree tree;
    const string conf = tree.write("luna.conf",
        "[LaunchAtBoot]\nApplications=com.example.boot\n\n"
        "[KeepAlive]\nApplications=org.webosports.app.phone;com.example.pinned\n\n"
        "[KeepAliveUntilMemPressure]\nApplications=com.example.browser\n");

    const set<string> apps = SAMConf::readKeptRunning({ conf });
    EXPECT_EQ((set<string>{ "com.example.pinned", "org.webosports.app.phone" }), apps);
}

TEST(KeptRunningTest, ALaterFilesListReplacesAnEarlierOnes)
{
    const TempTree tree;
    const string first = tree.write("luna.conf", "[KeepAlive]\nApplications=com.example.one;com.example.two\n");
    const string second = tree.write("luna-platform.conf", "[KeepAlive]\nApplications=com.example.three\n");

    EXPECT_EQ((set<string>{ "com.example.three" }), SAMConf::readKeptRunning({ first, second }));
}

TEST(KeptRunningTest, AFileWithoutTheListLeavesItAsItWas)
{
    const TempTree tree;
    const string first = tree.write("luna.conf", "[KeepAlive]\nApplications=com.example.one\n");
    const string other = tree.write("luna-platform.conf", "[General]\nDisplayWidth=320\n");
    const string broken = tree.write("broken.conf", "this is no key file\n");

    EXPECT_EQ((set<string>{ "com.example.one" }),
              SAMConf::readKeptRunning({ first, other, broken, tree.path("no-such.conf") }));
    EXPECT_TRUE(SAMConf::readKeptRunning({ tree.path("no-such.conf") }).empty());
    EXPECT_TRUE(SAMConf::readKeptRunning({}).empty());
}

// SAM runs with -1000 and a child inherits that: the app has to start with 0.
// Here it is the test that plays SAM, with a score of its own that is not 0.
// Without root a process cannot go below the score its session was given
// (200 in a systemd user session), so there this is skipped: run it on a device.
TEST(OomScoreAdjSpawnTest, ASpawnedAppStartsWithZeroWhateverItsParentHas)
{
    const string previous = File::readFile("/proc/self/oom_score_adj");
    ASSERT_FALSE(previous.empty());
    {
        std::ofstream own("/proc/self/oom_score_adj");
        own << 0 << std::flush;
        if (!own)
            GTEST_SKIP() << "may not lower its own oom_score_adj from " << previous;
    }
    {
        std::ofstream own("/proc/self/oom_score_adj");
        own << 100 << std::flush;
        ASSERT_TRUE(static_cast<bool>(own));
    }

    const TempTree tree;
    const string log = tree.path("score");
    NativeProcess process;
    process.setCommand("/bin/sh");
    process.addArgument("-c");
    process.addArgument("cat /proc/self/oom_score_adj");
    process.openStdFile(log);
    const bool ran = process.run();
    int status = 0;
    if (ran)
        waitpid(process.getPid(), &status, 0);

    std::ofstream restore("/proc/self/oom_score_adj");
    restore << previous << std::flush;

    ASSERT_TRUE(ran);
    EXPECT_EQ("0\n", File::readFile(log));
}
