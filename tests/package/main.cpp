// SPDX-License-Identifier: Apache-2.0
// Builds and runs against the installed headers and libraries only: a node serving one tool, called in memory.
#include <cstdio>
#include <string_view>

#include "mcp/mcp.hpp"
#ifdef CONSUMER_HAS_PAHO
#include "mcp/port/paho.hpp"
#endif

namespace {

class LoopbackTransport : public mcp::ITransport {
public:
    bool publish(const mcp::transport::MqttPublish&) override { return true; }
    void subscribe(std::string_view) override {}
    void unsubscribe(std::string_view) override {}
    void set_message_handler(mcp::transport::MessageHandler) override {}
};

}  // namespace

int main() {
    LoopbackTransport transport;
    const mcp::SteadyClock clock;
    mcp::Implementation info;
    info.name = "consumer";
    info.version = "1.0";
    mcp::McpNode node("consumer", mcp::CorrelationMode::Mqtt5Properties, transport, clock, info);
    if (!node.add_tool("ping", "Replies.", [] { return "pong"; }) || !node.start()) {
        return 1;
    }
#ifdef CONSUMER_HAS_PAHO
    if (!mcp::port::paho::build_connect_options({}).get_automatic_reconnect()) {
        return 1;
    }
#endif
    // The library and the headers must come from the same release.
    if (std::string_view(mcp::version()) != MCP_VERSION_STRING) {
        return 1;
    }
    std::puts("OK");
    return 0;
}
