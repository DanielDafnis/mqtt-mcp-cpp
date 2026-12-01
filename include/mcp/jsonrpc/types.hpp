// SPDX-License-Identifier: Apache-2.0
#pragma once
// JSON-RPC 2.0 message types, constrained the way MCP constrains them: request and response ids are a string or
// a number, never null. Transport- and JSON-backend-agnostic.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"

namespace mcp::jsonrpc {

/// A request id: a number or a string; std::monostate means "no id" (only valid on an error for an unreadable id).
using Id = std::variant<std::monostate, int64_t, String>;

/**
 * Formats an id as text, e.g. for MQTT correlation data.
 * @param id The id to format.
 * @return The number or string; empty for std::monostate.
 */
String id_to_string(const Id& id);

/// Hash for Id, so ids can key a hash map.
struct IdHash {
    /// Hashes an id of any type.
    size_t operator()(const Id& id) const noexcept;
};

/// The standard JSON-RPC 2.0 error codes.
namespace error_code {
/// The input is not valid JSON.
constexpr int ParseError = -32700;
/// The JSON is not a valid request; also sent for a payload over MCP_MAX_PAYLOAD_BYTES.
constexpr int InvalidRequest = -32600;
/// No handler is registered for the method.
constexpr int MethodNotFound = -32601;
/// The params are missing or wrong, including an unknown tool, resource or prompt.
constexpr int InvalidParams = -32602;
/// The server failed, for example a reply that would not fit.
constexpr int InternalError = -32603;
}  // namespace error_code

/// The error member of a failed response.
struct Error {
    /// A JSON-RPC or MCP error code.
    int code = error_code::InternalError;
    /// A short human-readable description.
    String message;
    /// Optional extra detail.
    std::optional<json::Value> data;
};

/// A call that expects a response with the same id.
struct Request {
    /// Echoed by the response.
    Id id;
    /// The method name, e.g. "tools/call".
    String method;
    /// Must be an object when present.
    std::optional<json::Value> params;
};

/// A one-way message: no id, and never answered.
struct Notification {
    /// The method name, e.g. "notifications/resources/updated".
    String method;
    /// An object, or absent.
    std::optional<json::Value> params;
};

/// The answer to a Request: exactly one of `result` and `error` is set.
struct Response {
    /// The id of the request this answers; null when that id could not be read.
    Id id;
    /// Set on success; exactly one of result and error is set.
    std::optional<json::Value> result;
    /// Set on failure; exactly one of result and error is set.
    std::optional<Error> error;

    /// True if this response carries an error rather than a result.
    bool is_error() const { return error.has_value(); }

    /**
     * Builds a successful response.
     * @param id The id of the request being answered.
     * @param result The result value.
     * @return The response.
     */
    static Response success(Id id, json::Value result);

    /**
     * Builds an error response.
     * @param id The id of the request being answered, or std::monostate if it could not be read.
     * @param error The error to report.
     * @return The response.
     */
    static Response failure(Id id, Error error);
};

}  // namespace mcp::jsonrpc
