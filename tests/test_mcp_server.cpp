// SPDX-License-Identifier: Apache-2.0
// Every request here goes through McpServer::handle_message() as raw bytes, the path a real device runs.
#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "fake/fake_clock.hpp"
#include "fake/requests.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::json::Value;
using mcp::test::contains;
using mcp::test::FakeClock;
using mcp::test::message_for;
using mcp::test::request_json;
using mcp::transport::MqttMessage;

namespace {

constexpr char kSetLed[] = R"("name":"set_led","arguments":{"on":true},)";

struct Fixture {
    FakeClock clock;
    std::unique_ptr<mcp::McpServer> server;
    int calls = 0;

    explicit Fixture(mcp::CorrelationMode mode = mcp::CorrelationMode::Mqtt5Properties,
                     const char* self = mcp::test::kServerId) {
        mcp::Implementation info;
        info.name = "test-server";
        info.version = "1.0";
        server = std::make_unique<mcp::McpServer>(self, mode, clock, info);
        MCP_CHECK(server->add_tool("set_led", "Sets the LED.", mcp::schema().required("on", mcp::boolean()),
                                   [this](const mcp::ToolArgs& args) {
                                       ++calls;
                                       return args.get_bool("on") ? "on" : "off";
                                   }));
    }

    // The reply's text, or nullopt when none was published.
    std::optional<std::string> send(const MqttMessage& message) {
        const auto reply = server->handle_message(message);
        if (!reply) {
            return std::nullopt;
        }
        return std::string(reply->payload);
    }
    std::optional<std::string> send(const std::string& payload, std::string_view requester = mcp::test::kClientId) {
        return send(message_for(payload, requester));
    }
};

int error_code(const std::string& reply) {
    return static_cast<int>(Value::parse(reply).get("error")->get("code")->as_integer());
}

Value result_of(const std::string& reply) { return *Value::parse(reply).get("result"); }

void test_reply_is_addressed_to_the_requester() {
    Fixture fixture;
    const auto message = message_for(request_json("1", "tools/list"));
    const auto reply = fixture.server->handle_message(message);
    MCP_CHECK(reply.has_value());
    MCP_CHECK(std::string_view(reply->topic) == "mcp/client-1/rpc/response");
    MCP_CHECK(std::string_view(*reply->correlation_data) == "corr-1");
    MCP_CHECK(reply->qos == 1);
    MCP_CHECK(!reply->retain);
}

void test_discover() {
    Fixture fixture;
    const auto reply = fixture.send(request_json("1", "server/discover"));
    MCP_CHECK(reply.has_value());
    const Value result = result_of(*reply);
    MCP_CHECK(result.get("_meta")->get("io.modelcontextprotocol/serverInfo")->get("name")->as_string() ==
              "test-server");
    MCP_CHECK(result.get("capabilities")->contains("tools"));
    MCP_CHECK(result.get("resultType")->as_string() == "complete");
}

void test_tools_list() {
    Fixture fixture;
    const auto reply = fixture.send(request_json("1", "tools/list"));
    const Value tools = *result_of(*reply).get("tools");
    MCP_CHECK(tools.size() == 1);
    MCP_CHECK(tools.at(0).get("name")->as_string() == "set_led");
    MCP_CHECK(tools.at(0).get("inputSchema")->get("properties")->contains("on"));
}

// A required argument the schema couldn't keep would let calls through without it, so the tool is refused.
void test_a_tool_with_too_many_required_arguments_is_refused() {
    Fixture fixture;
    mcp::SchemaBuilder input_schema;
    for (int index = 0; index <= MCP_MAX_SCHEMA_PROPERTIES; ++index) {
        input_schema.required("arg" + std::to_string(index), mcp::boolean());
    }
    MCP_CHECK(
        fixture.server->add_tool("too_many", "Takes too many arguments.", input_schema, [] { return "ok"; }).error() ==
        mcp::AddToolError::InvalidSchema);
    MCP_CHECK(fixture.server->add_tool("null_schema", "No schema.", Value(), [] { return "ok"; }).error() ==
              mcp::AddToolError::InvalidSchema);
    const auto reply = fixture.send(request_json("1", "tools/list"));
    MCP_CHECK(result_of(*reply).get("tools")->size() == 1);
}

void test_a_tool_without_arguments_lists_an_empty_object_schema() {
    Fixture fixture;
    MCP_CHECK(fixture.server->add_tool("ping", "Answers pong.", [] { return "pong"; }));
    const auto reply = fixture.send(request_json("1", "tools/list"));
    const Value schema = *result_of(*reply).get("tools")->at(1).get("inputSchema");
    MCP_CHECK(schema.get("type")->as_string() == "object");
    MCP_CHECK(schema.get("properties")->is_object() && schema.get("properties")->size() == 0);
    MCP_CHECK(!schema.contains("required"));
}

// Each reason is reported, and the cheap checks win over building the list.
void test_add_tool_reports_why_it_refused() {
    Fixture fixture;
    const auto ok = [] { return "ok"; };
    MCP_CHECK(fixture.server->add_tool("bad name", "d", ok).error() == mcp::AddToolError::InvalidName);
    MCP_CHECK(fixture.server->add_tool("long", std::string(MCP_MAX_DESCRIPTION_LEN + 1, 'd'), ok).error() ==
              mcp::AddToolError::TextTooLong);
    MCP_CHECK(fixture.server->add_tool("set_led", "Replaces the fixture's tool.", ok).error() ==
              mcp::AddToolError::None);
    for (int index = 1; index < MCP_MAX_TOOLS; ++index) {
        const mcp::AddToolResult added = fixture.server->add_tool("t" + std::to_string(index), "d", ok);
        if (!added) {
            // A small payload limit can fill the list before the slots; that is a valid refusal too.
            MCP_CHECK(added.error() == mcp::AddToolError::ListTooLarge ||
                      added.error() == mcp::AddToolError::JsonMemoryFull);
            return;
        }
    }
    MCP_CHECK(fixture.server->add_tool("one_too_many", "d", ok).error() == mcp::AddToolError::NoFreeSlot);
    MCP_CHECK(std::string(mcp::protocol::to_string(mcp::AddToolError::NoFreeSlot)) == "NoFreeSlot");
}

void test_tools_call() {
    Fixture fixture;
    const auto reply = fixture.send(request_json("1", "tools/call", kSetLed));
    MCP_CHECK(fixture.calls == 1);
    const Value result = result_of(*reply);
    MCP_CHECK(result.get("content")->at(0).get("text")->as_string() == "on");
    MCP_CHECK(!result.contains("isError"));
    MCP_CHECK(result.get("_meta")->contains("io.modelcontextprotocol/serverInfo"));
}

void test_subscriptions_listen_grants_only_what_exists() {
    Fixture fixture;
    const auto reply = fixture.send(request_json(
        "1", "subscriptions/listen", R"("notifications":{"toolsListChanged":true,"promptsListChanged":true},)"));
    MCP_CHECK(reply.has_value());
    MCP_CHECK(!contains(*reply, "\"error\""));
    const Value granted = *result_of(*reply).get("notifications");
    const auto prompts = granted.get("promptsListChanged");
    MCP_CHECK(!prompts || !prompts->as_bool());
    MCP_CHECK(result_of(*reply).get("_meta")->contains("io.modelcontextprotocol/subscriptionId"));
}

void test_string_ids_are_echoed() {
    Fixture fixture;
    const auto reply = fixture.send(request_json(R"("abc")", "tools/list"));
    MCP_CHECK(Value::parse(*reply).get("id")->as_string() == "abc");
}

void test_error_replies() {
    Fixture fixture;
    MCP_CHECK(error_code(*fixture.send(request_json("1", "no/such/method"))) == -32601);
    MCP_CHECK(error_code(*fixture.send(R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})")) == -32602);
    MCP_CHECK(error_code(*fixture.send(R"({"jsonrpc":"2.0","id":3,"method":"tools/list"})")) == -32602);
    MCP_CHECK(error_code(*fixture.send(request_json("4", "tools/call", R"("name":"nope",)"))) == -32602);
    MCP_CHECK(error_code(*fixture.send(request_json("5", "tools/call"))) == -32602);

    const std::string wrong_version = R"({"jsonrpc":"2.0","id":6,"method":"tools/list","params":{"_meta":{)"
                                      R"("io.modelcontextprotocol/protocolVersion":"1999-01-01",)"
                                      R"("io.modelcontextprotocol/clientCapabilities":{}}}})";
    MCP_CHECK(error_code(*fixture.send(wrong_version)) == mcp::protocol::error_code::UnsupportedProtocolVersion);
    MCP_CHECK(fixture.calls == 0);
}

void test_bad_arguments_do_not_run_the_handler() {
    Fixture fixture;
    const auto reply = fixture.send(request_json("1", "tools/call", R"("name":"set_led","arguments":{"on":"yes"},)"));
    MCP_CHECK(fixture.calls == 0);
    MCP_CHECK(result_of(*reply).get("isError")->as_bool());
    const auto missing = fixture.send(request_json("2", "tools/call", R"("name":"set_led","arguments":{},)"));
    MCP_CHECK(fixture.calls == 0);
    MCP_CHECK(result_of(*missing).get("isError")->as_bool());
}

void test_oversized_payload_is_refused_before_parsing() {
    Fixture fixture;
    const auto reply = fixture.send(std::string(MCP_MAX_PAYLOAD_BYTES + 1, ' '));
    MCP_CHECK(reply.has_value());
    MCP_CHECK(error_code(*reply) == -32600);
}

void test_notification_gets_no_reply() {
    Fixture fixture;
    const std::string notification = R"({"jsonrpc":"2.0","method":"notifications/x","params":{}})";
    MCP_CHECK(!fixture.send(notification).has_value());
}

void test_response_on_the_request_topic_is_ignored() {
    Fixture fixture;
    MCP_CHECK(!fixture.send(R"({"jsonrpc":"2.0","id":1,"result":{}})").has_value());
}

void test_no_reply_address_means_no_reply() {
    Fixture fixture;
    MqttMessage message = message_for(request_json("1", "tools/call", kSetLed));
    message.response_topic.reset();
    MCP_CHECK(!fixture.send(message).has_value());
}

void test_invalid_server_id_stays_silent() {
    Fixture fixture(mcp::CorrelationMode::Mqtt5Properties, "bad/id");
    MCP_CHECK(!fixture.send(request_json("1", "tools/list")).has_value());
}

void test_owns_topic() {
    Fixture fixture;
    MCP_CHECK(fixture.server->owns_topic("mcp/device-a/rpc/request"));
    MCP_CHECK(!fixture.server->owns_topic("mcp/other/rpc/request"));
    MCP_CHECK(std::string_view(fixture.server->request_topic_filter()) == "mcp/device-a/rpc/request");
}

void test_topic_pair_mode_addresses_by_topic() {
    Fixture fixture(mcp::CorrelationMode::TopicPair);
    auto message = std::make_unique<MqttMessage>();
    message->topic = mcp::String("mcp/device-a/rpc/request/client-9");
    message->payload.assign(request_json("1", "tools/call", kSetLed));
    const auto reply = fixture.server->handle_message(*message);
    MCP_CHECK(reply.has_value());
    MCP_CHECK(std::string_view(reply->topic) == "mcp/client-9/rpc/response/device-a");
    MCP_CHECK(!fixture.send(*message).value().empty());
    MCP_CHECK(fixture.calls == 1);
}

void test_repeat_replays_identical_bytes_without_running() {
    Fixture fixture;
    const std::string request = request_json("1", "tools/call", kSetLed);
    const auto first = fixture.send(request);
    const auto second = fixture.send(request);
    MCP_CHECK(fixture.calls == 1);
    MCP_CHECK(first == second);
}

void test_repeat_is_keyed_by_requester_and_id_type() {
    Fixture fixture;
    fixture.send(request_json("1", "tools/call", kSetLed));
    fixture.send(request_json("1", "tools/call", kSetLed), "client-2");
    MCP_CHECK(fixture.calls == 2);
    fixture.send(request_json(R"("1")", "tools/call", kSetLed));
    MCP_CHECK(fixture.calls == 3);
    fixture.send(request_json("2", "tools/call", kSetLed));
    MCP_CHECK(fixture.calls == 4);
}

void test_repeat_after_the_ttl_runs_again() {
    Fixture fixture;
    const std::string request = request_json("1", "tools/call", kSetLed);
    fixture.send(request);
    fixture.clock.advance(std::chrono::milliseconds(29999));
    fixture.send(request);
    MCP_CHECK(fixture.calls == 1);
    fixture.clock.advance(std::chrono::milliseconds(1));
    fixture.send(request);
    MCP_CHECK(fixture.calls == 2);
}

void test_repeat_after_eviction_runs_again() {
    Fixture fixture;
    const std::string first = request_json("1", "tools/call", kSetLed);
    fixture.send(first);
    const int flood = MCP_DEDUP_WINDOW_BYTES / 64;
    for (int i = 0; i < flood; ++i) {
        fixture.send(request_json(std::to_string(i + 100), "tools/call", kSetLed));
    }
    const int before = fixture.calls;
    fixture.send(first);
    MCP_CHECK(fixture.calls == before + 1);
}

void test_no_identifiable_requester_is_not_cached() {
    Fixture fixture;
    MqttMessage message = message_for(request_json("1", "tools/call", kSetLed));
    message.response_topic = mcp::String("not/a/device/topic");
    MCP_CHECK(fixture.send(message).has_value());
    MCP_CHECK(fixture.send(message).has_value());
    MCP_CHECK(fixture.calls == 2);
}

void test_error_replies_are_cached_too() {
    Fixture fixture;
    const std::string request = request_json("1", "no/such/method");
    const auto first = fixture.send(request);
    MCP_CHECK(first == fixture.send(request));
}

void test_many_clients_keep_no_state_per_client() {
    Fixture fixture;
    for (int round = 0; round < 10; ++round) {
        for (int client = 0; client < 50; ++client) {
            const std::string requester = "client-" + std::to_string(client);
            const std::string id = std::to_string(round * 100 + client);
            MCP_CHECK(fixture.send(request_json(id, "tools/call", kSetLed), requester).has_value());
        }
    }
    MCP_CHECK(fixture.calls == 500);
}

}  // namespace

int main() {
    test_reply_is_addressed_to_the_requester();
    test_discover();
    test_tools_list();
    test_a_tool_with_too_many_required_arguments_is_refused();
    test_a_tool_without_arguments_lists_an_empty_object_schema();
    test_add_tool_reports_why_it_refused();
    test_tools_call();
    test_subscriptions_listen_grants_only_what_exists();
    test_string_ids_are_echoed();
    test_error_replies();
    test_bad_arguments_do_not_run_the_handler();
    test_oversized_payload_is_refused_before_parsing();
    test_notification_gets_no_reply();
    test_response_on_the_request_topic_is_ignored();
    test_no_reply_address_means_no_reply();
    test_invalid_server_id_stays_silent();
    test_owns_topic();
    test_topic_pair_mode_addresses_by_topic();
    test_repeat_replays_identical_bytes_without_running();
    test_repeat_is_keyed_by_requester_and_id_type();
    test_repeat_after_the_ttl_runs_again();
    test_repeat_after_eviction_runs_again();
    test_no_identifiable_requester_is_not_cached();
    test_error_replies_are_cached_too();
    test_many_clients_keep_no_state_per_client();
    return mcp::test::summarize();
}
