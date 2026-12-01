// SPDX-License-Identifier: Apache-2.0
#pragma once
// Builds and parses the retained presence document a device publishes to announce itself. JSON only; the node
// layer turns it into an MQTT publish.

#include <optional>
#include <string>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/protocol/types.hpp"

namespace mcp::protocol {

/// The role a presence document advertises, also sent as the `mcp-component-type` MQTT user property.
enum class ComponentType {
    Server,
    Client,
};

/// The wire name of a ComponentType ("server" or "client").
String to_string(ComponentType type);

/**
 * Parses a component type.
 * @param value The wire value.
 * @return The type, or nullopt for anything other than "server" or "client".
 */
std::optional<ComponentType> component_type_from_string(std::string_view value);

/// A peer's parsed presence document; self-reported and informational, the topic it came on is the real address.
struct PeerPresence {
    /// The id the document claims; trust the topic it arrived on instead.
    String device_id;
    /// Server or client.
    ComponentType component_type;
    /// The peer's self-reported MCP identity.
    Implementation implementation;
    /// The MCP revision the peer speaks; another revision is not rejected.
    String protocol_version;
    /// Where the peer's capability document is retained.
    String capability_topic;
};

/**
 * Builds a presence document.
 * @param device_id The announcing device.
 * @param component_type Its role.
 * @param implementation Its MCP identity.
 * @param capability_topic Where its capability document is retained.
 * @return The document, which also carries the protocol version.
 */
json::Value build_presence_document(std::string_view device_id, ComponentType component_type,
                                    const Implementation& implementation, std::string_view capability_topic);

/**
 * Parses a presence document; other protocol versions are accepted.
 * @param payload The parsed JSON payload.
 * @return The presence, or nullopt if a field is missing or malformed.
 */
std::optional<PeerPresence> parse_presence_document(const json::Value& payload);

}  // namespace mcp::protocol
