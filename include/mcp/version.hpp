// SPDX-License-Identifier: Apache-2.0
#pragma once
// The library's version. CMakeLists.txt reads it from here, and idf_component.yml must state the same one.
// Before 1.0, a minor version may change the API; a patch version never does.

// Macros, not constants, so the preprocessor can compare versions with #if.
// NOLINTBEGIN(cppcoreguidelines-macro-to-enum,modernize-macro-to-enum)
/// Major version.
#define MCP_VERSION_MAJOR 0
/// Minor version; before 1.0 a new minor version may break the API.
#define MCP_VERSION_MINOR 1
/// Patch version; never breaks the API.
#define MCP_VERSION_PATCH 0
/// The version as a string literal.
#define MCP_VERSION_STRING "0.1.0"
// NOLINTEND(cppcoreguidelines-macro-to-enum,modernize-macro-to-enum)

namespace mcp {

/**
 * The library's version, as built.
 * @return MCP_VERSION_STRING; compare it with the header's to detect a stale library.
 */
const char* version();

}  // namespace mcp
