// SPDX-License-Identifier: Apache-2.0
#pragma once
// Resource-update notifications, published on a per-resource topic that peers subscribe to directly over MQTT.
// Not used by the project itself yet.

#include <optional>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::node {

/**
 * Builds a notifications/resources/updated publish on `mcp/<device_id>/res/<resource_id>`.
 * @param device_id The publishing device.
 * @param resource_id Must not contain '/' or wildcards.
 * @param uri The URI of the resource that changed.
 * @param buffer Receives the notification; the publish's payload points into it.
 * @return The publish, valid while `buffer` is alive and unchanged; nullopt if the topic would be too long.
 */
std::optional<transport::MqttPublish> resource_update_notification(std::string_view device_id,
                                                                   std::string_view resource_id, std::string_view uri,
                                                                   Payload& buffer);

}  // namespace mcp::node
