// Copyright (c) 2026 Herman van Hazendonk <github.com@herrie.org>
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
#include <gtest/gtest.h>

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <pbnjson.hpp>

#include "SchemaDir.h"
#include "util/LegacyAppinfo.h"

using namespace std;
using namespace pbnjson;

namespace {

JValue parse(const string& text)
{
    return JDomParser::fromString(text);
}

JValue schemaDoc()
{
    return JDomParser::fromFile(samSchemaFile("ApplicationDescription.schema").c_str());
}

JSchema schema()
{
    return JSchema::fromFile(samSchemaFile("ApplicationDescription.schema").c_str());
}

bool validates(JValue appinfo)
{
    return JDomParser::fromString(appinfo.stringify(), schema()).isValid();
}

// An app folder in a fresh temporary directory, with or without icon.png.
class AppFolder {
public:
    explicit AppFolder(bool withIcon)
    {
        char templ[] = "/tmp/sam-legacy-XXXXXX";
        const char* dir = mkdtemp(templ);
        m_path = dir ? dir : "";
        if (withIcon && !m_path.empty()) {
            FILE* f = fopen((m_path + "/icon.png").c_str(), "w");
            if (f)
                fclose(f);
        }
    }
    ~AppFolder()
    {
        if (m_path.empty())
            return;
        unlink((m_path + "/icon.png").c_str());
        rmdir(m_path.c_str());
    }
    const string& path() const { return m_path; }

private:
    string m_path;
};

} // namespace

// What the catalogue's apps actually ship (Evernote, Stocks, PowFish, Notes).
TEST(LegacyAppinfoTest, CoercesTheTypesTheOldSystemManagerAccepted)
{
    JValue appinfo = parse(R"({"id":"com.example.old","title":"Old","main":"index.html","icon":"icon.png",
        "type":"web","version":"1.0.0","removable":"true","visible":"FALSE","requiredMemory":"25"})");
    ASSERT_FALSE(validates(appinfo));

    const vector<string> fixed = LegacyAppinfo::normalize(appinfo, schemaDoc(), "");
    EXPECT_EQ(3u, fixed.size());
    EXPECT_TRUE(appinfo["removable"].isBoolean());
    EXPECT_TRUE(appinfo["removable"].asBool());
    EXPECT_TRUE(appinfo["visible"].isBoolean());
    EXPECT_FALSE(appinfo["visible"].asBool());
    EXPECT_TRUE(appinfo["requiredMemory"].isNumber());
    EXPECT_EQ(25, appinfo["requiredMemory"].asNumber<int32_t>());
    EXPECT_TRUE(validates(appinfo));
}

TEST(LegacyAppinfoTest, LeavesWhatItCannotReadAlone)
{
    JValue appinfo = parse(R"({"id":"com.example.old","removable":"yes","visible":" true",
        "requiredMemory":"25MB","transparent":"","version":"1.0","title":"true"})");
    const string before = appinfo.stringify();
    EXPECT_TRUE(LegacyAppinfo::normalize(appinfo, schemaDoc(), "").empty());
    EXPECT_EQ(before, appinfo.stringify());

    for (const char* bad : { "1e999", "--1", "1.2.3", "0x10", "inf", "nan" }) {
        JValue a = parse(string(R"({"requiredMemory":")") + bad + "\"}");
        EXPECT_TRUE(LegacyAppinfo::normalize(a, schemaDoc(), "").empty()) << bad;
        EXPECT_TRUE(a["requiredMemory"].isString()) << bad;
    }
}

TEST(LegacyAppinfoTest, OnlyKeysTheSchemaTypesAreTouched)
{
    JValue appinfo = parse(R"({"somethingElse":"true","noSuchKey":"25"})");
    EXPECT_TRUE(LegacyAppinfo::normalize(appinfo, schemaDoc(), "").empty());
    EXPECT_TRUE(appinfo["somethingElse"].isString());

    JValue none = parse(R"({"removable":"true"})");
    EXPECT_TRUE(LegacyAppinfo::normalize(none, JValue(), "").empty());
    EXPECT_TRUE(none["removable"].isString());
}

TEST(LegacyAppinfoTest, IntegersAreWholeNumbersOnly)
{
    const JValue doc = parse(R"({"properties":{"count":{"type":"integer"}}})");
    JValue whole = parse(R"({"count":"-42"})");
    EXPECT_EQ(1u, LegacyAppinfo::normalize(whole, doc, "").size());
    EXPECT_EQ(-42, whole["count"].asNumber<int64_t>());

    for (const char* bad : { "4.2", "1e3", "99999999999999999999" }) {
        JValue a = parse(string(R"({"count":")") + bad + "\"}");
        EXPECT_TRUE(LegacyAppinfo::normalize(a, doc, "").empty()) << bad;
    }
}

