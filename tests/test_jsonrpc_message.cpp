// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <variant>

#include "mcp/jsonrpc/message.hpp"
#include "test_util.hpp"

using namespace mcp::jsonrpc;
using mcp::test::contains;

namespace {

void test_request_with_number_id() {
    const ParsedMessage parsed = parse(R"({"jsonrpc":"2.0","id":7,"method":"tools/list","params":{"a":1}})");
    MCP_CHECK(parsed.kind() == MessageKind::Request);
    MCP_CHECK(std::get<std::int64_t>(parsed.request()->id) == 7);
    MCP_CHECK(std::string_view(parsed.request()->method) == "tools/list");
    MCP_CHECK(parsed.request()->params->get("a")->as_integer() == 1);
}

void test_request_with_string_id() {
    const ParsedMessage parsed = parse(R"({"jsonrpc":"2.0","id":"abc","method":"m"})");
    MCP_CHECK(parsed.kind() == MessageKind::Request);
    MCP_CHECK(std::string_view(std::get<mcp::String>(parsed.request()->id)) == "abc");
    MCP_CHECK(!parsed.request()->params.has_value());
}

void test_notification_has_no_id() {
    const ParsedMessage parsed = parse(R"({"jsonrpc":"2.0","method":"notifications/x"})");
    MCP_CHECK(parsed.kind() == MessageKind::Notification);
    MCP_CHECK(std::string_view(parsed.notification()->method) == "notifications/x");
}

void test_responses() {
    const ParsedMessage ok = parse(R"({"jsonrpc":"2.0","id":1,"result":{"x":true}})");
    MCP_CHECK(ok.kind() == MessageKind::Response);
    MCP_CHECK(!ok.response()->is_error());
    MCP_CHECK(ok.response()->result->get("x")->as_bool());

    const ParsedMessage failed = parse(R"({"jsonrpc":"2.0","id":1,"error":{"code":-32601,"message":"no"}})");
    MCP_CHECK(failed.kind() == MessageKind::Response);
    MCP_CHECK(failed.response()->is_error());
    MCP_CHECK(failed.response()->error->code == error_code::MethodNotFound);
}

void test_unparseable_text_is_a_parse_error_with_no_id() {
    for (const char* text : {"", "{not json", "not json at all {{{", "{\"jsonrpc\":"}) {
        const ParsedMessage parsed = parse(text);
        MCP_CHECK(parsed.kind() == MessageKind::Invalid);
        MCP_CHECK(parsed.parse_error()->code == error_code::ParseError);
        MCP_CHECK(std::holds_alternative<std::monostate>(parsed.recovered_id));
    }
}

void test_valid_json_that_is_not_jsonrpc_is_invalid() {
    for (const char* text :
         {"[]", "1", R"("text")", "{}", R"({"id":1,"method":"m"})", R"({"jsonrpc":"1.0","id":1,"method":"m"})",
          R"({"jsonrpc":"2.0","id":1,"method":5})", R"({"jsonrpc":"2.0","id":1})"}) {
        const ParsedMessage parsed = parse(text);
        MCP_CHECK(parsed.kind() == MessageKind::Invalid);
        MCP_CHECK(parsed.parse_error()->code == error_code::InvalidRequest);
    }
}

void test_batches_are_refused() {
    const ParsedMessage parsed = parse(R"([{"jsonrpc":"2.0","id":1,"method":"m"}])");
    MCP_CHECK(parsed.kind() == MessageKind::Invalid);
}

void test_null_id_is_refused() {
    MCP_CHECK(parse(R"({"jsonrpc":"2.0","id":null,"method":"m"})").kind() == MessageKind::Invalid);
}

void test_invalid_message_keeps_a_readable_id() {
    const ParsedMessage parsed = parse(R"({"jsonrpc":"1.0","id":9,"method":"m"})");
    MCP_CHECK(parsed.kind() == MessageKind::Invalid);
    MCP_CHECK(std::get<std::int64_t>(parsed.recovered_id) == 9);
}

void test_message_too_large_to_hold_keeps_its_id() {
#ifdef MCP_JSON_BACKEND_ARDUINOJSON
    const std::string filler(MCP_MAX_PAYLOAD_BYTES + 1, 'x');
    const ParsedMessage numeric = parse(R"({"jsonrpc":"2.0","method":"m","params":{"s":")" + filler + R"("},"id":5})");
    MCP_CHECK(numeric.kind() == MessageKind::Invalid);
    MCP_CHECK(numeric.parse_error()->code == error_code::InvalidRequest);
    MCP_CHECK(std::get<std::int64_t>(numeric.recovered_id) == 5);

    const ParsedMessage text = parse(R"({"jsonrpc":"2.0","id":"abc","method":"m","params":{"s":")" + filler + R"("}})");
    MCP_CHECK(std::string_view(std::get<mcp::String>(text.recovered_id)) == "abc");

    const ParsedMessage no_id = parse(R"({"jsonrpc":"2.0","method":"m","params":{"s":")" + filler + R"("}})");
    MCP_CHECK(no_id.kind() == MessageKind::Invalid);
    MCP_CHECK(std::holds_alternative<std::monostate>(no_id.recovered_id));

    // A value that lost data must not reach a handler, however it arrived here.
    mcp::json::Value damaged = mcp::json::Value::parse(R"({"jsonrpc":"2.0","id":4,"method":"m","params":{}})");
    damaged.set("extra", filler);
    const ParsedMessage from_damaged = parse_value(damaged);
    MCP_CHECK(from_damaged.kind() == MessageKind::Invalid);
    MCP_CHECK(from_damaged.parse_error()->code == error_code::InvalidRequest);

    const ParsedMessage null_id = parse(R"({"jsonrpc":"2.0","id":null,"params":{"s":")" + filler + R"("}})");
    MCP_CHECK(std::holds_alternative<std::monostate>(null_id.recovered_id));
#endif
}

void test_request_round_trips() {
    Request request;
    request.id = std::int64_t{42};
    request.method = "tools/call";
    mcp::json::Value params = mcp::json::Value::make_object();
    params.set("name", "x");
    request.params = params;
    const ParsedMessage parsed = parse(serialize(request));
    MCP_CHECK(parsed.kind() == MessageKind::Request);
    MCP_CHECK(std::get<std::int64_t>(parsed.request()->id) == 42);
    MCP_CHECK(parsed.request()->params->get("name")->as_string() == "x");
}

void test_response_serialization_has_the_exact_shape() {
    const mcp::Payload ok = serialize(Response::success(Id{std::int64_t{1}}, mcp::json::Value(true)));
    MCP_CHECK(contains(ok, R"("jsonrpc":"2.0")"));
    MCP_CHECK(contains(ok, R"("id":1)"));
    MCP_CHECK(contains(ok, R"("result":true)"));
    MCP_CHECK(!contains(ok, "error"));

    const mcp::Payload failed =
        serialize(Response::failure(Id{mcp::String("a")}, Error{error_code::InvalidParams, "bad", std::nullopt}));
    MCP_CHECK(contains(failed, R"("id":"a")"));
    MCP_CHECK(contains(failed, R"("code":-32602)"));
    MCP_CHECK(contains(failed, R"("message":"bad")"));
    MCP_CHECK(!contains(failed, "result"));
}

void test_serialize_to_reports_what_does_not_fit() {
    mcp::json::Value object = mcp::json::Value::make_object();
    mcp::Payload out;
    MCP_CHECK(dump_to_payload(object, out));
    MCP_CHECK(std::string_view(out) == "{}");
#ifdef MCP_JSON_BACKEND_ARDUINOJSON
    // A short message can still be incomplete: what it lost serializes as a valid-looking null.
    mcp::json::Value lost = mcp::json::Value::make_object();
    lost.set("text", std::string(MCP_MAX_PAYLOAD_BYTES + 1, 'x'));
    MCP_CHECK(lost.dump().size() < 100);
    MCP_CHECK(!dump_to_payload(lost, out));
    MCP_CHECK(!serialize_to(Response::success(Id{std::int64_t{1}}, lost), out));
#endif
#ifdef MCP_PROFILE_EMBEDDED
    // Quotes double when escaped, so this fits in a Value but not in the payload buffer.
    Notification large;
    large.method = "m";
    mcp::json::Value params = mcp::json::Value::make_object();
    params.set("text", std::string(MCP_MAX_PAYLOAD_BYTES * 3 / 4, '"'));
    large.params = params;
    MCP_CHECK(!serialize_to(large, out));
#endif
}

}  // namespace

int main() {
    test_request_with_number_id();
    test_request_with_string_id();
    test_notification_has_no_id();
    test_responses();
    test_unparseable_text_is_a_parse_error_with_no_id();
    test_valid_json_that_is_not_jsonrpc_is_invalid();
    test_batches_are_refused();
    test_null_id_is_refused();
    test_invalid_message_keeps_a_readable_id();
    test_message_too_large_to_hold_keeps_its_id();
    test_request_round_trips();
    test_response_serialization_has_the_exact_shape();
    test_serialize_to_reports_what_does_not_fit();
    return mcp::test::summarize();
}
