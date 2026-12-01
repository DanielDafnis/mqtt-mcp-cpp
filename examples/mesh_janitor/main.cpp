// SPDX-License-Identifier: Apache-2.0
// Runs beside the broker and tidies it: a device's discovery documents never expire, so this clears those of a
// device that has been offline for a long time, and those of every offline device when it is stopped with Ctrl+C.
// Usage: mesh_janitor [seconds-offline-before-clearing], default 86400 (one day).

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include <mqtt/async_client.h>

#include "janitor.hpp"
#include "mcp/mcp.hpp"
#include "mcp/port/paho.hpp"

namespace {

volatile std::sig_atomic_t g_stop = 0;

void handle_signal(int) { g_stop = 1; }

// Broker address from MCP_EXAMPLE_BROKER_HOST / MCP_EXAMPLE_BROKER_PORT, default localhost:1883.
std::string broker_uri() {
    const char* host = std::getenv("MCP_EXAMPLE_BROKER_HOST");
    const char* port = std::getenv("MCP_EXAMPLE_BROKER_PORT");
    return "tcp://" + std::string(host ? host : "localhost") + ":" + std::string(port ? port : "1883");
}

// An empty retained message makes the broker delete what it holds on the topic.
void clear(mcp::ITransport& transport, const std::vector<std::string>& topics) {
    for (const std::string& topic : topics) {
        mcp::transport::MqttPublish publish;
        publish.topic = topic;
        publish.retain = true;
        std::cout << (transport.publish(publish) ? "cleared " : "could not clear ") << topic << "\n";
    }
}

}  // namespace

int main(int argc, char** argv) {
    long offline_seconds = 86400;
    if (argc > 1) {
        char* end = nullptr;
        offline_seconds = std::strtol(argv[1], &end, 10);
        if (end == argv[1] || *end != '\0' || offline_seconds < 1) {
            std::cerr << "usage: mesh_janitor [seconds-offline-before-clearing]\n";
            return 2;
        }
    }
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    mqtt::async_client client(broker_uri(), "mesh-janitor", mqtt::create_options(MQTTVERSION_5));
    try {
        client.connect(mcp::port::paho::build_connect_options({}))->wait();
    } catch (const mqtt::exception& e) {
        std::cerr << "connect failed: " << e.what() << " (is a broker running at " << broker_uri() << "?)\n";
        return 1;
    }

    // The inbox moves Paho's messages to this thread. The clears go straight to the transport: ConnectionManager
    // would remember them as this client's own retained documents and send them again after every reconnect.
    mcp::port::paho::PahoTransport transport(client);
    mcp::ConnectionManager connection_manager(transport);
    mcp::port::paho::Inbox inbox(connection_manager);
    client.set_connected_handler([&](const std::string&) { inbox.on_connected(); });
    client.set_connection_lost_handler([&](const std::string&) { inbox.on_disconnected(); });
    connection_manager.set_message_handler(inbox.handler());

    namespace topic = mcp::transport::topic;
    connection_manager.subscribe(topic::presence_filter());
    connection_manager.subscribe(topic::capability_filter());
    connection_manager.subscribe(topic::tools_filter());
    connection_manager.subscribe(topic::resources_filter());
    connection_manager.subscribe(topic::prompts_filter());
    connection_manager.on_connected();

    mesh_janitor::Janitor janitor{std::chrono::seconds(offline_seconds)};
    std::cout << "mesh-janitor on " << broker_uri() << ": clears a device's documents after " << offline_seconds
              << " s offline. Ctrl+C to stop.\n";

    while (g_stop == 0) {
        inbox.wait(std::chrono::seconds(1));
        const auto now = std::chrono::steady_clock::now();
        inbox.drain([&](const mcp::transport::MqttMessage& message) { janitor.on_message(message, now); });
        clear(transport, janitor.sweep(now));
    }

    std::cout << "shutting down: clearing the documents of offline devices\n";
    clear(transport, janitor.shutdown(std::chrono::steady_clock::now()));
    client.disconnect()->wait();
    return 0;
}
