// SPDX-License-Identifier: Apache-2.0
#include "mcp/node/presence.hpp"

#include "mcp/jsonrpc/message.hpp"
#include "mcp/transport/topic_scheme.hpp"

namespace mcp::node {

namespace {
constexpr const char* kComponentTypeUserPropertyKey = "mcp-component-type";
}  // namespace

transport::MqttPublish presence_online(std::string_view device_id, protocol::ComponentType component_type,
                                       const protocol::Implementation& implementation, Payload& buffer) {
    transport::MqttPublish publish;
    publish.topic = transport::topic::presence(device_id);
    const String capability_topic = transport::topic::capability(device_id);
    json::Value const document =
        protocol::build_presence_document(device_id, component_type, implementation, capability_topic);
    jsonrpc::dump_to_payload(document, buffer);
    publish.payload = buffer;
    publish.retain = true;
    publish.user_properties.add(kComponentTypeUserPropertyKey, protocol::to_string(component_type));
    return publish;
}

transport::MqttPublish presence_offline(std::string_view device_id) {
    transport::MqttPublish publish;
    publish.topic = transport::topic::presence(device_id);
    publish.retain = true;
    // An empty retained payload makes the broker delete the presence message.
    return publish;
}

}  // namespace mcp::node
