// SPDX-License-Identifier: Apache-2.0
#pragma once
// Tool declarations, content builders, typed argument access, and what a tool handler returns.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/protocol/request_context.hpp"

namespace mcp::protocol {

/// Optional hints about a tool's behaviour for clients; not enforced.
struct ToolAnnotations {
    /// Optional display name.
    std::optional<String> title;
    /// The tool changes nothing.
    std::optional<bool> read_only_hint;
    /// The tool may undo or destroy something; meaningful only when not read-only.
    std::optional<bool> destructive_hint;
    /// Calling it again with the same arguments has no further effect.
    std::optional<bool> idempotent_hint;
    /// The tool reaches beyond this device, e.g. the network.
    std::optional<bool> open_world_hint;
};

/**
 * A text content block, for tool results and prompts.
 * @param text The text.
 * @return The content block.
 */
json::Value text_content(std::string_view text);

/**
 * An image content block.
 * @param base64_data The image, already base64-encoded.
 * @param mime_type E.g. "image/png".
 * @return The content block.
 */
json::Value image_content(std::string_view base64_data, std::string_view mime_type);

/**
 * An audio content block.
 * @param base64_data The audio, already base64-encoded.
 * @param mime_type E.g. "audio/wav".
 * @return The content block.
 */
json::Value audio_content(std::string_view base64_data, std::string_view mime_type);

/**
 * A link to a resource the caller can read separately.
 * @param uri The resource URI.
 * @param name A display name.
 * @param mime_type Optional MIME type.
 * @param description Optional description.
 * @return The content block.
 */
json::Value resource_link(std::string_view uri, std::string_view name,
                          std::optional<std::string_view> mime_type = std::nullopt,
                          std::optional<std::string_view> description = std::nullopt);

/**
 * A resource embedded as text.
 * @param uri The resource URI.
 * @param text The resource's text.
 * @param mime_type Optional MIME type.
 * @return The content block.
 */
json::Value embedded_text_resource(std::string_view uri, std::string_view text,
                                   std::optional<std::string_view> mime_type = std::nullopt);

/**
 * A resource embedded as binary data.
 * @param uri The resource URI.
 * @param base64_blob The data, already base64-encoded.
 * @param mime_type Optional MIME type.
 * @return The content block.
 */
json::Value embedded_blob_resource(std::string_view uri, std::string_view base64_blob,
                                   std::optional<std::string_view> mime_type = std::nullopt);

/// What a tool handler returns: content blocks, optional structured content, and an error flag.
struct ToolResult {
    /// At most MCP_MAX_CONTENT_BLOCKS entries; more turns the reply into an error result.
    Vector<json::Value, MCP_MAX_CONTENT_BLOCKS> content;
    /// Required when the tool declares an output schema, and checked against it.
    std::optional<json::Value> structured_content;
    /// True if the tool failed; the content then explains why.
    bool is_error = false;

    /**
     * A result holding one text block.
     * @param text The text.
     * @return The result.
     */
    static ToolResult text(std::string_view text);

    /**
     * A failed result: a normal reply with isError set, so the caller can read the message and react.
     * @param message What went wrong.
     * @return The result.
     */
    static ToolResult error(std::string_view message);
};

/// The raw handler form: arguments arrive as an object (empty if none were sent); don't keep the context.
using ToolHandler = Function<ToolResult(const RequestContext&, const json::Value& arguments)>;

/// Typed, read-only access to a tool call's arguments; valid only during the handler call it was given to.
class ToolArgs {
public:
    /**
     * Wraps a call's arguments.
     * @param arguments The arguments object; not copied, so it must outlive this object.
     */
    explicit ToolArgs(const json::Value& arguments) : arguments_(arguments) {}

    /// True if the caller supplied argument `name`.
    bool has(std::string_view name) const;

    /**
     * Reads a boolean argument.
     * @param name The argument name.
     * @param fallback Returned if the argument is missing or not a boolean.
     * @return The value.
     */
    bool get_bool(std::string_view name, bool fallback = false) const;

    /**
     * Reads an integer argument.
     * @param name The argument name.
     * @param fallback Returned if the argument is missing or not an integer.
     * @return The value.
     */
    int64_t get_int(std::string_view name, int64_t fallback = 0) const;

