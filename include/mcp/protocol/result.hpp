// SPDX-License-Identifier: Apache-2.0
#pragma once
// Helpers that add required fields to results: McpServer stamps every successful result once, and cacheable
// methods add their TTL and cache scope.

#include <chrono>
#include <optional>

#include "mcp/json/value.hpp"
#include "mcp/protocol/types.hpp"

namespace mcp::protocol {

/**
 * Adds resultType (Complete) and server info to a result, unless the handler already set them.
 * @param result The result object to modify.
 * @param server_info Added under `_meta`; skipped when nullopt.
 */
void stamp_result(json::Value& result, const std::optional<Implementation>& server_info);

/**
 * Sets ttlMs and cacheScope on a cacheable result (e.g. server/discover, tools/list), never tools/call.
 * @param result The result object to modify.
 * @param ttl How long callers may cache the result.
 * @param scope Who may share the cached result.
 */
void set_cacheable_fields(json::Value& result, std::chrono::milliseconds ttl, CacheScope scope);

}  // namespace mcp::protocol
