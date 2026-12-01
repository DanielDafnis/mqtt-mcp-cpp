// SPDX-License-Identifier: Apache-2.0
// A limit must be refused visibly: a tool result too large to hold must never become a success with empty text.
// Kept on its own so a failure here names exactly this rule.
#include <memory>
#include <string>

#include "fake/fake_clock.hpp"
#include "fake/requests.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::json::Value;
using mcp::test::contains;
using mcp::test::message_for;
using mcp::test::request_json;
using mcp::transport::MqttMessage;

namespace {

std::size_t g_text_bytes = 0;
char g_fill = 'x';
int g_calls = 0;

struct Fixture {
    mcp::test::FakeClock clock;
    std::unique_ptr<mcp::McpServer> server;

    Fixture() {
        mcp::Implementation info;
        info.name = "test-server";
        info.version = "1.0";
        server =
            std::make_unique<mcp::McpServer>(mcp::test::kServerId, mcp::CorrelationMode::Mqtt5Properties, clock, info);
        MCP_CHECK(server->add_tool("big", "Returns a large text.", [](const mcp::ToolArgs&) {
            ++g_calls;
            return mcp::ToolResult::text(std::string(g_text_bytes, g_fill));
        }));
    }

    std::string call(int id) {
        const auto message = std::make_unique<MqttMessage>(
            message_for(request_json(std::to_string(id), "tools/call", R"("name":"big",)")));
        const auto reply = server->handle_message(*message);
        MCP_CHECK(reply.has_value());
        return std::string(reply->payload);
    }
};

// Checks brackets and strings by hand: Value::parse() has a memory limit of its own, which would hide what's tested.
bool is_whole_json_object(std::string_view text) {
    int depth = 0;
    bool in_string = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (in_string) {
            if (c == '\\') {
                ++i;
            } else if (c == '"') {
                in_string = false;
            }
        } else if (c == '"') {
            in_string = true;
        } else if (c == '{' || c == '[') {
            ++depth;
        } else if (c == '}' || c == ']') {
            --depth;
            if (depth == 0 && i + 1 != text.size()) {
                return false;
            }
        }
    }
    return !text.empty() && text.front() == '{' && depth == 0 && !in_string;
}

// Every reply is whole JSON that carries the full text or says it failed; it is never a success without the text.
void test_every_size_is_whole_or_refused() {
    Fixture fixture;
    int id = 1;
    for (std::size_t size = 500; size <= MCP_MAX_PAYLOAD_BYTES + 1000; size += 500) {
        g_text_bytes = size;
        const std::string reply = fixture.call(id++);
        MCP_CHECK(reply.size() <= MCP_MAX_PAYLOAD_BYTES);
        MCP_CHECK(is_whole_json_object(reply));
        MCP_CHECK(contains(reply, std::string(size, 'x')) || contains(reply, "-32603"));
    }
}

void test_too_large_is_an_internal_error_with_the_id() {
    Fixture fixture;
    g_text_bytes = MCP_MAX_PAYLOAD_BYTES + 1000;
    const Value reply = Value::parse(fixture.call(77));
    MCP_CHECK(reply.get("error")->get("code")->as_integer() == -32603);
    MCP_CHECK(reply.get("id")->as_integer() == 77);
    MCP_CHECK(!reply.contains("result"));
}

// Quotes double when escaped: the result fits in memory, but its text doesn't fit the payload buffer.
void test_reply_that_only_grows_when_escaped_is_refused() {
    Fixture fixture;
    g_text_bytes = MCP_MAX_PAYLOAD_BYTES * 3 / 4;
    g_fill = '"';
    const std::string reply = fixture.call(1);
    g_fill = 'x';
    MCP_CHECK(is_whole_json_object(reply));
    MCP_CHECK(contains(reply, "-32603"));
}

// The tool has already run, so a redelivery must get the same error and not run it twice.
void test_redelivery_after_a_refused_reply_does_not_run_again() {
    Fixture fixture;
    g_text_bytes = MCP_MAX_PAYLOAD_BYTES + 1000;
    g_calls = 0;
    const std::string first = fixture.call(5);
    const std::string second = fixture.call(5);
    MCP_CHECK(g_calls == 1);
    MCP_CHECK(first == second);
}

void test_small_replies_are_unaffected_afterwards() {
    Fixture fixture;
    g_text_bytes = MCP_MAX_PAYLOAD_BYTES + 1000;
    fixture.call(1);
    g_text_bytes = 100;
    MCP_CHECK(contains(fixture.call(2), std::string(100, 'x')));
    MCP_CHECK(mcp::json::pool_stats().values_in_use < 10);
}

}  // namespace

int main() {
    test_every_size_is_whole_or_refused();
    test_too_large_is_an_internal_error_with_the_id();
    test_reply_that_only_grows_when_escaped_is_refused();
    test_redelivery_after_a_refused_reply_does_not_run_again();
    test_small_replies_are_unaffected_afterwards();
    return mcp::test::summarize();
}
