// SPDX-License-Identifier: Apache-2.0
#include "mcp/transport/connection_manager.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace mcp::transport {

namespace {

// A stored publish is keyed by its topic. Its value is: flags (1 byte), QoS (1), expiry in seconds (4), then
// the response topic, correlation data and packed user properties, each after a 2-byte length, then the payload.
constexpr uint8_t kRetain = 1U << 0U;
constexpr uint8_t kHasExpiry = 1U << 1U;
constexpr uint8_t kHasResponseTopic = 1U << 2U;
constexpr uint8_t kHasCorrelationData = 1U << 3U;
constexpr size_t kFixedBytes = 6;
constexpr size_t kLengthBytes = 2;

void put_u16(char* out, size_t value) {
    const auto v = static_cast<uint16_t>(value);
    std::memcpy(out, &v, sizeof(v));
}

// Reads a 2-byte length and the field after it from `value` at `at`; false if the stored data is cut short.
bool take_field(std::string_view value, size_t& at, std::string_view& field) {
    if (value.size() - at < kLengthBytes) {
        return false;
    }
    uint16_t length = 0;
    std::memcpy(&length, value.data() + at, sizeof(length));
    at += kLengthBytes;
    if (value.size() - at < length) {
        return false;
    }
    field = value.substr(at, length);
    at += length;
    return true;
}

std::optional<MqttPublish> decode(std::string_view topic, std::string_view value) {
    if (value.size() < kFixedBytes) {
        return std::nullopt;
    }
    MqttPublish publish;
    publish.topic = String(topic);
    const auto flags = static_cast<uint8_t>(value[0]);
    publish.qos = static_cast<uint8_t>(value[1]);
    publish.retain = (flags & kRetain) != 0;
    if ((flags & kHasExpiry) != 0) {
        uint32_t seconds = 0;
        std::memcpy(&seconds, value.data() + 2, sizeof(seconds));
        publish.message_expiry_interval = std::chrono::seconds(seconds);
    }

    size_t at = kFixedBytes;
    std::string_view response_topic;
    std::string_view correlation_data;
    std::string_view user_properties;
    if (!take_field(value, at, response_topic) || !take_field(value, at, correlation_data) ||
        !take_field(value, at, user_properties)) {
        return std::nullopt;
    }
    if ((flags & kHasResponseTopic) != 0) {
        publish.response_topic = String(response_topic);
    }
    if ((flags & kHasCorrelationData) != 0) {
        publish.correlation_data = String(correlation_data);
    }
    // The packed properties alternate NUL-terminated names and values.
    while (!user_properties.empty()) {
        const size_t key_end = user_properties.find('\0');
        const size_t value_end = user_properties.find('\0', key_end + 1);
        if (key_end == std::string_view::npos || value_end == std::string_view::npos) {
            return std::nullopt;
        }
        publish.user_properties.add(user_properties.substr(0, key_end),
                                    user_properties.substr(key_end + 1, value_end - key_end - 1));
        user_properties.remove_prefix(value_end + 1);
    }
    publish.payload = value.substr(at);
    return publish;
}

}  // namespace

ConnectionManager::ConnectionManager(ITransport& inner, size_t max_filters)
    : inner_(inner),
      // Clamped to the compile-time capacity so the cap means the same thing in both profiles.
      max_filters_(max_filters < MCP_MAX_TRACKED_FILTERS ? max_filters : MCP_MAX_TRACKED_FILTERS) {}

bool ConnectionManager::publish(const MqttPublish& message) {
    if (message.retain) {
        if (!add_connect_publish(message)) {
            ++rejected_connect_publish_count_;
        } else if (state_ != ConnectionState::kReady) {
            // on_connected() sends it; sending it now as well would deliver it twice.
            return true;
        }
    }
    return inner_.publish(message);
}

bool ConnectionManager::add_connect_publish(const MqttPublish& message) {
    char fixed[kFixedBytes] = {};
    uint8_t flags = message.retain ? kRetain : 0;
    if (message.message_expiry_interval) {
        flags |= kHasExpiry;
        const auto seconds = static_cast<uint32_t>(message.message_expiry_interval->count());
        std::memcpy(fixed + 2, &seconds, sizeof(seconds));
    }
    flags |= message.response_topic ? kHasResponseTopic : 0;
    flags |= message.correlation_data ? kHasCorrelationData : 0;
    fixed[0] = static_cast<char>(flags);
    fixed[1] = static_cast<char>(message.qos);

    const std::string_view response_topic = message.response_topic ? std::string_view(*message.response_topic) : "";
    const std::string_view correlation_data =
        message.correlation_data ? std::string_view(*message.correlation_data) : "";
    const std::string_view user_properties = message.user_properties.packed();
    char lengths[3][kLengthBytes] = {};
    put_u16(lengths[0], response_topic.size());
    put_u16(lengths[1], correlation_data.size());
    put_u16(lengths[2], user_properties.size());

    return connect_publishes_.assign(message.topic,
                                     {std::string_view(fixed, kFixedBytes), std::string_view(lengths[0], kLengthBytes),
                                      response_topic, std::string_view(lengths[1], kLengthBytes), correlation_data,
                                      std::string_view(lengths[2], kLengthBytes), user_properties, message.payload});
}

std::optional<MqttPublish> ConnectionManager::connect_publish(size_t index) const {
    if (index >= connect_publishes_.size()) {
        return std::nullopt;
    }
    auto it = connect_publishes_.begin();
    for (size_t i = 0; i < index; ++i) {
        ++it;
    }
    return decode((*it).key, (*it).value);
}

void ConnectionManager::subscribe(std::string_view topic_filter) {
    bool tracked = std::find(filters_.begin(), filters_.end(), topic_filter) != filters_.end();
    if (!tracked) {
        if (filters_.size() < max_filters_) {
            filters_.emplace_back(topic_filter);
            tracked = true;
        } else {
            ++rejected_subscribe_count_;
        }
    }
    // A tracked filter waits for on_connected(); one past max_filters_ is only ever subscribed live.
    if (state_ == ConnectionState::kReady || !tracked) {
        inner_.subscribe(topic_filter);
    }
}

void ConnectionManager::unsubscribe(std::string_view topic_filter) {
    // Sent even while disconnected: a persistent session may still hold the filter on the broker.
    filters_.erase(std::remove(filters_.begin(), filters_.end(), topic_filter), filters_.end());
    inner_.unsubscribe(topic_filter);
}

void ConnectionManager::set_message_handler(MessageHandler handler) { inner_.set_message_handler(std::move(handler)); }

void ConnectionManager::on_connected() {
    for (const auto& filter : filters_) {
        inner_.subscribe(filter);
    }
    for (const auto record : connect_publishes_) {
        if (std::optional<MqttPublish> publish = decode(record.key, record.value)) {
            inner_.publish(*publish);
        }
    }
    state_ = ConnectionState::kReady;
}

void ConnectionManager::on_disconnected() { state_ = ConnectionState::kDisconnected; }

}  // namespace mcp::transport
