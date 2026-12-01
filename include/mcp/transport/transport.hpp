// SPDX-License-Identifier: Apache-2.0
#pragma once
// The MQTT interface each platform port implements: publish, subscribe, and a callback for inbound messages.
// Pure MQTT plumbing with no JSON-RPC or MCP knowledge; RequestCorrelator builds request/response on top.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "mcp/config.hpp"

namespace mcp::transport {

/// An MQTT 5 user property: a name/value pair attached to a PUBLISH. Both views end in a NUL character.
struct UserProperty {
    /// The property name.
    std::string_view key;
    /// The property value.
    std::string_view value;
};

/// Most user properties a port reads from one inbound PUBLISH; ports must enforce it.
inline constexpr size_t kMaxInboundUserProperties = MCP_MAX_USER_PROPERTIES;

/// A message's MQTT 5 user properties, packed into one buffer so each takes only its own length.
class UserProperties {
public:
    /// Iterates the properties in the order they were added.
    class const_iterator {
    public:
        /// Points at a property in a packed buffer; begin() and end() make these.
        const_iterator(const char* data, size_t position) : data_(data), position_(position) {}
        /// The property here.
        UserProperty operator*() const;
        /// Moves to the next property.
        const_iterator& operator++();
        /// True at the same position.
        bool operator==(const const_iterator& other) const { return position_ == other.position_; }
        /// True at different positions.
        bool operator!=(const const_iterator& other) const { return position_ != other.position_; }

    private:
        const char* data_;
        size_t position_;
    };

    /**
     * Appends a property.
     * @param key The property name; must not contain a NUL character.
     * @param value The property value; must not contain a NUL character.
     * @return False, adding nothing, past MCP_MAX_USER_PROPERTIES entries or MCP_MAX_USER_PROPERTY_BYTES bytes.
     */
    bool add(std::string_view key, std::string_view value);

    /// How many properties there are.
    size_t size() const { return count_; }
    /// True if there are none.
    bool empty() const { return count_ == 0; }
    /// Bytes of the buffer in use: each name and value plus one NUL character after each.
    size_t bytes_used() const { return data_.size(); }

    /**
     * The property at a position, found by walking the buffer.
     * @param index Position, from 0 to size() - 1.
     * @return The property; empty views when `index` is out of range.
     */
    UserProperty operator[](size_t index) const;

    /// The packed buffer itself: each name and value followed by one NUL character.
    std::string_view packed() const { return std::string_view(data_.data(), data_.size()); }

    /// The first property.
    const_iterator begin() const { return const_iterator(data_.data(), 0); }
    /// Past the last property.
    const_iterator end() const { return const_iterator(data_.data(), data_.size()); }

private:
#ifdef MCP_PROFILE_EMBEDDED
    detail::static_string<MCP_MAX_USER_PROPERTY_BYTES> data_;
#else
    std::string data_;
#endif
    size_t count_ = 0;
};

/// One inbound MQTT message, as delivered by a port.
struct MqttMessage {
    /// The topic it was published on.
    String topic;
    /// The message body; a request or reply is one JSON-RPC message.
    Payload payload;
    /// MQTT 5 response-topic property; absent if the sender didn't set it.
    std::optional<String> response_topic;
    /// MQTT 5 correlation-data property; absent if the sender didn't set it.
    std::optional<String> correlation_data;
    /// True if the broker delivered this because it was retained.
    bool retain = false;
    /// Its MQTT 5 user properties, at most kMaxInboundUserProperties.
    UserProperties user_properties;
};

/// One MQTT message the core asks a port to send. The payload is not owned, so the message stays small.
struct MqttPublish {
    /// The topic to publish on.
    String topic;
    /// Not owned: must stay valid until publish() returns. Ports and ConnectionManager copy what they keep.
    std::string_view payload;
    /// MQTT 5 response-topic property, set on requests in Mqtt5Properties mode.
    std::optional<String> response_topic;
    /// MQTT 5 correlation-data property, echoed back on replies.
    std::optional<String> correlation_data;
    /// 1 for everything this library sends.
    int qos = 1;
    /// True for the retained discovery documents.
    bool retain = false;
    /// MQTT 5 message expiry: the broker drops the message if undelivered after this long; absent means never.
    std::optional<std::chrono::seconds> message_expiry_interval;
    /// MQTT 5 user properties to send.
    UserProperties user_properties;
};

/// Called by a port for every inbound message, possibly on the MQTT client's own thread.
using MessageHandler = Function<void(const MqttMessage&)>;

/**
 * Computes the encoded size of a message as an MQTT 5 PUBLISH packet.
 * @param message The message to measure.
 * @return Size in bytes; ports compare it with the broker's maximum packet size before sending.
 */
size_t encoded_publish_size(const MqttPublish& message);

/// The interface a platform port implements around one MQTT client; connecting and reconnecting stay with the app.
class ITransport {
public:
    virtual ~ITransport() = default;

    /**
     * Sends a message. Must never throw: a port catches its client library's exceptions.
     * @param message The message to send.
     * @return True if the client accepted it; false does not by itself fail any pending request.
     */
    virtual bool publish(const MqttPublish& message) = 0;

    /**
     * Subscribes to a topic filter; matching messages go to the message handler.
     * @param topic_filter An MQTT topic filter, wildcards allowed.
     */
    virtual void subscribe(std::string_view topic_filter) = 0;

    /**
     * Removes a subscription made with subscribe().
     * @param topic_filter The same filter that was subscribed.
     */
    virtual void unsubscribe(std::string_view topic_filter) = 0;

    /**
     * Sets the one handler called for every inbound message, whichever subscription matched.
     * @param handler Replaces any previous handler.
     */
    virtual void set_message_handler(MessageHandler handler) = 0;
};

}  // namespace mcp::transport
