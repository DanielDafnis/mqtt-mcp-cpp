// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <variant>

#include "mcp/jsonrpc/message.hpp"
#include "mcp/protocol/request_context.hpp"
#include "test_util.hpp"

using mcp::jsonrpc::Error;
using mcp::protocol::ContextResult;
using mcp::protocol::parse_context;
using mcp::protocol::RequestContext;

namespace {

constexpr char kVersion[] = "io.modelcontextprotocol/protocolVersion";
constexpr char kCapabilities[] = "io.modelcontextprotocol/clientCapabilities";

ContextResult context_for(const std::string& params) {
    std::string text = R"({"jsonrpc":"2.0","id":1,"method":"m")";
    if (!params.empty()) {
        text += R"(,"params":)" + params;
    }
    text += "}";
    const mcp::jsonrpc::ParsedMessage parsed = mcp::jsonrpc::parse(text);
    return parse_context(*parsed.request());
}

std::string meta(const std::string& body) { return R"({"_meta":{)" + body + "}}"; }

std::string version_member(const std::string& version) {
    return "\"" + std::string(kVersion) + "\":\"" + version + "\"";
}

std::string capabilities_member() { return "\"" + std::string(kCapabilities) + "\":{}"; }

int error_code_of(const ContextResult& result) { return std::get<Error>(result).code; }

void test_valid_context() {
    const ContextResult result = context_for(meta(version_member("2026-07-28") + "," + capabilities_member()));
    MCP_CHECK(std::holds_alternative<RequestContext>(result));
    MCP_CHECK(std::string_view(std::get<RequestContext>(result).protocol_version) == "2026-07-28");
}

void test_params_and_meta_must_be_objects() {
    const int invalid = mcp::jsonrpc::error_code::InvalidParams;
    MCP_CHECK(error_code_of(context_for("")) == invalid);
    MCP_CHECK(error_code_of(context_for("[]")) == invalid);
    MCP_CHECK(error_code_of(context_for("{}")) == invalid);
    MCP_CHECK(error_code_of(context_for(R"({"_meta":5})")) == invalid);
}

void test_version_is_required_and_checked() {
    const int invalid = mcp::jsonrpc::error_code::InvalidParams;
    MCP_CHECK(error_code_of(context_for(meta(capabilities_member()))) == invalid);
    MCP_CHECK(error_code_of(context_for(meta(version_member("") + "," + capabilities_member()))) == invalid);
    MCP_CHECK(error_code_of(context_for(meta(version_member("1999-01-01") + "," + capabilities_member()))) ==
              mcp::protocol::error_code::UnsupportedProtocolVersion);
}

void test_capabilities_are_required() {
    const int invalid = mcp::jsonrpc::error_code::InvalidParams;
    MCP_CHECK(error_code_of(context_for(meta(version_member("2026-07-28")))) == invalid);
    MCP_CHECK(error_code_of(context_for(meta(version_member("2026-07-28") + ",\"" + kCapabilities + "\":5"))) ==
              invalid);
}

void test_client_info_is_read_when_present() {
    const std::string info = R"("io.modelcontextprotocol/clientInfo":{"name":"tester","version":"1"})";
    const ContextResult result =
        context_for(meta(version_member("2026-07-28") + "," + capabilities_member() + "," + info));
    const auto& context = std::get<RequestContext>(result);
    MCP_CHECK(context.client_info.has_value());
    MCP_CHECK(std::string_view(context.client_info->name) == "tester");
}

}  // namespace

int main() {
    test_valid_context();
    test_params_and_meta_must_be_objects();
    test_version_is_required_and_checked();
    test_capabilities_are_required();
    test_client_info_is_read_when_present();
    return mcp::test::summarize();
}
