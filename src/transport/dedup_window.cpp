// SPDX-License-Identifier: Apache-2.0
#include "mcp/transport/dedup_window.hpp"

#include <charconv>
#include <cstring>
#include <variant>

namespace mcp::transport {

namespace {

// Builds "<requester>\0<kind><id>" in `buffer`; nullopt when it does not fit, so nothing is ever truncated.
// MQTT topics cannot contain NUL, so the requester cannot run into the id, and the kind keeps 1 apart from "1".
std::optional<std::string_view> make_key(char (&buffer)[DedupWindow::kMaxKeyBytes], std::string_view requester,
                                         const jsonrpc::Id& id) {
    if (requester.size() + 2 > sizeof(buffer)) {
        return std::nullopt;
    }
    if (!requester.empty()) {
        std::memcpy(buffer, requester.data(), requester.size());
    }
    std::size_t used = requester.size();
    buffer[used++] = '\0';

    if (const auto* number = std::get_if<int64_t>(&id)) {
        buffer[used++] = 'i';
        const std::to_chars_result result = std::to_chars(buffer + used, buffer + sizeof(buffer), *number);
        if (result.ec != std::errc()) {
            return std::nullopt;
        }
        used = static_cast<std::size_t>(result.ptr - buffer);
    } else if (const auto* text = std::get_if<String>(&id)) {
        const std::string_view id_text = *text;
        if (id_text.size() > sizeof(buffer) - used - 1) {
            return std::nullopt;
        }
        buffer[used++] = 's';
        std::memcpy(buffer + used, id_text.data(), id_text.size());
        used += id_text.size();
    } else {
        // A request always has an id; an id-less message is never de-duplicated.
        return std::nullopt;
    }
    return std::string_view(buffer, used);
}

}  // namespace

DedupWindow::DedupWindow(const IClock& clock, std::chrono::milliseconds ttl) : clock_(clock), ttl_(ttl) {}

std::int64_t DedupWindow::now_ms() const {
    return std::chrono::duration_cast<std::chrono::milliseconds>(clock_.now().time_since_epoch()).count();
}

void DedupWindow::prune_expired() { replies_.expire(now_ms(), ttl_.count()); }

std::optional<std::string_view> DedupWindow::find(std::string_view requester_device_id, const jsonrpc::Id& request_id) {
    prune_expired();
    char buffer[kMaxKeyBytes];
    const std::optional<std::string_view> key = make_key(buffer, requester_device_id, request_id);
    if (!key) {
        return std::nullopt;
    }
    return replies_.find(*key);
}

bool DedupWindow::insert(std::string_view requester_device_id, const jsonrpc::Id& request_id,
                         std::string_view serialized_response) {
    prune_expired();
    char buffer[kMaxKeyBytes];
    const std::optional<std::string_view> key = make_key(buffer, requester_device_id, request_id);
    if (!key) {
        return false;
    }
    auto reservation = replies_.reserve(*key, serialized_response.size());
    if (!reservation) {
        return false;
    }
    if (!serialized_response.empty()) {
        std::memcpy(reservation.data, serialized_response.data(), serialized_response.size());
    }
    return replies_.commit(serialized_response.size(), now_ms());
}

}  // namespace mcp::transport
