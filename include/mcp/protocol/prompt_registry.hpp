// SPDX-License-Identifier: Apache-2.0
#pragma once
// Holds registered prompts and builds the prompts/list and prompts/get handlers that serve them.

#include <chrono>
#include <string>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/protocol/prompt.hpp"
#include "mcp/protocol/request_context.hpp"

#ifdef MCP_ENABLE_PROMPTS

namespace mcp::protocol {

/// A set of prompts and their handlers, served through McpServer::install_prompts().
class PromptRegistry {
public:
    /**
     * Adds a prompt, or replaces the one with the same name.
     * @param prompt The declaration.
     * @param handler Runs on each prompts/get of that name.
     * @return False for a new name once MCP_MAX_PROMPTS are registered, or past MCP_MAX_PROMPT_ARGUMENTS.
     */
    [[nodiscard]] bool register_prompt(Prompt prompt, PromptHandler handler);

    /// True if no prompt is registered.
    bool empty() const { return entries_.empty(); }
    /// How many prompts are registered.
    size_t size() const { return entries_.size(); }

    /**
     * Builds the prompts/list result.
     * @param ttl How long callers may cache the result.
     * @return The result object.
     */
    json::Value build_list_result(std::chrono::milliseconds ttl) const;

    /**
     * Builds the prompts/list handler: the full list, unpaginated, so any cursor gets -32602.
     * @param ttl How long callers may cache the result.
     * @return The handler; it reads this registry live, so the registry must outlive it.
     */
    MethodHandler prompts_list_handler(std::chrono::milliseconds ttl) const;

    /**
     * Builds the prompts/get handler: unknown name or missing required argument gives -32602.
     * @return The handler; only argument presence is checked, so handlers validate values themselves.
     */
    MethodHandler prompts_get_handler() const;

private:
    struct Entry {
        Prompt prompt;
        PromptHandler handler;
    };

    // Kept in registration order so prompts/list output is deterministic.
    Vector<Entry, MCP_MAX_PROMPTS> entries_;
    const Entry* find(std::string_view name) const;
};

}  // namespace mcp::protocol

#else
// Built without -DMCP_ENABLE_PROMPTS=ON -- see prompt.hpp.
#endif  // MCP_ENABLE_PROMPTS
