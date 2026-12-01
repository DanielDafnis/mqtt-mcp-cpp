// SPDX-License-Identifier: Apache-2.0
#include <string>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "test_util.hpp"

using mcp::json::Type;
using mcp::json::Value;

namespace {

void test_scalars() {
    MCP_CHECK(Value().is_null());
    MCP_CHECK(Value(nullptr).is_null());
    MCP_CHECK(Value(true).as_bool());
    MCP_CHECK(Value(5).as_integer() == 5);
    MCP_CHECK(Value(std::int64_t{1} << 40).as_integer() == std::int64_t{1} << 40);
    MCP_CHECK(Value(1.5).as_double() == 1.5);
    MCP_CHECK(Value(1.5).is_number());
    MCP_CHECK(Value(5).is_number());
    MCP_CHECK(Value("text").as_string() == "text");
    MCP_CHECK(Value(std::string("text")).type() == Type::String);
}

void test_objects() {
    Value object = Value::make_object();
    MCP_CHECK(object.is_object());
    object.set("a", 1).set("b", "two");
    MCP_CHECK(object.size() == 2);
    MCP_CHECK(object.contains("a"));
    MCP_CHECK(!object.contains("z"));
    MCP_CHECK(object.get("b")->as_string() == "two");
    MCP_CHECK(!object.get("z").has_value());
    object.set("a", 9);
    MCP_CHECK(object.size() == 2);
    MCP_CHECK(object.get("a")->as_integer() == 9);
}

void test_null_member_differs_from_missing() {
    const Value object = Value::parse(R"({"present":null})");
    MCP_CHECK(object.contains("present"));
    MCP_CHECK(object.get("present").has_value());
    MCP_CHECK(object.get("present")->is_null());
    MCP_CHECK(!object.contains("absent"));
}

void test_arrays() {
    Value array = Value::make_array();
    array.push_back(1);
    array.push_back("two");
    MCP_CHECK(array.size() == 2);
    MCP_CHECK(array.at(0).as_integer() == 1);
    MCP_CHECK(array.at(1).as_string() == "two");
}

void test_copies_are_independent() {
    Value original = Value::make_object();
    original.set("a", 1);
    Value copy = original;
    copy.set("a", 2);
    MCP_CHECK(original.get("a")->as_integer() == 1);
    MCP_CHECK(copy.get("a")->as_integer() == 2);
}

void test_nested_values_survive_the_source_going_away() {
    Value outer = Value::make_object();
    {
        Value inner = Value::make_object();
        inner.set("name", std::string("kept"));
        outer.set("inner", inner);
    }
    MCP_CHECK(outer.get("inner")->get("name")->as_string() == "kept");
}

void test_parse_and_dump() {
    const std::string text = R"({"a":[1,true,null,"x"],"b":{"c":1.5}})";
    const Value value = Value::parse(text);
    MCP_CHECK(value.is_object());
    MCP_CHECK(value.get("a")->size() == 4);
    const Value again = Value::parse(value.dump());
    MCP_CHECK(again.get("b")->get("c")->as_double() == 1.5);
    MCP_CHECK(again.get("a")->at(3).as_string() == "x");
}

void test_strings_are_escaped() {
    const Value value("quote\" newline\n");
    const Value again = Value::parse(value.dump());
    MCP_CHECK(again.as_string() == "quote\" newline\n");
}

void test_parse_errors_are_reported() {
    std::string error;
    MCP_CHECK(Value::parse("{bad", &error).is_null());
    MCP_CHECK(!error.empty());
    MCP_CHECK(Value::parse("").is_null());
}

void test_deep_nesting_does_not_crash() {
    const std::string deep(2000, '[');
    MCP_CHECK(Value::parse(deep).is_null());
}

void test_dump_to_a_small_buffer_stays_in_bounds() {
    char buffer[8];
    buffer[sizeof(buffer) - 1] = 'Z';
    const Value value = Value::parse(R"({"long":"this does not fit"})");
    const std::size_t written = value.dump_to(buffer, sizeof(buffer) - 1);
    MCP_CHECK(written <= sizeof(buffer) - 1 || written == value.dump().size());
    MCP_CHECK(buffer[sizeof(buffer) - 1] == 'Z');
}

void test_overflow_is_reported_and_follows_copies() {
    MCP_CHECK(!Value::parse(R"({"a":[1,2]})").overflowed());
    Value object = Value::make_object();
    object.set("small", "text");
    MCP_CHECK(!object.overflowed());
#ifdef MCP_JSON_BACKEND_ARDUINOJSON
    // Each of these is more than one Value can hold.
    const std::string too_large(MCP_MAX_PAYLOAD_BYTES + 1, 'x');
    const Value lost(too_large);
    MCP_CHECK(lost.overflowed());
    MCP_CHECK(lost.is_null());
    MCP_CHECK(Value(too_large.c_str()).overflowed());

    const Value copied = lost;
    MCP_CHECK(copied.overflowed());
    Value assigned;
    assigned = lost;
    MCP_CHECK(assigned.overflowed());
    Value moved = Value(too_large);
    MCP_CHECK(moved.overflowed());

    object.set("lost", lost);
    MCP_CHECK(object.overflowed());
    MCP_CHECK(object.get("small")->overflowed());

    Value array = Value::make_array();
    array.push_back(lost);
    MCP_CHECK(array.overflowed());
    MCP_CHECK(array.at(0).overflowed());

    Value outer = Value::make_object();
    outer.set("array", array);
    MCP_CHECK(outer.overflowed());

    // Each write fits on its own; the document runs out on the second. The contents differ because ArduinoJson
    // stores identical strings once.
    Value filling = Value::make_object();
    filling.set("first", std::string(MCP_MAX_PAYLOAD_BYTES / 2, 'y'));
    MCP_CHECK(!filling.overflowed());
    filling.set("second", std::string(MCP_MAX_PAYLOAD_BYTES / 2, 'z'));
    MCP_CHECK(filling.overflowed());

    assigned = Value("fresh");
    MCP_CHECK(!assigned.overflowed());
#endif
}

void test_parse_says_why_it_failed() {
    bool out_of_memory = true;
    MCP_CHECK(Value::parse("{bad", nullptr, &out_of_memory).is_null());
    MCP_CHECK(!out_of_memory);
    MCP_CHECK(Value::parse(R"({"a":1})", nullptr, &out_of_memory).is_object());
    MCP_CHECK(!out_of_memory);
#ifdef MCP_JSON_BACKEND_ARDUINOJSON
    const std::string too_large = R"({"a":")" + std::string(MCP_MAX_PAYLOAD_BYTES + 1, 'x') + R"("})";
    std::string error;
    MCP_CHECK(Value::parse(too_large, &error, &out_of_memory).is_null());
    MCP_CHECK(out_of_memory);
    MCP_CHECK(!error.empty());
#endif
}

void test_parse_member() {
    const std::string filler(MCP_MAX_PAYLOAD_BYTES + 1, 'x');
    const std::string text = R"({"before":")" + filler + R"(","id":77,"after":[1,{"a":2}]})";
    MCP_CHECK(Value::parse_member(text, "id")->as_integer() == 77);
    MCP_CHECK(Value::parse_member(R"({"id":"abc"})", "id")->as_string() == "abc");
    MCP_CHECK(!Value::parse_member(R"({"other":1})", "id").has_value());
    MCP_CHECK(!Value::parse_member("[1,2]", "id").has_value());
    MCP_CHECK(!Value::parse_member("7", "id").has_value());
    MCP_CHECK(!Value::parse_member("", "id").has_value());
    MCP_CHECK(!Value::parse_member("{not json", "id").has_value());
    MCP_CHECK(!Value::parse_member(R"({"id":1} trailing)", "id").has_value());
    MCP_CHECK(!Value::parse_member(R"({"id":1,"open":")" + filler, "id").has_value());
}

void test_pools_are_returned() {
    const mcp::json::PoolStats before = mcp::json::pool_stats();
    {
        Value object = Value::parse(R"({"a":{"b":[1,2,3]}})");
        Value copy = object;
        copy.set("c", 1);
    }
    const mcp::json::PoolStats after = mcp::json::pool_stats();
    MCP_CHECK(after.values_in_use == before.values_in_use);
    MCP_CHECK(after.chunks_in_use == before.chunks_in_use);
#ifdef MCP_JSON_BACKEND_ARDUINOJSON
    MCP_CHECK(after.values_peak > 0);
    MCP_CHECK(after.chunks_peak > 0);
    MCP_CHECK(after.heap_fallbacks == 0);
#endif
}

}  // namespace

int main() {
    test_scalars();
    test_objects();
    test_null_member_differs_from_missing();
    test_arrays();
    test_copies_are_independent();
    test_nested_values_survive_the_source_going_away();
    test_parse_and_dump();
    test_strings_are_escaped();
    test_parse_errors_are_reported();
    test_deep_nesting_does_not_crash();
    test_dump_to_a_small_buffer_stays_in_bounds();
    test_overflow_is_reported_and_follows_copies();
    test_parse_says_why_it_failed();
    test_parse_member();
    test_pools_are_returned();
    return mcp::test::summarize();
}
