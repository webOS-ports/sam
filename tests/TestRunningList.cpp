// Copyright (c) 2026 LG Electronics, Inc.
//
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <pbnjson.hpp>

#include "base/RunningApp.h"
#include "bus/client/WAM.h"

using namespace pbnjson;

// WAM gives a renderer's pid as text, and "0" until the renderer runs.
TEST(RunningListTest, ZeroIsNoPid)
{
    EXPECT_TRUE(RunningApp::isPid("1"));
    EXPECT_TRUE(RunningApp::isPid("4321"));
    EXPECT_TRUE(RunningApp::isPid("010"));
    for (const string pid : { "", "0", "000", "-1", "12a", "a12", "1 ", "../1", "1/2" })
        EXPECT_FALSE(RunningApp::isPid(pid)) << pid;
}

// The "running" list is not sent while an app is on its way to another status.
// An app that was launched hidden never leaves LAUNCHING, so waiting for it
// kept the list from the memory manager for good.
TEST(RunningListTest, AnAppThatWasLaunchedAndHasItsProcessDoesNotHoldTheList)
{
    for (auto status : { LifeStatus::LifeStatus_LAUNCHING, LifeStatus::LifeStatus_RELAUNCHING }) {
        EXPECT_FALSE(RunningApp::holdsRunningList(status, 1234, "")) << "a native app";
        EXPECT_FALSE(RunningApp::holdsRunningList(status, -1, "4321")) << "a web app";
    }
}

TEST(RunningListTest, AnAppThatHasNoProcessYetHoldsTheList)
{
    for (auto status : { LifeStatus::LifeStatus_LAUNCHING, LifeStatus::LifeStatus_RELAUNCHING }) {
        EXPECT_TRUE(RunningApp::holdsRunningList(status, -1, ""));
        EXPECT_TRUE(RunningApp::holdsRunningList(status, 0, ""));
        EXPECT_TRUE(RunningApp::holdsRunningList(status, -1, "0")) << "WAM's pid of a renderer that is still starting";
    }
}

TEST(RunningListTest, OtherTransitionsHoldTheListWithAProcessToo)
{
    for (auto status : { LifeStatus::LifeStatus_PRELOADING, LifeStatus::LifeStatus_SPLASHING,
                         LifeStatus::LifeStatus_PAUSING, LifeStatus::LifeStatus_CLOSING }) {
        EXPECT_TRUE(RunningApp::holdsRunningList(status, 1234, "")) << RunningApp::toString(status);
        EXPECT_TRUE(RunningApp::holdsRunningList(status, -1, "4321")) << RunningApp::toString(status);
    }
}

TEST(RunningListTest, AnAppThatIsWhereItIsGoingDoesNotHoldTheList)
{
    for (auto status : { LifeStatus::LifeStatus_STOP, LifeStatus::LifeStatus_PRELOADED, LifeStatus::LifeStatus_FOREGROUND,
                         LifeStatus::LifeStatus_BACKGROUND, LifeStatus::LifeStatus_PAUSED }) {
        EXPECT_FALSE(RunningApp::holdsRunningList(status, -1, "")) << RunningApp::toString(status);
        EXPECT_FALSE(RunningApp::holdsRunningList(status, 1234, "")) << RunningApp::toString(status);
    }
}

// WAM lists a web app before its renderer runs and does not post the list
// again once it does, so SAM asks until no pid is missing.
TEST(WamRunningTest, AsksAgainWhileAPidIsMissing)
{
    const JValue missing = JDomParser::fromString(R"([
        {"id":"com.example.one","instanceId":"a0","webprocessid":"4321"},
        {"id":"com.example.two","instanceId":"b0","webprocessid":"0"}])");
    const JValue complete = JDomParser::fromString(R"([
        {"id":"com.example.one","instanceId":"a0","webprocessid":"4321"},
        {"id":"com.example.two","instanceId":"b0","webprocessid":"4322"}])");

    EXPECT_TRUE(WAM::hasMissingPid(missing));
    EXPECT_FALSE(WAM::hasMissingPid(complete));
    EXPECT_FALSE(WAM::hasMissingPid(pbnjson::Array()));
    EXPECT_FALSE(WAM::hasMissingPid(JDomParser::fromString(R"([{"id":"com.example.one"}])"))) << "nothing to wait for";
}

TEST(WamRunningTest, TakesAnAppsPidFromEitherSpellingOfItsInstanceId)
{
    string instanceId;
    string webprocessid;

    // An answer to listRunningApps ...
    EXPECT_TRUE(WAM::getRefreshedPid(JDomParser::fromString(R"({"id":"com.example.one","instanceId":"a0","webprocessid":"4321"})"),
                                     instanceId, webprocessid));
    EXPECT_EQ("a0", instanceId);
    EXPECT_EQ("4321", webprocessid);

    // ... and a post to its subscribers.
    EXPECT_TRUE(WAM::getRefreshedPid(JDomParser::fromString(R"({"id":"com.example.two","instanceid":"b0","webprocessid":"4322"})"),
                                     instanceId, webprocessid));
    EXPECT_EQ("b0", instanceId);
    EXPECT_EQ("4322", webprocessid);
}

TEST(WamRunningTest, AnAppWithoutAPidOrAnInstanceIdChangesNothing)
{
    for (const char* app : { R"({"id":"com.example.one","instanceId":"a0","webprocessid":"0"})",
                             R"({"id":"com.example.one","instanceId":"a0","webprocessid":""})",
                             R"({"id":"com.example.one","instanceId":"a0"})",
                             R"({"id":"com.example.one","instanceId":"a0","webprocessid":4321})",
                             R"({"id":"com.example.one","instanceId":"","webprocessid":"4321"})",
                             R"({"id":"com.example.one","webprocessid":"4321"})",
                             R"({})" }) {
        string instanceId = "untouched";
        string webprocessid = "untouched";
        EXPECT_FALSE(WAM::getRefreshedPid(JDomParser::fromString(app), instanceId, webprocessid)) << app;
        EXPECT_EQ("untouched", instanceId) << app;
        EXPECT_EQ("untouched", webprocessid) << app;
    }
}
