// SPDX-License-Identifier: Apache-2.0
#pragma once
// The ESP32 transport port, for ESP-IDF's esp-mqtt client. Messages arrive on esp-mqtt's task, so size its stack
// for the whole request path. Fragmented payloads are reassembled; ones over MCP_MAX_PAYLOAD_BYTES are dropped.

#include <cstdint>
#include <optional>
#include <string_view>

#include <mqtt_client.h>

#include "mcp/config.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::port::esp_idf {

/// ITransport over an esp-mqtt client; wrap it in a ConnectionManager and hand that to McpNode.
class EspMqttTransport : public transport::ITransport {
public:
    /**
     * Wraps a client.
     * @param client From esp_mqtt_client_init(); not owned, must outlive this. It may be started later.
     */
    explicit EspMqttTransport(esp_mqtt_client_handle_t client);

    /// Unregisters the event handler first, so no message can reach a destroyed handler.
    ~EspMqttTransport() override;

    EspMqttTransport(const EspMqttTransport&) = delete;
    EspMqttTransport& operator=(const EspMqttTransport&) = delete;

    /**
     * Sets the MQTT 5 properties on the client, then publishes; concurrent calls need external locking.
     * @param message The message to send.
     * @return False if esp-mqtt reports a failure, or if the message exceeds the broker's maximum packet size.
     */
    bool publish(const transport::MqttPublish& message) override;

    /**
     * Sets the broker's packet-size limit, so oversized publishes are refused instead of dropping the connection.
     * @param bytes The broker's Maximum Packet Size (esp-mqtt does not expose CONNACK's); nullopt means no limit.
     */
    void set_broker_maximum_packet_size(std::optional<uint32_t> bytes) { broker_limit_ = bytes; }

    void subscribe(std::string_view topic_filter) override;
    void unsubscribe(std::string_view topic_filter) override;
    void set_message_handler(transport::MessageHandler handler) override;

private:
    static void event_handler_thunk(void* handler_args, esp_event_base_t base, int32_t event_id, void* event_data);
    void handle_data_event(const esp_mqtt_event_t& event);

    esp_mqtt_client_handle_t client_;
    transport::MessageHandler handler_;
    std::optional<uint32_t> broker_limit_;

    // The message being reassembled from fragments, kept here rather than on esp-mqtt's task stack. Only
    // meaningful while reassembling_ is true.
    bool reassembling_ = false;
    bool reassembly_overflowed_ = false;
    transport::MqttMessage message_;
};

}  // namespace mcp::port::esp_idf
