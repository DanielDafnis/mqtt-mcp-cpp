// SPDX-License-Identifier: Apache-2.0
// Binding section 2, addressing: the exact topic strings, the device-id grammar, and what is treated as foreign.
#include <optional>
#include <string>

#include "conformance.hpp"

using mcp::CorrelationMode;
using mcp::test::Device;
using mcp::test::SentPublish;
namespace topic = mcp::transport::topic;

namespace {

// [B2.1] Every topic in the table, byte for byte.
void test_b2_1_topic_table() {
    MCP_CONFORM("B2.1", topic::request("dev", "me", CorrelationMode::Mqtt5Properties) == "mcp/dev/rpc/request");
    MCP_CONFORM("B2.1", topic::request("dev", "me", CorrelationMode::TopicPair) == "mcp/dev/rpc/request/me");
    MCP_CONFORM("B2.1", topic::response("me", "dev", CorrelationMode::Mqtt5Properties) == "mcp/me/rpc/response");
    MCP_CONFORM("B2.1", topic::response("me", "dev", CorrelationMode::TopicPair) == "mcp/me/rpc/response/dev");
    MCP_CONFORM("B2.1", topic::presence("dev") == "mcp/dev/presence");
    MCP_CONFORM("B2.1", topic::capability("dev") == "mcp/dev/capability");
    MCP_CONFORM("B2.1", topic::tools("dev") == "mcp/dev/tools");
    MCP_CONFORM("B2.1", topic::resources("dev") == "mcp/dev/resources");
    MCP_CONFORM("B2.1", topic::prompts("dev") == "mcp/dev/prompts");
    MCP_CONFORM("B2.1", *topic::resource("dev", "temp") == "mcp/dev/res/temp");
}

// [B2.2] The discovery filters.
void test_b2_2_discovery_filters() {
    MCP_CONFORM("B2.2", topic::presence_filter() == "mcp/+/presence");
    MCP_CONFORM("B2.2", topic::capability_filter() == "mcp/+/capability");
    MCP_CONFORM("B2.2", topic::tools_filter() == "mcp/+/tools");
    MCP_CONFORM("B2.2", topic::resources_filter() == "mcp/+/resources");
    MCP_CONFORM("B2.2", topic::prompts_filter() == "mcp/+/prompts");
}

// [B2.3] [A-Za-z0-9_-]{1,64} and nothing else.
void test_b2_3_device_id_grammar() {
    using mcp::transport::is_valid_device_id;
    MCP_CONFORM("B2.3", is_valid_device_id("a"));
    MCP_CONFORM("B2.3", is_valid_device_id("Sensor_7-b"));
    MCP_CONFORM("B2.3", is_valid_device_id(std::string(64, 'x')));
    MCP_CONFORM("B2.3", !is_valid_device_id(""));
    MCP_CONFORM("B2.3", !is_valid_device_id(std::string(65, 'x')));
    for (const char* bad : {"a/b", "a+b", "a#b", "$sys", "a b", "a.b", "caf\xc3\xa9", "a\nb"}) {
        MCP_CONFORM("B2.3", !is_valid_device_id(bad));
    }
    // Parsing validates what it extracts from the wire.
    MCP_CONFORM("B2.3", !topic::device_from_presence("mcp/a.b/presence").has_value());
    MCP_CONFORM("B2.3", topic::device_from_presence("mcp/a_b/presence") == mcp::String("a_b"));
}

// [B2.4] A wildcard or otherwise invalid segment in a published topic makes the topic foreign.
void test_b2_4_wildcards_in_a_published_topic_are_foreign() {
    MCP_CONFORM("B2.4", !topic::device_from_presence("mcp/+/presence").has_value());
    MCP_CONFORM("B2.4", !topic::device_from_capability("mcp/#/capability").has_value());
    MCP_CONFORM("B2.4", !topic::device_from_tools("mcp/+/tools").has_value());
    MCP_CONFORM("B2.4", !topic::device_from_response("mcp/+/rpc/response").has_value());
    MCP_CONFORM("B2.4",
                !topic::requester_from_request("mcp/device-a/rpc/request/+", CorrelationMode::TopicPair).has_value());
    MCP_CONFORM("B2.4", !topic::is_request("device-a", CorrelationMode::TopicPair, "mcp/device-a/rpc/request/#"));
    for (const char* bad : {"+", "#", "bad.id", "bad id"}) {
        const std::string segment = std::string("/") + bad;
        MCP_CONFORM("B2.4", !topic::is_request("b", CorrelationMode::TopicPair, "mcp/b/rpc/request" + segment));
        MCP_CONFORM("B2.4", !topic::is_response("a", CorrelationMode::TopicPair, "mcp/a/rpc/response" + segment));
    }

    // A request published with a wildcard as its requester never reaches a tool.
    Device pair_device(mcp::test::kServerId, CorrelationMode::TopicPair);
    int calls = 0;
    MCP_CHECK(pair_device.node->add_tool("run", "Runs.", [&calls] {
        ++calls;
        return "ok";
    }));
    pair_device.start_connected();
    mcp::transport::MqttMessage wildcard_request;
    wildcard_request.topic = "mcp/device-a/rpc/request/+";
    wildcard_request.payload.assign(mcp::test::request_json("1", "tools/call", R"("name":"run",)"));
    MCP_CONFORM("B2.4", !pair_device.node->route(wildcard_request));
    MCP_CONFORM("B2.4", calls == 0);

    Device device;
    int presence_seen = 0;
    device.node->subscribe_presence([&presence_seen](const mcp::protocol::PeerPresence&) { ++presence_seen; });
    device.start_connected();
    mcp::transport::MqttMessage message;
    message.topic = "mcp/+/presence";
    message.payload.assign(R"({"deviceId":"+","componentType":"server","implementation":{"name":"x","version":"1"},)"
                           R"("protocolVersion":"2026-07-28","capabilityTopic":"mcp/+/capability"})");
    MCP_CONFORM("B2.4", !device.node->route(message));
    MCP_CONFORM("B2.4", presence_seen == 0);
}

// [B2.5] The device id addresses; the self-reported Implementation plays no part in routing.
void test_b2_5_identity_is_not_used_for_routing() {
    // Two devices reporting the same Implementation are still two addresses.
    MCP_CONFORM("B2.5", topic::presence("device-a") != topic::presence("device-b"));

    Device device;
    MCP_CHECK(device.node->add_tool("ping", "Replies.", [] { return "pong"; }));
    device.start_connected();
    // clientInfo claims to be another device; the reply still goes to the topic the request named.
    const std::string payload =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"ping","arguments":{},)"
        R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
        R"("io.modelcontextprotocol/clientInfo":{"name":"device-b","version":"9"},)"
        R"("io.modelcontextprotocol/clientCapabilities":{}}}})";
    const std::optional<SentPublish> reply = device.ask(payload, "client-1");
    MCP_CONFORM("B2.5", reply.has_value() && reply->topic == "mcp/client-1/rpc/response");
    MCP_CONFORM("B2.5", reply.has_value() && mcp::test::contains(reply->payload, "pong"));
}

// [B2.6] The one unbounded segment is bounded by refusing, never by truncating.
void test_b2_6_resource_topic_is_bounded() {
    const std::string prefix = "mcp/dev/res/";
    const std::string longest(MCP_MAX_TOPIC_LEN - prefix.size(), 'r');
    const std::optional<mcp::String> at_bound = topic::resource("dev", longest);
    MCP_CONFORM("B2.6", at_bound.has_value() && at_bound->size() == MCP_MAX_TOPIC_LEN);
    MCP_CONFORM("B2.6", !topic::resource("dev", longest + "r").has_value());
}

}  // namespace

int main() {
    test_b2_1_topic_table();
    test_b2_2_discovery_filters();
    test_b2_3_device_id_grammar();
    test_b2_4_wildcards_in_a_published_topic_are_foreign();
    test_b2_5_identity_is_not_used_for_routing();
    test_b2_6_resource_topic_is_bounded();
    return mcp::test::summarize();
}
