// Copyright (c) 2026 LG Electronics, Inc.
//
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include "base/RunningApp.h"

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

TEST(OomScoreAdj, SystemUiIsLeftAlone)
{
    const int keep = RunningApp::OOM_ADJ_KEEP;
    EXPECT_EQ(keep, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_LAUNCHING, "system_ui", false));
    EXPECT_EQ(keep, RunningApp::getOomScoreAdj(LifeStatus::LifeStatus_BACKGROUND, "system_ui", false));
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
