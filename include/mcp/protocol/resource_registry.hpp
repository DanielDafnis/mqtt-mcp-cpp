// SPDX-License-Identifier: Apache-2.0
#pragma once
// Holds registered resources and URI templates and builds the resources/* handlers that serve them. Works the
// same way as ToolRegistry.

#include <chrono>
#include <string>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/protocol/request_context.hpp"
#include "mcp/protocol/resource.hpp"

#ifdef MCP_ENABLE_RESOURCES

namespace mcp::protocol {

/// A set of resources and URI templates, served through McpServer::install_resources().
class ResourceRegistry {
public:
    /**
     * Adds a resource, or replaces the one with the same URI.
     * @param resource The declaration.
     * @param handler Runs on each resources/read of that URI.
     * @return False for a new URI once MCP_MAX_RESOURCES are registered.
     */
    [[nodiscard]] bool register_resource(Resource resource, ResourceHandler handler);

    /**
     * Adds a URI template, matched by prefix: "sensor://{id}" serves every URI starting "sensor://".
     * @param tmpl The declaration; a template starting with '{' is rejected.
     * @param handler Runs on each read of a matching URI.
     * @return False if rejected or once MCP_MAX_RESOURCE_TEMPLATES are registered.
     */
    [[nodiscard]] bool register_template(ResourceTemplate tmpl, ResourceHandler handler);

    /// True if no resource and no template is registered.
    bool empty() const { return resources_.empty() && templates_.empty(); }
    /// How many resources are registered, not counting templates.
    size_t size() const { return resources_.size(); }
    /// How many URI templates are registered.
    size_t template_count() const { return templates_.size(); }

    /**
     * Builds the resources/list result.
     * @param ttl How long callers may cache the result.
     * @return The result object.
     */
    json::Value build_list_result(std::chrono::milliseconds ttl) const;

    /**
     * Builds the resources/templates/list result.
     * @param ttl How long callers may cache the result.
     * @return The result object.
     */
    json::Value build_templates_list_result(std::chrono::milliseconds ttl) const;

    /**
     * Builds the resources/list handler: the full list, unpaginated, so any cursor gets -32602.
     * @param ttl How long callers may cache the result.
     * @return The handler; it reads this registry live, so the registry must outlive it.
     */
    MethodHandler resources_list_handler(std::chrono::milliseconds ttl) const;

    /**
     * Builds the resources/templates/list handler; same behaviour as resources_list_handler().
     * @param ttl How long callers may cache the result.
     * @return The handler; it reads this registry live, so the registry must outlive it.
     */
    MethodHandler resources_templates_list_handler(std::chrono::milliseconds ttl) const;

    /**
     * Builds the resources/read handler: exact URIs match before templates; no match gives -32602.
     * @param default_ttl Cache time for reads whose handler sets no ttl of its own.
     * @return The handler; it reads this registry live, so the registry must outlive it.
     */
    MethodHandler resources_read_handler(std::chrono::milliseconds default_ttl) const;

private:
    struct Entry {
        Resource resource;
        ResourceHandler handler;
    };
    struct TemplateEntry {
        ResourceTemplate tmpl;
        ResourceHandler handler;
        // Cached at registration: everything before the first '{'.
        String prefix;
    };

    // Kept in registration order so list output is deterministic.
    Vector<Entry, MCP_MAX_RESOURCES> resources_;
    Vector<TemplateEntry, MCP_MAX_RESOURCE_TEMPLATES> templates_;

    const Entry* find(std::string_view uri) const;
    const TemplateEntry* find_template(std::string_view uri) const;
};

}  // namespace mcp::protocol

#else
// Built without -DMCP_ENABLE_RESOURCES=ON -- see resource.hpp.
#endif  // MCP_ENABLE_RESOURCES
