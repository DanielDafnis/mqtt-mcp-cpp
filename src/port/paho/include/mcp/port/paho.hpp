// SPDX-License-Identifier: Apache-2.0
#pragma once
// The PC/SBC transport port, for Eclipse Paho MQTT C++. The application owns the client and connects it;
// messages arrive on Paho's own thread, and Inbox moves them to yours. Create the client with
// mqtt::create_options(MQTTVERSION_5).

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include <mqtt/async_client.h>
#include <mqtt/connect_options.h>
#include <mqtt/server_response.h>

#include "mcp/config.hpp"
#include "mcp/transport/connection_manager.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::port::paho {

/// A Last Will the broker publishes if this client disconnects without saying goodbye.
struct LastWill {
    /// Usually the device's presence topic.
    String topic;
    /// Empty, so the retained presence is cleared.
    Payload payload;
    /// QoS of the will message.
    int qos = 1;
    /// True, so the will replaces the retained presence.
    bool retain = false;
};

/// Portable MQTT 5 connect settings; turn them into Paho options with build_connect_options().
struct ConnectSettings {
    /// Start without the broker's stored session; ConnectionManager restores subscriptions anyway.
    bool clean_start = true;
    /// How long the broker keeps the session after a disconnect; 0 means not at all.
    std::chrono::seconds session_expiry_interval{0};
    /// How often the client and broker check the connection is alive.
    std::chrono::seconds keep_alive_interval{60};
    /// Usually node::presence_offline(), so a crash clears this device's presence.
    std::optional<LastWill> will;
    /// Largest packet this client accepts, sent to the broker (0 sends none); defaults to the payload limit plus room.
    uint32_t maximum_packet_size = MCP_MAX_PAYLOAD_BYTES + 2 * MCP_MAX_TOPIC_LEN + 256;
    /// Reconnects by itself after the connection is lost; ConnectionManager then restores subscriptions and documents.
    bool automatic_reconnect = true;
    /// Wait before the first reconnect attempt; it doubles after each failure, up to the maximum below.
    std::chrono::seconds reconnect_min_interval{1};
    /// Longest wait between reconnect attempts.
    std::chrono::seconds reconnect_max_interval{30};
};

/**
 * Builds Paho connect options; the application then calls client.connect() itself.
 * @param settings The settings to apply.
 * @return MQTT 5 connect options.
 */
mqtt::connect_options build_connect_options(const ConnectSettings& settings);

/**
 * Checks whether the broker accepted MQTT 5; call right after connecting, before creating the node.
 * @param response The connect response.
 * @return False for an MQTT 3.1.1-only broker; then use CorrelationMode::TopicPair.
 */
bool broker_supports_mqtt5(const mqtt::connect_response& response);

/**
 * Reads the broker's maximum packet size from CONNACK.
 * @param response The connect response.
 * @return The limit, or nullopt if the broker set none; pass it to set_broker_maximum_packet_size().
 */
std::optional<uint32_t> broker_maximum_packet_size(const mqtt::connect_response& response);

/// ITransport over a connected Paho async_client; wrap it in a ConnectionManager and hand that to McpNode.
class PahoTransport : public transport::ITransport {
public:
    /**
     * Wraps a client.
     * @param client Not owned; must already be connected and must outlive this transport.
     */
    explicit PahoTransport(mqtt::async_client& client);

    /// Disables Paho's callbacks first, so no message can reach a destroyed handler.
    ~PahoTransport() override;

    PahoTransport(const PahoTransport&) = delete;
    PahoTransport& operator=(const PahoTransport&) = delete;
    PahoTransport(PahoTransport&&) = delete;
    PahoTransport& operator=(PahoTransport&&) = delete;

    /**
     * Publishes a message; never throws.
     * @param message The message to send.
     * @return False on any Paho error, or if the message exceeds the broker's maximum packet size.
     */
    bool publish(const transport::MqttPublish& message) override;

    /**
     * Sets the broker's packet-size limit, so oversized publishes are refused instead of dropping the connection.
     * @param bytes The value from broker_maximum_packet_size(); nullopt means no limit.
     */
    void set_broker_maximum_packet_size(std::optional<uint32_t> bytes) { broker_limit_ = bytes; }

    void subscribe(std::string_view topic_filter) override;
    void unsubscribe(std::string_view topic_filter) override;
    void set_message_handler(transport::MessageHandler handler) override;

private:
    class Listener;

    mqtt::async_client& client_;
    transport::MessageHandler handler_;
    std::unique_ptr<Listener> listener_;
    std::optional<uint32_t> broker_limit_;
};

/// Moves Paho's messages and connection changes to the application's thread, so a node is used from one thread.
class Inbox {
public:
    /**
     * Creates an empty inbox.
     * @param connection_manager Told about connects and disconnects from drain(); not owned, must outlive this.
     * @param capacity Most events held between two drain() calls; newer ones are dropped and counted.
     */
    explicit Inbox(transport::ConnectionManager& connection_manager, size_t capacity = 1024);

    ~Inbox() = default;
    Inbox(const Inbox&) = delete;
    Inbox& operator=(const Inbox&) = delete;
    Inbox(Inbox&&) = delete;
    Inbox& operator=(Inbox&&) = delete;

    /**
     * Builds the handler that queues inbound messages; install it before the first on_connected().
     * @return A handler for ConnectionManager::set_message_handler(); this inbox must outlive it.
     */
    transport::MessageHandler handler();

    /// Queues a connect; call it from the client's connected handler.
    void on_connected();

    /// Queues a disconnect; call it from the client's connection-lost handler.
    void on_disconnected();

    /**
     * Blocks until something is queued or the time is up; call it from the application's run loop.
     * @param timeout Longest time to wait, usually what tick() returned.
     * @return True if drain() has something to do.
     */
    bool wait(std::chrono::milliseconds timeout);

    /**
     * Handles everything queued, in arrival order, on the calling thread.
     * @param deliver Called with each message, e.g. [&](const auto& message) { node.route(message); }.
     * @return How many events were handled.
     */
    template <class Deliver>
    size_t drain(Deliver deliver) {
        std::deque<Event> batch;
        {
            const std::scoped_lock lock(mutex_);
            batch.swap(events_);
        }
        for (const Event& event : batch) {
            switch (event.kind) {
                case Event::Kind::Message:
                    deliver(event.message);
                    break;
                case Event::Kind::Connected:
                    connection_manager_.on_connected();
                    break;
                case Event::Kind::Disconnected:
                    connection_manager_.on_disconnected();
                    break;
            }
        }
        return batch.size();
    }

    /// Events dropped because the inbox was full.
    size_t dropped() const;

private:
    struct Event {
        enum class Kind : uint8_t { Message, Connected, Disconnected };
        Kind kind = Kind::Message;
        transport::MqttMessage message;
    };

    void push(Event event);

    transport::ConnectionManager& connection_manager_;
    size_t capacity_;
    mutable std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<Event> events_;
    size_t dropped_ = 0;
};

}  // namespace mcp::port::paho
