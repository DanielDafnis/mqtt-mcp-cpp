// SPDX-License-Identifier: Apache-2.0
#pragma once
// The server role: answers requests addressed to this device. Add tools with add_tool(); McpNode bundles it
// with a client and wires it to a transport.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "mcp/config.hpp"
#include "mcp/core/dispatcher.hpp"
#include "mcp/protocol/prompt_registry.hpp"
#include "mcp/protocol/resource_registry.hpp"
#include "mcp/protocol/schema.hpp"
#include "mcp/protocol/tool.hpp"
#include "mcp/protocol/tool_registry.hpp"
#include "mcp/protocol/types.hpp"
#include "mcp/transport/correlator.hpp"
#include "mcp/transport/dedup_window.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::node {

/// Which of a device's lists is too large to send; a list also counts as too large when building it ran out of
/// JSON memory.
enum class CatalogueError : std::uint8_t {
    /// Every list that was checked fits.
    None,
    /// The tools/list reply would be larger than MCP_MAX_PAYLOAD_BYTES.
    ToolsListTooLarge,
    /// The resources/list reply would be larger than MCP_MAX_PAYLOAD_BYTES.
    ResourcesListTooLarge,
    /// The resources/templates/list reply would be larger than MCP_MAX_PAYLOAD_BYTES.
    ResourceTemplatesListTooLarge,
    /// The prompts/list reply would be larger than MCP_MAX_PAYLOAD_BYTES.
    PromptsListTooLarge,
};

/**
 * Names a CatalogueError, for logs.
 * @param error The error.
 * @return Its name, such as "ResourcesListTooLarge"; a string literal.
 */
const char* to_string(CatalogueError error);

/// The outcome of installing or publishing a device's lists: true if all fit, otherwise error() names the first
/// that does not. One byte; must be read.
class [[nodiscard]] CatalogueResult {
public:
    /**
     * Wraps an error code; implicit so functions can return a CatalogueError directly.
     * @param error CatalogueError::None for success.
     */
    constexpr CatalogueResult(
        CatalogueError error = CatalogueError::None) noexcept  // NOLINT(google-explicit-constructor)
        : error_(error) {}

    /// True if every list fits.
    constexpr explicit operator bool() const noexcept { return error_ == CatalogueError::None; }
    /// The first list that does not fit, or CatalogueError::None.
    constexpr CatalogueError error() const noexcept { return error_; }

private:
    CatalogueError error_;
};

/// The server role of a node: validates, de-duplicates and dispatches inbound requests. Not thread-safe; see McpNode.
class McpServer {
public:
    /**
     * Creates a server that answers server/discover and subscriptions/listen; add tools to do more.
     * @param self_device_id This device; requests addressed to it are answered.
     * @param mode How replies are addressed; must match the peers'.
     * @param clock Not owned; must outlive the server.
     * @param server_info This device's MCP identity, stamped on every result.
     * @param capabilities Starting capabilities; add_tool() and install_*() add to them.
     * @param instructions Optional free-text guidance reported by server/discover.
     * @param discover_ttl How long callers may cache server/discover and the capability document.
     * @param dedup_ttl How long a reply is remembered for answering a redelivered request.
     */
    McpServer(const transport::DeviceId& self_device_id, transport::CorrelationMode mode,
              const transport::IClock& clock, protocol::Implementation server_info,
              protocol::ServerCapabilities capabilities = {}, std::optional<String> instructions = std::nullopt,
              std::chrono::milliseconds discover_ttl = std::chrono::milliseconds(60000),
              std::chrono::milliseconds dedup_ttl = std::chrono::milliseconds(30000));

    McpServer(const McpServer&) = delete;
    McpServer& operator=(const McpServer&) = delete;
    McpServer(McpServer&&) = delete;
    McpServer& operator=(McpServer&&) = delete;

    /// This device's id; requests addressed to it are answered.
    const transport::DeviceId& self_device_id() const { return self_device_id_; }
    /// How replies are addressed.
    transport::CorrelationMode mode() const { return mode_; }

    /// The identity stamped on every result.
    const protocol::Implementation& server_info() const { return server_info_; }
    /// The declared capabilities; change them before start(), then republish.
    protocol::ServerCapabilities& capabilities() { return capabilities_; }
    /// The declared capabilities.
    const protocol::ServerCapabilities& capabilities() const { return capabilities_; }
    /// Free-text guidance reported by server/discover, if any.
    const std::optional<String>& instructions() const { return instructions_; }
    /// TTL of server/discover results; the retained capability document reuses it.
    std::chrono::milliseconds discover_ttl() const { return discover_ttl_; }

