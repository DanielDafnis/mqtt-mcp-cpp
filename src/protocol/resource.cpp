// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/resource.hpp"

namespace mcp::protocol {

namespace {

void set_optional_string(json::Value& obj, const char* key, const std::optional<String>& value) {
    if (value) {
        obj.set(key, json::Value(std::string(*value)));
    }
}

void set_optional_json(json::Value& obj, const char* key, const std::optional<json::Value>& value) {
    if (value) {
        obj.set(key, *value);
    }
}

}  // namespace

ResourceContents ResourceContents::text(std::string_view uri, std::string_view text,
                                        std::optional<std::string_view> mime_type) {
    ResourceContents contents;
    contents.uri = String(uri);
    contents.body = TextBody{ResourceText(text)};
    if (mime_type) {
        contents.mime_type = String(*mime_type);
    }
    return contents;
}

ResourceContents ResourceContents::blob(std::string_view uri, std::string_view base64_blob,
                                        std::optional<std::string_view> mime_type) {
    ResourceContents contents;
    contents.uri = String(uri);
    contents.body = BlobBody{ResourceText(base64_blob)};
    if (mime_type) {
        contents.mime_type = String(*mime_type);
    }
    return contents;
}

ResourceResult ResourceResult::text(std::string_view uri, std::string_view text,
                                    std::optional<std::string_view> mime_type) {
    ResourceResult result;
    result.contents.push_back(ResourceContents::text(uri, text, mime_type));
    return result;
}

json::Value to_json(const ResourceContents& contents) {
    json::Value obj = json::Value::make_object();
    obj.set("uri", json::Value(std::string(contents.uri)));
    set_optional_string(obj, "mimeType", contents.mime_type);
    // Exactly one of text or blob, as the variant guarantees.
    if (const auto* text = std::get_if<TextBody>(&contents.body)) {
        obj.set("text", json::Value(std::string(text->text)));
    } else {
        obj.set("blob", json::Value(std::string(std::get<BlobBody>(contents.body).blob)));
    }
    return obj;
}

json::Value to_json(const Resource& resource) {
    json::Value obj = json::Value::make_object();
    obj.set("uri", json::Value(std::string(resource.uri)));
    obj.set("name", json::Value(std::string(resource.name)));
    set_optional_string(obj, "title", resource.title);
    set_optional_string(obj, "description", resource.description);
    set_optional_string(obj, "mimeType", resource.mime_type);
    if (resource.size) {
        obj.set("size", json::Value(static_cast<int64_t>(*resource.size)));
    }
    set_optional_json(obj, "icons", resource.icons);
    set_optional_json(obj, "annotations", resource.annotations);
    set_optional_json(obj, "_meta", resource.meta);
    return obj;
}

json::Value to_json(const ResourceTemplate& tmpl) {
    json::Value obj = json::Value::make_object();
    obj.set("uriTemplate", json::Value(std::string(tmpl.uri_template)));
    obj.set("name", json::Value(std::string(tmpl.name)));
    set_optional_string(obj, "title", tmpl.title);
    set_optional_string(obj, "description", tmpl.description);
    set_optional_string(obj, "mimeType", tmpl.mime_type);
    set_optional_json(obj, "icons", tmpl.icons);
    set_optional_json(obj, "annotations", tmpl.annotations);
    set_optional_json(obj, "_meta", tmpl.meta);
    return obj;
}

}  // namespace mcp::protocol