// fastUpload's "keywords": "upload": one string where the schema asks for a list.
TEST(LegacyAppinfoTest, ALoneStringIsAListOfOne)
{
    JValue appinfo = parse(R"({"id":"com.example.old","title":"Old","main":"index.html","icon":"icon.png",
        "type":"web","version":"1.0.0","keywords":"upload"})");
    ASSERT_FALSE(validates(appinfo));

    EXPECT_EQ(vector<string>{ "keywords" }, LegacyAppinfo::normalize(appinfo, schemaDoc(), ""));
    ASSERT_TRUE(appinfo["keywords"].isArray());
    ASSERT_EQ(1, appinfo["keywords"].arraySize());
    EXPECT_EQ("upload", appinfo["keywords"][0].asString());
    EXPECT_TRUE(validates(appinfo));

    // a list is left as it is, and only a list of strings takes one
    JValue list = parse(R"({"keywords":["a","b"]})");
    EXPECT_TRUE(LegacyAppinfo::normalize(list, schemaDoc(), "").empty());
    const JValue doc = parse(R"({"properties":{"counts":{"type":"array","items":{"type":"integer"}},
        "any":{"type":"array"}}})");
    JValue other = parse(R"({"counts":"3","any":"x"})");
    EXPECT_TRUE(LegacyAppinfo::normalize(other, doc, "").empty());
    EXPECT_TRUE(other["counts"].isString());
    EXPECT_TRUE(other["any"].isString());
}

// webOS defaulted the icon to icon.png in the app folder (Spaz, Newsroom, Snes9x).
TEST(LegacyAppinfoTest, AMissingIconIsTheFoldersIconPng)
{
    AppFolder with(true), without(false);
    ASSERT_FALSE(with.path().empty());
    ASSERT_FALSE(without.path().empty());

    JValue appinfo = parse(R"({"id":"com.example.old","title":"Old","main":"index.html","type":"web","version":"1.0.0"})");
    ASSERT_FALSE(validates(appinfo));
    JValue noIcon = appinfo.duplicate();

    EXPECT_EQ(vector<string>{ "icon" }, LegacyAppinfo::normalize(appinfo, schemaDoc(), with.path()));
    EXPECT_EQ("icon.png", appinfo["icon"].asString());
    EXPECT_TRUE(validates(appinfo));

    EXPECT_TRUE(LegacyAppinfo::normalize(noIcon, schemaDoc(), without.path()).empty());
    EXPECT_FALSE(noIcon.hasKey("icon"));

    JValue ownIcon = parse(R"({"icon":"images/mine.png"})");
    EXPECT_TRUE(LegacyAppinfo::normalize(ownIcon, schemaDoc(), with.path()).empty());
    EXPECT_EQ("images/mine.png", ownIcon["icon"].asString());
}

TEST(LegacyAppinfoTest, NotAnObjectIsNotTouched)
{
    JValue array = parse("[1,2]");
    EXPECT_TRUE(LegacyAppinfo::normalize(array, schemaDoc(), "/").empty());
    JValue null;
    EXPECT_TRUE(LegacyAppinfo::normalize(null, schemaDoc(), "/").empty());
}

TEST(LegacyAppinfoTest, ReadsAFlagAsTheOldSystemManagerDid)
{
    bool flag = false;
    EXPECT_TRUE(LegacyAppinfo::readFlag(JValue(true), flag));
    EXPECT_TRUE(flag);
    EXPECT_TRUE(LegacyAppinfo::readFlag(JValue(false), flag));
    EXPECT_FALSE(flag);
    EXPECT_TRUE(LegacyAppinfo::readFlag(JValue("true"), flag));
    EXPECT_TRUE(flag);
    EXPECT_TRUE(LegacyAppinfo::readFlag(JValue("FALSE"), flag));
    EXPECT_FALSE(flag);
    EXPECT_TRUE(LegacyAppinfo::readFlag(JValue("True"), flag));
    EXPECT_TRUE(flag);

    // anything else is not a flag, and the value is left as it was
    for (JValue v : {JValue("yes"), JValue(" true"), JValue(""), JValue(1), JValue(), Object()}) {
        flag = true;
        EXPECT_FALSE(LegacyAppinfo::readFlag(v, flag)) << v.stringify();
        EXPECT_TRUE(flag) << v.stringify();
    }
}
