// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/tool.hpp"

#include <algorithm>

namespace mcp::protocol {

namespace {

json::Value block_of(const char* type) {
    json::Value block = json::Value::make_object();
    block.set("type", json::Value(type));
    return block;
}

void set_optional(json::Value& obj, const char* key, std::optional<std::string_view> value) {
    if (value) {
        obj.set(key, json::Value(std::string(*value)));
    }
}

json::Value binary_block(const char* type, std::string_view base64_data, std::string_view mime_type) {
    json::Value block = block_of(type);
    block.set("data", json::Value(std::string(base64_data)));
    block.set("mimeType", json::Value(std::string(mime_type)));
    return block;
}

json::Value embedded(json::Value resource) {
    json::Value block = block_of("resource");
    block.set("resource", std::move(resource));
    return block;
}

json::Value resource_contents(std::string_view uri, const char* body_key, std::string_view body,
                              std::optional<std::string_view> mime_type) {
    json::Value contents = json::Value::make_object();
    contents.set("uri", json::Value(std::string(uri)));
    set_optional(contents, "mimeType", mime_type);
    contents.set(body_key, json::Value(std::string(body)));
    return contents;
}

bool is_tool_name_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
           c == '.';
}

}  // namespace

json::Value text_content(std::string_view text) {
    json::Value block = block_of("text");
    block.set("text", json::Value(std::string(text)));
    return block;
}

json::Value image_content(std::string_view base64_data, std::string_view mime_type) {
    return binary_block("image", base64_data, mime_type);
}

json::Value audio_content(std::string_view base64_data, std::string_view mime_type) {
    return binary_block("audio", base64_data, mime_type);
}

json::Value resource_link(std::string_view uri, std::string_view name, std::optional<std::string_view> mime_type,
                          std::optional<std::string_view> description) {
    json::Value block = block_of("resource_link");
    block.set("uri", json::Value(std::string(uri)));
    block.set("name", json::Value(std::string(name)));
    set_optional(block, "description", description);
    set_optional(block, "mimeType", mime_type);
    return block;
}

json::Value embedded_text_resource(std::string_view uri, std::string_view text,
                                   std::optional<std::string_view> mime_type) {
    return embedded(resource_contents(uri, "text", text, mime_type));
}

json::Value embedded_blob_resource(std::string_view uri, std::string_view base64_blob,
                                   std::optional<std::string_view> mime_type) {
    return embedded(resource_contents(uri, "blob", base64_blob, mime_type));
}

bool is_valid_tool_name(std::string_view name) {
    return !name.empty() && name.size() <= 128 && std::all_of(name.begin(), name.end(), is_tool_name_char);
}

bool ToolArgs::has(std::string_view name) const { return arguments_.contains(name); }

bool ToolArgs::get_bool(std::string_view name, bool fallback) const {
    const auto value = arguments_.get(name);
    return value && value->is_bool() ? value->as_bool() : fallback;
}

int64_t ToolArgs::get_int(std::string_view name, int64_t fallback) const {
    const auto value = arguments_.get(name);
    return value && value->is_integer() ? value->as_integer() : fallback;
}

double ToolArgs::get_double(std::string_view name, double fallback) const {
    const auto value = arguments_.get(name);
    if (!value) {
        return fallback;
    }
    if (value->is_double()) {
        return value->as_double();
    }
    return value->is_integer() ? static_cast<double>(value->as_integer()) : fallback;
}

String ToolArgs::get_string(std::string_view name, std::string_view fallback) const {
    const auto value = arguments_.get(name);
    return value && value->is_string() ? String(value->as_string()) : String(fallback);
}

ToolResult ToolResult::text(std::string_view text) {
    ToolResult result;
    result.content.push_back(text_content(text));
    return result;
}

ToolResult ToolResult::error(std::string_view message) {
    ToolResult result;
    result.content.push_back(text_content(message));
    result.is_error = true;
    return result;
}

namespace {

json::Value annotations_to_json(const ToolAnnotations& annotations) {
    json::Value obj = json::Value::make_object();
    if (annotations.title) {
        obj.set("title", json::Value(annotations.title->c_str()));
    }
    if (annotations.read_only_hint) {
        obj.set("readOnlyHint", json::Value(*annotations.read_only_hint));
    }
    if (annotations.destructive_hint) {
        obj.set("destructiveHint", json::Value(*annotations.destructive_hint));
    }
    if (annotations.idempotent_hint) {
        obj.set("idempotentHint", json::Value(*annotations.idempotent_hint));
    }
    if (annotations.open_world_hint) {
        obj.set("openWorldHint", json::Value(*annotations.open_world_hint));
    }
    return obj;
}

}  // namespace

json::Value to_json(const Tool& tool) {
    json::Value obj = json::Value::make_object();
    obj.set("name", json::Value(tool.name.c_str()));
    if (tool.title) {
        obj.set("title", json::Value(tool.title->c_str()));
    }
    if (tool.description) {
        obj.set("description", json::Value(tool.description->c_str()));
    }
    obj.set("inputSchema", tool.input_schema);
    if (tool.output_schema) {
        obj.set("outputSchema", *tool.output_schema);
    }
    if (tool.annotations) {
        obj.set("annotations", annotations_to_json(*tool.annotations));
    }
    if (tool.icons) {
        obj.set("icons", *tool.icons);
    }
    if (tool.meta) {
        obj.set("_meta", *tool.meta);
    }
    return obj;
}

}  // namespace mcp::protocol
