// SPDX-License-Identifier: Apache-2.0
#pragma once
// Turns presence documents into MQTT publishes on the device's presence topic.

#include <string_view>

#include "mcp/config.hpp"
#include "mcp/protocol/presence.hpp"
#include "mcp/protocol/types.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::node {

/**
 * The retained "online" presence publish; McpNode::start() sends it for you.
 * @param device_id The announcing device.
 * @param component_type Its role, also sent as the `mcp-component-type` user property.
 * @param implementation Its MCP identity.
 * @param buffer Receives the document; the publish's payload points into it.
 * @return The publish, valid while `buffer` is alive and unchanged.
 */
transport::MqttPublish presence_online(std::string_view device_id, protocol::ComponentType component_type,
                                       const protocol::Implementation& implementation, Payload& buffer);

/**
 * The empty retained publish that clears a device's presence; use it as the connection's Last Will.
 * @param device_id The device going offline.
 * @return The publish; also send it on a clean shutdown.
 */
transport::MqttPublish presence_offline(std::string_view device_id);

}  // namespace mcp::node
