// SPDX-License-Identifier: Apache-2.0
// A reply this client can't use but whose id it can read ends the call at once, instead of at the timeout.
#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "fake/fake_clock.hpp"
#include "fake/fake_transport.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::json::Value;
using mcp::test::FakeClock;
using mcp::test::FakeTransport;
using std::chrono::milliseconds;

namespace {

constexpr char kReplyTopic[] = "mcp/client-1/rpc/response";

struct Fixture {
    FakeClock clock;
    FakeTransport transport;
    std::unique_ptr<mcp::McpNode> node;
    int callbacks = 0;
    std::optional<mcp::LocalFailure> failure;
    bool ok = false;

    Fixture() {
        mcp::Implementation info;
        info.name = "client";
        info.version = "1.0";
        node =
            std::make_unique<mcp::McpNode>("client-1", mcp::CorrelationMode::Mqtt5Properties, transport, clock, info);
        MCP_CHECK(node->start());
    }

    // Starts a call and returns the JSON text of the id it was sent with.
    std::string call() {
        MCP_CHECK(
            node->call_tool("peer", "tool", mcp::args(), milliseconds(5000), [this](const mcp::ToolCallResult& r) {
                ++callbacks;
                failure = r.failure();
                ok = r.ok();
            }));
        return std::to_string(Value::parse(transport.published.back().payload).get("id")->as_integer());
    }

    void deliver(const std::string& payload) {
        auto message = std::make_unique<mcp::transport::MqttMessage>();
        message->topic = mcp::String(kReplyTopic);
        message->payload.assign(payload);
        transport.deliver(*message);
    }
};

std::string result_with_text(const std::string& id, std::size_t bytes) {
    return R"({"jsonrpc":"2.0","id":)" + id + R"(,"result":{"content":[{"type":"text","text":")" +
           std::string(bytes, 'x') + R"("}]}})";
}

void check_failed_now(const Fixture& fixture) {
    MCP_CHECK(fixture.callbacks == 1);
    MCP_CHECK(fixture.failure == mcp::LocalFailure::MalformedReply);
}

void test_a_usable_reply_resolves_normally() {
    Fixture fixture;
    fixture.deliver(result_with_text(fixture.call(), 10));
    MCP_CHECK(fixture.callbacks == 1);
    MCP_CHECK(fixture.ok);
}

void test_an_invalid_reply_with_the_id_fails_the_call_at_once() {
    Fixture fixture;
    fixture.deliver(R"({"jsonrpc":"1.0","id":)" + fixture.call() + R"(,"result":{}})");
    check_failed_now(fixture);
}

void test_the_call_is_not_resolved_twice() {
    Fixture fixture;
    fixture.deliver(R"({"jsonrpc":"1.0","id":)" + fixture.call() + R"(,"result":{}})");
    fixture.clock.advance(milliseconds(6000));
    fixture.node->tick();
    MCP_CHECK(fixture.callbacks == 1);
}

void test_an_invalid_reply_for_another_call_changes_nothing() {
    Fixture fixture;
    const std::string id = fixture.call();
    fixture.deliver(R"({"jsonrpc":"1.0","id":)" + id + R"(1,"result":{}})");
    MCP_CHECK(fixture.callbacks == 0);
    fixture.deliver(result_with_text(id, 10));
    MCP_CHECK(fixture.ok);
}

void test_what_names_no_call_still_waits_for_the_timeout() {
    Fixture fixture;
    fixture.call();
    fixture.deliver("{not json");
    fixture.deliver("{}");
    MCP_CHECK(fixture.callbacks == 0);
    fixture.clock.advance(milliseconds(6000));
    fixture.node->tick();
    MCP_CHECK(fixture.callbacks == 1);
    MCP_CHECK(fixture.failure == mcp::LocalFailure::Timeout);
}

// Scans every size: a reply is either delivered whole or ends the call, and never leaves it waiting.
void test_every_reply_size_resolves_at_once() {
    int refused = 0;
    for (std::size_t bytes = 50; bytes < MCP_MAX_PAYLOAD_BYTES - 100; bytes += 50) {
        Fixture fixture;
        fixture.deliver(result_with_text(fixture.call(), bytes));
        MCP_CHECK(fixture.callbacks == 1);
        if (!fixture.ok) {
            MCP_CHECK(fixture.failure == mcp::LocalFailure::MalformedReply);
            ++refused;
        }
    }
#ifdef MCP_JSON_BACKEND_ARDUINOJSON
    MCP_CHECK(refused > 0);
#else
    MCP_CHECK(refused == 0);
#endif
}

}  // namespace

int main() {
    test_a_usable_reply_resolves_normally();
    test_an_invalid_reply_with_the_id_fails_the_call_at_once();
    test_the_call_is_not_resolved_twice();
    test_an_invalid_reply_for_another_call_changes_nothing();
    test_what_names_no_call_still_waits_for_the_timeout();
    test_every_reply_size_resolves_at_once();
    return mcp::test::summarize();
}
