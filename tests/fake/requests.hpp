// SPDX-License-Identifier: Apache-2.0
#pragma once
// Builds the wire form of requests, written out by hand so tests don't depend on the code they check.

#include <string>
#include <string_view>

#include "mcp/transport/topic_scheme.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::test {

inline constexpr char kServerId[] = "device-a";
inline constexpr char kClientId[] = "client-1";
inline constexpr char kMeta[] = R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
                                R"("io.modelcontextprotocol/clientCapabilities":{}})";

// `id` is the JSON text of the id. `params` is empty or ends in a comma.
inline std::string request_json(std::string_view id, std::string_view method, std::string_view params = "") {
    std::string out = R"({"jsonrpc":"2.0","id":)";
    out += id;
    out += R"(,"method":")";
    out += method;
    out += R"(","params":{)";
    out += params;
    out += kMeta;
    out += "}}";
    return out;
}

// A message as a port delivers it in Mqtt5Properties mode.
inline transport::MqttMessage message_for(std::string_view payload, std::string_view requester = kClientId) {
    using transport::CorrelationMode;
    transport::MqttMessage message;
    message.topic = transport::topic::request(kServerId, requester, CorrelationMode::Mqtt5Properties);
    message.response_topic = transport::topic::response(requester, kServerId, CorrelationMode::Mqtt5Properties);
    message.correlation_data = String("corr-1");
    message.payload.assign(payload);
    return message;
}

}  // namespace mcp::test
