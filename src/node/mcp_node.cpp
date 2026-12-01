// SPDX-License-Identifier: Apache-2.0
#include "mcp/node/mcp_node.hpp"

namespace mcp::node {

namespace {

// Catalogue documents are JSON objects; anything else (e.g. a truncated payload) is ignored.
void deliver_document(const Function<void(const String&, const json::Value&)>& callback, const String& device_id,
                      std::string_view payload) {
    if (!callback || payload.empty()) {
        return;
    }
    if (json::Value const doc = json::Value::parse(payload); doc.is_object()) {
        callback(device_id, doc);
    }
}

// The topic is the address; a document claiming another device id is spoofed or misconfigured, so it is dropped.
void deliver_presence(const Function<void(const protocol::PeerPresence&)>& callback, const String& topic_device_id,
                      std::string_view payload) {
    if (auto presence = protocol::parse_presence_document(json::Value::parse(payload));
        presence && presence->device_id == topic_device_id) {
        callback(*presence);
    }
}

}  // namespace

McpNode::McpNode(const transport::DeviceId& self_device_id, transport::CorrelationMode mode,
                 transport::ITransport& transport, const transport::IClock& clock,
                 protocol::Implementation implementation, protocol::ServerCapabilities server_capabilities,
                 protocol::ClientCapabilities client_capabilities, std::optional<String> instructions)
    : self_device_id_(self_device_id),
      transport_(transport),
      client_(self_device_id, mode, clock, std::move(client_capabilities), implementation),
      server_(self_device_id, mode, clock, std::move(implementation), std::move(server_capabilities),
              std::move(instructions)) {}

CatalogueResult McpNode::start() {
    // With an invalid device id the node stays off the broker entirely.
    if (!self_device_id_.valid()) {
        return CatalogueError::None;
    }
    transport_.subscribe(client_.reply_topic_filter());
    transport_.subscribe(server_.request_topic_filter());
    transport_.set_message_handler([this](const transport::MqttMessage& message) { route(message); });
    transport_.publish(presence_online(self_device_id_.view(), protocol::ComponentType::Server, server_.server_info(),
                                       document_payload_));
    started_ = true;
    return publish_capabilities();
}

CatalogueResult McpNode::publish_capabilities() {
    // A list too large for a reply is not published: an empty retained payload would clear the topic, so the
    // previous document stays and the caller is told. The first such list is the one reported.
    CatalogueError first_error = CatalogueError::None;
    const auto fits = [&first_error](CatalogueResult checked) {
        if (!checked && first_error == CatalogueError::None) {
            first_error = checked.error();
        }
        return static_cast<bool>(checked);
    };

    transport_.publish(capability_document(self_device_id_.view(), server_.capabilities(), server_.instructions(),
                                           server_.server_info(), server_.discover_ttl(), document_payload_));
    if (const protocol::ToolRegistry* registry = server_.tools_registry();
        registry != nullptr && fits(server_.check_tools())) {
        transport_.publish(tools_document(self_device_id_.view(), *registry, server_.server_info(),
                                          server_.tools_list_ttl(), document_payload_));
    }
#ifdef MCP_ENABLE_RESOURCES
    if (const protocol::ResourceRegistry* registry = server_.resources_registry();
        registry != nullptr && fits(server_.check_resources())) {
        transport_.publish(resources_document(self_device_id_.view(), *registry, server_.server_info(),
                                              server_.resources_list_ttl(), document_payload_));
    }
#endif
#ifdef MCP_ENABLE_PROMPTS
    if (const protocol::PromptRegistry* registry = server_.prompts_registry();
        registry != nullptr && fits(server_.check_prompts())) {
        transport_.publish(prompts_document(self_device_id_.view(), *registry, server_.server_info(),
                                            server_.prompts_list_ttl(), document_payload_));
    }
#endif
    return first_error;
}

void McpNode::subscribe_presence(Function<void(const protocol::PeerPresence&)> callback) {
    presence_callback_ = std::move(callback);
    transport_.subscribe(transport::topic::presence_filter());
}

void McpNode::subscribe_capabilities(Function<void(const String&, const json::Value&)> callback) {
    capability_callback_ = std::move(callback);
    transport_.subscribe(transport::topic::capability_filter());
}

void McpNode::subscribe_tools(Function<void(const String&, const json::Value&)> callback) {
    tools_callback_ = std::move(callback);
    transport_.subscribe(transport::topic::tools_filter());
}

void McpNode::subscribe_resources(Function<void(const String&, const json::Value&)> callback) {
    resources_callback_ = std::move(callback);
    transport_.subscribe(transport::topic::resources_filter());
}

void McpNode::subscribe_prompts(Function<void(const String&, const json::Value&)> callback) {
    prompts_callback_ = std::move(callback);
    transport_.subscribe(transport::topic::prompts_filter());
}

bool McpNode::route(const transport::MqttMessage& message) {
    if (client_.owns_topic(message.topic)) {
        client_.handle_message(message);
        return true;
    }
    if (server_.owns_topic(message.topic)) {
        std::optional<transport::MqttPublish> reply = server_.handle_message(message);
        if (reply) {
            transport_.publish(*reply);
        }
        return true;
    }
    if (auto device_id = transport::topic::device_from_presence(message.topic)) {
        if (presence_callback_ && !message.payload.empty()) {
            deliver_presence(presence_callback_, *device_id, message.payload);
        }
        return true;
    }
    if (auto device_id = transport::topic::device_from_capability(message.topic)) {
        deliver_document(capability_callback_, *device_id, message.payload);
        return true;
    }
    if (auto device_id = transport::topic::device_from_tools(message.topic)) {
        deliver_document(tools_callback_, *device_id, message.payload);
        return true;
    }
    if (auto device_id = transport::topic::device_from_resources(message.topic)) {
        deliver_document(resources_callback_, *device_id, message.payload);
        return true;
    }
    if (auto device_id = transport::topic::device_from_prompts(message.topic)) {
        deliver_document(prompts_callback_, *device_id, message.payload);
        return true;
    }
    return false;
}

}  // namespace mcp::node
