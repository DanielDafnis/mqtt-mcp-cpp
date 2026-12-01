// SPDX-License-Identifier: Apache-2.0
#pragma once
// One device on the MQTT mesh: a server (its own tools) and a client (calling other devices' tools) sharing one
// transport. Not thread-safe: the "message thread" is the one the transport delivers messages on (Paho's thread,
// the esp-mqtt task). Once the MQTT client runs, call the node only from that thread.

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "mcp/config.hpp"
#include "mcp/node/capability.hpp"
#include "mcp/node/mcp_client.hpp"
#include "mcp/node/mcp_server.hpp"
#include "mcp/node/presence.hpp"
#include "mcp/protocol/presence.hpp"
#include "mcp/protocol/schema.hpp"
#include "mcp/protocol/tool.hpp"
#include "mcp/protocol/types.hpp"
#include "mcp/transport/clock.hpp"
#include "mcp/transport/correlator.hpp"
#include "mcp/transport/topic_scheme.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::node {

/// A device on the mesh: serves its own tools, calls other devices' tools, and announces itself. Not thread-safe.
class McpNode {
public:
    /**
     * Creates a node; call start() once the transport is connected.
     * @param self_device_id This device's MQTT address; with an invalid id the node stays inert.
     * @param mode How replies are addressed; Mqtt5Properties unless the broker only speaks MQTT 3.1.1.
     * @param transport Not owned; must outlive the node. Usually a ConnectionManager around a port.
     * @param clock Not owned; must outlive the node.
     * @param implementation This device's MCP identity (name, version), seen by peers.
     * @param server_capabilities Starting server capabilities; add_tool() adds the tools capability.
     * @param client_capabilities Declared in every outgoing request.
     * @param instructions Optional free-text guidance reported by server/discover.
     */
    McpNode(const transport::DeviceId& self_device_id, transport::CorrelationMode mode,
            transport::ITransport& transport, const transport::IClock& clock, protocol::Implementation implementation,
            protocol::ServerCapabilities server_capabilities = {},
            protocol::ClientCapabilities client_capabilities = {}, std::optional<String> instructions = std::nullopt);

    McpNode(const McpNode&) = delete;
    McpNode& operator=(const McpNode&) = delete;
    McpNode(McpNode&&) = delete;
    McpNode& operator=(McpNode&&) = delete;

    /// This device's MQTT address.
    const transport::DeviceId& self_device_id() const { return self_device_id_; }

    /// The client role, for lower-level calls.
    McpClient& client() { return client_; }
    /// The client role, read-only.
    const McpClient& client() const { return client_; }

    /// The server role, for custom methods, resources and prompts.
    McpServer& server() { return server_; }
    /// The server role, read-only.
    const McpServer& server() const { return server_; }

    /**
     * Adds a tool, republished after start(); call it before the MQTT client starts or on the message thread.
     * @param name 1-128 characters from [A-Za-z0-9_.-]; an existing tool with this name is replaced.
     * @param description What the tool does, shown to callers.
     * @param input_schema Its arguments, e.g. mcp::schema().required("on", mcp::boolean()).
     * @param handler Runs on each call; see protocol::make_tool_handler() for the accepted shapes.
     * @return Success, or the AddToolError saying why the tool was refused.
     */
    template <class Handler>
    protocol::AddToolResult add_tool(std::string_view name, std::string_view description,
                                     const protocol::SchemaBuilder& input_schema, Handler handler) {
        return after_tool_added(server_.add_tool(name, description, input_schema, std::move(handler)));
    }

    /**
     * Adds a tool whose input schema is already built JSON; same threading rule as the overload above.
     * @param name 1-128 characters from [A-Za-z0-9_.-]; an existing tool with this name is replaced.
     * @param description What the tool does, shown to callers.
     * @param input_schema An object schema.
     * @param handler Runs on each call; see protocol::make_tool_handler() for the accepted shapes.
     * @return Success, or the AddToolError saying why the tool was refused.
     */
    template <class Handler>
    protocol::AddToolResult add_tool(std::string_view name, std::string_view description, json::Value input_schema,
                                     Handler handler) {
        return after_tool_added(server_.add_tool(name, description, std::move(input_schema), std::move(handler)));
    }

    /**
     * Adds a tool that takes no arguments; same threading rule as the overloads above.
     * @param name 1-128 characters from [A-Za-z0-9_.-]; an existing tool with this name is replaced.
     * @param description What the tool does, shown to callers.
     * @param handler Runs on each call; see protocol::make_tool_handler() for the accepted shapes.
     * @return Success, or the AddToolError saying why the tool was refused.
     */
    template <class Handler>
    protocol::AddToolResult add_tool(std::string_view name, std::string_view description, Handler handler) {
        return after_tool_added(server_.add_tool(name, description, std::move(handler)));
    }

