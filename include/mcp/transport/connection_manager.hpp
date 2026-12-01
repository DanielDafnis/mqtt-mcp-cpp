// SPDX-License-Identifier: Apache-2.0
#pragma once
// An ITransport wrapper that remembers subscriptions and retained publishes and sends them on every connect.
// It doesn't decide when to reconnect; the application calls on_connected()/on_disconnected(), and must call
// on_connected() once the first connection is up, even for a client that was already connected.

#include <cstddef>
#include <optional>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/detail/record_list.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::transport {

/// Whether a ConnectionManager's connection is usable.
enum class ConnectionState {
    /// Not connected yet, or disconnected since; tracked subscriptions and retained publishes wait for on_connected().
    kDisconnected,
    /// Connected, with every tracked subscription reissued.
    kReady,
};

// The store must hold at least one retained publish of the largest size, with its topic and properties.
static_assert(MCP_CONNECT_PUBLISH_BYTES >=
                  MCP_MAX_PAYLOAD_BYTES + 3 * MCP_MAX_TOPIC_LEN + MCP_MAX_USER_PROPERTY_BYTES + 16,
              "MCP_CONNECT_PUBLISH_BYTES must hold one MCP_MAX_PAYLOAD_BYTES publish plus its topic and properties");

/// Wraps a port so subscriptions and retained publishes survive reconnects; not thread-safe, see McpNode.
class ConnectionManager : public ITransport {
public:
    /**
     * Wraps a port.
     * @param inner The port to forward to; not owned, must outlive this object.
     * @param max_filters Most subscriptions remembered for replay (at most MCP_MAX_TRACKED_FILTERS when embedded).
     */
    explicit ConnectionManager(ITransport& inner, size_t max_filters = 64);

    /**
     * Forwards a publish; a retained one is remembered and, until kReady, sent only by on_connected().
     * @param message The message to send; a retained one that doesn't fit is sent at once but not replayed.
     * @return What the inner port returned, or true for a retained publish held for on_connected().
     */
    bool publish(const MqttPublish& message) override;

    /**
     * Remembers a subscription, sent now when kReady, else by on_connected(); past max_filters it is sent at once.
     * @param topic_filter The filter to subscribe to.
     */
    void subscribe(std::string_view topic_filter) override;

    /**
     * Forwards an unsubscribe in any state and stops replaying that filter.
     * @param topic_filter The filter to remove.
     */
    void unsubscribe(std::string_view topic_filter) override;

    /**
     * Forwards the message handler to the inner port.
     * @param handler The handler for every inbound message.
     */
    void set_message_handler(MessageHandler handler) override;

    /**
     * Registers a retained message to publish on every future connect; publish() already does this.
     * @param message Copied in; replaces any registered entry for the same topic, keeping its place.
     * @return False if it doesn't fit in MCP_CONNECT_PUBLISH_BYTES; the store is then unchanged.
     */
    bool add_connect_publish(const MqttPublish& message);

    /// Call when the connection becomes usable (first connect or reconnect): sends everything tracked, then kReady.
    void on_connected();

    /// Call when the connection is lost; everything stays tracked for the next on_connected().
    void on_disconnected();

    /// Whether the connection is usable.
    ConnectionState state() const { return state_; }

    /// Subscriptions on_connected() would replay, in subscribe order.
    const Vector<String, MCP_MAX_TRACKED_FILTERS>& tracked_filters() const { return filters_; }

    /// Number of retained publishes on_connected() would replay.
    size_t connect_publish_count() const { return connect_publishes_.size(); }

    /**
     * A retained publish on_connected() would replay.
     * @param index Position in first-registered order, from 0 to connect_publish_count() - 1.
     * @return The publish, its payload valid until the store next changes; nullopt when out of range.
     */
    std::optional<MqttPublish> connect_publish(size_t index) const;

    /// Number of retained publishes that didn't fit and won't be replayed after a reconnect.
    size_t rejected_connect_publish_count() const { return rejected_connect_publish_count_; }

    /// Bytes the stored retained publishes take, out of MCP_CONNECT_PUBLISH_BYTES.
    size_t connect_publish_bytes() const { return connect_publishes_.used_bytes(); }

    /// Most subscriptions remembered for replay.
    size_t max_filters() const { return max_filters_; }

    /// Number of subscriptions that hit max_filters and won't be replayed after a reconnect.
    size_t rejected_subscribe_count() const { return rejected_subscribe_count_; }

private:
    ITransport& inner_;
    ConnectionState state_ = ConnectionState::kDisconnected;
    size_t max_filters_;
    size_t rejected_subscribe_count_ = 0;
    size_t rejected_connect_publish_count_ = 0;
    Vector<String, MCP_MAX_TRACKED_FILTERS> filters_;
    // Retained publishes keyed by topic, each packed into only the bytes it needs.
    detail::record_list<MCP_CONNECT_PUBLISH_BYTES> connect_publishes_;
};

}  // namespace mcp::transport
