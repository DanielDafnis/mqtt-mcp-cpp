// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/prompt.hpp"

#include "mcp/protocol/tool.hpp"

namespace mcp::protocol {

const char* to_wire(Role role) { return role == Role::Assistant ? "assistant" : "user"; }

PromptMessage PromptMessage::text(Role role, std::string_view text) {
    PromptMessage message;
    message.role = role;
    // Prompt content uses the same content block builders as tool results.
    message.content = text_content(text);
    return message;
}

PromptResult PromptResult::single(Role role, std::string_view text) {
    PromptResult result;
    result.messages.push_back(PromptMessage::text(role, text));
    return result;
}

json::Value to_json(const PromptMessage& message) {
    json::Value obj = json::Value::make_object();
    obj.set("role", json::Value(std::string(to_wire(message.role))));
    obj.set("content", message.content);
    return obj;
}

json::Value to_json(const PromptArgument& argument) {
    json::Value obj = json::Value::make_object();
    obj.set("name", json::Value(std::string(argument.name)));
    if (argument.title) obj.set("title", json::Value(std::string(*argument.title)));
    if (argument.description) obj.set("description", json::Value(std::string(*argument.description)));
    // `required` defaults to false, so it is only written when true.
    if (argument.required) obj.set("required", json::Value(true));
    return obj;
}

json::Value to_json(const Prompt& prompt) {
    json::Value obj = json::Value::make_object();
    obj.set("name", json::Value(std::string(prompt.name)));
    if (prompt.title) obj.set("title", json::Value(std::string(*prompt.title)));
    if (prompt.description) obj.set("description", json::Value(std::string(*prompt.description)));
    if (!prompt.arguments.empty()) {
        json::Value arguments = json::Value::make_array();
        for (const auto& argument : prompt.arguments) {
            arguments.push_back(to_json(argument));
        }
        obj.set("arguments", arguments);
    }
    if (prompt.icons) {
        obj.set("icons", *prompt.icons);
    }
    if (prompt.meta) {
        obj.set("_meta", *prompt.meta);
    }
    return obj;
}

}  // namespace mcp::protocol
