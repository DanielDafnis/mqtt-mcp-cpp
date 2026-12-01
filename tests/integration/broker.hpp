// SPDX-License-Identifier: Apache-2.0
#pragma once
// A device on a real broker, wired the way the examples wire one: Paho, ConnectionManager, an Inbox, and a node
// used only from the test's thread. The broker is MCP_TEST_BROKER (default tcp://localhost:1883).

#include <unistd.h>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>

#include <mqtt/async_client.h>

#include "mcp/mcp.hpp"
#include "mcp/port/paho.hpp"

namespace mcp::test {

inline std::string broker_uri() {
    const char* uri = std::getenv("MCP_TEST_BROKER");
    return uri != nullptr ? uri : "tcp://localhost:1883";
}

// Device ids unique to this process, so runs never see each other's retained documents.
inline std::string unique_id(const std::string& role) { return "it" + std::to_string(::getpid()) + "-" + role; }

struct BrokerDevice {
    std::string id;
    mqtt::async_client client;
    port::paho::PahoTransport transport;
    ConnectionManager manager;
    port::paho::Inbox inbox;
    SteadyClock clock;
    McpNode node;

    explicit BrokerDevice(const std::string& device_id, CorrelationMode mode = CorrelationMode::Mqtt5Properties)
        : id(device_id),
          client(broker_uri(), device_id, mqtt::create_options(MQTTVERSION_5)),
          transport(client),
          manager(transport),
          inbox(manager),
          node(DeviceId(device_id), mode, manager, clock, implementation(device_id)) {}

    ~BrokerDevice() {
        try {
            if (client.is_connected()) {
                client.disconnect()->wait();
            }
        } catch (const mqtt::exception&) {
        }
    }

    static Implementation implementation(const std::string& name) {
        Implementation info;
        info.name = name;
        info.version = "1.0";
        return info;
    }

    // Connects, then routes Paho's callbacks through the inbox; the first connect is reported by hand.
    bool connect(port::paho::ConnectSettings settings = {}) {
        const transport::MqttPublish will = node::presence_offline(id);
        settings.will = port::paho::LastWill{will.topic, Payload(will.payload), will.qos, will.retain};
        try {
            client.connect(port::paho::build_connect_options(settings))->wait();
        } catch (const mqtt::exception&) {
            return false;
        }
        client.set_connected_handler([this](const std::string&) { inbox.on_connected(); });
        client.set_connection_lost_handler([this](const std::string&) { inbox.on_disconnected(); });
        return true;
    }

    bool start() {
        if (!node.start()) {
            return false;
        }
        manager.set_message_handler(inbox.handler());
        manager.on_connected();
        return true;
    }

    // Handles messages and timeouts until `done` is true or `limit` passes; returns `done()`.
    bool pump_until(const std::function<bool()>& done, std::chrono::milliseconds limit = std::chrono::seconds(5)) {
        const auto deadline = std::chrono::steady_clock::now() + limit;
        while (!done() && std::chrono::steady_clock::now() < deadline) {
            pump(std::chrono::milliseconds(20));
        }
        return done();
    }

    void pump(std::chrono::milliseconds wait) {
        inbox.wait(std::min(node.tick().value_or(wait), wait));
        inbox.drain([this](const transport::MqttMessage& message) { node.route(message); });
    }

    // Clears this device's retained topics, so the broker keeps nothing from the test.
    void clear_retained() {
        for (const String& topic :
             {transport::topic::presence(id), transport::topic::capability(id), transport::topic::tools(id),
              transport::topic::resources(id), transport::topic::prompts(id)}) {
            try {
                client.publish(std::string(topic), "", 0, 1, true)->wait();
            } catch (const mqtt::exception&) {
            }
        }
    }
};

}  // namespace mcp::test
