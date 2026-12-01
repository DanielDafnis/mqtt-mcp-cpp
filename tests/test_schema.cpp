// SPDX-License-Identifier: Apache-2.0
#include <string>

#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::json::Value;
using mcp::protocol::SchemaBuilder;
using mcp::protocol::validate_against_schema;
namespace schema = mcp::protocol::schema;

namespace {

bool accepts(const Value& schema_value, const char* json_text) {
    return !validate_against_schema(schema_value, Value::parse(json_text)).has_value();
}

void test_builder_shape() {
    const Value built = SchemaBuilder()
                            .description("what")
                            .required("on", schema::boolean_schema("flag"))
                            .optional("count", schema::integer_schema())
                            .build();
    MCP_CHECK(built.get("type")->as_string() == "object");
    MCP_CHECK(built.get("description")->as_string() == "what");
    MCP_CHECK(built.get("properties")->get("on")->get("type")->as_string() == "boolean");
    MCP_CHECK(built.get("properties")->get("on")->get("description")->as_string() == "flag");
    MCP_CHECK(built.get("required")->size() == 1);
    MCP_CHECK(built.get("required")->at(0).as_string() == "on");
}

void test_required_is_enforced() {
    const Value built = SchemaBuilder().required("on", schema::boolean_schema()).build();
    MCP_CHECK(accepts(built, R"({"on":true})"));
    MCP_CHECK(!accepts(built, "{}"));
    MCP_CHECK(!accepts(built, R"({"on":null})"));
}

void test_types_are_enforced() {
    const Value built = SchemaBuilder()
                            .optional("b", schema::boolean_schema())
                            .optional("i", schema::integer_schema())
                            .optional("n", schema::number_schema())
                            .optional("s", schema::string_schema())
                            .optional("a", schema::array_schema(schema::integer_schema()))
                            .build();
    MCP_CHECK(accepts(built, "{}"));
    MCP_CHECK(accepts(built, R"({"b":false,"i":1,"n":1.5,"s":"x","a":[1,2]})"));
    MCP_CHECK(accepts(built, R"({"n":1})"));
    MCP_CHECK(!accepts(built, R"({"b":"yes"})"));
    MCP_CHECK(!accepts(built, R"({"i":1.5})"));
    MCP_CHECK(!accepts(built, R"({"n":"1"})"));
    MCP_CHECK(!accepts(built, R"({"s":1})"));
    MCP_CHECK(!accepts(built, R"({"a":1})"));
    MCP_CHECK(!accepts(built, R"({"a":[1,"x"]})"));
}

void test_enum_is_enforced() {
    mcp::Vector<mcp::String, MCP_MAX_SCHEMA_PROPERTIES> values;
    values.push_back(mcp::String("red"));
    values.push_back(mcp::String("blue"));
    const Value built = SchemaBuilder().required("color", schema::enum_schema(values)).build();
    MCP_CHECK(accepts(built, R"({"color":"red"})"));
    MCP_CHECK(!accepts(built, R"({"color":"green"})"));
}

void test_arguments_must_be_an_object() {
    const Value built = SchemaBuilder().build();
    MCP_CHECK(accepts(built, "{}"));
    MCP_CHECK(!accepts(built, "[]"));
    MCP_CHECK(!accepts(built, "1"));
}

std::string arg_name(int index) { return "arg" + std::to_string(index); }

void test_required_up_to_the_limit_are_kept() {
    SchemaBuilder builder;
    for (int index = 0; index < MCP_MAX_SCHEMA_PROPERTIES; ++index) {
        builder.required(arg_name(index), schema::boolean_schema());
    }
    // Optional properties don't count toward the limit.
    builder.optional("extra", schema::boolean_schema());
    MCP_CHECK(!builder.overflowed());
    const Value built = builder.build();
    MCP_CHECK(built.get("required")->size() == MCP_MAX_SCHEMA_PROPERTIES);
}

void test_one_required_too_many_refuses_to_build() {
    SchemaBuilder builder;
    for (int index = 0; index <= MCP_MAX_SCHEMA_PROPERTIES; ++index) {
        builder.required(arg_name(index), schema::boolean_schema());
    }
    MCP_CHECK(builder.overflowed());
    MCP_CHECK(builder.build().is_null());
}

void test_a_required_name_too_long_refuses_to_build() {
    SchemaBuilder builder;
    builder.required(std::string(MCP_MAX_TOPIC_LEN + 1, 'a'), schema::boolean_schema());
    MCP_CHECK(builder.overflowed());
    MCP_CHECK(builder.build().is_null());
}

}  // namespace

int main() {
    test_required_up_to_the_limit_are_kept();
    test_one_required_too_many_refuses_to_build();
    test_a_required_name_too_long_refuses_to_build();
    test_builder_shape();
    test_required_is_enforced();
    test_types_are_enforced();
    test_enum_is_enforced();
    test_arguments_must_be_an_object();
    return mcp::test::summarize();
}
