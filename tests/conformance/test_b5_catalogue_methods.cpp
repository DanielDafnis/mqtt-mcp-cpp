// SPDX-License-Identifier: Apache-2.0
// Binding section 5.3, the catalogue methods: unpaginated cacheable lists, -32602 for unknown names, and whole
// results or an error.
#include <optional>
#include <string>

#include "conformance.hpp"

using mcp::json::Value;
using mcp::test::contains;
using mcp::test::Device;

namespace {

constexpr char kCursor[] = R"("cursor":"page-2",)";

struct Catalogue : Device {
#ifdef MCP_ENABLE_RESOURCES
    mcp::protocol::ResourceRegistry resources;
#endif
#ifdef MCP_ENABLE_PROMPTS
    mcp::protocol::PromptRegistry prompts;
#endif

    Catalogue() {
        MCP_CHECK(node->add_tool("ping", "Replies.", [] { return "pong"; }));
        MCP_CHECK(node->add_tool("big", "Returns more than fits.",
                                 [] { return mcp::ToolResult::text(std::string(MCP_MAX_PAYLOAD_BYTES, 'x')); }));
#ifdef MCP_ENABLE_RESOURCES
        mcp::protocol::Resource resource;
        resource.uri = "sensor://temp";
        resource.name = "temperature";
        MCP_CHECK(
            resources.register_resource(std::move(resource), [](const mcp::RequestContext&, std::string_view uri) {
                return mcp::protocol::ResourceResult::text(uri, "21.5");
            }));
        mcp::protocol::Resource large;
        large.uri = "sensor://large";
        large.name = "text over MCP_MAX_RESOURCE_TEXT_BYTES";
        MCP_CHECK(resources.register_resource(std::move(large), [](const mcp::RequestContext&, std::string_view uri) {
            return mcp::protocol::ResourceResult::text(uri, std::string(MCP_MAX_RESOURCE_TEXT_BYTES + 1, 'x'));
        }));
        mcp::protocol::ResourceTemplate tmpl;
        tmpl.uri_template = "log://{id}";
        tmpl.name = "log";
        MCP_CHECK(resources.register_template(std::move(tmpl), [](const mcp::RequestContext&, std::string_view uri) {
            auto result = mcp::protocol::ResourceResult::text(uri, "entry");
            result.ttl = std::chrono::milliseconds(1234);
            return result;
        }));
        MCP_CHECK(node->install_resources(resources));
#endif
#ifdef MCP_ENABLE_PROMPTS
        mcp::protocol::Prompt prompt;
        prompt.name = "status_report";
        mcp::protocol::PromptArgument argument;
        argument.name = "room";
        argument.required = true;
        prompt.arguments.push_back(argument);
        MCP_CHECK(prompts.register_prompt(std::move(prompt), [](const mcp::RequestContext&, const Value&) {
            return mcp::protocol::PromptResult::single(mcp::protocol::Role::User, "Report.");
        }));
        MCP_CHECK(node->install_prompts(prompts));
#endif
        start_connected();
    }

    // Every request gets a fresh id, or the de-duplication window would answer with an earlier reply.
    int next_id = 1;
    std::string fresh_id() { return std::to_string(next_id++); }

    Value result(std::string_view method, std::string_view params = "") {
        const std::optional<Value> found = Value::parse(ask_text(fresh_id(), method, params)).get("result");
        return found ? *found : Value();
    }

