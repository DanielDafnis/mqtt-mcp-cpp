// SPDX-License-Identifier: Apache-2.0
#include <string>

#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::json::Value;
using mcp::protocol::make_tool_handler;
using mcp::protocol::RequestContext;
using mcp::protocol::ToolArgs;
using mcp::protocol::ToolResult;

namespace {

void test_tool_args_reads_with_fallbacks() {
    const Value arguments = Value::parse(R"({"b":true,"i":5,"d":1.5,"s":"text"})");
    const ToolArgs args(arguments);
    MCP_CHECK(args.has("b"));
    MCP_CHECK(!args.has("z"));
    MCP_CHECK(args.get_bool("b"));
    MCP_CHECK(args.get_int("i") == 5);
    MCP_CHECK(args.get_double("d") == 1.5);
    MCP_CHECK(std::string_view(args.get_string("s")) == "text");
    MCP_CHECK(args.get_bool("z", true));
    MCP_CHECK(args.get_int("z", 7) == 7);
    MCP_CHECK(args.get_double("z", 2.5) == 2.5);
    MCP_CHECK(std::string_view(args.get_string("z", "fallback")) == "fallback");
    MCP_CHECK(args.get_int("s", 3) == 3);
}

void test_result_builders() {
    const ToolResult ok = ToolResult::text("hello");
    MCP_CHECK(!ok.is_error);
    MCP_CHECK(ok.content.size() == 1);
    MCP_CHECK(ok.content[0].get("type")->as_string() == "text");
    MCP_CHECK(ok.content[0].get("text")->as_string() == "hello");

    const ToolResult failed = ToolResult::error("broken");
    MCP_CHECK(failed.is_error);
    MCP_CHECK(failed.content[0].get("text")->as_string() == "broken");
}

void test_handler_shapes() {
    const RequestContext context;
    const Value arguments = Value::parse(R"({"n":2})");

    auto no_args = make_tool_handler([] { return "plain"; });
    MCP_CHECK(no_args(context, arguments).content[0].get("text")->as_string() == "plain");

    auto with_args = make_tool_handler([](const ToolArgs& args) {
        return args.get_int("n") == 2 ? ToolResult::text("two") : ToolResult::error("other");
    });
    MCP_CHECK(with_args(context, arguments).content[0].get("text")->as_string() == "two");

    auto with_context = make_tool_handler([](const RequestContext&, const ToolArgs&) { return "both"; });
    MCP_CHECK(with_context(context, arguments).content[0].get("text")->as_string() == "both");

    auto raw = make_tool_handler(
        [](const RequestContext&, const Value& value) { return value.contains("n") ? "raw" : "none"; });
    MCP_CHECK(raw(context, arguments).content[0].get("text")->as_string() == "raw");
}

}  // namespace

int main() {
    test_tool_args_reads_with_fallbacks();
    test_result_builders();
    test_handler_shapes();
    return mcp::test::summarize();
}
