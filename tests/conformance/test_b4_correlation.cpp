// SPDX-License-Identifier: Apache-2.0
// Binding section 4, correlation: how a request names its reply address in each mode, and what is discarded.
#include <optional>
#include <string>

#include "conformance.hpp"

using mcp::CorrelationMode;
using mcp::test::as_delivered;
using mcp::test::contains;
using mcp::test::Device;
using mcp::test::request_json;
using mcp::test::SentPublish;

namespace {

const char kPing[] = R"("name":"ping","arguments":{},)";

void serve_ping(Device& device) {
    MCP_CHECK(device.node->add_tool("ping", "Replies.", [] { return "pong"; }));
    device.start_connected();
}

// The request a client in `mode` publishes for one call to device-a.
SentPublish request_from(Device& client) {
    client.start_connected();
    client.transport.published.clear();
    MCP_CHECK(client.node->call_tool("device-a", "ping", mcp::args(), std::chrono::seconds(3),
                                     [](const mcp::ToolCallResult&) {}));
    return client.transport.published.back();
}

std::string id_text(const SentPublish& request) {
    return std::string(
        std::string_view(mcp::jsonrpc::id_to_string(mcp::jsonrpc::parse(request.payload).request()->id)));
}

// [B4.1] The mode belongs to the connection: every request a node sends uses the one it was built with.
void test_b4_1_one_mode_per_connection() {
    Device mqtt5("client-1", CorrelationMode::Mqtt5Properties);
    const SentPublish first = request_from(mqtt5);
    MCP_CHECK(mqtt5.node->call_tool("device-a", "ping", mcp::args(), std::chrono::seconds(3),
                                    [](const mcp::ToolCallResult&) {}));
    const SentPublish second = mqtt5.transport.published.back();
    MCP_CONFORM("B4.1", first.topic == "mcp/device-a/rpc/request" && second.topic == first.topic);
    MCP_CONFORM("B4.1", first.response_topic.has_value() && second.response_topic.has_value());

    Device pair("client-1", CorrelationMode::TopicPair);
    const SentPublish fallback = request_from(pair);
    MCP_CONFORM("B4.1", fallback.topic == "mcp/device-a/rpc/request/client-1");
    MCP_CONFORM("B4.1", !fallback.response_topic.has_value() && !fallback.correlation_data.has_value());
}

// [B4.2] MQTT 5 mode: the request carries both properties, and the responder copies both unchanged.
void test_b4_2_mqtt5_properties_mode() {
    Device client("client-1");
    const SentPublish request = request_from(client);
    MCP_CONFORM("B4.2", request.topic == "mcp/device-a/rpc/request");
    MCP_CONFORM("B4.2", request.response_topic == std::string("mcp/client-1/rpc/response"));
    MCP_CONFORM("B4.2", request.correlation_data == id_text(request));

    Device server;
    serve_ping(server);
    const std::size_t before = server.transport.published.size();
    server.transport.deliver(as_delivered(request));
    MCP_CONFORM("B4.2", server.transport.published.size() == before + 1);
    const SentPublish reply = server.transport.published.back();
    MCP_CONFORM("B4.2", reply.topic == *request.response_topic);
    MCP_CONFORM("B4.2", reply.correlation_data == request.correlation_data);
    MCP_CONFORM("B4.2", id_text(request) == std::string_view(mcp::jsonrpc::id_to_string(
                                                mcp::jsonrpc::parse(reply.payload).response()->id)));

    // An opaque token that is not the request id comes back byte for byte.
    mcp::transport::MqttMessage opaque = mcp::test::message_for(request_json("41", "tools/call", kPing));
    opaque.correlation_data = mcp::String("opaque\x01token/#+");
    server.transport.deliver(opaque);
    MCP_CONFORM("B4.2", server.transport.published.back().correlation_data == std::string("opaque\x01token/#+"));
}

// [B4.3] Topic-pair mode: the requester is a topic segment, and the reply goes to the mirrored topic.
void test_b4_3_topic_pair_mode() {
    Device client("client-1", CorrelationMode::TopicPair);
    const SentPublish request = request_from(client);
    MCP_CONFORM("B4.3", request.topic == "mcp/device-a/rpc/request/client-1");
    MCP_CONFORM("B4.3", std::find(client.transport.subscribed.begin(), client.transport.subscribed.end(),
                                  "mcp/client-1/rpc/response/+") != client.transport.subscribed.end());

    Device server("device-a", CorrelationMode::TopicPair);
    serve_ping(server);
    MCP_CONFORM("B4.3", std::find(server.transport.subscribed.begin(), server.transport.subscribed.end(),
                                  "mcp/device-a/rpc/request/+") != server.transport.subscribed.end());
    server.transport.deliver(as_delivered(request));
    const SentPublish reply = server.transport.published.back();
    MCP_CONFORM("B4.3", reply.topic == "mcp/client-1/rpc/response/device-a");
    MCP_CONFORM("B4.3", !reply.response_topic.has_value() && !reply.correlation_data.has_value());

    // And the requester matches that reply to its call.
    bool answered = false;
    Device caller("client-1", CorrelationMode::TopicPair);
    caller.start_connected();
    MCP_CHECK(caller.node->call_tool("device-a", "ping", mcp::args(), std::chrono::seconds(3),
                                     [&answered](const mcp::ToolCallResult& result) { answered = result.ok(); }));
    server.transport.deliver(as_delivered(caller.transport.published.back()));
    caller.transport.deliver(as_delivered(server.transport.published.back()));
    MCP_CONFORM("B4.3", answered);
}

// [B4.4] The reply mode comes from the request: a response topic means MQTT 5 mode, its absence topic-pair mode.
void test_b4_4_reply_mode_follows_the_request() {
    mcp::transport::MqttMessage with_property;
    with_property.topic = "mcp/device-a/rpc/request";
    with_property.response_topic = mcp::String("mcp/client-1/rpc/response");
    with_property.correlation_data = mcp::String("c-1");
    const std::optional<mcp::transport::MqttPublish> mqtt5 = mcp::transport::reply_target("device-a", with_property);
    MCP_CONFORM("B4.4", mqtt5.has_value() && mqtt5->topic == "mcp/client-1/rpc/response");
    MCP_CONFORM("B4.4", mqtt5.has_value() && mqtt5->correlation_data == mcp::String("c-1"));

    mcp::transport::MqttMessage without_property;
    without_property.topic = "mcp/device-a/rpc/request/client-1";
    const std::optional<mcp::transport::MqttPublish> pair = mcp::transport::reply_target("device-a", without_property);
    MCP_CONFORM("B4.4", pair.has_value() && pair->topic == "mcp/client-1/rpc/response/device-a");
    MCP_CONFORM("B4.4", pair.has_value() && !pair->response_topic.has_value());

    // A response topic wins even on a topic-pair shaped request topic.
    without_property.response_topic = mcp::String("mcp/client-1/rpc/response");
    const std::optional<mcp::transport::MqttPublish> mixed = mcp::transport::reply_target("device-a", without_property);
    MCP_CONFORM("B4.4", mixed.has_value() && mixed->topic == "mcp/client-1/rpc/response");
}

// [B4.5] No reply without a reply address, and a reply nobody is waiting for is dropped quietly.
void test_b4_5_malformed_correlation_is_discarded() {
    Device server;
    serve_ping(server);
    // MQTT 5 shaped topic, but no response topic: nowhere to reply to.
    mcp::transport::MqttMessage no_address = mcp::test::message_for(request_json("1", "tools/call", kPing));
    no_address.response_topic.reset();
    const std::size_t before = server.transport.published.size();
    server.transport.deliver(no_address);
    MCP_CONFORM("B4.5", server.transport.published.size() == before);
    // A topic this device does not own is not routed at all.
    mcp::transport::MqttMessage foreign = mcp::test::message_for(request_json("2", "tools/call", kPing));
    foreign.topic = "mcp/device-b/rpc/request";
    MCP_CONFORM("B4.5", !server.node->route(foreign));
    MCP_CONFORM("B4.5", server.transport.published.size() == before);

    // A reply whose id matches no pending call is dropped, and the pending call is untouched.
    Device client("client-1");
    client.start_connected();
    int resolved = 0;
    bool ok = false;
    MCP_CHECK(client.node->call_tool("device-a", "ping", mcp::args(), std::chrono::seconds(3),
                                     [&](const mcp::ToolCallResult& result) {
                                         ++resolved;
                                         ok = result.ok();
                                     }));
    const SentPublish request = client.transport.published.back();
    mcp::transport::MqttMessage stray;
    stray.topic = "mcp/client-1/rpc/response";
    stray.correlation_data = mcp::String("no-such-call");
    stray.payload.assign(R"({"jsonrpc":"2.0","id":"no-such-call","result":{"content":[]}})");
    client.transport.deliver(stray);
    MCP_CONFORM("B4.5", resolved == 0);
    server.transport.deliver(as_delivered(request));
    client.transport.deliver(as_delivered(server.transport.published.back()));
    MCP_CONFORM("B4.5", resolved == 1 && ok);
    // The same reply delivered again finds nothing pending.
    client.transport.deliver(as_delivered(server.transport.published.back()));
    MCP_CONFORM("B4.5", resolved == 1);
}

}  // namespace

int main() {
    test_b4_1_one_mode_per_connection();
    test_b4_2_mqtt5_properties_mode();
    test_b4_3_topic_pair_mode();
    test_b4_4_reply_mode_follows_the_request();
    test_b4_5_malformed_correlation_is_discarded();
    return mcp::test::summarize();
}
