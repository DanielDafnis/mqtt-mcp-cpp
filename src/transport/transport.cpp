// SPDX-License-Identifier: Apache-2.0
#include "mcp/transport/transport.hpp"

#include <cstring>

namespace mcp::transport {

namespace {

// MQTT 5.0 §1.5.5 Variable Byte Integer.
size_t varint_size(size_t value) {
    if (value < 128) {
        return 1;
    }
    if (value < 16384) {
        return 2;
    }
    return value < 2097152 ? 3 : 4;
}

// A UTF-8 string or binary data field: two length bytes, then the bytes.
size_t prefixed(size_t length) { return 2 + length; }

// Length of the NUL-terminated field starting at `data`; every field in a UserProperties buffer ends in one.
size_t field_length(const char* data) { return std::strlen(data); }

}  // namespace

UserProperty UserProperties::const_iterator::operator*() const {
    const char* key = data_ + position_;
    const size_t key_size = field_length(key);
    const char* value = key + key_size + 1;
    return UserProperty{std::string_view(key, key_size), std::string_view(value, field_length(value))};
}

UserProperties::const_iterator& UserProperties::const_iterator::operator++() {
    const UserProperty entry = **this;
    position_ += entry.key.size() + 1 + entry.value.size() + 1;
    return *this;
}

bool UserProperties::add(std::string_view key, std::string_view value) {
    // A NUL inside a field would split it in two; MQTT 5 forbids one in a UTF-8 string anyway.
    if (key.find('\0') != std::string_view::npos || value.find('\0') != std::string_view::npos) {
        return false;
    }
    const size_t needed = key.size() + 1 + value.size() + 1;
    if (count_ >= MCP_MAX_USER_PROPERTIES || needed > MCP_MAX_USER_PROPERTY_BYTES - data_.size()) {
        return false;
    }
    const char nul = '\0';
    data_.append(key);
    data_.append(std::string_view(&nul, 1));
    data_.append(value);
    data_.append(std::string_view(&nul, 1));
    ++count_;
    return true;
}

UserProperty UserProperties::operator[](size_t index) const {
    if (index >= count_) {
        return UserProperty{};
    }
    auto it = begin();
    for (size_t i = 0; i < index; ++i) {
        ++it;
    }
    return *it;
}

size_t encoded_publish_size(const MqttPublish& message) {
    // MQTT 5.0 §3.3.2.3: each property is a one-byte identifier plus its value.
    size_t properties = 0;
    if (message.message_expiry_interval) {
        properties += 1 + 4;
    }
    if (message.response_topic) {
        properties += 1 + prefixed(message.response_topic->size());
    }
    if (message.correlation_data) {
        properties += 1 + prefixed(message.correlation_data->size());
    }
    for (const auto& user_property : message.user_properties) {
        properties += 1 + prefixed(user_property.key.size()) + prefixed(user_property.value.size());
    }
    const size_t packet_identifier = message.qos > 0 ? 2 : 0;
    const size_t remaining = prefixed(message.topic.size()) + packet_identifier + varint_size(properties) + properties +
                             message.payload.size();
    return 1 + varint_size(remaining) + remaining;
}

}  // namespace mcp::transport