    /**
     * Adds a tool from a full declaration (title, annotations, output schema); same threading rule as above.
     * @param tool The declaration.
     * @param handler The raw handler; wrap friendlier shapes with protocol::make_tool_handler().
     * @return Success, or the AddToolError saying why the tool was refused.
     */
    protocol::AddToolResult add_tool(protocol::Tool tool, protocol::ToolHandler handler) {
        return after_tool_added(server_.add_tool(std::move(tool), std::move(handler)));
    }

#ifdef MCP_ENABLE_RESOURCES
    /**
     * Serves resources from a registry, republished after start(); same threading rule as add_tool().
     * @param registry Not owned; must outlive the node. Call publish_capabilities() after changing it.
     * @param list_ttl How long callers may cache resources/list, resources/templates/list and the document.
     * @param read_ttl Default cache time for reads; a handler can override it per response.
     * @return Success, or the list that is too large for a reply; a registry that does not fit is not installed.
     */
    CatalogueResult install_resources(const protocol::ResourceRegistry& registry,
                                      std::chrono::milliseconds list_ttl = std::chrono::milliseconds(60000),
                                      std::chrono::milliseconds read_ttl = std::chrono::milliseconds(5000)) {
        return after_catalogue_installed(server_.install_resources(registry, list_ttl, read_ttl));
    }
#endif

#ifdef MCP_ENABLE_PROMPTS
    /**
     * Serves prompts from a registry, republished after start(); same threading rule as add_tool().
     * @param registry Not owned; must outlive the node. Call publish_capabilities() after changing it.
     * @param list_ttl How long callers may cache prompts/list and the document.
     * @return Success, or the list that is too large for a reply; a registry that does not fit is not installed.
     */
    CatalogueResult install_prompts(const protocol::PromptRegistry& registry,
                                    std::chrono::milliseconds list_ttl = std::chrono::milliseconds(60000)) {
        return after_catalogue_installed(server_.install_prompts(registry, list_ttl));
    }
#endif

    /**
     * Calls a tool on another device; once the MQTT client runs, call it only on the message thread.
     * @param target_device_id Device that hosts the tool.
     * @param tool_name The tool's name.
     * @param arguments An object, e.g. mcp::args().set("on", true); null means no arguments.
     * @param timeout How long to wait before resolving with LocalFailure::Timeout.
     * @param on_result Called once with the outcome; drive tick() so timeouts fire.
     * @return False if nothing could be sent: bad arguments, an invalid target, a full pending table, or too large.
     */
    [[nodiscard]] bool call_tool(std::string_view target_device_id, std::string_view tool_name, json::Value arguments,
                                 std::chrono::milliseconds timeout, ToolCallback on_result) {
        return client_.call_tool(target_device_id, tool_name, std::move(arguments), timeout, transport_,
                                 std::move(on_result));
    }

    /**
     * Sends any request through this node (see McpClient::call()); same threading rule as call_tool().
     * @param request The request; its id and `_meta` are filled in here.
     * @param target_device_id Device the request is for.
     * @param timeout How long to wait before resolving with LocalFailure::Timeout.
     * @param on_response Called once with the outcome.
     * @return False if nothing was sent, e.g. for an invalid target or a request too large to send.
     */
    [[nodiscard]] bool call(jsonrpc::Request& request, std::string_view target_device_id,
                            std::chrono::milliseconds timeout,
                            transport::RequestCorrelator::ResponseCallback on_response) {
        return client_.call(request, target_device_id, timeout, transport_, std::move(on_response));
    }

    /**
     * Expires timed-out calls and reports how long you may sleep; off the message thread only if this node never calls.
     * @return Time until the next deadline (rounded up), or nullopt if no call is pending.
     */
    std::optional<std::chrono::milliseconds> tick() { return client_.tick(); }

    /**
     * Subscribes to this node's topics, starts routing messages, and publishes its presence and catalogue documents.
     * @return Success, or the first list too large to publish; the node has started either way.
     */
    CatalogueResult start();

    /**
     * Republishes the retained documents; call it before the MQTT client starts or on the message thread.
     * @return Success, or the first list too large for a reply; that list's previous document is left in place.
     */
    CatalogueResult publish_capabilities();

    /**
     * Reports every presence document on the mesh (this node's included); no peer state is kept.
     * @param callback Called for each document received.
     */
    void subscribe_presence(Function<void(const protocol::PeerPresence&)> callback);

    /**
     * Reports every capability document on the mesh; empty (offline) payloads are skipped.
     * @param callback Called with the device id and the parsed document.
     */
    void subscribe_capabilities(Function<void(const String& device_id, const json::Value& document)> callback);

    /**
     * Reports every tools document on the mesh; empty (offline) payloads are skipped.
     * @param callback Called with the device id and the parsed document.
     */
    void subscribe_tools(Function<void(const String& device_id, const json::Value& document)> callback);

    /**
     * Reports every resources document on the mesh; empty (offline) payloads are skipped.
     * @param callback Called with the device id and the parsed document.
     */
    void subscribe_resources(Function<void(const String& device_id, const json::Value& document)> callback);

    /**
     * Reports every prompts document on the mesh; empty (offline) payloads are skipped.
     * @param callback Called with the device id and the parsed document.
     */
    void subscribe_prompts(Function<void(const String& device_id, const json::Value& document)> callback);

    /**
     * Routes one inbound message to the client, the server or a subscribe_*() callback; start() installs this.
     * @param message The inbound message.
     * @return True if a route matched.
     */
    bool route(const transport::MqttMessage& message);

private:
    protocol::AddToolResult after_tool_added(protocol::AddToolResult added) {
        if (added && started_) {
            // The new tool is known to fit. Another list that has outgrown a reply is not this call's failure;
            // the application's own publish_capabilities() reports it.
            static_cast<void>(publish_capabilities());
        }
        return added;
    }

    CatalogueResult after_catalogue_installed(CatalogueResult installed) {
        if (installed && started_) {
            return publish_capabilities();
        }
        return installed;
    }

    transport::DeviceId self_device_id_;
    transport::ITransport& transport_;
    McpClient client_;
    McpServer server_;
    Function<void(const protocol::PeerPresence&)> presence_callback_;
    Function<void(const String&, const json::Value&)> capability_callback_;
    Function<void(const String&, const json::Value&)> tools_callback_;
    Function<void(const String&, const json::Value&)> resources_callback_;
    Function<void(const String&, const json::Value&)> prompts_callback_;
    bool started_ = false;
    // Holds the document being published.
    Payload document_payload_;
};

}  // namespace mcp::node
