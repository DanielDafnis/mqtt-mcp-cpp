// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/resource_registry.hpp"

#include "mcp/config.hpp"
#include "mcp/protocol/result.hpp"

namespace mcp::protocol {

namespace {

jsonrpc::Error invalid_params(std::string_view message) {
    return jsonrpc::Error{jsonrpc::error_code::InvalidParams, String(message), std::nullopt};
}

// The template text before the first '{', used for prefix matching.
String literal_prefix(std::string_view uri_template) {
    const size_t brace = uri_template.find('{');
    return String(brace == std::string_view::npos ? uri_template : uri_template.substr(0, brace));
}

// True if the body didn't fit: truncated in the embedded profile, too long in the hosted one.
bool body_exceeds_bound(const ResourceContents& contents) {
    const ResourceText& body = std::holds_alternative<TextBody>(contents.body) ? std::get<TextBody>(contents.body).text
                                                                               : std::get<BlobBody>(contents.body).blob;
#ifdef MCP_PROFILE_EMBEDDED
    return body.overflowed();
#else
    return body.size() > MCP_MAX_RESOURCE_TEXT_BYTES;
#endif
}

bool starts_with(std::string_view haystack, std::string_view prefix) {
    return haystack.size() >= prefix.size() && haystack.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

bool ResourceRegistry::register_resource(Resource resource, ResourceHandler handler) {
    for (auto& entry : resources_) {
        if (entry.resource.uri == resource.uri) {
            entry.resource = std::move(resource);
            entry.handler = std::move(handler);
            return true;
        }
    }
    if (resources_.size() >= MCP_MAX_RESOURCES) {
        return false;
    }
    resources_.push_back(Entry{std::move(resource), std::move(handler)});
    return true;
}

bool ResourceRegistry::register_template(ResourceTemplate tmpl, ResourceHandler handler) {
    String prefix = literal_prefix(std::string_view(tmpl.uri_template));
    // A template starting with '{' would match every URI, so it is rejected.
    if (prefix.empty()) {
        return false;
    }

    for (auto& entry : templates_) {
        if (entry.tmpl.uri_template == tmpl.uri_template) {
            entry.tmpl = std::move(tmpl);
            entry.handler = std::move(handler);
            entry.prefix = std::move(prefix);
            return true;
        }
    }
    if (templates_.size() >= MCP_MAX_RESOURCE_TEMPLATES) {
        return false;
    }
    templates_.push_back(TemplateEntry{std::move(tmpl), std::move(handler), std::move(prefix)});
    return true;
}

const ResourceRegistry::Entry* ResourceRegistry::find(std::string_view uri) const {
    for (const auto& entry : resources_) {
        if (entry.resource.uri == uri) {
            return &entry;
        }
    }
    return nullptr;
}

const ResourceRegistry::TemplateEntry* ResourceRegistry::find_template(std::string_view uri) const {
    // The longest matching prefix wins, regardless of registration order.
    const TemplateEntry* best = nullptr;
    for (const auto& entry : templates_) {
        if (!starts_with(uri, std::string_view(entry.prefix))) {
            continue;
        }
        if (best == nullptr || entry.prefix.size() > best->prefix.size()) {
            best = &entry;
        }
    }
    return best;
}

json::Value ResourceRegistry::build_list_result(std::chrono::milliseconds ttl) const {
    json::Value resources = json::Value::make_array();
    for (const auto& entry : resources_) {
        resources.push_back(to_json(entry.resource));
    }

    json::Value result = json::Value::make_object();
    result.set("resources", resources);
    set_cacheable_fields(result, ttl, CacheScope::Public);
    return result;
}

json::Value ResourceRegistry::build_templates_list_result(std::chrono::milliseconds ttl) const {
    json::Value templates = json::Value::make_array();
    for (const auto& entry : templates_) {
        templates.push_back(to_json(entry.tmpl));
    }

    json::Value result = json::Value::make_object();
    result.set("resourceTemplates", templates);
    set_cacheable_fields(result, ttl, CacheScope::Public);
    return result;
}

MethodHandler ResourceRegistry::resources_list_handler(std::chrono::milliseconds ttl) const {
    return [this, ttl](const RequestContext&, const jsonrpc::Request& request) -> jsonrpc::Response {
        if (auto cursor = request.params->get("cursor");
            cursor && cursor->is_string() && !cursor->as_string().empty()) {
            return jsonrpc::Response::failure(
                request.id, invalid_params("unknown cursor: this server does not paginate resources/list"));
        }
        return jsonrpc::Response::success(request.id, build_list_result(ttl));
    };
}

MethodHandler ResourceRegistry::resources_templates_list_handler(std::chrono::milliseconds ttl) const {
    return [this, ttl](const RequestContext&, const jsonrpc::Request& request) -> jsonrpc::Response {
        if (auto cursor = request.params->get("cursor");
            cursor && cursor->is_string() && !cursor->as_string().empty()) {
            return jsonrpc::Response::failure(
                request.id, invalid_params("unknown cursor: this server does not paginate resources/templates/list"));
        }
        return jsonrpc::Response::success(request.id, build_templates_list_result(ttl));
    };
}

MethodHandler ResourceRegistry::resources_read_handler(std::chrono::milliseconds default_ttl) const {
    return [this, default_ttl](const RequestContext& context, const jsonrpc::Request& request) -> jsonrpc::Response {
        auto uri_val = request.params->get("uri");
        if (!uri_val || !uri_val->is_string() || uri_val->as_string().empty()) {
            return jsonrpc::Response::failure(request.id, invalid_params("resources/read requires a string \"uri\""));
        }
        const String uri(uri_val->as_string());

        const ResourceHandler* handler = nullptr;
        if (const Entry* entry = find(uri)) {
            handler = &entry->handler;
        } else if (const TemplateEntry* tmpl = find_template(uri)) {
            handler = &tmpl->handler;
        }
        if (handler == nullptr) {
            String msg("unknown resource: ");
            msg += uri;
            return jsonrpc::Response::failure(request.id, invalid_params(msg));
        }

        ResourceResult read = (*handler)(context, std::string_view(uri));
        if (read.contents.size() > MCP_MAX_RESOURCE_CONTENTS) {
            return jsonrpc::Response::failure(
                request.id, jsonrpc::Error{jsonrpc::error_code::InternalError,
                                           "resource result exceeds MCP_MAX_RESOURCE_CONTENTS", std::nullopt});
        }
        for (const auto& entry : read.contents) {
            if (body_exceeds_bound(entry)) {
                return jsonrpc::Response::failure(
                    request.id, jsonrpc::Error{jsonrpc::error_code::InternalError,
                                               "resource contents exceed MCP_MAX_RESOURCE_TEXT_BYTES", std::nullopt});
            }
        }

        json::Value contents = json::Value::make_array();
        for (const auto& block : read.contents) {
            contents.push_back(to_json(block));
        }

        json::Value result = json::Value::make_object();
        result.set("contents", contents);
        // resources/read results are cacheable, so they carry a TTL and cache scope.
        set_cacheable_fields(result, read.ttl.value_or(default_ttl), CacheScope::Public);
        return jsonrpc::Response::success(request.id, result);
    };
}

}  // namespace mcp::protocol
