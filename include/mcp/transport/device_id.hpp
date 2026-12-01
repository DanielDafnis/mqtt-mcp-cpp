// SPDX-License-Identifier: Apache-2.0
#pragma once
// Device ids are [A-Za-z0-9_-]{1,64}, so they can be placed in MQTT topics without adding '/', '+', '#' or '$'.
// A device id is only an address and authenticates nothing; access control comes from broker ACLs and TLS.

#include <optional>
#include <string_view>

#include "mcp/config.hpp"

namespace mcp::transport {

/**
 * Checks a string against the device id grammar.
 * @param id The candidate id.
 * @return True if `id` is 1-64 characters from [A-Za-z0-9_-].
 */
bool is_valid_device_id(std::string_view id);

/// A device's MQTT address, checked against the grammar; anything holding an invalid id stays inert.
class DeviceId {
public:
    /// Creates an invalid (empty) id.
    DeviceId() = default;

    /**
     * Creates an id, invalid if `id` breaks the grammar; use make() to detect that.
     * @param id The id text.
     */
    DeviceId(std::string_view id) {
        if (is_valid_device_id(id)) {
            value_ = String(id);
            valid_ = true;
        }
    }

    /**
     * Same as the string_view constructor, so string literals convert implicitly.
     * @param id The id text.
     */
    DeviceId(const char* id) : DeviceId(std::string_view(id)) {}

    /**
     * Creates an id, reporting invalid input; use this for ids read from config or storage.
     * @param id The id text.
     * @return The id, or nullopt if `id` breaks the grammar.
     */
    static std::optional<DeviceId> make(std::string_view id) {
        if (!is_valid_device_id(id)) return std::nullopt;
        return DeviceId(id);
    }

    /// True if the id satisfies the grammar.
    bool valid() const { return valid_; }

    /// The id text; empty when invalid.
    const String& str() const { return value_; }
    /// The id text as a view; empty when invalid.
    std::string_view view() const { return std::string_view(value_); }

    /// True if both hold the same text; two invalid ids are equal.
    friend bool operator==(const DeviceId& lhs, const DeviceId& rhs) {
        return lhs.valid_ == rhs.valid_ && lhs.value_ == rhs.value_;
    }
    /// True if the ids differ.
    friend bool operator!=(const DeviceId& lhs, const DeviceId& rhs) { return !(lhs == rhs); }

private:
    String value_;
    bool valid_ = false;
};

}  // namespace mcp::transport
