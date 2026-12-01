// SPDX-License-Identifier: Apache-2.0
#include "mcp/node/subscriptions.hpp"

#include "mcp/json/value.hpp"
#include "mcp/jsonrpc/message.hpp"
#include "mcp/transport/topic_scheme.hpp"

namespace mcp::node {

std::optional<transport::MqttPublish> resource_update_notification(std::string_view device_id,
                                                                   std::string_view resource_id, std::string_view uri,
                                                                   Payload& buffer) {
    std::optional<String> topic = transport::topic::resource(device_id, resource_id);
    if (!topic) {
        return std::nullopt;
    }

    jsonrpc::Notification notification;
    notification.method = "notifications/resources/updated";
    json::Value params = json::Value::make_object();
    params.set("uri", json::Value(std::string(uri)));
    notification.params = params;

    transport::MqttPublish publish;
    publish.topic = std::move(*topic);
    jsonrpc::serialize_to(notification, buffer);
    publish.payload = buffer;
    publish.qos = 1;
    publish.retain = false;
    return publish;
}

}  // namespace mcp::node
