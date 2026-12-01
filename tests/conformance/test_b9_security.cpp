// SPDX-License-Identifier: Apache-2.0
// Binding section 9, security. Everything but B9.4 is deployment guidance (EXEMPT). B9.4: nothing in a payload
// authorizes anything; routing uses topics alone, so only the broker's ACL can protect a device id.
#include <optional>
#include <string>

#include "conformance.hpp"

using mcp::test::Device;
using mcp::test::request_json;
using mcp::test::SentPublish;

namespace {

void test_b9_4_identity_comes_from_the_topic_not_the_payload() {
    // A well-formed id copying a real device's is accepted here: only the broker can stop it.
    MCP_CONFORM("B9.4", mcp::transport::is_valid_device_id("device-a"));

    // Replies are addressed from topics and properties alone; there is no credential to pass or check.
    mcp::transport::MqttMessage message;
    message.topic = "mcp/device-a/rpc/request";
    message.response_topic = mcp::String("mcp/anyone/rpc/response");
    const std::optional<mcp::transport::MqttPublish> reply = mcp::transport::reply_target("device-a", message);
    MCP_CONFORM("B9.4", reply.has_value() && reply->topic == "mcp/anyone/rpc/response");

    // A payload that claims a privileged identity changes nothing about how the request is handled.
    Device device;
    MCP_CHECK(device.node->add_tool("ping", "Replies.", [] { return "pong"; }));
    device.start_connected();
    const std::string plain = request_json("1", "tools/call", R"("name":"ping","arguments":{},)");
    const std::string claiming =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"ping","arguments":{},)"
        R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
        R"("io.modelcontextprotocol/clientInfo":{"name":"admin","version":"1"},)"
        R"("io.modelcontextprotocol/clientCapabilities":{}}}})";
    const std::optional<SentPublish> first = device.ask(plain, "client-1");
    const std::optional<SentPublish> second = device.ask(claiming, "client-2");
    MCP_CONFORM("B9.4", first.has_value() && second.has_value() && first->payload == second->payload);
}

}  // namespace

int main() {
    test_b9_4_identity_comes_from_the_topic_not_the_payload();
    return mcp::test::summarize();
}