    /**
     * Reads a numeric argument; integers are converted.
     * @param name The argument name.
     * @param fallback Returned if the argument is missing or not a number.
     * @return The value.
     */
    double get_double(std::string_view name, double fallback = 0.0) const;

    /**
     * Reads a string argument.
     * @param name The argument name.
     * @param fallback Returned if the argument is missing or not a string.
     * @return A copy; truncated to MCP_MAX_TOPIC_LEN in the embedded profile.
     */
    String get_string(std::string_view name, std::string_view fallback = {}) const;

    /**
     * Reads an argument of any type, e.g. an array or object.
     * @param name The argument name.
     * @return A copy of the value, or nullopt if missing.
     */
    std::optional<json::Value> get(std::string_view name) const { return arguments_.get(name); }

    /// The whole arguments object.
    const json::Value& raw() const { return arguments_; }

private:
    const json::Value& arguments_;  // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members): a view, by design
};

namespace internal {

inline ToolResult to_tool_result(ToolResult result) { return result; }
inline ToolResult to_tool_result(std::string_view text) { return ToolResult::text(text); }

template <class>
inline constexpr bool kUnsupportedToolHandler = false;

}  // namespace internal

/**
 * Adapts a callable into a ToolHandler; McpServer::add_tool() calls this for you.
 * @tparam Handler Takes (const ToolArgs&), (const RequestContext&, const ToolArgs&), the raw form, or nothing.
 * @param handler The callable; it may return a ToolResult or any string, which becomes a text result.
 * @return The wrapped handler.
 */
template <class Handler>
ToolHandler make_tool_handler(Handler handler) {
    if constexpr (std::is_invocable_v<const Handler&, const RequestContext&, const ToolArgs&>) {
        return [h = std::move(handler)](const RequestContext& context, const json::Value& arguments) -> ToolResult {
            return internal::to_tool_result(h(context, ToolArgs(arguments)));
        };
    } else if constexpr (std::is_invocable_v<const Handler&, const ToolArgs&>) {
        return [h = std::move(handler)](const RequestContext&, const json::Value& arguments) -> ToolResult {
            return internal::to_tool_result(h(ToolArgs(arguments)));
        };
    } else if constexpr (std::is_invocable_v<const Handler&, const RequestContext&, const json::Value&>) {
        return [h = std::move(handler)](const RequestContext& context, const json::Value& arguments) -> ToolResult {
            return internal::to_tool_result(h(context, arguments));
        };
    } else if constexpr (std::is_invocable_v<const Handler&>) {
        return [h = std::move(handler)](const RequestContext&, const json::Value&) -> ToolResult {
            return internal::to_tool_result(h());
        };
    } else {
        static_assert(internal::kUnsupportedToolHandler<Handler>,
                      "tool handler must take (const ToolArgs&), (const RequestContext&, const ToolArgs&), "
                      "(const RequestContext&, const json::Value&) or no arguments");
        return {};
    }
}

/// A tool's full declaration, as listed by tools/list; add_tool() fills in the common fields for you.
struct Tool {
    /// 1-128 characters from [A-Za-z0-9_.-].
    String name;
    /// At most MCP_MAX_TOPIC_LEN characters; register_tool() rejects a longer one.
    std::optional<String> title;
    /// At most MCP_MAX_DESCRIPTION_LEN characters; register_tool() rejects a longer one.
    std::optional<Text> description;
    /// Must be an object schema, or register_tool() refuses the tool; build it with SchemaBuilder.
    json::Value input_schema;
    /// When set, tools/call checks the handler's structured content against it.
    std::optional<json::Value> output_schema;
    /// Optional hints about the tool's behaviour, for callers; never enforced.
    std::optional<ToolAnnotations> annotations;
    /// Opaque Icon[] array, emitted as given.
    std::optional<json::Value> icons;
    /// Opaque _meta object, emitted as given.
    std::optional<json::Value> meta;
};

/**
 * Checks a tool name.
 * @param name The candidate name.
 * @return True if it is 1-128 characters from [A-Za-z0-9_.-].
 */
bool is_valid_tool_name(std::string_view name);

/// The JSON form of a Tool, as tools/list reports it.
json::Value to_json(const Tool& tool);

}  // namespace mcp::protocol
