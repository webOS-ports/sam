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
#include "LegacyAppinfo.h"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>

#include "File.h"

using namespace std;
using namespace pbnjson;

namespace {

string lower(const string& s)
{
    string out(s);
    for (auto& c : out)
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return out;
}

// A whole decimal number with nothing around it.
bool wellFormed(const string& s, bool integer)
{
    if (s.empty())
        return false;
    for (char c : s) {
        bool digit = (c >= '0' && c <= '9');
        bool sign = (c == '-' || c == '+');
        bool frac = (c == '.' || c == 'e' || c == 'E');
        if (!digit && !sign && !(frac && !integer))
            return false;
    }
    return true;
}

bool parseInteger(const string& s, long long& out)
{
    if (!wellFormed(s, true))
        return false;
    errno = 0;
    char* end = nullptr;
    long long v = strtoll(s.c_str(), &end, 10);
    if (errno != 0 || end == nullptr || *end != '\0')
        return false;
    out = v;
    return true;
}

bool parseNumber(const string& s, double& out)
{
    if (!wellFormed(s, false))
        return false;
    errno = 0;
    char* end = nullptr;
    double v = strtod(s.c_str(), &end);
    if (errno != 0 || end == nullptr || *end != '\0' || !std::isfinite(v))
        return false;
    out = v;
    return true;
}

} // namespace

namespace LegacyAppinfo {

vector<string> normalize(JValue& appinfo, const JValue& schemaDoc, const string& folderPath)
{
    vector<string> changed;
    if (!appinfo.isObject())
        return changed;

    JValue props = schemaDoc.isObject() ? schemaDoc["properties"] : JValue();
    if (props.isObject()) {
        // collect first: appinfo is not changed while its children are walked
        vector<pair<string, JValue>> fixes;
        for (JValue::KeyValue kv : appinfo.children()) {
            const string key = kv.first.asString();
            if (!kv.second.isString() || !props.hasKey(key) || !props[key].isObject())
                continue;
            const JValue type = props[key]["type"];
            if (!type.isString())
                continue;
            const string t = type.asString();
            const string v = kv.second.asString();
            if (t == "boolean") {
                const string l = lower(v);
                if (l == "true" || l == "false")
                    fixes.emplace_back(key, JValue(l == "true"));
            } else if (t == "integer") {
                long long i = 0;
                if (parseInteger(v, i))
                    fixes.emplace_back(key, JValue(static_cast<int64_t>(i)));
            } else if (t == "number") {
                double d = 0;
                if (parseNumber(v, d))
                    fixes.emplace_back(key, JValue(d));
            } else if (t == "array") {
                // "keywords": "upload" (fastUpload): one item, where the
                // schema asks for a list of strings
                const JValue items = props[key]["items"];
                if (items.isObject() && items["type"].isString() && items["type"].asString() == "string") {
                    JValue one = Array();
                    one.append(JValue(v));
                    fixes.emplace_back(key, one);
                }
            }
        }
        for (auto& fix : fixes) {
            appinfo.put(fix.first, fix.second);
            changed.push_back(fix.first);
        }
    }

    if (!appinfo.hasKey("icon") && !folderPath.empty() && File::isFile(folderPath + "/icon.png")) {
        appinfo.put("icon", "icon.png");
        changed.push_back("icon");
    }
    return changed;
}

bool readFlag(const JValue& value, bool& flag)
{
    if (value.isBoolean())
        return value.asBool(flag) == CONV_OK;
    if (!value.isString())
        return false;
    const string l = lower(value.asString());
    if (l != "true" && l != "false")
        return false;
    flag = (l == "true");
    return true;
}

} // namespace LegacyAppinfo
