// Copyright (c) 2026 LG Electronics, Inc.
//
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include "bus/client/Tweaks.h"

// The unified-settings tweak decides whether the launcher shows the one unified
// Settings app or the separate per-category apps. The decision is the pure pair
// Tweaks::isSettingsFamily() / Tweaks::isVisibleFor(); these tests pin it so the
// launcher behaviour cannot drift without a test failing.
class TweaksTest : public ::testing::Test {
protected:
    // A concrete category id and a near-miss that must NOT be taken for one.
    const string unified = "org.webosports.app.settings";
    const string wifi = "org.webosports.app.settings.network.wifi";
    const string phone = "org.webosports.app.settings.phone";
    const string lookalike = "org.webosports.app.settingsfoo";
    const string other = "com.palm.app.email";
};

TEST_F(TweaksTest, RecognisesTheSettingsFamily)
{
    EXPECT_TRUE(Tweaks::isSettingsFamily(unified));
    EXPECT_TRUE(Tweaks::isSettingsFamily(wifi));
    EXPECT_TRUE(Tweaks::isSettingsFamily(phone));
}

TEST_F(TweaksTest, LeavesOtherAppsOutOfTheFamily)
{
    EXPECT_FALSE(Tweaks::isSettingsFamily(other));
    // The trailing dot in the prefix keeps a longer id that merely starts with
    // "org.webosports.app.settings" (no dot) from being mistaken for a category.
    EXPECT_FALSE(Tweaks::isSettingsFamily(lookalike));
    EXPECT_FALSE(Tweaks::isSettingsFamily(""));
}

TEST_F(TweaksTest, UnifiedShowsOnlyWhenTheTweakIsOn)
{
    EXPECT_TRUE(Tweaks::isVisibleFor(unified, true));
    EXPECT_FALSE(Tweaks::isVisibleFor(unified, false));
}

TEST_F(TweaksTest, CategoriesShowOnlyWhenTheTweakIsOff)
{
    EXPECT_TRUE(Tweaks::isVisibleFor(wifi, false));
    EXPECT_TRUE(Tweaks::isVisibleFor(phone, false));
    EXPECT_FALSE(Tweaks::isVisibleFor(wifi, true));
    EXPECT_FALSE(Tweaks::isVisibleFor(phone, true));
}

TEST_F(TweaksTest, UnifiedAndCategoriesAreNeverShownTogether)
{
    // Whatever the tweak, exactly one side of the Settings family is visible.
    EXPECT_NE(Tweaks::isVisibleFor(unified, true), Tweaks::isVisibleFor(wifi, true));
    EXPECT_NE(Tweaks::isVisibleFor(unified, false), Tweaks::isVisibleFor(wifi, false));
}

TEST_F(TweaksTest, OtherAppsAreNeverHiddenByTheTweak)
{
    EXPECT_TRUE(Tweaks::isVisibleFor(other, true));
    EXPECT_TRUE(Tweaks::isVisibleFor(other, false));
    EXPECT_TRUE(Tweaks::isVisibleFor(lookalike, true));
    EXPECT_TRUE(Tweaks::isVisibleFor(lookalike, false));
}
