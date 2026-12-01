// SPDX-License-Identifier: Apache-2.0
// The Paho port's connect options: binding item B1.7, the Maximum Packet Size this client advertises.
#include "mcp/port/paho.hpp"
#include "test_util.hpp"

namespace {

void test_b1_7_maximum_packet_size_is_advertised() {
    mcp::port::paho::ConnectSettings settings;
    MCP_CONFORM("B1.7", settings.maximum_packet_size == MCP_MAX_PAYLOAD_BYTES + 2 * MCP_MAX_TOPIC_LEN + 256);
    const mqtt::properties advertised = mcp::port::paho::build_connect_options(settings).get_properties();
    MCP_CONFORM("B1.7", advertised.contains(mqtt::property::MAXIMUM_PACKET_SIZE));
    MCP_CONFORM("B1.7",
                mqtt::get<uint32_t>(advertised, mqtt::property::MAXIMUM_PACKET_SIZE) == settings.maximum_packet_size);

    // Zero is a protocol error in CONNECT, so it means "advertise nothing".
    settings.maximum_packet_size = 0;
    MCP_CONFORM("B1.7", !mcp::port::paho::build_connect_options(settings).get_properties().contains(
                            mqtt::property::MAXIMUM_PACKET_SIZE));
}

}  // namespace

int main() {
    test_b1_7_maximum_packet_size_is_advertised();
    return mcp::test::summarize();
}
