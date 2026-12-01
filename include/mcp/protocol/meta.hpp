// SPDX-License-Identifier: Apache-2.0
#pragma once
// Builds the `_meta` object outgoing requests carry and adds it to their params. Keys are literal: `_meta` keys
// contain '/' and '.', so never treat them as paths.

#include <optional>
#include <string>
#include <string_view>

#include "mcp/json/value.hpp"
#include "mcp/jsonrpc/types.hpp"
#include "mcp/protocol/types.hpp"

namespace mcp::protocol {

/**
 * Sets params["_meta"][key], creating `params` and `_meta` as needed; other keys are left alone.
 * @param params The params object to modify.
 * @param key The literal `_meta` key.
 * @param value The value to store.
 */
void set_meta(json::Value& params, std::string_view key, json::Value value);

/**
 * Builds the standard request `_meta`.
 * @param protocol_version The protocol version to declare.
 * @param capabilities The client's capabilities.
 * @param client_info The client's identity; omitted when nullopt.
 * @return The `_meta` object.
 */
json::Value build_request_meta(std::string_view protocol_version, const ClientCapabilities& capabilities,
                               const std::optional<Implementation>& client_info = std::nullopt);

/**
 * Adds the standard `_meta` to a request's params; McpClient::call() does this for every request.
 * @param request The request to modify; params is created if unset.
 * @param protocol_version The protocol version to declare.
 * @param capabilities The client's capabilities.
 * @param client_info The client's identity; omitted when nullopt.
 */
void inject_request_meta(jsonrpc::Request& request, std::string_view protocol_version,
                         const ClientCapabilities& capabilities,
                         const std::optional<Implementation>& client_info = std::nullopt);

}  // namespace mcp::protocol
