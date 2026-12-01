// SPDX-License-Identifier: Apache-2.0
#include "mcp/transport/topic_scheme.hpp"

#include "mcp/config.hpp"
#include "mcp/transport/device_id.hpp"

namespace mcp::transport::topic {

namespace {
constexpr const char* kPrefix = "mcp/";
constexpr const char* kRequestSuffix = "/rpc/request";
constexpr const char* kResponseSuffix = "/rpc/response";
constexpr const char* kPresenceSuffix = "/presence";
constexpr const char* kCapabilitySuffix = "/capability";
constexpr const char* kToolsSuffix = "/tools";
constexpr const char* kResourcesSuffix = "/resources";
constexpr const char* kPromptsSuffix = "/prompts";
constexpr const char* kResourceInfix = "/res/";
constexpr const char* kRequestMarker = "/rpc/request/";

// True if `topic` equals `base`, or `base` plus exactly one non-empty segment. Topics with extra segments
// don't match.
bool matches_fixed_or_one_segment_below(std::string_view topic_str, std::string_view base, CorrelationMode mode) {
    if (mode == CorrelationMode::Mqtt5Properties) {
        return topic_str == base;
    }
    // Compare `base` and the '/' separately instead of building a new string.
    if (topic_str.size() <= base.size() + 1 || topic_str.substr(0, base.size()) != base ||
        topic_str[base.size()] != '/') {
        return false;
    }
    return is_valid_device_id(topic_str.substr(base.size() + 1));
}

// Builds `mcp/<device><suffix>`.
String device_topic(std::string_view device, std::string_view suffix) {
    String out(kPrefix);
    out += device;
    out += suffix;
    return out;
}

// Builds `mcp/+<suffix>`.
String any_device_filter(std::string_view suffix) {
    String out(kPrefix);
    out += "+";
    out += suffix;
    return out;
}

// Parses `mcp/<device><suffix>` exactly and validates the device id.
std::optional<String> device_from_fixed(std::string_view topic_str, std::string_view suffix) {
    const std::string_view prefix = kPrefix;
    if (topic_str.size() <= prefix.size() + suffix.size()) {
        return std::nullopt;
    }
    if (topic_str.substr(0, prefix.size()) != prefix) {
        return std::nullopt;
    }
    if (topic_str.substr(topic_str.size() - suffix.size()) != suffix) {
        return std::nullopt;
    }
    const std::string_view device = topic_str.substr(prefix.size(), topic_str.size() - prefix.size() - suffix.size());
    if (!is_valid_device_id(device)) {
        return std::nullopt;
    }
    return String(device);
}
}  // namespace

String request(std::string_view target, std::string_view self, CorrelationMode mode) {
    String out(kPrefix);
    out += target;
    out += kRequestSuffix;
    if (mode == CorrelationMode::TopicPair) {
        out += "/";
        out += self;
    }
    return out;
}

String request_filter(std::string_view self, CorrelationMode mode) {
    String out(kPrefix);
    out += self;
    out += kRequestSuffix;
    if (mode == CorrelationMode::TopicPair) {
        out += "/+";
    }
    return out;
}

String response(std::string_view requester, std::string_view responder, CorrelationMode mode) {
    String out(kPrefix);
    out += requester;
    out += kResponseSuffix;
    if (mode == CorrelationMode::TopicPair) {
        out += "/";
        out += responder;
    }
    return out;
}

String response_filter(std::string_view self, CorrelationMode mode) {
    String out(kPrefix);
    out += self;
    out += kResponseSuffix;
    if (mode == CorrelationMode::TopicPair) {
        out += "/+";
    }
    return out;
}

String presence(std::string_view device) {
    String out(kPrefix);
    out += device;
    out += kPresenceSuffix;
    return out;
}

String capability(std::string_view device) {
    String out(kPrefix);
    out += device;
    out += kCapabilitySuffix;
    return out;
}

String tools(std::string_view device) { return device_topic(device, kToolsSuffix); }

String resources(std::string_view device) { return device_topic(device, kResourcesSuffix); }

String prompts(std::string_view device) { return device_topic(device, kPromptsSuffix); }

std::optional<String> resource(std::string_view device, std::string_view resource_id) {
    // Check the length before building: in the embedded profile String truncates silently, so checking its size
    // afterwards would never catch an overflow.
    const std::string_view prefix = kPrefix;
    const std::string_view infix = kResourceInfix;
    if (prefix.size() + device.size() + infix.size() + resource_id.size() > MCP_MAX_TOPIC_LEN) {
        return std::nullopt;
    }
    String out(kPrefix);
    out += device;
    out += kResourceInfix;
    out += resource_id;
    return out;
}

String presence_filter() {
    String out(kPrefix);
    out += "+";
    out += kPresenceSuffix;
    return out;
}

String capability_filter() {
    String out(kPrefix);
    out += "+";
    out += kCapabilitySuffix;
    return out;
}

String tools_filter() { return any_device_filter(kToolsSuffix); }

String resources_filter() { return any_device_filter(kResourcesSuffix); }

String prompts_filter() { return any_device_filter(kPromptsSuffix); }

String resource_filter(std::string_view device) {
    String out(kPrefix);
    out += device;
    out += kResourceInfix;
    out += "+";
    return out;
}

bool is_request(std::string_view self, CorrelationMode mode, std::string_view topic_str) {
    String base(kPrefix);
    base += self;
    base += kRequestSuffix;
    return matches_fixed_or_one_segment_below(topic_str, base, mode);
}

bool is_response(std::string_view self, CorrelationMode mode, std::string_view topic_str) {
    String base(kPrefix);
    base += self;
    base += kResponseSuffix;
    return matches_fixed_or_one_segment_below(topic_str, base, mode);
}

std::optional<String> requester_from_request(std::string_view topic_str, CorrelationMode mode) {
    if (mode != CorrelationMode::TopicPair) {
        return std::nullopt;
    }
    const std::string_view marker = kRequestMarker;
    const auto pos = topic_str.find(marker);
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view target_segment = topic_str.substr(0, pos);
    const std::string_view prefix = kPrefix;
    if (target_segment.size() <= prefix.size() || target_segment.substr(0, prefix.size()) != prefix) {
        return std::nullopt;
    }
    if (!is_valid_device_id(target_segment.substr(prefix.size()))) {
        return std::nullopt;
    }

    const std::string_view requester = topic_str.substr(pos + marker.size());
    // Reject extra slashes after the requester segment explicitly.
    if (requester.empty() || requester.find('/') != std::string_view::npos || !is_valid_device_id(requester)) {
        return std::nullopt;
    }
    return String(requester);
}

std::optional<String> device_from_response(std::string_view topic_str) {
    return device_from_fixed(topic_str, kResponseSuffix);
}

std::optional<String> device_from_presence(std::string_view topic_str) {
    return device_from_fixed(topic_str, kPresenceSuffix);
}

std::optional<String> device_from_capability(std::string_view topic_str) {
    return device_from_fixed(topic_str, kCapabilitySuffix);
}

std::optional<String> device_from_tools(std::string_view topic_str) {
    return device_from_fixed(topic_str, kToolsSuffix);
}

std::optional<String> device_from_resources(std::string_view topic_str) {
    return device_from_fixed(topic_str, kResourcesSuffix);
}

std::optional<String> device_from_prompts(std::string_view topic_str) {
    return device_from_fixed(topic_str, kPromptsSuffix);
}

}  // namespace mcp::transport::topic
