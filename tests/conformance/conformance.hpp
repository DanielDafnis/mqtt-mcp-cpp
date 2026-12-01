// SPDX-License-Identifier: Apache-2.0
#pragma once
// Shared by the conformance tests: two device ids, a node on a fake transport, and the wire form of requests.

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "fake/fake_clock.hpp"
#include "fake/fake_transport.hpp"
#include "fake/requests.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

namespace mcp::test {

inline Implementation implementation(std::string_view name) {
    Implementation info;
    info.name = String(name);
    info.version = "1.0";
    return info;
}

// One device: a node wired to its own fake transport through a ConnectionManager, as an application wires it.
struct Device {
    FakeClock clock;
    FakeTransport transport;
    std::unique_ptr<ConnectionManager> manager;
    std::unique_ptr<McpNode> node;

    explicit Device(std::string_view device_id = kServerId, CorrelationMode mode = CorrelationMode::Mqtt5Properties) {
        manager = std::make_unique<ConnectionManager>(transport);
        node = std::make_unique<McpNode>(DeviceId(device_id), mode, *manager, clock, implementation(device_id));
    }

    void start_connected() {
        MCP_CHECK(node->start());
        manager->on_connected();
    }

    // The latest publish on a topic, or nullptr.
    const SentPublish* last_on(std::string_view topic) const {
        const SentPublish* found = nullptr;
        for (const SentPublish& sent : transport.published) {
            if (sent.topic == topic) {
                found = &sent;
            }
        }
        return found;
    }

    std::size_t count_on(std::string_view topic) const {
        return static_cast<std::size_t>(
            std::count_if(transport.published.begin(), transport.published.end(),
                          [topic](const SentPublish& sent) { return sent.topic == topic; }));
    }

    // Delivers a request from `requester` and returns what was published in reply, if anything.
    std::optional<SentPublish> ask(std::string_view payload, std::string_view requester = kClientId) {
        const std::size_t before = transport.published.size();
        transport.deliver(message_for(payload, requester));
        return transport.published.size() > before ? std::optional<SentPublish>(transport.published.back())
                                                   : std::nullopt;
    }

    // The reply text for a well-formed request; empty if none was published.
    std::string ask_text(std::string_view id, std::string_view method, std::string_view params = "") {
        const std::optional<SentPublish> reply = ask(request_json(id, method, params));
        return reply ? reply->payload : std::string();
    }
};

}  // namespace mcp::test