    /// The registry tools are served from, or nullptr before any tool is added. Not owned by the caller.
    const protocol::ToolRegistry* tools_registry() const { return tools_registry_; }
    /// How long callers may cache tools/list and the tools document.
    std::chrono::milliseconds tools_list_ttl() const { return tools_list_ttl_; }

#ifdef MCP_ENABLE_RESOURCES
    /// The installed resource registry, or nullptr before install_resources(). Not owned.
    const protocol::ResourceRegistry* resources_registry() const { return resources_registry_; }
    /// How long callers may cache resources/list and the resources document.
    std::chrono::milliseconds resources_list_ttl() const { return resources_list_ttl_; }
#endif

#ifdef MCP_ENABLE_PROMPTS
    /// The installed prompt registry, or nullptr before install_prompts(). Not owned.
    const protocol::PromptRegistry* prompts_registry() const { return prompts_registry_; }
    /// How long callers may cache prompts/list and the prompts document.
    std::chrono::milliseconds prompts_list_ttl() const { return prompts_list_ttl_; }
#endif

    /// The method table; register custom methods here before messages arrive.
    core::Dispatcher& dispatcher() { return dispatcher_; }
    /// The method table, read-only.
    const core::Dispatcher& dispatcher() const { return dispatcher_; }

    /**
     * Adds a tool and starts serving it; the easiest way to create one.
     * @param name 1-128 characters from [A-Za-z0-9_.-]; an existing tool with this name is replaced.
     * @param description What the tool does, shown to callers.
     * @param input_schema Its arguments, e.g. mcp::schema().required("on", mcp::boolean()).
     * @param handler Runs on each call; see protocol::make_tool_handler() for the accepted shapes.
     * @return Success, or the AddToolError saying why the tool was refused.
     */
    template <class Handler>
    protocol::AddToolResult add_tool(std::string_view name, std::string_view description,
                                     const protocol::SchemaBuilder& input_schema, Handler handler) {
        return add_described_tool(name, description, input_schema.build(),
                                  protocol::make_tool_handler(std::move(handler)));
    }

    /**
     * Adds a tool whose input schema is already built JSON.
     * @param name 1-128 characters from [A-Za-z0-9_.-]; an existing tool with this name is replaced.
     * @param description What the tool does, shown to callers.
     * @param input_schema An object schema.
     * @param handler Runs on each call; see protocol::make_tool_handler() for the accepted shapes.
     * @return Success, or the AddToolError saying why the tool was refused.
     */
    template <class Handler>
    protocol::AddToolResult add_tool(std::string_view name, std::string_view description, json::Value input_schema,
                                     Handler handler) {
        return add_described_tool(name, description, std::move(input_schema),
                                  protocol::make_tool_handler(std::move(handler)));
    }

    /**
     * Adds a tool that takes no arguments.
     * @param name 1-128 characters from [A-Za-z0-9_.-]; an existing tool with this name is replaced.
     * @param description What the tool does, shown to callers.
     * @param handler Runs on each call; see protocol::make_tool_handler() for the accepted shapes.
     * @return Success, or the AddToolError saying why the tool was refused.
     */
    template <class Handler>
    protocol::AddToolResult add_tool(std::string_view name, std::string_view description, Handler handler) {
        return add_described_tool(name, description, std::nullopt, protocol::make_tool_handler(std::move(handler)));
    }

    /**
     * Adds a tool from a full declaration, for title, annotations or an output schema.
     * @param tool The declaration.
     * @param handler The raw handler; wrap friendlier shapes with protocol::make_tool_handler().
     * @return Success, or the AddToolError saying why the tool was refused.
     */
    protocol::AddToolResult add_tool(protocol::Tool tool, protocol::ToolHandler handler);

    /**
     * Serves tools from your own registry instead of the built-in one, until the next add_tool().
     * @param registry Not owned; must outlive this server. Tools added to it later are served too.
     * @param list_ttl How long callers may cache tools/list.
     * @return Success, or ToolsListTooLarge; then nothing is installed.
     */
    CatalogueResult install_tools(const protocol::ToolRegistry& registry,
                                  std::chrono::milliseconds list_ttl = std::chrono::milliseconds(60000));

