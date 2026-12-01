// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/presence.hpp"

namespace mcp::protocol {

String to_string(ComponentType type) { return type == ComponentType::Client ? "client" : "server"; }

std::optional<ComponentType> component_type_from_string(std::string_view value) {
    if (value == "server") {
        return ComponentType::Server;
    }
    if (value == "client") {
        return ComponentType::Client;
    }
    return std::nullopt;
}

json::Value build_presence_document(std::string_view device_id, ComponentType component_type,
                                    const Implementation& implementation, std::string_view capability_topic) {
    json::Value doc = json::Value::make_object();
    doc.set("deviceId", json::Value(std::string(device_id)));
    doc.set("componentType", json::Value(std::string(to_string(component_type))));
    doc.set("implementation", to_json(implementation));
    doc.set("protocolVersion", json::Value(kProtocolVersion));
    doc.set("capabilityTopic", json::Value(std::string(capability_topic)));
    return doc;
}

std::optional<PeerPresence> parse_presence_document(const json::Value& payload) {
    if (!payload.is_object()) {
        return std::nullopt;
    }

    auto device_id = payload.get("deviceId");
    if (!device_id || !device_id->is_string()) {
        return std::nullopt;
    }

    auto component_type_field = payload.get("componentType");
    if (!component_type_field || !component_type_field->is_string()) {
        return std::nullopt;
    }
    auto component_type = component_type_from_string(component_type_field->as_string());
    if (!component_type) {
        return std::nullopt;
    }

    auto implementation_field = payload.get("implementation");
    if (!implementation_field) {
        return std::nullopt;
    }
    auto implementation = implementation_from_json(*implementation_field);
    if (!implementation) {
        return std::nullopt;
    }

    auto protocol_version = payload.get("protocolVersion");
    if (!protocol_version || !protocol_version->is_string()) {
        return std::nullopt;
    }

    auto capability_topic = payload.get("capabilityTopic");
    if (!capability_topic || !capability_topic->is_string()) {
        return std::nullopt;
    }

    PeerPresence presence;
    presence.device_id.assign(device_id->as_string());
    presence.component_type = *component_type;
    presence.implementation = std::move(*implementation);
    presence.protocol_version.assign(protocol_version->as_string());
    presence.capability_topic.assign(capability_topic->as_string());
    return presence;
}

}  // namespace mcp::protocol
