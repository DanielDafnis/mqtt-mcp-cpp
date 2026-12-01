// SPDX-License-Identifier: Apache-2.0
#include "mcp/transport/device_id.hpp"

namespace mcp::transport {

namespace {
bool is_allowed_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}
}  // namespace

bool is_valid_device_id(std::string_view id) {
    if (id.empty() || id.size() > 64) {
        return false;
    }
    for (char const c : id) {
        if (!is_allowed_char(c)) {
            return false;
        }
    }
    return true;
}

}  // namespace mcp::transport
