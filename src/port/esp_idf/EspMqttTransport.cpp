// SPDX-License-Identifier: Apache-2.0
#include "mcp/port/esp_idf.hpp"

#include <cstdlib>

#include <mqtt5_client.h>

namespace mcp::port::esp_idf {

namespace {
constexpr int kDefaultQos = 1;

#ifdef CONFIG_MQTT_PROTOCOL_5
// esp-mqtt's only public reader hands out heap copies of each key and value, which are freed here. Messages
// without user properties, such as requests, make no call. A peer can attach any number, so only the first
// kMaxInboundUserProperties are read.
void copy_user_properties(mqtt5_user_property_handle_t handle, transport::UserProperties& out) {
    esp_mqtt5_user_property_item_t items[transport::kMaxInboundUserProperties];
    const uint8_t available = esp_mqtt5_client_get_user_property_count(handle);
    uint8_t count = available < transport::kMaxInboundUserProperties
                        ? available
                        : static_cast<uint8_t>(transport::kMaxInboundUserProperties);
    if (count == 0 || esp_mqtt5_client_get_user_property(handle, items, &count) != ESP_OK) {
        return;
    }
    for (uint8_t i = 0; i < count; ++i) {
        out.add(items[i].key, items[i].value);
        std::free(const_cast<char*>(items[i].key));
        std::free(const_cast<char*>(items[i].value));
    }
}
#endif
}  // namespace

EspMqttTransport::EspMqttTransport(esp_mqtt_client_handle_t client) : client_(client) {
    esp_mqtt_client_register_event(client_, MQTT_EVENT_DATA, &EspMqttTransport::event_handler_thunk, this);
}

EspMqttTransport::~EspMqttTransport() {
    esp_mqtt_client_unregister_event(client_, MQTT_EVENT_DATA, &EspMqttTransport::event_handler_thunk);
}

bool EspMqttTransport::publish(const transport::MqttPublish& message) {
    if (broker_limit_ && transport::encoded_publish_size(message) > *broker_limit_) {
        return false;
    }
    esp_mqtt5_publish_property_config_t props{};
    if (message.response_topic) {
        props.response_topic = message.response_topic->c_str();
    }
    if (message.correlation_data) {
        props.correlation_data = message.correlation_data->c_str();
        props.correlation_data_len = static_cast<uint16_t>(message.correlation_data->size());
    }
    if (message.message_expiry_interval) {
        props.message_expiry_interval = static_cast<uint32_t>(message.message_expiry_interval->count());
    }

    // esp-mqtt copies each key and value, so `items` only needs to live for this call. Every key and value in
    // UserProperties ends in a NUL character, so data() is a C string.
    mqtt5_user_property_handle_t user_property = nullptr;
    if (!message.user_properties.empty()) {
        esp_mqtt5_user_property_item_t items[MCP_MAX_USER_PROPERTIES];
        uint8_t count = 0;
        for (const auto& entry : message.user_properties) {
            items[count].key = entry.key.data();
            items[count].value = entry.value.data();
            ++count;
        }
        esp_mqtt5_client_set_user_property(&user_property, items, count);
        props.user_property = user_property;
    }

    // Sets the properties for the next publish; esp-mqtt has no per-call properties argument.
    esp_mqtt5_client_set_publish_property(client_, &props);
    const int message_id =
        esp_mqtt_client_publish(client_, message.topic.c_str(), message.payload.data(),
                                static_cast<int>(message.payload.size()), message.qos, message.retain ? 1 : 0);
    if (user_property != nullptr) {
        esp_mqtt5_client_delete_user_property(user_property);
    }
    // esp-mqtt reports errors as codes (disconnected, outbox full), which become false.
    return message_id >= 0;
}

void EspMqttTransport::subscribe(std::string_view topic_filter) {
    esp_mqtt_client_subscribe(client_, String(topic_filter).c_str(), kDefaultQos);
}

void EspMqttTransport::unsubscribe(std::string_view topic_filter) {
    esp_mqtt_client_unsubscribe(client_, String(topic_filter).c_str());
}

void EspMqttTransport::set_message_handler(transport::MessageHandler handler) { handler_ = std::move(handler); }

void EspMqttTransport::event_handler_thunk(void* handler_args, esp_event_base_t /*base*/, int32_t /*event_id*/,
                                           void* event_data) {
    // Registered for MQTT_EVENT_DATA only, so event_data is always a data event.
    static_cast<EspMqttTransport*>(handler_args)->handle_data_event(*static_cast<esp_mqtt_event_handle_t>(event_data));
}

void EspMqttTransport::handle_data_event(const esp_mqtt_event_t& event) {
    if (!handler_) {
        return;
    }

    // Only the first fragment carries the topic and properties; later ones have topic_len == 0.
    if (event.topic_len > 0) {
        reassembling_ = true;
        reassembly_overflowed_ = static_cast<size_t>(event.total_data_len) > MCP_MAX_PAYLOAD_BYTES;
        message_.topic.assign(std::string_view(event.topic, static_cast<size_t>(event.topic_len)));
        message_.payload.assign(std::string_view());
        message_.retain = event.retain;
        message_.response_topic.reset();
        message_.correlation_data.reset();
        message_.user_properties = transport::UserProperties();
#ifdef CONFIG_MQTT_PROTOCOL_5
        if (event.property != nullptr) {
            if (event.property->response_topic != nullptr && event.property->response_topic_len > 0) {
                message_.response_topic = String(std::string_view(
                    event.property->response_topic, static_cast<size_t>(event.property->response_topic_len)));
            }
            if (event.property->correlation_data != nullptr && event.property->correlation_data_len > 0) {
                message_.correlation_data = String(std::string_view(
                    event.property->correlation_data, static_cast<size_t>(event.property->correlation_data_len)));
            }
            if (event.property->user_property != nullptr) {
                copy_user_properties(event.property->user_property, message_.user_properties);
            }
        }
#endif
    }

    if (!reassembling_) {
        // A fragment with no first fragment before it (the transport started mid-message): drop it.
        return;
    }

    if (!reassembly_overflowed_ && event.data_len > 0) {
        if (message_.payload.size() + static_cast<size_t>(event.data_len) > MCP_MAX_PAYLOAD_BYTES) {
            reassembly_overflowed_ = true;
        } else {
            message_.payload.append(std::string_view(event.data, static_cast<size_t>(event.data_len)));
        }
    }

    const bool last_fragment =
        static_cast<size_t>(event.current_data_offset + event.data_len) >= static_cast<size_t>(event.total_data_len);
    if (!last_fragment) {
        return;
    }
    reassembling_ = false;

    if (reassembly_overflowed_) {
        // Too large for MCP_MAX_PAYLOAD_BYTES: the message is dropped, not truncated.
        return;
    }

    handler_(message_);
}

}  // namespace mcp::port::esp_idf
