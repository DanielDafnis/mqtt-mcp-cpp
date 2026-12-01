// SPDX-License-Identifier: Apache-2.0
#pragma once
// An in-memory ITransport: it records what the code under test sends and delivers messages tests hand it.

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mcp/transport/transport.hpp"

namespace mcp::test {

struct SentPublish {
    std::string topic;
    std::string payload;
    std::optional<std::string> response_topic;
    std::optional<std::string> correlation_data;
    int qos = 0;
    bool retain = false;
    std::optional<std::chrono::seconds> message_expiry_interval;
    std::vector<std::pair<std::string, std::string>> user_properties;
};

// The message a subscriber would receive for a publish; a live delivery, so not marked retained.
inline transport::MqttMessage as_delivered(const SentPublish& sent) {
    transport::MqttMessage message;
    message.topic = String(sent.topic);
    message.payload.assign(sent.payload);
    if (sent.response_topic) {
        message.response_topic = String(*sent.response_topic);
    }
    if (sent.correlation_data) {
        message.correlation_data = String(*sent.correlation_data);
    }
    for (const auto& [key, value] : sent.user_properties) {
        message.user_properties.add(key, value);
    }
    return message;
}

class FakeTransport : public transport::ITransport {
public:
    bool publish(const transport::MqttPublish& message) override {
        SentPublish sent;
        sent.topic = std::string(std::string_view(message.topic));
        sent.payload = std::string(message.payload);
        if (message.response_topic) {
            sent.response_topic = std::string(std::string_view(*message.response_topic));
        }
        if (message.correlation_data) {
            sent.correlation_data = std::string(std::string_view(*message.correlation_data));
        }
        sent.qos = message.qos;
        sent.retain = message.retain;
        sent.message_expiry_interval = message.message_expiry_interval;
        for (const auto& property : message.user_properties) {
            sent.user_properties.emplace_back(std::string(property.key), std::string(property.value));
        }
        published.push_back(std::move(sent));
        return publish_result;
    }
    void subscribe(std::string_view filter) override { subscribed.emplace_back(filter); }
    void unsubscribe(std::string_view filter) override { unsubscribed.emplace_back(filter); }
    void set_message_handler(transport::MessageHandler handler) override { handler_ = std::move(handler); }

    bool has_handler() const { return static_cast<bool>(handler_); }
    void deliver(const transport::MqttMessage& message) { handler_(message); }

    std::vector<SentPublish> published;
    std::vector<std::string> subscribed;
    std::vector<std::string> unsubscribed;
    bool publish_result = true;

private:
    transport::MessageHandler handler_;
};

}  // namespace mcp::test
