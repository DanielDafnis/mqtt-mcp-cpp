// SPDX-License-Identifier: Apache-2.0
#pragma once
// A small check harness: each test file is its own program, and a failed check makes it exit non-zero.

#include <cstdio>
#include <string_view>

namespace mcp::test {

inline int& failures() {
    static int count = 0;
    return count;
}

inline void check(bool passed, const char* expression, const char* file, int line) {
    if (!passed) {
        std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", file, line, expression);
        ++failures();
    }
}

inline bool contains(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

inline int summarize() {
    if (failures() == 0) {
        std::puts("OK");
        return 0;
    }
    std::fprintf(stderr, "%d check(s) failed\n", failures());
    return 1;
}

}  // namespace mcp::test

#define MCP_CHECK(expression) ::mcp::test::check(static_cast<bool>(expression), #expression, __FILE__, __LINE__)

// A check of one numbered item of the MQTT binding (docs/architecture/mqtt-binding.md). `item` is a string literal
// such as "B4.2"; the binding's checklist is compared with these citations by tests/check_conformance.cmake.
#define MCP_CONFORM(item, expression) \
    ::mcp::test::check(static_cast<bool>(expression), item ": " #expression, __FILE__, __LINE__)
