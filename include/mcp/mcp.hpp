// SPDX-License-Identifier: Apache-2.0
#pragma once
// Everything a typical application needs from the core, plus short mcp:: names for the common types.
// Also include your platform's transport port, from mcp/port/ (one per MQTT client library).

#include <optional>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/jsonrpc/message.hpp"
#include "mcp/jsonrpc/types.hpp"
#include "mcp/node/mcp_client.hpp"
#include "mcp/node/mcp_node.hpp"
#include "mcp/node/mcp_server.hpp"
#include "mcp/node/presence.hpp"
#include "mcp/protocol/request_context.hpp"
#include "mcp/protocol/schema.hpp"
#include "mcp/protocol/tool.hpp"
#include "mcp/protocol/tool_registry.hpp"
#include "mcp/protocol/types.hpp"
#include "mcp/transport/clock.hpp"
#include "mcp/transport/connection_manager.hpp"
#include "mcp/transport/correlator.hpp"
#include "mcp/transport/device_id.hpp"
#include "mcp/transport/topic_scheme.hpp"
#include "mcp/transport/transport.hpp"
#include "mcp/version.hpp"

#ifdef MCP_ENABLE_RESOURCES
#include "mcp/protocol/resource.hpp"
#include "mcp/protocol/resource_registry.hpp"
#endif

#ifdef MCP_ENABLE_PROMPTS
#include "mcp/protocol/prompt.hpp"
#include "mcp/protocol/prompt_registry.hpp"
#endif

namespace mcp {

using node::CatalogueError;
using node::CatalogueResult;
using node::McpClient;
using node::McpNode;
using node::McpServer;
using node::ToolCallback;
using node::ToolCallResult;
using protocol::AddToolError;
using protocol::AddToolResult;
using protocol::Implementation;
using protocol::RequestContext;
using protocol::SchemaBuilder;
using protocol::Tool;
using protocol::ToolArgs;
using protocol::ToolResult;
using transport::ConnectionManager;
using transport::CorrelationMode;
using transport::DeviceId;
using transport::ITransport;
using transport::LocalFailure;
using transport::SteadyClock;

/// Starts an input schema for add_tool(); chain .required() and .optional() onto it.
inline SchemaBuilder schema() { return {}; }

/**
 * Schema for a true/false argument.
 * @param description Shown to callers; optional.
 * @return The property schema, for SchemaBuilder::required() or optional().
 */
inline json::Value boolean(std::optional<std::string_view> description = std::nullopt) {
    return protocol::schema::boolean_schema(description);
}

/**
 * Schema for a whole-number argument.
 * @param description Shown to callers; optional.
 * @return The property schema, for SchemaBuilder::required() or optional().
 */
inline json::Value integer(std::optional<std::string_view> description = std::nullopt) {
    return protocol::schema::integer_schema(description);
}

/**
 * Schema for a numeric argument that may have a fractional part.
 * @param description Shown to callers; optional.
 * @return The property schema, for SchemaBuilder::required() or optional().
 */
inline json::Value number(std::optional<std::string_view> description = std::nullopt) {
    return protocol::schema::number_schema(description);
}

/**
 * Schema for a string argument.
 * @param description Shown to callers; optional.
 * @return The property schema, for SchemaBuilder::required() or optional().
 */
inline json::Value text(std::optional<std::string_view> description = std::nullopt) {
    return protocol::schema::string_schema(description);
}

/**
 * Schema for an array argument.
 * @param items Schema every element must match, e.g. mcp::integer().
 * @param description Shown to callers; optional.
 * @return The property schema, for SchemaBuilder::required() or optional().
 */
inline json::Value array_of(json::Value items, std::optional<std::string_view> description = std::nullopt) {
    return protocol::schema::array_schema(std::move(items), description);
}

/// Starts the arguments object for call_tool(); chain .set("name", value) onto it.
inline json::Value args() { return json::Value::make_object(); }

}  // namespace mcp
