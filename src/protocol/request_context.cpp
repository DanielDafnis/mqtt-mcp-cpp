// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/request_context.hpp"

namespace mcp::protocol {

namespace {

jsonrpc::Error invalid_params(std::string_view message) {
    return jsonrpc::Error{jsonrpc::error_code::InvalidParams, String(message), std::nullopt};
}

}  // namespace

ContextResult parse_context(const jsonrpc::Request& request) {
    // (1) params must be an object, since `_meta` lives inside it.
    if (!request.params || !request.params->is_object()) {
        return ContextResult{invalid_params(R"(MCP request "params" must be an object carrying "_meta")")};
    }
    const json::Value& params = *request.params;

    // (2) params._meta must be an object.
    auto meta = params.get("_meta");
    if (!meta || !meta->is_object()) {
        return ContextResult{invalid_params("MCP request is missing required \"_meta\"")};
    }

    // (3) protocolVersion is required and must be the supported version.
    auto version_val = meta->get(meta_key::kProtocolVersion);
    if (!version_val || !version_val->is_string() || version_val->as_string().empty()) {
        return ContextResult{invalid_params(std::string("MCP request is missing required _meta[\"") +
                                            meta_key::kProtocolVersion + "\"]")};
    }
    const String protocol_version(version_val->as_string());
    if (!is_supported_protocol_version(protocol_version)) {
        String msg("unsupported protocol version: ");
        msg += protocol_version;
        return ContextResult{jsonrpc::Error{error_code::UnsupportedProtocolVersion, std::move(msg), std::nullopt}};
    }

    // (4) clientCapabilities is required and must be an object (it may be empty).
    auto capabilities_val = meta->get(meta_key::kClientCapabilities);
    if (!capabilities_val || !capabilities_val->is_object()) {
        return ContextResult{invalid_params(std::string("MCP request is missing required _meta[\"") +
                                            meta_key::kClientCapabilities + "\"]")};
    }

    RequestContext context;
    context.protocol_version = protocol_version;
    context.client_capabilities = client_capabilities_from_json(*capabilities_val);
    context.raw_meta = *meta;

    if (auto client_info_val = meta->get(meta_key::kClientInfo)) {
        context.client_info = implementation_from_json(*client_info_val);
    }
    if (auto log_level_val = meta->get(meta_key::kLogLevel); log_level_val && log_level_val->is_string()) {
        context.log_level = String(log_level_val->as_string());
    }
    if (auto progress_token_val = meta->get(meta_key::kProgressToken)) {
        context.progress_token = *progress_token_val;
    }
    if (auto traceparent = meta->get(meta_key::kTraceparent); traceparent && traceparent->is_string()) {
        context.trace_context.traceparent = String(traceparent->as_string());
    }
    if (auto tracestate = meta->get(meta_key::kTracestate); tracestate && tracestate->is_string()) {
        context.trace_context.tracestate = String(tracestate->as_string());
    }
    if (auto baggage = meta->get(meta_key::kBaggage); baggage && baggage->is_string()) {
        context.trace_context.baggage = String(baggage->as_string());
    }

    return ContextResult{std::move(context)};
}

}  // namespace mcp::protocol
