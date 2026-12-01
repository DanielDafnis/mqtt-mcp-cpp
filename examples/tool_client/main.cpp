// SPDX-License-Identifier: Apache-2.0
// Calls one tool on one device: reads the target's capabilities and tool list from retained MQTT messages (no
// request sent), then makes the call. Usage: tool_client [device [tool [json-arguments]]], for example
// tool_client esp32-led set_led '{"on":true}'. With no arguments it calls examples/echo_server's "echo" tool.

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <utility>

#include <mqtt/async_client.h>

#include "mcp/mcp.hpp"
#include "mcp/port/paho.hpp"

namespace {

// Broker address from MCP_EXAMPLE_BROKER_HOST / MCP_EXAMPLE_BROKER_PORT, default localhost:1883.
std::string broker_uri() {
    const char* host = std::getenv("MCP_EXAMPLE_BROKER_HOST");
    const char* port = std::getenv("MCP_EXAMPLE_BROKER_PORT");
    return "tcp://" + std::string(host ? host : "localhost") + ":" + std::string(port ? port : "1883");
}

// The device from the command line, else MCP_EXAMPLE_TARGET, else "echo-server".
std::string target_device(int argc, char** argv) {
    if (argc > 1) {
        return argv[1];
    }
    const char* target = std::getenv("MCP_EXAMPLE_TARGET");
    return target ? target : "echo-server";
}

}  // namespace

int main(int argc, char** argv) {
    const std::string target = target_device(argc, argv);
    const std::string tool_name = argc > 2 ? argv[2] : "echo";
    mcp::json::Value arguments = mcp::args().set("text", "hello from tool_client");
    if (argc > 2) {
        arguments = argc > 3 ? mcp::json::Value::parse(argv[3]) : mcp::args();
        if (!arguments.is_object()) {
            std::cerr << "the arguments must be a JSON object, for example '{\"on\":true}'\n";
            return 2;
        }
    }
    if (!mcp::DeviceId::make(target)) {
        std::cerr << "\"" << target << "\" is not a valid device id\n";
        return 2;
    }

    const mcp::DeviceId device_id("tool-client");

    mqtt::async_client client(broker_uri(), std::string(device_id.view()), mqtt::create_options(MQTTVERSION_5));
    // NOLINTNEXTLINE(misc-const-correctness): assigned below; lint has no Paho headers to see that.
    mcp::CorrelationMode mode = mcp::CorrelationMode::Mqtt5Properties;
    std::optional<uint32_t> broker_limit;
    try {
        const auto response = client.connect(mcp::port::paho::build_connect_options({}))->get_connect_response();
        mode = mcp::port::paho::broker_supports_mqtt5(response) ? mcp::CorrelationMode::Mqtt5Properties
                                                                : mcp::CorrelationMode::TopicPair;
        broker_limit = mcp::port::paho::broker_maximum_packet_size(response);
    } catch (const mqtt::exception& e) {
        std::cerr << "connect failed: " << e.what() << " (is a broker running at " << broker_uri() << "?)\n";
        return 1;
    }

    // Paho calls back on its own threads and McpClient is not thread-safe, so the inbox queues every message and
    // connection change, and main() handles them. Every use of mcp_client is then on this one thread.
    mcp::port::paho::PahoTransport transport(client);
    transport.set_broker_maximum_packet_size(broker_limit);
    mcp::ConnectionManager connection_manager(transport);
    mcp::port::paho::Inbox inbox(connection_manager);
    client.set_connected_handler([&](const std::string&) { inbox.on_connected(); });
    client.set_connection_lost_handler([&](const std::string&) { inbox.on_disconnected(); });

    // A device that only calls tools can use McpClient alone, without a server role. McpNode would also work.
    mcp::Implementation client_info;
    client_info.name = "tool-client";
    client_info.version = "0.1.0";
    const mcp::SteadyClock clock;
    mcp::McpClient mcp_client(device_id, mode, clock, mcp::protocol::ClientCapabilities{}, client_info);

    const std::string capability_topic(mcp::transport::topic::capability(target));
    const std::string tools_topic(mcp::transport::topic::tools(target));

    connection_manager.set_message_handler(inbox.handler());

    std::optional<mcp::json::Value> capability_doc;
    std::optional<mcp::json::Value> tools_doc;
    auto process_inbox = [&] {
        inbox.drain([&](const mcp::transport::MqttMessage& message) {
            if (message.topic == capability_topic && !message.payload.empty()) {
                capability_doc = mcp::json::Value::parse(message.payload);
            } else if (message.topic == tools_topic && !message.payload.empty()) {
                tools_doc = mcp::json::Value::parse(message.payload);
            } else if (mcp_client.owns_topic(message.topic)) {
                mcp_client.handle_message(message);
            }
        });
    };

    // The broker replays the target's retained capability and tools documents as soon as we subscribe.
    connection_manager.subscribe(mcp_client.reply_topic_filter());
    connection_manager.subscribe(capability_topic);
    connection_manager.subscribe(tools_topic);
    connection_manager.on_connected();

    // Subscribing is fire-and-forget, so give the retained replay up to half a second to arrive.
    const auto replay_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (!(capability_doc && tools_doc) && std::chrono::steady_clock::now() < replay_deadline) {
        inbox.wait(std::chrono::milliseconds(50));
        process_inbox();
    }
    std::cout << "capabilities (retained, no request sent): "
              << (capability_doc ? capability_doc->dump() : "none -- is " + target + " running?") << "\n";
    std::cout << "tools (retained, no request sent): " << (tools_doc ? tools_doc->dump() : "none") << "\n";

    // Call the tool. The callback runs once, from process_inbox() or tick(): with the reply, or a local failure.
    bool done = false;
    bool succeeded = false;
    const bool sent = mcp_client.call_tool(target, tool_name, std::move(arguments), std::chrono::milliseconds(3000),
                                           connection_manager, [&](const mcp::ToolCallResult& result) {
                                               if (result.ok()) {
                                                   std::cout << tool_name << " replied: " << result.text() << "\n";
                                               } else {
                                                   std::cout << tool_name << " failed: " << result.error_message()
                                                             << "\n";
                                               }
                                               succeeded = result.ok();
                                               done = true;
                                           });
    if (!sent) {
        std::cerr << "could not send the call\n";
        return 1;
    }

    // tick() resolves the call by its deadline at the latest, and wait() returns as soon as a reply is queued.
    while (!done) {
        inbox.wait(mcp_client.tick().value_or(std::chrono::milliseconds(200)));
        process_inbox();
    }

    client.disconnect()->wait();
    return succeeded ? 0 : 1;
}