    /**
     * Checks that the installed tools list still fits a reply; call it after changing your own registry.
     * @return Success, also when no registry is installed, or ToolsListTooLarge.
     */
    CatalogueResult check_tools();

#ifdef MCP_ENABLE_RESOURCES
    /**
     * Serves resources/list, resources/read and resources/templates/list from a registry, declaring listChanged.
     * @param registry Not owned; must outlive this server. Call McpNode::publish_capabilities() after changing it.
     * @param list_ttl How long callers may cache both lists.
     * @param read_ttl Default cache time for reads; a handler can override it per response.
     * @return Success, or the list that is too large; then nothing is installed.
     */
    CatalogueResult install_resources(const protocol::ResourceRegistry& registry,
                                      std::chrono::milliseconds list_ttl = std::chrono::milliseconds(60000),
                                      std::chrono::milliseconds read_ttl = std::chrono::milliseconds(5000));

    /**
     * Checks that the installed resource lists still fit a reply; call it after changing the registry.
     * @return Success, also when no registry is installed, or the list that is too large.
     */
    CatalogueResult check_resources();
#endif

#ifdef MCP_ENABLE_PROMPTS
    /**
     * Serves prompts/list and prompts/get from a registry, declaring listChanged.
     * @param registry Not owned; must outlive this server. Call McpNode::publish_capabilities() after changing it.
     * @param list_ttl How long callers may cache prompts/list; prompts/get is never cacheable.
     * @return Success, or PromptsListTooLarge; then nothing is installed.
     */
    CatalogueResult install_prompts(const protocol::PromptRegistry& registry,
                                    std::chrono::milliseconds list_ttl = std::chrono::milliseconds(60000));

    /**
     * Checks that the installed prompts list still fits a reply; call it after changing the registry.
     * @return Success, also when no registry is installed, or PromptsListTooLarge.
     */
    CatalogueResult check_prompts();
#endif

    /// Topic filter to subscribe to so this server receives its requests.
    String request_topic_filter() const;

    /**
     * Checks whether a topic carries requests for this server, without reading the payload.
     * @param topic The topic of an inbound message.
     * @return True if the message should go to handle_message().
     */
    bool owns_topic(std::string_view topic) const;

    /**
     * Parses, validates and dispatches one inbound message; McpNode does this for you.
     * @param message A message received on request_topic_filter().
     * @return The reply to publish, its payload valid until the next handle_message(); nullopt when none is due.
     */
    std::optional<transport::MqttPublish> handle_message(const transport::MqttMessage& message);

private:
    // The add_tool() overloads end here, out of line, so the Tool is built once in one frame and then passed by
    // reference. A nullopt schema means the tool takes no arguments.
    protocol::AddToolResult add_described_tool(std::string_view name, std::string_view description,
                                               std::optional<json::Value> input_schema, protocol::ToolHandler handler);
    protocol::AddToolResult register_owned_tool(protocol::Tool& tool, protocol::ToolHandler& handler);

    enum class Fit : std::uint8_t { Fits, TooLarge, JsonMemoryFull };
    // Whether a list result fits a reply once stamped and wrapped. Serializes into reply_payload_.
    Fit reply_fits(json::Value result);
    // Registers the tools handlers for a registry whose list is known to fit.
    void serve_tools(const protocol::ToolRegistry& registry, std::chrono::milliseconds list_ttl);
#ifdef MCP_ENABLE_RESOURCES
    CatalogueError resources_error(const protocol::ResourceRegistry& registry, std::chrono::milliseconds list_ttl);
#endif

    // Device id of the requester, used as the de-duplication key; nullopt if the topics don't identify one.
    std::optional<String> requester_device_id(const transport::MqttMessage& message) const;

    transport::DeviceId self_device_id_;
    transport::CorrelationMode mode_;
    protocol::Implementation server_info_;
    protocol::ServerCapabilities capabilities_;
    std::optional<String> instructions_;
    std::chrono::milliseconds discover_ttl_;
    core::Dispatcher dispatcher_;
    protocol::ToolRegistry owned_tools_;
    const protocol::ToolRegistry* tools_registry_ = nullptr;
    std::chrono::milliseconds tools_list_ttl_{60000};
#ifdef MCP_ENABLE_RESOURCES
    const protocol::ResourceRegistry* resources_registry_ = nullptr;
    std::chrono::milliseconds resources_list_ttl_{60000};
#endif
#ifdef MCP_ENABLE_PROMPTS
    const protocol::PromptRegistry* prompts_registry_ = nullptr;
    std::chrono::milliseconds prompts_list_ttl_{60000};
#endif
    transport::DedupWindow dedup_;
    // The reply being sent; the publish handle_message() returns points into it or into dedup_.
    Payload reply_payload_;
};

}  // namespace mcp::node
