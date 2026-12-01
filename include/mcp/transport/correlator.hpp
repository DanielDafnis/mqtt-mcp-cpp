// SPDX-License-Identifier: Apache-2.0
#pragma once
// Matches MQTT replies to outgoing JSON-RPC requests by request id. Mqtt5Properties mode sends the reply address
// as MQTT 5 properties; TopicPair mode (MQTT 3.1.1-safe) encodes the requester's id in the request topic.

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "mcp/config.hpp"
#include "mcp/jsonrpc/types.hpp"
#include "mcp/transport/clock.hpp"
#include "mcp/transport/device_id.hpp"
#include "mcp/transport/random.hpp"
#include "mcp/transport/topic_scheme.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::transport {

/// Why a request ended without a reply from the peer; distinct from an error the peer sent back.
enum class LocalFailure {
    /// The deadline passed with no matching reply.
    Timeout,
    /// The port could not send or receive.
    TransportError,
    /// A reply with the matching id arrived but failed to parse.
    MalformedReply,
    /// The caller withdrew the request before it resolved.
    Cancelled,
    /// A local bound such as MCP_MAX_PENDING_REQUESTS was full, or the request didn't fit; nothing was sent.
    CapacityExceeded,
};

/// Tracks one node's outgoing requests and resolves replies. Not thread-safe; serialize access across threads.
class RequestCorrelator {
public:
    /// The result of a request: the peer's Response, or a LocalFailure decided on this node.
    using Outcome = std::variant<jsonrpc::Response, LocalFailure>;
    /// Receives the outcome of one request, exactly once.
    using ResponseCallback = Function<void(Outcome)>;

    /**
     * Creates a correlator whose request ids come from a generator seeded from the clock and device id.
     * @param self_device_id This device; if invalid, the correlator refuses to send anything.
     * @param mode How replies are addressed.
     * @param clock Not owned; must outlive the correlator.
     */
    RequestCorrelator(const DeviceId& self_device_id, CorrelationMode mode, const IClock& clock);

    /**
     * Creates a correlator whose request ids come from `random`; prefer this with a real entropy source.
     * @param self_device_id This device; if invalid, the correlator refuses to send anything.
     * @param mode How replies are addressed.
     * @param clock Not owned; must outlive the correlator.
     * @param random Not owned; must outlive the correlator.
     */
    RequestCorrelator(const DeviceId& self_device_id, CorrelationMode mode, const IClock& clock, IRandom& random);

    /// How requests and replies are addressed.
    CorrelationMode mode() const { return mode_; }
    /// This device's id; replies are addressed to it.
    const DeviceId& self_device_id() const { return self_device_id_; }
    /// The clock deadlines are measured with.
    const IClock& clock() const { return clock_; }

    /// Topic filter to subscribe to so replies reach handle_incoming().
    String reply_topic_filter() const;

    /**
     * Checks whether a topic is this node's reply topic, without reading the payload.
     * @param topic The topic of an inbound message.
     * @return True if replies for this node arrive on it.
     */
    bool owns_reply_topic(std::string_view topic) const;

    /**
     * Topic to publish a request on.
     * @param target_device_id Device the request is for.
     * @return The request topic.
     */
    String request_topic(std::string_view target_device_id) const;

    /**
     * Reserves a request id and registers a callback for its outcome.
     * @param target_device_id Device the request is for.
     * @param timeout How long to wait before resolving with LocalFailure::Timeout.
     * @param on_response Called once; with CapacityExceeded right away if the pending table is full.
     * @return The new request id, or nullopt for an invalid target or a full pending table.
     */
    std::optional<jsonrpc::Id> begin_request(std::string_view target_device_id, std::chrono::milliseconds timeout,
                                             ResponseCallback on_response);

    /**
     * Builds the MQTT publish for a request; does not touch the pending table.
     * @param request The request, already carrying an id from begin_request().
     * @param target_device_id Device the request is for.
     * @param buffer Receives the serialized request; the publish's payload points into it.
     * @return The publish, valid while `buffer` is alive and unchanged; nullopt for a bad target or an oversized
     * request.
     */
    std::optional<MqttPublish> build_publish(const jsonrpc::Request& request, std::string_view target_device_id,
                                             Payload& buffer) const;

    /**
     * Resolves the pending request a reply belongs to.
     * @param message A message received on the reply topic.
     * @return True if it resolved a pending request; false for foreign, stale or malformed messages.
     */
    bool handle_incoming(const MqttMessage& message);

    /// Resolves every request whose deadline has passed with LocalFailure::Timeout; call it periodically.
    void expire_timeouts();

    /**
     * The earliest deadline among pending requests.
     * @return The deadline, or nullopt if nothing is pending.
     */
    std::optional<std::chrono::steady_clock::time_point> next_deadline() const;

    /**
     * Resolves a still-pending request with a local failure, e.g. after ITransport::publish() returned false.
     * @param id The request to fail.
     * @param reason The failure to report.
     * @return False (and does nothing) if `id` is not pending.
     */
    bool fail_pending(const jsonrpc::Id& id, LocalFailure reason = LocalFailure::TransportError);

    /// Number of requests still awaiting a reply.
    size_t pending_count() const { return pending_.size(); }

private:
    struct Pending {
        ResponseCallback callback;
        std::chrono::steady_clock::time_point deadline;
        // Order of creation, so expire_timeouts() can skip requests started by its own callbacks.
        uint64_t sequence;
    };

    // Picks a random id that fits in a JavaScript-safe integer and isn't already pending.
    jsonrpc::Id mint_id();

    DeviceId self_device_id_;
    CorrelationMode mode_;
    const IClock& clock_;
    // Declared before random_, which may refer to it; unused when a random source is injected.
    SplitMix64Random fallback_random_;
    IRandom& random_;
    // Keyed on the id itself, since its string form can't tell 1 from "1".
    Map<jsonrpc::Id, Pending, MCP_MAX_PENDING_REQUESTS, jsonrpc::IdHash> pending_;
    uint64_t next_sequence_ = 0;
};

/**
 * Topic filter a server subscribes to in order to receive its requests.
 * @param self_device_id This device.
 * @param mode How replies are addressed.
 * @return The topic filter.
 */
String request_topic_filter(std::string_view self_device_id, CorrelationMode mode);

/**
 * Checks whether a topic is a request topic for this device, without reading the payload.
 * @param self_device_id This device.
 * @param mode How replies are addressed.
 * @param topic The topic of an inbound message.
 * @return True if it is one of this device's request topics.
 */
bool is_request_topic(std::string_view self_device_id, CorrelationMode mode, std::string_view topic);

/**
 * Works out where to send the reply to a request: its response-topic property, else the TopicPair reply topic.
 * @param self_device_id This device.
 * @param request_message The inbound request.
 * @return A publish with topic and correlation data set (fill in the payload), or nullopt if no address is known.
 */
std::optional<MqttPublish> reply_target(std::string_view self_device_id, const MqttMessage& request_message);

}  // namespace mcp::transport