    std::int64_t error_code(std::string_view method, std::string_view params) {
        const std::optional<Value> error = Value::parse(ask_text(fresh_id(), method, params)).get("error");
        return error ? error->get("code")->as_integer() : 0;
    }
};

const char* const kLists[] = {
    "tools/list",
#ifdef MCP_ENABLE_RESOURCES
    "resources/list",
    "resources/templates/list",
#endif
#ifdef MCP_ENABLE_PROMPTS
    "prompts/list",
#endif
};

// [B5.15] The whole list, no nextCursor, and -32602 for any cursor.
void test_b5_15_lists_are_not_paginated() {
    Catalogue catalogue;
    for (const char* method : kLists) {
        const Value result = catalogue.result(method);
        MCP_CONFORM("B5.15", result.is_object() && !result.contains("nextCursor"));
        MCP_CONFORM("B5.15", catalogue.error_code(method, kCursor) == -32602);
    }
    MCP_CONFORM("B5.15", catalogue.result("tools/list").get("tools")->size() == 2);
}

// [B5.16] Every list result is cacheable and public.
void test_b5_16_lists_are_cacheable_and_public() {
    Catalogue catalogue;
    for (const char* method : kLists) {
        const Value result = catalogue.result(method);
        MCP_CONFORM("B5.16", result.contains("ttlMs") && result.get("ttlMs")->is_integer());
        MCP_CONFORM("B5.16", result.get("cacheScope")->as_string() == "public");
    }
}

// [B5.17] Unknown or missing names are -32602; the method itself exists.
void test_b5_17_unknown_names_are_invalid_params() {
    Catalogue catalogue;
    MCP_CONFORM("B5.17", catalogue.error_code("tools/call", R"("name":"nope","arguments":{},)") == -32602);
#ifdef MCP_ENABLE_RESOURCES
    MCP_CONFORM("B5.17", catalogue.error_code("resources/read", R"("uri":"sensor://nope",)") == -32602);
    MCP_CONFORM("B5.17", catalogue.error_code("resources/read", R"("uri":7,)") == -32602);
    MCP_CONFORM("B5.17", catalogue.error_code("resources/read", "") == -32602);
#endif
#ifdef MCP_ENABLE_PROMPTS
    MCP_CONFORM("B5.17", catalogue.error_code("prompts/get", R"("name":"nope",)") == -32602);
    MCP_CONFORM("B5.17", catalogue.error_code("prompts/get", "") == -32602);
    MCP_CONFORM("B5.17", catalogue.error_code("prompts/get", R"("name":"status_report",)") == -32602);
#endif
}

// [B5.18] resources/read carries cache fields, the handler's TTL winning; prompts/get carries none.
void test_b5_18_read_is_cacheable_and_get_is_not() {
    Catalogue catalogue;
#ifdef MCP_ENABLE_RESOURCES
    const Value read = catalogue.result("resources/read", R"("uri":"sensor://temp",)");
    MCP_CONFORM("B5.18", read.get("ttlMs")->as_integer() == 5000);
    MCP_CONFORM("B5.18", read.get("cacheScope")->as_string() == "public");
    MCP_CONFORM("B5.18", catalogue.result("resources/read", R"("uri":"log://7",)").get("ttlMs")->as_integer() == 1234);
#endif
#ifdef MCP_ENABLE_PROMPTS
    const Value prompt = catalogue.result("prompts/get", R"("name":"status_report","arguments":{"room":"lab"},)");
    MCP_CONFORM("B5.18", prompt.contains("messages"));
    MCP_CONFORM("B5.18", !prompt.contains("ttlMs") && !prompt.contains("cacheScope"));
#endif
    MCP_CONFORM("B5.18", catalogue.count_on("mcp/device-a/tools") == 1);
}

// [B5.19] A result over a bound is an error, never a shortened result.
void test_b5_19_results_that_do_not_fit_are_refused() {
    Catalogue catalogue;
    const std::string big = catalogue.ask_text(catalogue.fresh_id(), "tools/call", R"("name":"big","arguments":{},)");
    MCP_CONFORM("B5.19", contains(big, "-32603") && !contains(big, "xxxxxxxx"));
#ifdef MCP_ENABLE_RESOURCES
    MCP_CONFORM("B5.19", catalogue.error_code("resources/read", R"("uri":"sensor://large",)") == -32603);
#endif
}

}  // namespace

int main() {
    test_b5_15_lists_are_not_paginated();
    test_b5_16_lists_are_cacheable_and_public();
    test_b5_17_unknown_names_are_invalid_params();
    test_b5_18_read_is_cacheable_and_get_is_not();
    test_b5_19_results_that_do_not_fit_are_refused();
    return mcp::test::summarize();
}
