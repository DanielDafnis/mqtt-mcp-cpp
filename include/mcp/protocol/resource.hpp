// SPDX-License-Identifier: Apache-2.0
#pragma once
// Resource declarations and what a resource handler returns. A read returns a list of contents, each holding
// either text or a base64 blob. Only available when built with MCP_ENABLE_RESOURCES (the default).

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/protocol/request_context.hpp"

#ifdef MCP_ENABLE_RESOURCES

namespace mcp::protocol {

/// A text body for one resource contents entry.
struct TextBody {
    /// The text, at most MCP_MAX_RESOURCE_TEXT_BYTES.
    ResourceText text;
};

/// A binary body for one resource contents entry.
struct BlobBody {
    /// Must already be base64-encoded; sent as-is.
    ResourceText blob;
};

/// One entry of a resource read: a URI plus a text or blob body, never both.
struct ResourceContents {
    /// The URI this entry is for.
    String uri;
    /// Optional MIME type.
    std::optional<String> mime_type;
    /// The text or the blob.
    std::variant<TextBody, BlobBody> body;

    /**
     * A text entry.
     * @param uri The resource URI.
     * @param text The text; truncated to MCP_MAX_RESOURCE_TEXT_BYTES in the embedded profile.
     * @param mime_type Optional MIME type.
     * @return The entry.
     */
    static ResourceContents text(std::string_view uri, std::string_view text,
                                 std::optional<std::string_view> mime_type = std::nullopt);

    /**
     * A binary entry.
     * @param uri The resource URI.
     * @param base64_blob The data, already base64-encoded.
     * @param mime_type Optional MIME type.
     * @return The entry.
     */
    static ResourceContents blob(std::string_view uri, std::string_view base64_blob,
                                 std::optional<std::string_view> mime_type = std::nullopt);
};

/// The JSON form of a ResourceContents entry.
json::Value to_json(const ResourceContents& contents);

/// What a resource handler returns: the contents of one read.
struct ResourceResult {
    /// At most MCP_MAX_RESOURCE_CONTENTS entries.
    Vector<ResourceContents, MCP_MAX_RESOURCE_CONTENTS> contents;
    /// Overrides the default read TTL, e.g. short for a live reading, long for static data.
    std::optional<std::chrono::milliseconds> ttl;

    /**
     * A result holding one text entry.
     * @param uri The resource URI.
     * @param text The text.
     * @param mime_type Optional MIME type.
     * @return The result.
     */
    static ResourceResult text(std::string_view uri, std::string_view text,
                               std::optional<std::string_view> mime_type = std::nullopt);
};

/// Reads a resource; `uri` is the URI actually requested, even for a template. Don't keep the context.
using ResourceHandler = Function<ResourceResult(const RequestContext&, std::string_view uri)>;

/// A resource's declaration, as listed by resources/list.
struct Resource {
    /// Unique within the registry; resources/read looks resources up by it.
    String uri;
    /// A short name for the resource.
    String name;
    /// Optional display name.
    std::optional<String> title;
    /// Optional text shown to callers.
    std::optional<String> description;
    /// Optional MIME type of the contents.
    std::optional<String> mime_type;
    /// Size hint for clients; not checked.
    std::optional<uint64_t> size;
    /// Opaque passthroughs, emitted as given.
    std::optional<json::Value> icons;
    /// Optional annotations, emitted as given.
    std::optional<json::Value> annotations;
    /// Optional `_meta`, emitted as given.
    std::optional<json::Value> meta;
};

/// A URI template declaration, as listed by resources/templates/list.
struct ResourceTemplate {
    /// An RFC 6570 template; matched by its text before the first '{'.
    String uri_template;
    /// A short name for the template.
    String name;
    /// Optional display name.
    std::optional<String> title;
    /// Optional text shown to callers.
    std::optional<String> description;
    /// Optional MIME type of what matching reads return.
    std::optional<String> mime_type;
    /// Opaque passthroughs, emitted as given.
    std::optional<json::Value> icons;
    /// Optional annotations, emitted as given.
    std::optional<json::Value> annotations;
    /// Optional `_meta`, emitted as given.
    std::optional<json::Value> meta;
};

/// The JSON form of a Resource.
json::Value to_json(const Resource& resource);
/// The JSON form of a ResourceTemplate.
json::Value to_json(const ResourceTemplate& tmpl);

}  // namespace mcp::protocol

#else
// Resources support is compiled out, so using these types fails at compile time.
#endif  // MCP_ENABLE_RESOURCES
