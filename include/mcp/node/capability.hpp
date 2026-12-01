// SPDX-License-Identifier: Apache-2.0
#pragma once
// Builds the retained capability and catalogue documents that let peers discover a device without a request.
// McpNode::publish_capabilities() publishes them.

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/protocol/prompt_registry.hpp"
#include "mcp/protocol/resource_registry.hpp"
#include "mcp/protocol/tool_registry.hpp"
#include "mcp/protocol/types.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::node {

/**
 * Wraps a cacheable result as a retained publish with no expiry; it stays until replaced or cleared.
 * @param topic Where to retain it.
 * @param result The result object; a private (cacheScope "private") result is published with an empty payload.
 * @param buffer Receives the document; the publish's payload points into it.
 * @return The publish, valid while `buffer` is alive and unchanged.
 */
transport::MqttPublish retained_result_publish(std::string_view topic, const json::Value& result, Payload& buffer);

/**
 * The retained server/discover document for a device (`mcp/<device>/capability`).
 * @param device_id The device.
 * @param capabilities Its server capabilities.
 * @param instructions Optional free-text guidance.
 * @param server_info Its MCP identity.
 * @param ttl How long readers may treat it as fresh.
 * @param buffer Receives the document; the publish's payload points into it.
 * @return The publish, valid while `buffer` is alive and unchanged.
 */
transport::MqttPublish capability_document(std::string_view device_id, const protocol::ServerCapabilities& capabilities,
                                           const std::optional<String>& instructions,
                                           const protocol::Implementation& server_info, std::chrono::milliseconds ttl,
                                           Payload& buffer);

/**
 * The retained tools/list document for a device (`mcp/<device>/tools`).
 * @param device_id The device.
 * @param registry The tools it serves.
 * @param server_info Its MCP identity.
 * @param ttl How long readers may treat it as fresh.
 * @param buffer Receives the document; the publish's payload points into it.
 * @return The publish, valid while `buffer` is alive and unchanged.
 */
transport::MqttPublish tools_document(std::string_view device_id, const protocol::ToolRegistry& registry,
                                      const protocol::Implementation& server_info, std::chrono::milliseconds ttl,
                                      Payload& buffer);

#ifdef MCP_ENABLE_RESOURCES
/**
 * The retained resources/list document for a device (`mcp/<device>/resources`).
 * @param device_id The device.
 * @param registry The resources it serves.
 * @param server_info Its MCP identity.
 * @param ttl How long readers may treat it as fresh.
 * @param buffer Receives the document; the publish's payload points into it.
 * @return The publish, valid while `buffer` is alive and unchanged.
 */
transport::MqttPublish resources_document(std::string_view device_id, const protocol::ResourceRegistry& registry,
                                          const protocol::Implementation& server_info, std::chrono::milliseconds ttl,
                                          Payload& buffer);
#endif

#ifdef MCP_ENABLE_PROMPTS
/**
 * The retained prompts/list document for a device (`mcp/<device>/prompts`).
 * @param device_id The device.
 * @param registry The prompts it serves.
 * @param server_info Its MCP identity.
 * @param ttl How long readers may treat it as fresh.
 * @param buffer Receives the document; the publish's payload points into it.
 * @return The publish, valid while `buffer` is alive and unchanged.
 */
transport::MqttPublish prompts_document(std::string_view device_id, const protocol::PromptRegistry& registry,
                                        const protocol::Implementation& server_info, std::chrono::milliseconds ttl,
                                        Payload& buffer);
#endif

}  // namespace mcp::node
