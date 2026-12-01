// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/tool_registry.hpp"

#include "mcp/config.hpp"
#include "mcp/protocol/result.hpp"
#include "mcp/protocol/schema.hpp"

namespace mcp::protocol {

namespace {

jsonrpc::Error invalid_params(std::string_view message) {
    return jsonrpc::Error{jsonrpc::error_code::InvalidParams, String(message), std::nullopt};
}

json::Value build_call_tool_result(const ToolResult& result) {
    json::Value obj = json::Value::make_object();
    json::Value content = json::Value::make_array();
    for (const auto& block : result.content) {
        content.push_back(block);
    }
    obj.set("content", content);
    if (result.structured_content) {
        obj.set("structuredContent", *result.structured_content);
    }
    if (result.is_error) {
        obj.set("isError", json::Value(true));
    }
    return obj;
}

// A successful result must match the declared output schema; error results are exempt.
std::optional<String> output_schema_violation(const Tool& tool, const ToolResult& result) {
    if (!tool.output_schema || result.is_error) {
        return std::nullopt;
    }
    if (!result.structured_content) {
        return String("tool declares an outputSchema but returned no structuredContent");
    }
    if (auto error = validate_against_schema(*tool.output_schema, *result.structured_content)) {
        String msg("structuredContent does not match outputSchema: ");
        msg += *error;
        return msg;
    }
    return std::nullopt;
}

// True if `text` was stored whole: the embedded profile truncates on assignment and flags it.
template <class Text>
bool stored_whole(const Text& text, size_t limit) {
#ifdef MCP_PROFILE_EMBEDDED
    (void)limit;
    return !text.overflowed();
#else
    return text.size() <= limit;
#endif
}

template <class Text>
bool stored_whole(const std::optional<Text>& text, size_t limit) {
    return !text || stored_whole(*text, limit);
}

// A cut-off title or description would change what a client thinks the tool does, so it is refused instead.
bool text_fits(const Tool& tool) {
    return stored_whole(tool.title, MCP_MAX_TOPIC_LEN) && stored_whole(tool.description, MCP_MAX_DESCRIPTION_LEN) &&
           (!tool.annotations || stored_whole(tool.annotations->title, MCP_MAX_TOPIC_LEN));
}

}  // namespace

const char* to_string(AddToolError error) {
    switch (error) {
        case AddToolError::None:
            return "None";
        case AddToolError::InvalidName:
            return "InvalidName";
        case AddToolError::InvalidSchema:
            return "InvalidSchema";
        case AddToolError::TextTooLong:
            return "TextTooLong";
        case AddToolError::NoFreeSlot:
            return "NoFreeSlot";
        case AddToolError::ListTooLarge:
            return "ListTooLarge";
        case AddToolError::JsonMemoryFull:
            return "JsonMemoryFull";
    }
    return "Unknown";
}

AddToolError ToolRegistry::check(const Tool& tool) const {
    if (!is_valid_tool_name(tool.name)) {
        return AddToolError::InvalidName;
    }
    if (!text_fits(tool)) {
        return AddToolError::TextTooLong;
    }
    // MCP requires an object input schema; a null one also means a SchemaBuilder overflowed.
    if (!tool.input_schema.is_object()) {
        return AddToolError::InvalidSchema;
    }
    // Replacing a tool needs no new slot.
    if (entries_.size() >= MCP_MAX_TOOLS && find(tool.name) == nullptr) {
        return AddToolError::NoFreeSlot;
    }
    return AddToolError::None;
}

AddToolResult ToolRegistry::register_tool(Tool&& tool, ToolHandler&& handler) {
    if (const AddToolError error = check(tool); error != AddToolError::None) {
        return error;
    }
    for (auto& entry : entries_) {
        if (entry.tool.name == tool.name) {
            entry.tool = std::move(tool);
            entry.handler = std::move(handler);
            return AddToolError::None;
        }
    }
    entries_.emplace_back(std::move(tool), std::move(handler));
    return AddToolError::None;
}

const ToolRegistry::Entry* ToolRegistry::find(std::string_view name) const {
    for (const auto& entry : entries_) {
        if (entry.tool.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

json::Value ToolRegistry::build_list_result(std::chrono::milliseconds ttl, const Tool* candidate) const {
    json::Value tools = json::Value::make_array();
    bool candidate_listed = candidate == nullptr;
    for (const auto& entry : entries_) {
        if (candidate != nullptr && entry.tool.name == candidate->name) {
            tools.push_back(to_json(*candidate));
            candidate_listed = true;
        } else {
            tools.push_back(to_json(entry.tool));
        }
    }
    if (!candidate_listed) {
        tools.push_back(to_json(*candidate));
    }

    json::Value result = json::Value::make_object();
    result.set("tools", tools);
    set_cacheable_fields(result, ttl, CacheScope::Public);
    return result;
}

MethodHandler ToolRegistry::tools_list_handler(std::chrono::milliseconds ttl) const {
    return [this, ttl](const RequestContext&, const jsonrpc::Request& request) -> jsonrpc::Response {
        // params is already known to be an object; cursor is the only field read here.
        if (auto cursor = request.params->get("cursor");
            cursor && cursor->is_string() && !cursor->as_string().empty()) {
            return jsonrpc::Response::failure(
                request.id, invalid_params("unknown cursor: this server does not paginate tools/list"));
        }

        return jsonrpc::Response::success(request.id, build_list_result(ttl));
    };
}

MethodHandler ToolRegistry::tools_call_handler() const {
    return [this](const RequestContext& context, const jsonrpc::Request& request) -> jsonrpc::Response {
        auto name_val = request.params->get("name");
        if (!name_val || !name_val->is_string() || name_val->as_string().empty()) {
            return jsonrpc::Response::failure(request.id, invalid_params("tools/call requires a string \"name\""));
        }
        const String name(name_val->as_string());

        const Entry* entry = find(name);
        if (!entry) {
            String msg("unknown tool: ");
            msg += name;
            return jsonrpc::Response::failure(request.id, invalid_params(msg));
        }

        json::Value arguments = json::Value::make_object();
        if (auto args_val = request.params->get("arguments"); args_val && args_val->is_object()) {
            arguments = *args_val;
        }

        if (auto validation_error = validate_against_schema(entry->tool.input_schema, arguments)) {
            return jsonrpc::Response::success(request.id, build_call_tool_result(ToolResult::error(*validation_error)));
        }

        ToolResult const tool_result = entry->handler(context, arguments);
        // Problems in the handler's output become isError results so the caller sees why. The size check only
        // applies to the hosted profile, where vectors are unbounded.
        if (tool_result.content.size() > MCP_MAX_CONTENT_BLOCKS) {
            return jsonrpc::Response::success(
                request.id, build_call_tool_result(ToolResult::error("tool result exceeds MCP_MAX_CONTENT_BLOCKS")));
        }
        if (auto violation = output_schema_violation(entry->tool, tool_result)) {
            return jsonrpc::Response::success(request.id, build_call_tool_result(ToolResult::error(*violation)));
        }
        return jsonrpc::Response::success(request.id, build_call_tool_result(tool_result));
    };
}

}  // namespace mcp::protocol
