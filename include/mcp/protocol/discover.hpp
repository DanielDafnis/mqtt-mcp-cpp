// SPDX-License-Identifier: Apache-2.0
#pragma once
// server/discover: the method every server must implement, describing its supported versions and capabilities.
// The retained capability document uses the same result shape.

#include <chrono>
#include <optional>
#include <string>

#include "mcp/config.hpp"
#include "mcp/jsonrpc/types.hpp"
#include "mcp/protocol/request_context.hpp"
#include "mcp/protocol/types.hpp"

namespace mcp::protocol {

/// The server/discover method name.
constexpr const char* kDiscoverMethod = "server/discover";

/**
 * Builds a server/discover result.
 * @param supported_versions The protocol versions this server accepts.
 * @param capabilities The server's capabilities.
 * @param instructions Optional free-text guidance for clients.
 * @return The result object.
 */
json::Value build_discover_result(const Vector<String, 4>& supported_versions, const ServerCapabilities& capabilities,
                                  const std::optional<String>& instructions);

/**
 * Builds the server/discover handler; McpServer registers it automatically.
 * @param capabilities Read live on each call; must outlive the handler.
 * @param instructions Read live on each call; must outlive the handler.
 * @param ttl How long callers may cache the result.
 * @return The handler.
 */
MethodHandler make_discover_handler(const ServerCapabilities& capabilities, const std::optional<String>& instructions,
                                    std::chrono::milliseconds ttl);

}  // namespace mcp::protocol
