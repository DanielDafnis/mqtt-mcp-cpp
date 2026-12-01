// SPDX-License-Identifier: Apache-2.0
#pragma once
// Decides which retained discovery documents to clear. A device's documents stay on the broker with no expiry,
// so something has to remove those of a device that is gone for good. No MQTT here: main.cpp feeds it messages.

#include <array>
#include <chrono>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mcp/mcp.hpp"

namespace mesh_janitor {

/// Tracks which devices are offline and which documents they left behind.
class Janitor {
public:
    /// The clock every decision is made against; tests pass their own time points.
    using TimePoint = std::chrono::steady_clock::time_point;

    /// How long a device must have been offline before shutdown() clears it, so a start-up replay can finish.
    static constexpr std::chrono::seconds kSettleTime{10};

    /**
     * Creates a janitor.
     * @param offline_grace How long a device may be offline before its documents are cleared.
     */
    explicit Janitor(std::chrono::seconds offline_grace) : offline_grace_(offline_grace) {}

    /**
     * Records one message from the discovery topics; anything else is ignored.
     * @param message A presence, capability, tools, resources or prompts message.
     * @param now The current time.
     */
    void on_message(const mcp::transport::MqttMessage& message, TimePoint now) {
        namespace topic = mcp::transport::topic;
        const std::string_view name(message.topic);
        const bool has_content = !message.payload.empty();
        if (const auto device = topic::device_from_presence(name)) {
            on_presence(std::string(std::string_view(*device)), has_content, now);
            return;
        }
        const std::array<std::optional<mcp::String>, kKinds> owners = {
            topic::device_from_capability(name), topic::device_from_tools(name), topic::device_from_resources(name),
            topic::device_from_prompts(name)};
        for (std::size_t kind = 0; kind < kKinds; ++kind) {
            if (owners.at(kind)) {
                on_document(std::string(std::string_view(*owners.at(kind))), kind, has_content, now);
                return;
            }
        }
    }

    /**
     * Finds the documents of devices that have been offline for the whole grace period, and forgets those devices.
     * @param now The current time.
     * @return The topics to clear: publish an empty retained message to each.
     */
    std::vector<std::string> sweep(TimePoint now) { return collect(now, offline_grace_); }

    /**
     * Finds the documents of every device that is offline now, for a clean shutdown.
     * @param now The current time.
     * @return The topics to clear. Devices seen offline for less than kSettleTime are left alone.
     */
    std::vector<std::string> shutdown(TimePoint now) {
        return collect(now, offline_grace_ < kSettleTime ? offline_grace_ : kSettleTime);
    }

    /// How many devices are being tracked.
    std::size_t tracked() const { return devices_.size(); }

private:
    static constexpr std::size_t kKinds = 4;

    struct Device {
        bool online = false;
        TimePoint offline_since;
        std::array<bool, kKinds> has_document{};

        bool has_documents() const {
            for (const bool present : has_document) {
                if (present) {
                    return true;
                }
            }
            return false;
        }
    };

    void on_presence(const std::string& device, bool online, TimePoint now) {
        const auto found = devices_.find(device);
        if (online) {
            devices_[device].online = true;
        } else if (found != devices_.end()) {
            found->second.online = false;
            found->second.offline_since = now;
            forget_if_empty(found);
        }
    }

    void on_document(const std::string& device, std::size_t kind, bool has_content, TimePoint now) {
        auto found = devices_.find(device);
        if (found == devices_.end()) {
            if (!has_content) {
                return;
            }
            // A document with no presence seen yet: offline from now, until a presence message says otherwise.
            found = devices_.emplace(device, Device{}).first;
            found->second.offline_since = now;
        }
        found->second.has_document.at(kind) = has_content;
        forget_if_empty(found);
    }

    void forget_if_empty(std::map<std::string, Device>::iterator device) {
        if (!device->second.online && !device->second.has_documents()) {
            devices_.erase(device);
        }
    }

    std::vector<std::string> collect(TimePoint now, std::chrono::seconds offline_for) {
        namespace topic = mcp::transport::topic;
        std::vector<std::string> topics;
        for (auto device = devices_.begin(); device != devices_.end();) {
            const Device& state = device->second;
            if (state.online || now - state.offline_since < offline_for) {
                ++device;
                continue;
            }
            const std::array<mcp::String, kKinds> names = {topic::capability(device->first),
                                                           topic::tools(device->first), topic::resources(device->first),
                                                           topic::prompts(device->first)};
            for (std::size_t kind = 0; kind < kKinds; ++kind) {
                if (state.has_document.at(kind)) {
                    topics.emplace_back(std::string_view(names.at(kind)));
                }
            }
            device = devices_.erase(device);
        }
        return topics;
    }

    std::chrono::seconds offline_grace_;
    std::map<std::string, Device> devices_;
};

}  // namespace mesh_janitor
