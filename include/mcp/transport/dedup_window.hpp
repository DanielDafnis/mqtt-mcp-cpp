// SPDX-License-Identifier: Apache-2.0
#pragma once
// Remembers recent replies by (requester device id, request id), so a redelivered request gets the same reply
// instead of running its handler twice. Replies share one fixed byte buffer (oldest dropped first) and expire.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/detail/record_ring.hpp"
#include "mcp/jsonrpc/types.hpp"
#include "mcp/transport/clock.hpp"

namespace mcp::transport {

/// A bounded, expiring cache of recent replies; McpServer uses one to answer QoS 1 redeliveries.
class DedupWindow {
public:
    /// Longest key stored: a requester id and a request id of up to MCP_MAX_TOPIC_LEN each, plus two marker bytes.
    static constexpr std::size_t kMaxKeyBytes = 2 * MCP_MAX_TOPIC_LEN + 2;

    static_assert(MCP_DEDUP_WINDOW_BYTES >=
                      MCP_MAX_PAYLOAD_BYTES + kMaxKeyBytes + detail::record_ring<MCP_DEDUP_WINDOW_BYTES>::kHeaderBytes,
                  "MCP_DEDUP_WINDOW_BYTES must hold at least one reply of MCP_MAX_PAYLOAD_BYTES with its key");

    /**
     * Creates an empty window.
     * @param clock Not owned; must outlive this window.
     * @param ttl How long an entry counts as a duplicate.
     */
    explicit DedupWindow(const IClock& clock, std::chrono::milliseconds ttl = std::chrono::milliseconds(30000));

    /**
     * Looks up a stored reply, dropping expired entries first.
     * @param requester_device_id Device that sent the request.
     * @param request_id The request's id.
     * @return A view of the stored reply, valid until the next insert(); nullopt if never seen, dropped or expired.
     */
    std::optional<std::string_view> find(std::string_view requester_device_id, const jsonrpc::Id& request_id);

    /**
     * Stores a copy of a reply, replacing any entry with the same key; drops the oldest entries to make room.
     * @param requester_device_id Device that sent the request.
     * @param request_id The request's id.
     * @param serialized_response The reply exactly as published.
     * @return False when the reply or key is too large to store; a repeat of that request then runs again.
     */
    bool insert(std::string_view requester_device_id, const jsonrpc::Id& request_id,
                std::string_view serialized_response);

    /// Number of replies currently stored.
    std::size_t size() const { return replies_.size(); }
    /// Bytes of reply storage, keys and record headers included: MCP_DEDUP_WINDOW_BYTES.
    static constexpr std::size_t capacity_bytes() { return MCP_DEDUP_WINDOW_BYTES; }

private:
    // Drops every entry older than the TTL.
    void prune_expired();
    std::int64_t now_ms() const;

    const IClock& clock_;
    std::chrono::milliseconds ttl_;
    detail::record_ring<MCP_DEDUP_WINDOW_BYTES> replies_;
};

}  // namespace mcp::transport
