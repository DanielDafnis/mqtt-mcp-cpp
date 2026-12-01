// SPDX-License-Identifier: Apache-2.0
#pragma once
// Each request's `_meta` is parsed and validated once, before dispatch, and handed to the handler as a
// RequestContext. Nothing is cached between requests.

#include <optional>
#include <string>
#include <variant>

#include "mcp/config.hpp"
#include "mcp/jsonrpc/types.hpp"
#include "mcp/protocol/types.hpp"

namespace mcp::protocol {

/// W3C trace context fields, carried through unchanged.
struct TraceContext {
    /// The W3C traceparent header value.
    std::optional<String> traceparent;
    /// The W3C tracestate header value.
    std::optional<String> tracestate;
    /// The W3C baggage header value.
    std::optional<String> baggage;
};

/// The validated `_meta` of one request; valid only during that request's handler, never store it.
struct RequestContext {
    /// The MCP revision the request was made for.
    String protocol_version;
    /// What the caller declared it supports.
    ClientCapabilities client_capabilities;
    /// The caller's self-reported identity, if sent; never use it to authorize anything.
    std::optional<Implementation> client_info;
    /// The log level the caller asked for, if any.
    std::optional<String> log_level;
    /// The caller's progress token, if any; this library sends no progress notifications.
    std::optional<json::Value> progress_token;
    /// W3C trace context, for passing on to calls this handler makes.
    TraceContext trace_context;
    /// The original `_meta` object, for extension keys not modeled above.
    json::Value raw_meta;
};

/// Either a valid RequestContext, or the error to reply with.
using ContextResult = std::variant<RequestContext, jsonrpc::Error>;

/// Handles one request; the same type as core::Dispatcher::Handler.
using MethodHandler = Function<jsonrpc::Response(const RequestContext&, const jsonrpc::Request&)>;

/**
 * Validates a request's `params._meta`; malformed optional fields are treated as absent.
 * @param request The request to validate.
 * @return The context, or -32602 for missing/invalid params or `_meta`, or -32022 for an unsupported version.
 */
ContextResult parse_context(const jsonrpc::Request& request);

}  // namespace mcp::protocol
