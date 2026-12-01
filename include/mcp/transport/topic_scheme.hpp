// SPDX-License-Identifier: Apache-2.0
#pragma once
// Every MQTT topic the project uses is built and parsed here, and nowhere else. Build functions expect
// already-valid device ids; parse functions validate everything and return nullopt/false on bad input.

#include <optional>
#include <string>
#include <string_view>

#include "mcp/config.hpp"

namespace mcp::transport {

/// How requests and replies are addressed.
enum class CorrelationMode {
    /// The reply address travels as MQTT 5 response-topic and correlation-data properties.
    Mqtt5Properties,
    /// The requester's id is part of the request topic; works on MQTT 3.1.1 brokers.
    TopicPair,
};

namespace topic {

// -- build --------------------------------------------------------------

/**
 * Topic for sending a request to a device.
 * @param target Device the request is for.
 * @param self This device; appended in TopicPair mode, ignored otherwise.
 * @param mode The correlation mode in use.
 * @return `mcp/<target>/rpc/request`, plus `/<self>` in TopicPair mode.
 */
String request(std::string_view target, std::string_view self, CorrelationMode mode);

/**
 * Filter a server subscribes to in order to receive its requests.
 * @param self This device.
 * @param mode The correlation mode in use.
 * @return The topic filter.
 */
String request_filter(std::string_view self, CorrelationMode mode);

/**
 * Topic for sending a reply back to a requester.
 * @param requester Device that sent the request.
 * @param responder This device; appended in TopicPair mode, ignored otherwise.
 * @param mode The correlation mode in use.
 * @return `mcp/<requester>/rpc/response`, plus `/<responder>` in TopicPair mode.
 */
String response(std::string_view requester, std::string_view responder, CorrelationMode mode);

/**
 * Filter a client subscribes to in order to receive its replies.
 * @param self This device.
 * @param mode The correlation mode in use; in Mqtt5Properties mode this is also the request's response topic.
 * @return The topic filter.
 */
String response_filter(std::string_view self, CorrelationMode mode);

/// Retained presence document topic: `mcp/<device>/presence`.
String presence(std::string_view device);

/// Retained server/discover result topic: `mcp/<device>/capability`.
String capability(std::string_view device);

/// Retained tools/list result topic: `mcp/<device>/tools`.
String tools(std::string_view device);

/// Retained resources/list result topic: `mcp/<device>/resources`.
String resources(std::string_view device);

/// Retained prompts/list result topic: `mcp/<device>/prompts`.
String prompts(std::string_view device);

/**
 * Resource-update topic: `mcp/<device>/res/<resource_id>`.
 * @param device The device publishing the update.
 * @param resource_id Must contain no '/' or wildcard characters.
 * @return The topic, or nullopt if it would exceed MCP_MAX_TOPIC_LEN.
 */
std::optional<String> resource(std::string_view device, std::string_view resource_id);

/// Discovery filter matching every device's presence: mcp/+/presence.
String presence_filter();
/// Discovery filter matching every device's capability document: mcp/+/capability.
String capability_filter();
/// Discovery filter matching every device's tools document: mcp/+/tools.
String tools_filter();
/// Discovery filter matching every device's resources document: mcp/+/resources.
String resources_filter();
/// Discovery filter matching every device's prompts document: mcp/+/prompts.
String prompts_filter();

/// Filter matching every resource-update topic of one device: `mcp/<device>/res/+`.
String resource_filter(std::string_view device);

// -- parse (inverse of the above) ----------------------------------------

/**
 * Checks whether a topic is a request topic for this device.
 * @param self This device.
 * @param mode The correlation mode in use.
 * @param topic The topic to check; extra segments never match.
 * @return True if it is one of this device's request topics.
 */
bool is_request(std::string_view self, CorrelationMode mode, std::string_view topic);

/**
 * Checks whether a topic is a reply topic for this device.
 * @param self This device.
 * @param mode The correlation mode in use.
 * @param topic The topic to check.
 * @return True if it is one of this device's reply topics.
 */
bool is_response(std::string_view self, CorrelationMode mode, std::string_view topic);

/**
 * Reads the requester's id from a TopicPair request topic (`mcp/<target>/rpc/request/<requester>`).
 * @param topic The request topic.
 * @param mode The correlation mode in use.
 * @return The requester id, or nullopt in Mqtt5Properties mode, for a malformed topic or an invalid id.
 */
std::optional<String> requester_from_request(std::string_view topic, CorrelationMode mode);

/**
 * Reads the device id from a reply topic (`mcp/<device>/rpc/response`), such as a response-topic property.
 * @param topic The reply topic.
 * @return The device id, or nullopt for a malformed topic or an invalid id.
 */
std::optional<String> device_from_response(std::string_view topic);

/// Device id from a presence topic; nullopt if the topic or the id is invalid.
std::optional<String> device_from_presence(std::string_view topic);
/// Device id from a capability topic; nullopt if the topic or the id is invalid.
std::optional<String> device_from_capability(std::string_view topic);
/// Device id from a tools topic; nullopt if the topic or the id is invalid.
std::optional<String> device_from_tools(std::string_view topic);
/// Device id from a resources topic; nullopt if the topic or the id is invalid.
std::optional<String> device_from_resources(std::string_view topic);
/// Device id from a prompts topic; nullopt if the topic or the id is invalid.
std::optional<String> device_from_prompts(std::string_view topic);

}  // namespace topic
}  // namespace mcp::transport
