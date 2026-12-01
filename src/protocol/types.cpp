// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/types.hpp"

namespace mcp::protocol {

String to_string(ResultType type) {
    switch (type) {
        case ResultType::InputRequired:
            return "input_required";
        case ResultType::Complete:
        default:
            return "complete";
    }
}

String to_string(CacheScope scope) { return scope == CacheScope::Private ? "private" : "public"; }

namespace {

void set_if_present(json::Value& obj, const char* key, const std::optional<String>& value) {
    if (value) {
        obj.set(key, json::Value(value->c_str()));
    }
}

void set_if_present(json::Value& obj, const char* key, const std::optional<json::Value>& value) {
    if (value) {
        obj.set(key, *value);
    }
}

}  // namespace

json::Value to_json(const Implementation& impl) {
    json::Value obj = json::Value::make_object();
    obj.set("name", json::Value(impl.name.c_str()));
    obj.set("version", json::Value(impl.version.c_str()));
    set_if_present(obj, "title", impl.title);
    set_if_present(obj, "description", impl.description);
    set_if_present(obj, "websiteUrl", impl.website_url);
    set_if_present(obj, "icons", impl.icons);
    return obj;
}

std::optional<Implementation> implementation_from_json(const json::Value& value) {
    if (!value.is_object()) {
        return std::nullopt;
    }
    auto name = value.get("name");
    auto version = value.get("version");
    if (!name || !name->is_string() || !version || !version->is_string()) {
        return std::nullopt;
    }

    Implementation impl;
    impl.name = String(name->as_string());
    impl.version = String(version->as_string());
    if (auto title = value.get("title"); title && title->is_string()) {
        impl.title = String(title->as_string());
    }
    if (auto description = value.get("description"); description && description->is_string()) {
        impl.description = String(description->as_string());
    }
    if (auto website_url = value.get("websiteUrl"); website_url && website_url->is_string()) {
        impl.website_url = String(website_url->as_string());
    }
    if (auto icons = value.get("icons")) {
        impl.icons = *icons;
    }
    return impl;
}

std::string_view to_string(ClientCapability capability) {
    switch (capability) {
        case ClientCapability::Experimental:
            return "experimental";
        case ClientCapability::Roots:
            return "roots";
        case ClientCapability::Sampling:
            return "sampling";
        case ClientCapability::Elicitation:
            return "elicitation";
        case ClientCapability::Extensions:
            return "extensions";
    }
    return {};
}

bool ClientCapabilities::has(std::string_view name) const {
    if (name == "experimental") {
        return experimental.has_value();
    }
    if (name == "roots") {
        return roots.has_value();
    }
    if (name == "sampling") {
        return sampling.has_value();
    }
    if (name == "elicitation") {
        return elicitation.has_value();
    }
    if (name == "extensions") {
        return extensions.has_value();
    }
    // Unknown capability names are looked up in `extensions`.
    if (extensions && extensions->is_object()) {
        return extensions->contains(name);
    }
    return false;
}

json::Value to_json(const ClientCapabilities& caps) {
    json::Value obj = json::Value::make_object();
    set_if_present(obj, "experimental", caps.experimental);
    set_if_present(obj, "roots", caps.roots);
    set_if_present(obj, "sampling", caps.sampling);
    set_if_present(obj, "elicitation", caps.elicitation);
    set_if_present(obj, "extensions", caps.extensions);
    return obj;
}

ClientCapabilities client_capabilities_from_json(const json::Value& value) {
    ClientCapabilities caps;
    if (!value.is_object()) {
        return caps;
    }
    caps.experimental = value.get("experimental");
    caps.roots = value.get("roots");
    caps.sampling = value.get("sampling");
    caps.elicitation = value.get("elicitation");
    caps.extensions = value.get("extensions");
    return caps;
}

json::Value to_json(const ServerCapabilities& caps) {
    json::Value obj = json::Value::make_object();
    set_if_present(obj, "experimental", caps.experimental);
    set_if_present(obj, "logging", caps.logging);
    set_if_present(obj, "completions", caps.completions);
    set_if_present(obj, "prompts", caps.prompts);
    set_if_present(obj, "resources", caps.resources);
    set_if_present(obj, "tools", caps.tools);
    set_if_present(obj, "extensions", caps.extensions);
    return obj;
}

}  // namespace mcp::protocol
