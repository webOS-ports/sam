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
#ifndef UTIL_LEGACYAPPINFO_H_
#define UTIL_LEGACYAPPINFO_H_

#include <string>
#include <vector>

#include <pbnjson.hpp>

/**
 * appinfo.json as webOS 1.x-3.x packages wrote it.
 *
 * The old system manager was loose about types, and the catalogue is full of
 * "removable": "true", "visible": "true" and "requiredMemory": "25", or of apps
 * with no "icon" at all (it defaulted to icon.png). SAM's schema refuses all of
 * these, so the app is never listed: 22 of the 500 most popular catalogue apps
 * on the Brax3.
 */
namespace LegacyAppinfo {

/**
 * Turn what the old system manager accepted into what the schema asks for, in
 * place:
 *  - a top-level string of "true" or "false" (any case), where the schema
 *    (schemaDoc, the schema file read as plain JSON) types that key boolean;
 *  - a top-level string holding a whole decimal number, where it types the key
 *    number or integer (integer: no fraction or exponent);
 *  - a top-level string where it types the key an array of strings: an
 *    array holding that one string ("keywords": "upload");
 *  - no "icon" while folderPath holds icon.png: "icon.png".
 * Nothing else is touched; the caller validates the result against the schema
 * as it would any appinfo.json.
 *
 * @return the keys changed, empty when nothing was.
 */
std::vector<std::string> normalize(pbnjson::JValue& appinfo,
                                   const pbnjson::JValue& schemaDoc,
                                   const std::string& folderPath);

/**
 * Read a flag as the old system manager did: a boolean, or a string of "true"
 * or "false" in any case. Needed for keys the schema does not type, which
 * normalize() leaves as written: "noWindow": "true" is common in catalogue
 * apps that open their own card.
 *
 * @return false, leaving value alone, when the value is neither.
 */
bool readFlag(const pbnjson::JValue& value, bool& flag);

} // namespace LegacyAppinfo

#endif // UTIL_LEGACYAPPINFO_H_
