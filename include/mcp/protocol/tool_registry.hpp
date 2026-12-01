// SPDX-License-Identifier: Apache-2.0
#pragma once
// Holds registered tools and builds the tools/list and tools/call handlers that serve them. Most applications
// use McpServer::add_tool(), which keeps a registry internally.

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "mcp/config.hpp"
#include "mcp/protocol/request_context.hpp"
#include "mcp/protocol/tool.hpp"

namespace mcp::protocol {

/// Why a tool was not added; None means it was.
enum class AddToolError : std::uint8_t {
    /// The tool was added, or replaced the one with the same name.
    None,
    /// The name is not 1-128 characters from [A-Za-z0-9_.-].
    InvalidName,
    /// The input schema is not an object; an overflowed SchemaBuilder builds null.
    InvalidSchema,
    /// The title or description is longer than MCP_MAX_TOPIC_LEN or MCP_MAX_DESCRIPTION_LEN.
    TextTooLong,
    /// MCP_MAX_TOOLS tools are already registered.
    NoFreeSlot,
    /// The tools/list reply would be larger than MCP_MAX_PAYLOAD_BYTES.
    ListTooLarge,
    /// Building the tools/list reply ran out of JSON memory, which is capped at MCP_MAX_PAYLOAD_BYTES per value.
    JsonMemoryFull,
};

/**
 * Names an AddToolError, for logs.
 * @param error The error.
 * @return Its name, such as "NoFreeSlot"; a string literal.
 */
const char* to_string(AddToolError error);

/// The outcome of adding a tool: true if it was added, otherwise error() says why. One byte; must be read.
class [[nodiscard]] AddToolResult {
public:
    /**
     * Wraps an error code; implicit so functions can return an AddToolError directly.
     * @param error AddToolError::None for success.
     */
    constexpr AddToolResult(AddToolError error = AddToolError::None) noexcept  // NOLINT(google-explicit-constructor)
        : error_(error) {}

    /// True if the tool was added.
    constexpr explicit operator bool() const noexcept { return error_ == AddToolError::None; }
    /// Why the tool was not added, or AddToolError::None.
    constexpr AddToolError error() const noexcept { return error_; }

private:
    AddToolError error_;
};

/// A set of tools and their handlers, served through McpServer::install_tools().
class ToolRegistry {
public:
    /**
     * Adds a tool, or replaces the one with the same name; both arguments are moved from, so pass std::move().
     * @param tool The declaration; taken by reference so a 1 KB Tool isn't copied onto the stack.
     * @param handler Runs on each tools/call; see make_tool_handler() for friendlier handler shapes.
     * @return Success, or the first failed check() reason; nothing is moved from on failure.
     */
    AddToolResult register_tool(Tool&& tool, ToolHandler&& handler);

    /**
     * Checks whether register_tool() would accept a tool, without adding it.
     * @param tool The declaration.
     * @return InvalidName, TextTooLong, InvalidSchema or NoFreeSlot, in that order of checking; None if it fits.
     */
    AddToolError check(const Tool& tool) const;

    /// True if no tool is registered.
    bool empty() const { return entries_.empty(); }
    /// How many tools are registered.
    size_t size() const { return entries_.size(); }

    /**
     * Builds the tools/list result; shared by the handler and the retained tools document so both match.
     * @param ttl How long callers may cache the result.
     * @param candidate If non-null, listed as though registered, replacing any tool with its name.
     * @return The result object.
     */
    json::Value build_list_result(std::chrono::milliseconds ttl, const Tool* candidate = nullptr) const;

    /**
     * Builds the tools/list handler: the full list, unpaginated, so any cursor gets -32602.
     * @param ttl How long callers may cache the result.
     * @return The handler; it reads this registry live, so the registry must outlive it.
     */
    MethodHandler tools_list_handler(std::chrono::milliseconds ttl) const;

    /**
     * Builds the tools/call handler: unknown tool gives -32602, schema-invalid arguments an isError result.
     * @return The handler; it reads this registry live, so the registry must outlive it.
     */
    MethodHandler tools_call_handler() const;

private:
    struct Entry {
        Entry(Tool&& t, ToolHandler&& h) : tool(std::move(t)), handler(std::move(h)) {}
        Tool tool;
        ToolHandler handler;
    };

    // Kept in registration order so tools/list output is deterministic.
    Vector<Entry, MCP_MAX_TOOLS> entries_;
    const Entry* find(std::string_view name) const;
};

}  // namespace mcp::protocol
