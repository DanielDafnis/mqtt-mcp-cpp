// SPDX-License-Identifier: Apache-2.0
#include "mcp/jsonrpc/types.hpp"

#include <charconv>
#include <functional>
#include <string_view>

namespace mcp::jsonrpc {

String id_to_string(const Id& id) {
    if (std::holds_alternative<String>(id)) {
        return std::get<String>(id);
    }
    if (std::holds_alternative<int64_t>(id)) {
        // std::to_chars needs no heap, unlike std::to_string; 20 digits and a sign hold any int64_t.
        char digits[21];
        const auto result = std::to_chars(digits, digits + sizeof(digits), std::get<int64_t>(id));
        return String(std::string_view(digits, static_cast<size_t>(result.ptr - digits)));
    }
    return {};
}

// Strings are hashed as string_view, which works for both String aliases.
size_t IdHash::operator()(const Id& id) const noexcept {
    size_t seed = id.index();
    // Golden-ratio constant sized to size_t, so a 32-bit MCU gets a correct value.
    constexpr size_t kGoldenRatio =
        sizeof(size_t) >= 8 ? static_cast<size_t>(0x9e3779b97f4a7c15ULL) : static_cast<size_t>(0x9e3779b9UL);
    if (const auto* i = std::get_if<int64_t>(&id)) {
        seed ^= std::hash<int64_t>{}(*i) + kGoldenRatio + (seed << 6) + (seed >> 2);
    } else if (const auto* s = std::get_if<String>(&id)) {
        seed ^= std::hash<std::string_view>{}(std::string_view(*s)) + kGoldenRatio + (seed << 6) + (seed >> 2);
    }
    return seed;
}

Response Response::success(Id id, json::Value result) {
    Response response;
    response.id = std::move(id);
    response.result = std::move(result);
    return response;
}

Response Response::failure(Id id, Error error) {
    Response response;
    response.id = std::move(id);
    response.error = std::move(error);
    return response;
}

}  // namespace mcp::jsonrpc
