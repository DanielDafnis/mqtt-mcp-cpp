// SPDX-License-Identifier: Apache-2.0
#include "mcp/node/capability.hpp"

#include "mcp/jsonrpc/message.hpp"
#include "mcp/protocol/discover.hpp"
#include "mcp/protocol/result.hpp"
#include "mcp/transport/topic_scheme.hpp"

namespace mcp::node {

transport::MqttPublish retained_result_publish(std::string_view topic, const json::Value& result, Payload& buffer) {
    transport::MqttPublish publish;
    publish.topic = topic;
    publish.qos = 1;
    publish.retain = true;
    // No message expiry: the broker keeps the document until this device replaces it or something clears it.

    auto scope = result.get("cacheScope");
    const bool is_private =
        scope && scope->is_string() && scope->as_string() == protocol::to_string(protocol::CacheScope::Private);
    // An empty retained payload clears the topic. A document that lost data would read as a shorter, valid one.
    if (!is_private && jsonrpc::dump_to_payload(result, buffer)) {
        publish.payload = buffer;
    }
    return publish;
}

transport::MqttPublish capability_document(std::string_view device_id, const protocol::ServerCapabilities& capabilities,
                                           const std::optional<String>& instructions,
                                           const protocol::Implementation& server_info, std::chrono::milliseconds ttl,
                                           Payload& buffer) {
    json::Value result = protocol::build_discover_result({protocol::kProtocolVersion}, capabilities, instructions);
    protocol::set_cacheable_fields(result, ttl, protocol::CacheScope::Public);
    protocol::stamp_result(result, server_info);
    return retained_result_publish(transport::topic::capability(device_id), result, buffer);
}

transport::MqttPublish tools_document(std::string_view device_id, const protocol::ToolRegistry& registry,
                                      const protocol::Implementation& server_info, std::chrono::milliseconds ttl,
                                      Payload& buffer) {
    json::Value result = registry.build_list_result(ttl);
    protocol::stamp_result(result, server_info);
    return retained_result_publish(transport::topic::tools(device_id), result, buffer);
}

#ifdef MCP_ENABLE_RESOURCES
transport::MqttPublish resources_document(std::string_view device_id, const protocol::ResourceRegistry& registry,
                                          const protocol::Implementation& server_info, std::chrono::milliseconds ttl,
                                          Payload& buffer) {
    json::Value result = registry.build_list_result(ttl);
    protocol::stamp_result(result, server_info);
    return retained_result_publish(transport::topic::resources(device_id), result, buffer);
}
#endif

#ifdef MCP_ENABLE_PROMPTS
transport::MqttPublish prompts_document(std::string_view device_id, const protocol::PromptRegistry& registry,
                                        const protocol::Implementation& server_info, std::chrono::milliseconds ttl,
                                        Payload& buffer) {
    json::Value result = registry.build_list_result(ttl);
    protocol::stamp_result(result, server_info);
    return retained_result_publish(transport::topic::prompts(device_id), result, buffer);
}
#endif

}  // namespace mcp::node
