// SPDX-License-Identifier: Apache-2.0
// Binding section 1, connection establishment. B1.1 to B1.3 are EXEMPT (broker and deployer behaviour); B1.7 is
// checked with the Paho port in tests/paho/.
#include <string>
#include <vector>

#include "conformance.hpp"

using mcp::test::Device;
using mcp::test::SentPublish;

namespace {

// [B1.4] Recovery after a reconnect must not depend on the broker having kept the session.
void test_b1_4_state_is_replayed_on_every_connect() {
    Device device;
    device.start_connected();
    const std::vector<std::string> first_subscriptions = device.transport.subscribed;
    const std::size_t first_presence = device.count_on("mcp/device-a/presence");
    MCP_CONFORM("B1.4", !first_subscriptions.empty());
    MCP_CONFORM("B1.4", first_presence == 1);

    // The broker may have lost everything; the node cannot tell, so everything is sent again.
    device.manager->on_disconnected();
    device.manager->on_connected();
    MCP_CONFORM("B1.4", device.transport.subscribed.size() == 2 * first_subscriptions.size());
    MCP_CONFORM("B1.4", device.count_on("mcp/device-a/presence") == 2);
    MCP_CONFORM("B1.4", device.count_on("mcp/device-a/capability") == 2);
}

// [B1.5] The Last Will is an empty, retained publish to the device's own presence topic, at the presence QoS.
void test_b1_5_last_will_clears_presence() {
    const mcp::transport::MqttPublish will = mcp::node::presence_offline("device-a");
    MCP_CONFORM("B1.5", will.topic == "mcp/device-a/presence");
    MCP_CONFORM("B1.5", will.payload.empty());
    MCP_CONFORM("B1.5", will.retain);
    MCP_CONFORM("B1.5", will.qos == 1);

    Device device;
    device.start_connected();
    const SentPublish* online = device.last_on("mcp/device-a/presence");
    MCP_CONFORM("B1.5", online != nullptr && online->qos == will.qos);
}

// [B1.6] An id that fails the grammar is never turned into a topic: the node stays off the broker.
void test_b1_6_invalid_device_id_builds_no_topic() {
    MCP_CONFORM("B1.6", !mcp::DeviceId::make("has/slash").has_value());
    MCP_CONFORM("B1.6", !mcp::DeviceId("has+plus").valid());
    MCP_CONFORM("B1.6", mcp::DeviceId("has+plus").view().empty());

    Device device("bad/id");
    device.start_connected();
    MCP_CONFORM("B1.6", device.transport.published.empty());
    MCP_CONFORM("B1.6", device.transport.subscribed.empty());
    MCP_CONFORM("B1.6", !device.transport.has_handler());
}

}  // namespace

int main() {
    test_b1_4_state_is_replayed_on_every_connect();
    test_b1_5_last_will_clears_presence();
    test_b1_6_invalid_device_id_builds_no_topic();
    return mcp::test::summarize();
}
