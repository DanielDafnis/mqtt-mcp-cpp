// SPDX-License-Identifier: Apache-2.0
#pragma once
// Parses JSON-RPC text into a Request, Notification or Response, and serializes them back.

#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/jsonrpc/types.hpp"

namespace mcp::jsonrpc {

/// Which kind of message parse() found; the order matches ParsedMessage::payload's alternatives.
enum class MessageKind {
    Request,
    Notification,
    Response,
    Invalid,
};

/// The result of parse(): one message, or the error to reply with if the input was invalid.
struct ParsedMessage {
    /// The message, or the error to reply with when it was invalid.
    std::variant<Request, Notification, Response, Error> payload;

    /// The id read from an invalid message, if one could be read, so the error reply can carry it.
    Id recovered_id;

    /// Which alternative `payload` holds.
    MessageKind kind() const { return static_cast<MessageKind>(payload.index()); }

    /// The request, or nullptr if this is another kind.
    Request* request() { return std::get_if<Request>(&payload); }
    /// The request, or nullptr if this is another kind of message.
    const Request* request() const { return std::get_if<Request>(&payload); }
    /// The notification, or nullptr if this is another kind.
    Notification* notification() { return std::get_if<Notification>(&payload); }
    /// The notification, or nullptr if this is another kind of message.
    const Notification* notification() const { return std::get_if<Notification>(&payload); }
    /// The response, or nullptr if this is another kind.
    Response* response() { return std::get_if<Response>(&payload); }
    /// The response, or nullptr if this is another kind of message.
    const Response* response() const { return std::get_if<Response>(&payload); }
    /// The parse error, or nullptr if the message was valid.
    Error* parse_error() { return std::get_if<Error>(&payload); }
    /// Why the input was invalid, or nullptr if it parsed.
    const Error* parse_error() const { return std::get_if<Error>(&payload); }
};

/**
 * Parses and validates one JSON-RPC message.
 * @param text The raw message text, e.g. an MQTT payload.
 * @return The message, or MessageKind::Invalid with a ParseError, or InvalidRequest when it was too large to hold.
 */
ParsedMessage parse(std::string_view text);

/**
 * Validates an already-parsed JSON value as one JSON-RPC message.
 * @param value The JSON value to classify.
 * @return The message, or MessageKind::Invalid with an InvalidRequest error.
 */
ParsedMessage parse_value(const json::Value& value);

/**
 * Builds the JSON form of a message, including "jsonrpc": "2.0".
 * @param request The message to convert.
 * @return The JSON object.
 */
json::Value to_json(const Request& request);
/// Builds the JSON form of a notification, including "jsonrpc": "2.0".
json::Value to_json(const Notification& notification);
/// Builds the JSON form of a response, including "jsonrpc": "2.0".
json::Value to_json(const Response& response);

/**
 * Serializes a JSON value into a payload buffer.
 * @param value The value to serialize.
 * @param out Replaced with the compact JSON text.
 * @return False if the text didn't fit in MCP_MAX_PAYLOAD_BYTES or `value` lost data; `out` must not be sent.
 */
bool dump_to_payload(const json::Value& value, Payload& out);

/**
 * Serializes a message to compact JSON text, ready to publish.
 * @param request The message to serialize.
 * @return The text; in the embedded profile it is truncated past MCP_MAX_PAYLOAD_BYTES.
 */
Payload serialize(const Request& request);
/// Serializes a notification to compact JSON text, ready to publish.
Payload serialize(const Notification& notification);
/// Serializes a response to compact JSON text, ready to publish.
Payload serialize(const Response& response);

/**
 * Serializes a message into a caller's buffer, so no payload-sized copy goes on the stack.
 * @param request The message to serialize.
 * @param out Replaced with the text.
 * @return False if the text didn't fit in MCP_MAX_PAYLOAD_BYTES or the message lost data; `out` must not be sent.
 */
bool serialize_to(const Request& request, Payload& out);
/// Serializes a notification into a caller's buffer; false if it didn't fit or lost data.
bool serialize_to(const Notification& notification, Payload& out);
/// Serializes a response into a caller's buffer; false if it didn't fit or lost data.
bool serialize_to(const Response& response, Payload& out);

}  // namespace mcp::jsonrpc
