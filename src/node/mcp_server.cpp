// SPDX-License-Identifier: Apache-2.0
#include "mcp/node/mcp_server.hpp"

#include <limits>

#include "mcp/config.hpp"
#include "mcp/jsonrpc/message.hpp"
#include "mcp/protocol/discover.hpp"
#include "mcp/protocol/result.hpp"
#include "mcp/protocol/subscriptions.hpp"
#include "mcp/transport/topic_scheme.hpp"

namespace mcp::node {

McpServer::McpServer(const transport::DeviceId& self_device_id, transport::CorrelationMode mode,
                     const transport::IClock& clock, protocol::Implementation server_info,
                     protocol::ServerCapabilities capabilities, std::optional<String> instructions,
                     std::chrono::milliseconds discover_ttl, std::chrono::milliseconds dedup_ttl)
    : self_device_id_(self_device_id),
      mode_(mode),
      server_info_(std::move(server_info)),
      capabilities_(std::move(capabilities)),
      instructions_(std::move(instructions)),
      discover_ttl_(discover_ttl),
      dedup_(clock, dedup_ttl) {
    // Every server answers server/discover; the handler reads capabilities_ and instructions_ live.
    dispatcher_.register_method(protocol::kDiscoverMethod,
                                protocol::make_discover_handler(capabilities_, instructions_, discover_ttl));
    // subscriptions/listen is always registered too; it reads capabilities_ live and grants list changes only for
    // catalogues declaring listChanged.
    dispatcher_.register_method(protocol::kSubscriptionsListenMethod,
                                protocol::make_subscriptions_listen_handler(capabilities_));
}

const char* to_string(CatalogueError error) {
    switch (error) {
        case CatalogueError::None:
            return "None";
        case CatalogueError::ToolsListTooLarge:
            return "ToolsListTooLarge";
        case CatalogueError::ResourcesListTooLarge:
            return "ResourcesListTooLarge";
        case CatalogueError::ResourceTemplatesListTooLarge:
            return "ResourceTemplatesListTooLarge";
        case CatalogueError::PromptsListTooLarge:
            return "PromptsListTooLarge";
    }
    return "Unknown";
}

McpServer::Fit McpServer::reply_fits(json::Value result) {
    protocol::stamp_result(result, server_info_);
    // The reply is the largest form of a list, so its retained document fits whenever the reply does.
    const jsonrpc::Response reply =
        jsonrpc::Response::success(jsonrpc::Id{std::numeric_limits<int64_t>::min()}, std::move(result));
    if (jsonrpc::serialize_to(reply, reply_payload_)) {
        return Fit::Fits;
    }
    // Serializing fails when the text overflows the payload or the JSON lost data; only the first fills it.
#ifdef MCP_PROFILE_EMBEDDED
    const bool text_too_large = reply_payload_.overflowed();
#else
    const bool text_too_large = reply_payload_.size() > MCP_MAX_PAYLOAD_BYTES;
#endif
    return text_too_large ? Fit::TooLarge : Fit::JsonMemoryFull;
}

protocol::AddToolResult McpServer::add_tool(protocol::Tool tool, protocol::ToolHandler handler) {
    return register_owned_tool(tool, handler);
}

protocol::AddToolResult McpServer::add_described_tool(std::string_view name, std::string_view description,
                                                      std::optional<json::Value> input_schema,
                                                      protocol::ToolHandler handler) {
    // Built in place; a String or Text temporary would put another full-capacity buffer on the stack.
    protocol::Tool tool;
    tool.name.assign(name);
    tool.description.emplace(description);
    if (input_schema) {
        tool.input_schema = std::move(*input_schema);
    } else {
        // The same schema SchemaBuilder builds with no properties, without its stack-heavy builder.
        tool.input_schema = json::Value::make_object();
        tool.input_schema.set("type", json::Value("object"));
        tool.input_schema.set("properties", json::Value::make_object());
    }
    return register_owned_tool(tool, handler);
}

protocol::AddToolResult McpServer::register_owned_tool(protocol::Tool& tool, protocol::ToolHandler& handler) {
    // The cheap checks go first, so their reason is reported rather than a list that doesn't fit.
    if (const protocol::AddToolError error = owned_tools_.check(tool); error != protocol::AddToolError::None) {
        return error;
    }
    switch (reply_fits(owned_tools_.build_list_result(tools_list_ttl_, &tool))) {
        case Fit::Fits:
            break;
        case Fit::TooLarge:
            return protocol::AddToolError::ListTooLarge;
        case Fit::JsonMemoryFull:
            return protocol::AddToolError::JsonMemoryFull;
    }
    const protocol::AddToolResult added = owned_tools_.register_tool(std::move(tool), std::move(handler));
    if (added && tools_registry_ != &owned_tools_) {
        serve_tools(owned_tools_, tools_list_ttl_);
    }
    return added;
}

CatalogueResult McpServer::install_tools(const protocol::ToolRegistry& registry, std::chrono::milliseconds list_ttl) {
    if (reply_fits(registry.build_list_result(list_ttl)) != Fit::Fits) {
        return CatalogueError::ToolsListTooLarge;
    }
    serve_tools(registry, list_ttl);
    return CatalogueError::None;
}

CatalogueResult McpServer::check_tools() {
    // add_tool() checks the built-in registry on every change, so only an installed one can have outgrown a reply.
    if (tools_registry_ == nullptr || tools_registry_ == &owned_tools_) {
        return CatalogueError::None;
    }
    return reply_fits(tools_registry_->build_list_result(tools_list_ttl_)) == Fit::Fits
               ? CatalogueError::None
               : CatalogueError::ToolsListTooLarge;
}

void McpServer::serve_tools(const protocol::ToolRegistry& registry, std::chrono::milliseconds list_ttl) {
    // listChanged is true because every catalogue change republishes the retained tools document.
    json::Value tools_capability = json::Value::make_object();
    tools_capability.set("listChanged", json::Value(true));
    capabilities_.tools = tools_capability;
    dispatcher_.register_method("tools/list", registry.tools_list_handler(list_ttl));
    dispatcher_.register_method("tools/call", registry.tools_call_handler());
    tools_registry_ = &registry;
    tools_list_ttl_ = list_ttl;
}

#ifdef MCP_ENABLE_RESOURCES
CatalogueError McpServer::resources_error(const protocol::ResourceRegistry& registry,
                                          std::chrono::milliseconds list_ttl) {
    if (reply_fits(registry.build_list_result(list_ttl)) != Fit::Fits) {
        return CatalogueError::ResourcesListTooLarge;
    }
    if (reply_fits(registry.build_templates_list_result(list_ttl)) != Fit::Fits) {
        return CatalogueError::ResourceTemplatesListTooLarge;
    }
    return CatalogueError::None;
}

CatalogueResult McpServer::check_resources() {
    return resources_registry_ == nullptr ? CatalogueError::None
                                          : resources_error(*resources_registry_, resources_list_ttl_);
}

CatalogueResult McpServer::install_resources(const protocol::ResourceRegistry& registry,
                                             std::chrono::milliseconds list_ttl, std::chrono::milliseconds read_ttl) {
    if (const CatalogueError error = resources_error(registry, list_ttl); error != CatalogueError::None) {
        return error;
    }
    // listChanged is true because the retained resources document is republished with every catalogue publish.
    // Per-resource subscriptions have no delivery yet, so subscribe stays false.
    json::Value resources_capability = json::Value::make_object();
    resources_capability.set("listChanged", json::Value(true));
    resources_capability.set("subscribe", json::Value(false));
    capabilities_.resources = resources_capability;
    dispatcher_.register_method("resources/list", registry.resources_list_handler(list_ttl));
    dispatcher_.register_method("resources/read", registry.resources_read_handler(read_ttl));
    dispatcher_.register_method("resources/templates/list", registry.resources_templates_list_handler(list_ttl));
    resources_registry_ = &registry;
    resources_list_ttl_ = list_ttl;
    return CatalogueError::None;
}
#endif

#ifdef MCP_ENABLE_PROMPTS
CatalogueResult McpServer::check_prompts() {
    if (prompts_registry_ == nullptr) {
        return CatalogueError::None;
    }
    return reply_fits(prompts_registry_->build_list_result(prompts_list_ttl_)) == Fit::Fits
               ? CatalogueError::None
               : CatalogueError::PromptsListTooLarge;
}

CatalogueResult McpServer::install_prompts(const protocol::PromptRegistry& registry,
                                           std::chrono::milliseconds list_ttl) {
    if (reply_fits(registry.build_list_result(list_ttl)) != Fit::Fits) {
        return CatalogueError::PromptsListTooLarge;
    }
    // listChanged is true because the retained prompts document is republished with every catalogue publish.
    json::Value prompts_capability = json::Value::make_object();
    prompts_capability.set("listChanged", json::Value(true));
    capabilities_.prompts = prompts_capability;
    dispatcher_.register_method("prompts/list", registry.prompts_list_handler(list_ttl));
    dispatcher_.register_method("prompts/get", registry.prompts_get_handler());
    prompts_registry_ = &registry;
    prompts_list_ttl_ = list_ttl;
    return CatalogueError::None;
}
#endif

String McpServer::request_topic_filter() const {
    return transport::request_topic_filter(self_device_id_.view(), mode_);
}

bool McpServer::owns_topic(std::string_view topic) const {
    return transport::is_request_topic(self_device_id_.view(), mode_, topic);
}

std::optional<String> McpServer::requester_device_id(const transport::MqttMessage& message) const {
    if (mode_ == transport::CorrelationMode::Mqtt5Properties) {
        if (!message.response_topic) {
            return std::nullopt;
        }
        return transport::topic::device_from_response(*message.response_topic);
    }
    return transport::topic::requester_from_request(message.topic, mode_);
}

std::optional<transport::MqttPublish> McpServer::handle_message(const transport::MqttMessage& message) {
    // A server with an invalid device id can't address replies, so it answers nothing.
    if (!self_device_id_.valid()) {
        return std::nullopt;
    }

    // Reject oversized requests with -32600 before parsing. In the embedded profile the payload is truncated to
    // its capacity, so its overflow flag is the signal instead of its size.
#ifdef MCP_PROFILE_EMBEDDED
    if (message.payload.overflowed()) {
#else
    if (message.payload.size() > MCP_MAX_PAYLOAD_BYTES) {
#endif
        std::optional<transport::MqttPublish> publish = transport::reply_target(self_device_id_.view(), message);
        if (!publish) {
            return std::nullopt;
        }
        jsonrpc::Response const response = jsonrpc::Response::failure(
            jsonrpc::Id{}, jsonrpc::Error{jsonrpc::error_code::InvalidRequest,
                                          "request payload exceeds MCP_MAX_PAYLOAD_BYTES", std::nullopt});
        jsonrpc::serialize_to(response, reply_payload_);
        publish->payload = reply_payload_;
        return publish;
    }

    jsonrpc::ParsedMessage parsed = jsonrpc::parse(message.payload);

    // Set only for valid requests; it is the key for recording the reply in the de-duplication window.
    std::optional<String> requester;

    jsonrpc::Response response;
    switch (parsed.kind()) {
        case jsonrpc::MessageKind::Request: {
            // `_meta` is validated before dispatch, so handlers never see an invalid request.
            protocol::ContextResult context_result = protocol::parse_context(*parsed.request());
            if (std::holds_alternative<jsonrpc::Error>(context_result)) {
                response = jsonrpc::Response::failure(parsed.request()->id, std::get<jsonrpc::Error>(context_result));
                break;
            }

            requester = requester_device_id(message);
            if (requester) {
                if (std::optional<std::string_view> replay = dedup_.find(*requester, parsed.request()->id)) {
                    // A repeated request: replay the stored reply instead of running the handler again.
                    std::optional<transport::MqttPublish> publish =
                        transport::reply_target(self_device_id_.view(), message);
                    if (!publish) {
                        return std::nullopt;
                    }
                    publish->payload = *replay;
                    return publish;
                }
            }
            response = dispatcher_.dispatch(std::get<protocol::RequestContext>(context_result), *parsed.request());
            break;
        }
        case jsonrpc::MessageKind::Notification:
            dispatcher_.dispatch(*parsed.notification());
            return std::nullopt;  // JSON-RPC forbids a reply to a notification
        case jsonrpc::MessageKind::Invalid:
            // With no id, the requester could not match an error to its request.
            if (std::holds_alternative<std::monostate>(parsed.recovered_id)) {
                return std::nullopt;
            }
            response = jsonrpc::Response::failure(parsed.recovered_id, *parsed.parse_error());
            break;
        case jsonrpc::MessageKind::Response:
            // A response on the request topic is misrouted traffic; there is nothing to reply to.
            return std::nullopt;
    }

    // Stamp resultType and serverInfo on successful results; errors are left unchanged.
    if (!response.is_error() && response.result) {
        protocol::stamp_result(*response.result, server_info_);
    }

    std::optional<transport::MqttPublish> publish = transport::reply_target(self_device_id_.view(), message);
    if (!publish) {
        return std::nullopt;
    }
    // A reply that can't be held whole is refused, never sent cut short. The handler may already have run, so
    // this error goes through the cache below like any other reply.
    if (!jsonrpc::serialize_to(response, reply_payload_)) {
        response = jsonrpc::Response::failure(
            response.id, jsonrpc::Error{jsonrpc::error_code::InternalError, "reply exceeds capacity", std::nullopt});
        jsonrpc::serialize_to(response, reply_payload_);
    }
    publish->payload = reply_payload_;

    // Record the reply only for a dispatched request with a known requester. A reply too large to store is
    // still sent; a repeat of that request then runs again rather than being refused.
    if (requester && parsed.request() != nullptr) {
        dedup_.insert(*requester, parsed.request()->id, publish->payload);
    }
    return publish;
}

}  // namespace mcp::node
