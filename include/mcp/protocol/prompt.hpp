// SPDX-License-Identifier: Apache-2.0
#pragma once
// Prompt declarations and what a prompt handler returns: a list of messages, each from the user or the
// assistant. Only available when built with MCP_ENABLE_PROMPTS (the default).

#include <optional>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/protocol/request_context.hpp"

#ifdef MCP_ENABLE_PROMPTS

namespace mcp::protocol {

/// Who a prompt message is from.
enum class Role {
    User,
    Assistant,
};

/// The wire name of a Role ("user" or "assistant").
const char* to_wire(Role role);

/// One message of a prompt.
struct PromptMessage {
    /// Who the message is from.
    Role role = Role::User;
    /// A content block, built with the helpers in tool.hpp (e.g. text_content()).
    json::Value content;

    /**
     * A message holding one text block.
     * @param role Who the message is from.
     * @param text The text.
     * @return The message.
     */
    static PromptMessage text(Role role, std::string_view text);
};

/// The JSON form of a PromptMessage.
json::Value to_json(const PromptMessage& message);

/// What a prompt handler returns; prompts have no error flag, so failures are JSON-RPC errors.
struct PromptResult {
    /// Optional text describing the result.
    std::optional<String> description;
    /// At most MCP_MAX_PROMPT_MESSAGES entries.
    Vector<PromptMessage, MCP_MAX_PROMPT_MESSAGES> messages;

    /**
     * A result holding one text message.
     * @param role Who the message is from.
     * @param text The text.
     * @return The result.
     */
    static PromptResult single(Role role, std::string_view text);
};

/// Builds a prompt; arguments arrive as an object (empty if none were sent). Don't keep the context.
using PromptHandler = Function<PromptResult(const RequestContext&, const json::Value& arguments)>;

/// One argument a prompt accepts.
struct PromptArgument {
    /// The argument's key in the arguments object.
    String name;
    /// Optional display name.
    std::optional<String> title;
    /// Optional text shown to callers.
    std::optional<String> description;
    /// If true, prompts/get rejects calls without it.
    bool required = false;
};

/// A prompt's declaration, as listed by prompts/list.
struct Prompt {
    /// Unique within the registry; prompts/get looks prompts up by it.
    String name;
    /// Optional display name.
    std::optional<String> title;
    /// Optional text shown to callers.
    std::optional<String> description;
    /// At most MCP_MAX_PROMPT_ARGUMENTS entries.
    Vector<PromptArgument, MCP_MAX_PROMPT_ARGUMENTS> arguments;
    /// Opaque passthroughs, emitted as given.
    std::optional<json::Value> icons;
    /// Optional `_meta`, emitted as given.
    std::optional<json::Value> meta;
};

/// The JSON form of a PromptArgument.
json::Value to_json(const PromptArgument& argument);
/// The JSON form of a Prompt.
json::Value to_json(const Prompt& prompt);

}  // namespace mcp::protocol

#else
// Prompts support is compiled out, so using these types fails at compile time.
#endif  // MCP_ENABLE_PROMPTS
