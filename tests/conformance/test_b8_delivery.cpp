// SPDX-License-Identifier: Apache-2.0
// Binding section 8, QoS and delivery: QoS 1 everywhere, the bounded idempotent receiver, and request expiry.
// B8.3 is broker behaviour, and B8.4, B8.9 and B8.10 are guidance resting on the items tested here (EXEMPT).
#include <chrono>
#include <optional>
#include <string>

#include "conformance.hpp"

using mcp::test::as_delivered;
using mcp::test::contains;
using mcp::test::Device;
using mcp::test::request_json;
using mcp::test::SentPublish;

namespace {

const char kCount[] = R"("name":"count","arguments":{},)";

struct Server : Device {
    int calls = 0;
    Server() {
        MCP_CHECK(node->add_tool("count", "Counts its calls.", [this] {
            ++calls;
            return mcp::ToolResult::text(std::to_string(calls));
        }));
        start_connected();
    }
};

// [B8.1] Requests and replies go out at QoS 1.
void test_b8_1_requests_and_replies_use_qos_1() {
    Device client("client-1");
    client.start_connected();
    MCP_CHECK(client.node->call_tool("device-a", "count", mcp::args(), std::chrono::seconds(3),
                                     [](const mcp::ToolCallResult&) {}));
    const SentPublish request = client.transport.published.back();
    MCP_CONFORM("B8.1", request.qos == 1);

    Server server;
    server.transport.deliver(as_delivered(request));
    MCP_CONFORM("B8.1", server.transport.published.back().qos == 1);
    // Error replies too.
    const std::optional<SentPublish> error = server.ask(request_json("9", "no/such/method"));
    MCP_CONFORM("B8.1", error.has_value() && error->qos == 1 && contains(error->payload, "-32601"));
}

// [B8.2] Every retained document goes out at QoS 1 or more.
void test_b8_2_retained_documents_use_qos_1() {
    Server server;
    int retained = 0;
    for (const SentPublish& sent : server.transport.published) {
        if (sent.retain) {
            ++retained;
            MCP_CONFORM("B8.2", sent.qos >= 1);
        }
    }
    MCP_CONFORM("B8.2", retained >= 3);
}

// [B8.5] A redelivered (requester, id) gets the same reply without running the handler again; ids are per requester.
void test_b8_5_redelivery_is_answered_from_the_cache() {
    Server server;
    const std::string request = request_json("1", "tools/call", kCount);
    const std::optional<SentPublish> first = server.ask(request);
    const std::optional<SentPublish> again = server.ask(request);
    MCP_CONFORM("B8.5", server.calls == 1);
    MCP_CONFORM("B8.5", first.has_value() && again.has_value() && first->payload == again->payload);
    MCP_CONFORM("B8.5", again->topic == first->topic && again->correlation_data == first->correlation_data);

    // The same id from another requester is another request.
    const std::optional<SentPublish> other = server.ask(request, "client-2");
    MCP_CONFORM("B8.5", server.calls == 2);
    MCP_CONFORM("B8.5", other.has_value() && other->topic == "mcp/client-2/rpc/response");
    // And a new id from the first requester runs too.
    server.ask(request_json("2", "tools/call", kCount));
    MCP_CONFORM("B8.5", server.calls == 3);
}

// [B8.6] The window is bounded in time and in size; past either bound a duplicate runs again.
void test_b8_6_the_window_is_bounded() {
    Server server;
    const std::string request = request_json("1", "tools/call", kCount);
    server.ask(request);
    server.clock.advance(std::chrono::seconds(29));
    server.ask(request);
    MCP_CONFORM("B8.6", server.calls == 1);
    server.clock.advance(std::chrono::seconds(2));
    server.ask(request);
    MCP_CONFORM("B8.6", server.calls == 2);

    // Enough other replies to push the first one out of a buffer of MCP_DEDUP_WINDOW_BYTES.
    Server crowded;
    crowded.ask(request);
    const std::size_t reply_size = crowded.transport.published.back().payload.size();
    const int fill = static_cast<int>(MCP_DEDUP_WINDOW_BYTES / reply_size) + 2;
    for (int index = 0; index < fill; ++index) {
        crowded.ask(request_json(std::to_string(100 + index), "tools/call", kCount));
    }
    const int before = crowded.calls;
    crowded.ask(request);
    MCP_CONFORM("B8.6", crowded.calls == before + 1);
}

// [B8.7] A request whose requester cannot be told is still answered; it is only not de-duplicated.
void test_b8_7_unknown_requester_fails_open() {
    Server server;
    mcp::transport::MqttMessage message = mcp::test::message_for(request_json("1", "tools/call", kCount));
    message.response_topic = mcp::String("replies/somewhere/else");
    server.transport.deliver(message);
    server.transport.deliver(message);
    MCP_CONFORM("B8.7", server.calls == 2);
    MCP_CONFORM("B8.7", server.transport.published.back().topic == "replies/somewhere/else");
}

// [B8.8] A request carries a message expiry from its timeout, rounded up to whole seconds.
void test_b8_8_request_expiry_follows_the_timeout() {
    Device client("client-1");
    client.start_connected();
    const auto expiry_for = [&client](std::chrono::milliseconds timeout) {
        MCP_CHECK(client.node->call_tool("device-a", "count", mcp::args(), timeout, [](const mcp::ToolCallResult&) {}));
        return client.transport.published.back().message_expiry_interval;
    };
    MCP_CONFORM("B8.8", expiry_for(std::chrono::milliseconds(3000)) == std::chrono::seconds(3));
    MCP_CONFORM("B8.8", expiry_for(std::chrono::milliseconds(1500)) == std::chrono::seconds(2));
    MCP_CONFORM("B8.8", expiry_for(std::chrono::milliseconds(200)) == std::chrono::seconds(1));
}

}  // namespace

int main() {
    test_b8_1_requests_and_replies_use_qos_1();
    test_b8_2_retained_documents_use_qos_1();
    test_b8_5_redelivery_is_answered_from_the_cache();
    test_b8_6_the_window_is_bounded();
    test_b8_7_unknown_requester_fails_open();
    test_b8_8_request_expiry_follows_the_timeout();
    return mcp::test::summarize();
}
