// Copyright (c) 2026 LG Electronics, Inc.
//
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include "TempTree.h"
#include "base/AppDescription.h"
#include "base/LaunchPoint.h"

// A launch point's JSON (listLaunchPoints, launchPointChanges) starts as its
// app's appinfo, then takes the launch point's own fields. Removability and
// systemApp have to be the launch point's: a bookmark a browser put on the
// launcher with addLaunchPoint is removable even when the browser is a
// system app, and removeLaunchPoint allows it - but the JSON said otherwise.
class LaunchPointJsonTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        // Keep SAMConf's read-write config inside the temp tree.
        m_previousHome = getenv("HOME") ? getenv("HOME") : "";
        setenv("HOME", m_tree.root().c_str(), 1);
    }

    void TearDown() override
    {
        if (m_previousHome.empty())
            unsetenv("HOME");
        else
            setenv("HOME", m_previousHome.c_str(), 1);
    }

    AppDescriptionPtr scanApp(const string& appId, AppLocation location)
    {
        m_tree.write(appId + "/appinfo.json",
            R"({"id":")" + appId + R"(","title":"Browser","main":"index.html","icon":"icon.png","type":"web","version":"1.0.0"})");
        AppDescriptionPtr appDesc = std::make_shared<AppDescription>(appId);
        appDesc->scan(m_tree.path(appId), location);
        return appDesc;
    }

    static JValue toJson(const LaunchPoint& launchPoint)
    {
        JValue json = pbnjson::Object();
        launchPoint.toJson(json);
        return json;
    }

    TempTree m_tree;
    string m_previousHome;
};

TEST_F(LaunchPointJsonTest, ASystemAppsBookmarkIsRemovableAndNoSystemApp)
{
    const AppDescriptionPtr browser = scanApp("com.webos.app.browser", AppLocation::AppLocation_System_ReadOnly);
    ASSERT_TRUE(browser->isScanned());
    ASSERT_FALSE(browser->isRemovable()) << "the fixture is meant to be a system app";

    LaunchPoint bookmark(browser, "com.webos.app.browser_1");
    bookmark.setType(LaunchPointType::LaunchPoint_BOOKMARK);
    JValue database = pbnjson::Object();
    database.put("title", "A page");
    database.put("params", pbnjson::Object());
    bookmark.setDatabase(database);

    const JValue json = toJson(bookmark);
    EXPECT_TRUE(json["removable"].asBool());
    EXPECT_FALSE(json["systemApp"].asBool());
    EXPECT_EQ(bookmark.isRemovable(), json["removable"].asBool()) << "what removeLaunchPoint enforces";
    EXPECT_EQ("A page", json["title"].asString());
    EXPECT_EQ("bookmark", json["lptype"].asString());
}

TEST_F(LaunchPointJsonTest, ASystemAppsOwnLaunchPointStaysAsItWas)
{
    const AppDescriptionPtr browser = scanApp("com.webos.app.browser", AppLocation::AppLocation_System_ReadOnly);
    ASSERT_TRUE(browser->isScanned());

    LaunchPoint own(browser, "com.webos.app.browser_default");
    own.setType(LaunchPointType::LaunchPoint_DEFAULT);

    const JValue json = toJson(own);
    EXPECT_FALSE(json["removable"].asBool());
    EXPECT_TRUE(json["systemApp"].asBool());
}

TEST_F(LaunchPointJsonTest, AnInstalledAppsLaunchPointIsRemovable)
{
    const AppDescriptionPtr app = scanApp("com.example.app", AppLocation::AppLocation_AppStore_Internal);
    ASSERT_TRUE(app->isScanned());

    LaunchPoint own(app, "com.example.app_default");
    own.setType(LaunchPointType::LaunchPoint_DEFAULT);

    const JValue json = toJson(own);
    EXPECT_TRUE(json["removable"].asBool());
    EXPECT_FALSE(json["systemApp"].asBool());
}
