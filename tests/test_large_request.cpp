// SPDX-License-Identifier: Apache-2.0
// A well-formed request within the payload limit is either delivered whole or refused with its id: it is never
// dropped silently, cut short, or answered with a misleading error. Scans every size, so no threshold is assumed.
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

int g_calls = 0;
std::size_t g_string_bytes = 0;
std::size_t g_members = 0;

struct Fixture {
    mcp::test::FakeClock clock;
    std::unique_ptr<mcp::McpServer> server;

    Fixture() {
        mcp::Implementation info;
        info.name = "test-server";
        info.version = "1.0";
        server =
            std::make_unique<mcp::McpServer>(mcp::test::kServerId, mcp::CorrelationMode::Mqtt5Properties, clock, info);
        MCP_CHECK(server->add_tool("read", "Reads its arguments.", [](const mcp::ToolArgs& args) {
            ++g_calls;
            const auto text = args.raw().get("s");
            g_string_bytes = text && text->is_string() ? text->as_string().size() : 0;
            g_members = args.raw().size();
            return "ok";
        }));
    }

    std::optional<std::string> send(const std::string& payload) {
        const auto message = std::make_unique<MqttMessage>(message_for(payload));
        const auto reply = server->handle_message(*message);
        if (!reply) {
            return std::nullopt;
        }
        return std::string(reply->payload);
    }
};

void check_refused_with_id(const std::optional<std::string>& reply, int id) {
    MCP_CHECK(reply.has_value());
    if (reply) {
        MCP_CHECK(contains(*reply, "-32600"));
        MCP_CHECK(contains(*reply, "exceeds JSON capacity"));
        MCP_CHECK(contains(*reply, R"("id":)" + std::to_string(id)));
    }
}

void test_long_strings_are_delivered_or_refused() {
    Fixture fixture;
    int id = 1;
    for (std::size_t size = 50; size < MCP_MAX_PAYLOAD_BYTES; size += 50) {
        const std::string args = R"("name":"read","arguments":{"s":")" + std::string(size, 'x') + R"("},)";
        const std::string payload = request_json(std::to_string(id), "tools/call", args);
        if (payload.size() > MCP_MAX_PAYLOAD_BYTES) {
            break;
        }
        g_calls = 0;
        g_string_bytes = 0;
        const auto reply = fixture.send(payload);
        if (g_calls == 1) {
            MCP_CHECK(g_string_bytes == size);
            MCP_CHECK(reply.has_value());
        } else {
            MCP_CHECK(g_calls == 0);
            check_refused_with_id(reply, id);
        }
        ++id;
    }
}

void test_dense_requests_are_delivered_or_refused() {
    Fixture fixture;
    int id = 1;
    for (std::size_t members = 1; members < MCP_MAX_PAYLOAD_BYTES; ++members) {
        std::string args = R"("name":"read","arguments":{)";
        for (std::size_t i = 0; i < members; ++i) {
            args += (i == 0 ? "" : ",");
            args += R"("k)" + std::to_string(i) + R"(":[1,2,3,{"a":{}}])";
        }
        args += "},";
        const std::string payload = request_json(std::to_string(id), "tools/call", args);
        if (payload.size() > MCP_MAX_PAYLOAD_BYTES) {
            break;
        }
        g_calls = 0;
        g_members = 0;
        const auto reply = fixture.send(payload);
        if (g_calls == 1) {
            MCP_CHECK(g_members == members);
        } else {
            MCP_CHECK(g_calls == 0);
            check_refused_with_id(reply, id);
        }
        ++id;
    }
}

void test_what_has_no_id_is_still_dropped() {
#ifdef MCP_JSON_BACKEND_ARDUINOJSON
    Fixture fixture;
    const std::string filler(MCP_MAX_PAYLOAD_BYTES - 200, 'x');
    const std::string notification =
        R"({"jsonrpc":"2.0","method":"notifications/x","params":{"s":")" + filler + R"("}})";
    MCP_CHECK(!fixture.send(notification).has_value());

    const std::string unterminated = R"({"jsonrpc":"2.0","id":1,"method":"m","params":{"s":")" + filler;
    MCP_CHECK(!fixture.send(unterminated).has_value());
#endif
}

void test_a_refused_request_can_be_followed_by_a_normal_one() {
#ifdef MCP_JSON_BACKEND_ARDUINOJSON
    Fixture fixture;
    const std::size_t pool_before = mcp::json::pool_stats().values_in_use;
    const std::string args =
        R"("name":"read","arguments":{"s":")" + std::string(MCP_MAX_PAYLOAD_BYTES - 300, 'x') + R"("},)";
    check_refused_with_id(fixture.send(request_json("9", "tools/call", args)), 9);
    MCP_CHECK(mcp::json::pool_stats().values_in_use == pool_before);

    g_calls = 0;
    const auto reply = fixture.send(request_json("10", "tools/call", R"("name":"read","arguments":{"s":"ok"},)"));
    MCP_CHECK(g_calls == 1);
    MCP_CHECK(reply.has_value() && !contains(*reply, "\"error\""));
#endif
}

}  // namespace

int main() {
    test_long_strings_are_delivered_or_refused();
    test_dense_requests_are_delivered_or_refused();
    test_what_has_no_id_is_still_dropped();
    test_a_refused_request_can_be_followed_by_a_normal_one();
    return mcp::test::summarize();
}
