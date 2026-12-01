// SPDX-License-Identifier: Apache-2.0
#include "mcp/transport/correlator.hpp"

#include <algorithm>

#include "mcp/config.hpp"
#include "mcp/jsonrpc/message.hpp"

namespace mcp::transport {

RequestCorrelator::RequestCorrelator(const DeviceId& self_device_id, CorrelationMode mode, const IClock& clock)
    : self_device_id_(self_device_id),
      mode_(mode),
      clock_(clock),
      fallback_random_(seed_from(static_cast<uint64_t>(clock.now().time_since_epoch().count()), self_device_id.view())),
      random_(fallback_random_) {}

RequestCorrelator::RequestCorrelator(const DeviceId& self_device_id, CorrelationMode mode, const IClock& clock,
                                     IRandom& random)
    : self_device_id_(self_device_id), mode_(mode), clock_(clock), fallback_random_(0), random_(random) {}

String RequestCorrelator::reply_topic_filter() const { return topic::response_filter(self_device_id_.view(), mode_); }

bool RequestCorrelator::owns_reply_topic(std::string_view topic_str) const {
    return topic::is_response(self_device_id_.view(), mode_, topic_str);
}

String RequestCorrelator::request_topic(std::string_view target_device_id) const {
    return topic::request(target_device_id, self_device_id_.view(), mode_);
}

jsonrpc::Id RequestCorrelator::mint_id() {
    // Limited to 53 bits so JavaScript peers, which parse numbers as doubles, read the id back exactly.
    constexpr uint64_t kJsSafeIntegerMask = (1ULL << 53) - 1;

    // Step past ids already pending so two requests never share an id.
    uint64_t candidate = random_.next() & kJsSafeIntegerMask;
    while (pending_.find(jsonrpc::Id{static_cast<int64_t>(candidate)}) != pending_.end()) {
        candidate = (candidate + 1) & kJsSafeIntegerMask;
    }
    return jsonrpc::Id{static_cast<int64_t>(candidate)};
}

std::optional<jsonrpc::Id> RequestCorrelator::begin_request(std::string_view target_device_id,
                                                            std::chrono::milliseconds timeout,
                                                            ResponseCallback on_response) {
    // An invalid own device id can't address anything, so nothing is registered or sent.
    if (!self_device_id_.valid() || !is_valid_device_id(target_device_id)) {
        return std::nullopt;
    }

    if (pending_.size() >= MCP_MAX_PENDING_REQUESTS) {
        ResponseCallback const callback = std::move(on_response);
        callback(Outcome{LocalFailure::CapacityExceeded});
        return std::nullopt;
    }

    jsonrpc::Id id = mint_id();
    // Capacity was checked above, so this insert always succeeds.
    pending_.insert_or_assign(id, Pending{std::move(on_response), clock_.now() + timeout, next_sequence_++});
    return id;
}

std::optional<MqttPublish> RequestCorrelator::build_publish(const jsonrpc::Request& request,
                                                            std::string_view target_device_id, Payload& buffer) const {
    if (!self_device_id_.valid() || !is_valid_device_id(target_device_id)) {
        return std::nullopt;
    }

    MqttPublish publish;
    publish.topic = request_topic(target_device_id);
    if (!jsonrpc::serialize_to(request, buffer)) {
        return std::nullopt;
    }
    publish.payload = buffer;

    if (mode_ == CorrelationMode::Mqtt5Properties) {
        // In this mode the response filter is exactly this node's reply topic.
        publish.response_topic = topic::response_filter(self_device_id_.view(), CorrelationMode::Mqtt5Properties);
        publish.correlation_data = jsonrpc::id_to_string(request.id);
    }
    // TopicPair mode needs no properties: the reply address is already in the request topic.

    return publish;
}

bool RequestCorrelator::handle_incoming(const MqttMessage& message) {
    jsonrpc::ParsedMessage parsed = jsonrpc::parse(message.payload);
    if (parsed.kind() == jsonrpc::MessageKind::Invalid) {
        // An unusable reply that still names its request ends that call now, not at its timeout.
        return fail_pending(parsed.recovered_id, LocalFailure::MalformedReply);
    }
    if (parsed.kind() != jsonrpc::MessageKind::Response) {
        return false;
    }

    auto it = pending_.find(parsed.response()->id);
    if (it == pending_.end()) {
        return false;
    }

    ResponseCallback const callback = std::move(it->second.callback);
    pending_.erase(it);
    callback(Outcome{std::move(*parsed.response())});
    return true;
}

bool RequestCorrelator::fail_pending(const jsonrpc::Id& id, LocalFailure reason) {
    auto it = pending_.find(id);
    if (it == pending_.end()) {
        return false;
    }
    ResponseCallback const callback = std::move(it->second.callback);
    pending_.erase(it);
    callback(Outcome{reason});
    return true;
}

void RequestCorrelator::expire_timeouts() {
    // A callback may start or cancel requests, so rescan after each one instead of holding an iterator, and skip
    // requests it started (they would otherwise expire in this same pass if their timeout is zero).
    const auto now = clock_.now();
    const uint64_t sequence_limit = next_sequence_;
    for (;;) {
        auto it = std::find_if(pending_.begin(), pending_.end(), [&](const auto& entry) {
            return entry.second.deadline <= now && entry.second.sequence < sequence_limit;
        });
        if (it == pending_.end()) {
            return;
        }
        ResponseCallback const callback = std::move(it->second.callback);
        pending_.erase(it);
        callback(Outcome{LocalFailure::Timeout});
    }
}

std::optional<std::chrono::steady_clock::time_point> RequestCorrelator::next_deadline() const {
    std::optional<std::chrono::steady_clock::time_point> earliest;
    for (const auto& entry : pending_) {
        if (!earliest || entry.second.deadline < *earliest) {
            earliest = entry.second.deadline;
        }
    }
    return earliest;
}

std::optional<MqttPublish> reply_target(std::string_view self_device_id, const MqttMessage& request_message) {
    if (request_message.response_topic) {
        MqttPublish publish;
        publish.topic = *request_message.response_topic;
        publish.correlation_data = request_message.correlation_data;
        return publish;
    }

    auto requester_device_id = topic::requester_from_request(request_message.topic, CorrelationMode::TopicPair);
    if (!requester_device_id) {
        return std::nullopt;
    }

    MqttPublish publish;
    publish.topic = topic::response(*requester_device_id, self_device_id, CorrelationMode::TopicPair);
    return publish;
}

String request_topic_filter(std::string_view self_device_id, CorrelationMode mode) {
    return topic::request_filter(self_device_id, mode);
}

bool is_request_topic(std::string_view self_device_id, CorrelationMode mode, std::string_view topic_string) {
    return topic::is_request(self_device_id, mode, topic_string);
}

}  // namespace mcp::transport
