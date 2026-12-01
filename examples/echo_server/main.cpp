// SPDX-License-Identifier: Apache-2.0
// The smallest complete MCP server over MQTT: one "echo" tool, served until Ctrl+C. examples/tool_client calls it.
// Build: cmake -B build -DMCP_BUILD_EXAMPLES=ON && cmake --build build. Run: ./build/examples/echo_server

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>

#include <mqtt/async_client.h>

#include "mcp/mcp.hpp"
#include "mcp/port/paho.hpp"

namespace {

std::atomic<bool> g_stop{false};
void handle_sigint(int) { g_stop = true; }

// Broker address from MCP_EXAMPLE_BROKER_HOST / MCP_EXAMPLE_BROKER_PORT, default localhost:1883.
std::string broker_uri() {
    const char* host = std::getenv("MCP_EXAMPLE_BROKER_HOST");
    const char* port = std::getenv("MCP_EXAMPLE_BROKER_PORT");
    return "tcp://" + std::string(host ? host : "localhost") + ":" + std::string(port ? port : "1883");
}

}  // namespace

int main() {
    std::signal(SIGINT, handle_sigint);

    // This device's MQTT address. Ids read from config should go through DeviceId::make(), which can fail.
    const mcp::DeviceId device_id("echo-server");
    const std::string client_id(device_id.view());

    // 1. Connect. The Last Will clears this device's retained presence if the process dies without disconnecting.
    mqtt::async_client client(broker_uri(), client_id, mqtt::create_options(MQTTVERSION_5));
    const mcp::transport::MqttPublish offline_presence = mcp::node::presence_offline(device_id.view());
    mcp::port::paho::ConnectSettings connect_settings;
    connect_settings.will = mcp::port::paho::LastWill{offline_presence.topic, mcp::Payload(offline_presence.payload),
                                                      offline_presence.qos, offline_presence.retain};
    mcp::CorrelationMode mode = mcp::CorrelationMode::Mqtt5Properties;
    std::optional<uint32_t> broker_limit;
    try {
        const auto response =
            client.connect(mcp::port::paho::build_connect_options(connect_settings))->get_connect_response();
        mode = mcp::port::paho::broker_supports_mqtt5(response) ? mcp::CorrelationMode::Mqtt5Properties
                                                                : mcp::CorrelationMode::TopicPair;
        broker_limit = mcp::port::paho::broker_maximum_packet_size(response);
    } catch (const mqtt::exception& e) {
        std::cerr << "connect failed: " << e.what() << " (is a broker running at " << broker_uri() << "?)\n";
        return 1;
    }

    // 2. Adapt the client: PahoTransport speaks to Paho, ConnectionManager resubscribes after a reconnect.
    // Paho calls back on its own threads and the node is not thread-safe, so the inbox queues every message and
    // connection change for the run loop below. The node is then only ever used from main().
    mcp::port::paho::PahoTransport transport(client);
    transport.set_broker_maximum_packet_size(broker_limit);
    mcp::ConnectionManager connection_manager(transport);
    mcp::port::paho::Inbox inbox(connection_manager);
    client.set_connected_handler([&](const std::string&) { inbox.on_connected(); });
    client.set_connection_lost_handler([&](const std::string&) { inbox.on_disconnected(); });

    // 3. The node: this device's address plus its MCP identity, which peers see in discovery.
    mcp::Implementation server_info;
    server_info.name = "echo-server";
    server_info.version = "0.1.0";
    server_info.description = "mqtt-mcp-cpp example: echoes its \"text\" argument back";
    mcp::SteadyClock clock;
    mcp::McpNode node(device_id, mode, connection_manager, clock, server_info);

    // 4. The tool: a name, a description, its arguments, and the code that runs when it is called.
    // A refused tool would simply be missing from the device, so the result says whether and why.
    const mcp::AddToolResult added = node.add_tool("echo", "Echoes the \"text\" argument back, unchanged.",
                                                   mcp::schema().required("text", mcp::text("the text to echo back")),
                                                   [](const mcp::ToolArgs& args) { return args.get_string("text"); });
    if (!added) {
        std::cerr << "the echo tool was refused: " << to_string(added.error()) << "\n";
        return 1;
    }

    // 5. Start serving. start() makes the node the message handler; the inbox takes its place before the first
    // on_connected() subscribes to anything, so no message can arrive on Paho's thread.
    if (const mcp::CatalogueResult started = node.start(); !started) {
        std::cerr << "a list is too large to publish: " << to_string(started.error()) << "\n";
    }
    connection_manager.set_message_handler(inbox.handler());
    connection_manager.on_connected();
    std::cout << "echo-server listening as \"" << client_id << "\" (" << broker_uri() << "). Ctrl+C to stop.\n";

    // 6. The run loop. The library has no thread of its own: tick() expires timeouts and says how long to wait,
    // and drain() hands the queued messages to the node. After a broker restart Paho reconnects by itself.
    while (!g_stop) {
        inbox.wait(std::min(node.tick().value_or(std::chrono::milliseconds(200)), std::chrono::milliseconds(200)));
        inbox.drain([&node](const mcp::transport::MqttMessage& message) { node.route(message); });
    }

    std::cout << "shutting down...\n";
    client.disconnect()->wait();
    return 0;
}
