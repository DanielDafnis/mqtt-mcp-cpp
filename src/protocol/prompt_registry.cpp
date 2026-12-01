// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/prompt_registry.hpp"

#include "mcp/config.hpp"
#include "mcp/protocol/result.hpp"

namespace mcp::protocol {

namespace {

jsonrpc::Error invalid_params(std::string_view message) {
    return jsonrpc::Error{jsonrpc::error_code::InvalidParams, String(message), std::nullopt};
}

}  // namespace

bool PromptRegistry::register_prompt(Prompt prompt, PromptHandler handler) {
    if (prompt.arguments.size() > MCP_MAX_PROMPT_ARGUMENTS) {
        return false;
    }
    for (auto& entry : entries_) {
        if (entry.prompt.name == prompt.name) {
            entry.prompt = std::move(prompt);
            entry.handler = std::move(handler);
            return true;
        }
    }
    if (entries_.size() >= MCP_MAX_PROMPTS) {
        return false;
    }
    entries_.push_back(Entry{std::move(prompt), std::move(handler)});
    return true;
}

const PromptRegistry::Entry* PromptRegistry::find(std::string_view name) const {
    for (const auto& entry : entries_) {
        if (entry.prompt.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

json::Value PromptRegistry::build_list_result(std::chrono::milliseconds ttl) const {
    json::Value prompts = json::Value::make_array();
    for (const auto& entry : entries_) {
        prompts.push_back(to_json(entry.prompt));
    }

    json::Value result = json::Value::make_object();
    result.set("prompts", prompts);
    set_cacheable_fields(result, ttl, CacheScope::Public);
    return result;
}

MethodHandler PromptRegistry::prompts_list_handler(std::chrono::milliseconds ttl) const {
    return [this, ttl](const RequestContext&, const jsonrpc::Request& request) -> jsonrpc::Response {
        if (auto cursor = request.params->get("cursor");
            cursor && cursor->is_string() && !cursor->as_string().empty()) {
            return jsonrpc::Response::failure(
                request.id, invalid_params("unknown cursor: this server does not paginate prompts/list"));
        }
        return jsonrpc::Response::success(request.id, build_list_result(ttl));
    };
}

MethodHandler PromptRegistry::prompts_get_handler() const {
    return [this](const RequestContext& context, const jsonrpc::Request& request) -> jsonrpc::Response {
        auto name_val = request.params->get("name");
        if (!name_val || !name_val->is_string() || name_val->as_string().empty()) {
            return jsonrpc::Response::failure(request.id, invalid_params("prompts/get requires a string \"name\""));
        }
        const String name(name_val->as_string());

        const Entry* entry = find(name);
        if (!entry) {
            String msg("unknown prompt: ");
            msg += name;
            return jsonrpc::Response::failure(request.id, invalid_params(msg));
        }

        json::Value arguments = json::Value::make_object();
        if (auto args_val = request.params->get("arguments"); args_val && args_val->is_object()) {
            arguments = *args_val;
        }

        // Prompt results have no error flag, so a missing required argument is a JSON-RPC error.
        for (const auto& declared : entry->prompt.arguments) {
            if (!declared.required) {
                continue;
            }
            if (!arguments.get(std::string(declared.name).c_str()).has_value()) {
                String msg("prompts/get is missing required argument: ");
                msg += declared.name;
                return jsonrpc::Response::failure(request.id, invalid_params(msg));
            }
        }

        PromptResult prompt_result = entry->handler(context, arguments);
        if (prompt_result.messages.size() > MCP_MAX_PROMPT_MESSAGES) {
            return jsonrpc::Response::failure(
                request.id, jsonrpc::Error{jsonrpc::error_code::InternalError,
                                           "prompt result exceeds MCP_MAX_PROMPT_MESSAGES", std::nullopt});
        }

        json::Value messages = json::Value::make_array();
        for (const auto& message : prompt_result.messages) {
            messages.push_back(to_json(message));
        }

        json::Value result = json::Value::make_object();
        if (prompt_result.description) {
            result.set("description", json::Value(std::string(*prompt_result.description)));
        }
        result.set("messages", messages);
        // prompts/get results are not cacheable, so no TTL or cache scope is set.
        return jsonrpc::Response::success(request.id, result);
    };
}

}  // namespace mcp::protocol
