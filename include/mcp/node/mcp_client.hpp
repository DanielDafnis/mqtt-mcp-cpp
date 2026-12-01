// SPDX-License-Identifier: Apache-2.0
#pragma once
// The client role: sends requests (usually tools/call) to other devices and resolves their replies.
// McpNode bundles it with a server; use it alone on a device that only calls tools.

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/jsonrpc/types.hpp"
#include "mcp/protocol/meta.hpp"
#include "mcp/protocol/types.hpp"
#include "mcp/transport/clock.hpp"
#include "mcp/transport/correlator.hpp"
#include "mcp/transport/transport.hpp"

namespace mcp::node {

/// The outcome of call_tool(): the tool's reply, a JSON-RPC error from the peer, or a local failure.
class ToolCallResult {
public:
    /**
     * Wraps a raw request outcome.
     * @param outcome The correlator's outcome for a tools/call request.
     */
    explicit ToolCallResult(transport::RequestCorrelator::Outcome outcome) : outcome_(std::move(outcome)) {}

    /// True if the tool ran and succeeded.
    bool ok() const;

    /// True if the tool ran but reported a failure (isError); the message is in text().
    bool is_tool_error() const;

    /**
     * Why no reply arrived, if that is what happened.
     * @return The local failure (e.g. Timeout), or nullopt if the peer replied.
     */
    std::optional<transport::LocalFailure> failure() const;

    /**
     * The JSON-RPC error the peer replied with, e.g. -32602 for an unknown tool.
     * @return The error, or nullptr if the peer sent a result or never replied.
     */
    const jsonrpc::Error* rpc_error() const;

    /**
     * The first text block of the tool's reply.
     * @return The text; empty if there is none; truncated to MCP_MAX_TOPIC_LEN in the embedded profile.
     */
    String text() const;

    /**
     * All content blocks of the tool's reply.
     * @return A JSON array; empty unless the peer sent a result.
     */
    json::Value content() const;

    /**
     * The tool's structured content.
     * @return The object, or nullopt if the reply had none.
     */
    std::optional<json::Value> structured_content() const;

    /**
     * A human-readable reason for a call that did not succeed.
     * @return The local failure, JSON-RPC error or tool error message; empty when ok().
     */
    String error_message() const;

    /// The raw outcome, for anything the accessors above don't cover.
    const transport::RequestCorrelator::Outcome& outcome() const { return outcome_; }

private:
    // The result object of a successful JSON-RPC reply, or nullptr.
    const json::Value* result() const;

    transport::RequestCorrelator::Outcome outcome_;
};

/// Receives a call_tool() outcome; in the embedded profile the callable may capture at most 48 bytes.
using ToolCallback = Function<void(const ToolCallResult&), 48>;

/// The client role of a node: sends requests and matches replies to them. Not thread-safe; see McpNode.
class McpClient {
public:
    /**
     * Creates a client.
     * @param self_device_id This device; replies are addressed to it.
     * @param mode How replies are addressed; must match the peers'.
     * @param clock Not owned; must outlive the client.
     * @param capabilities Declared in every request's `_meta`.
     * @param client_info This device's MCP identity, sent with every request; omitted when nullopt.
     */
    McpClient(const transport::DeviceId& self_device_id, transport::CorrelationMode mode,
              const transport::IClock& clock, protocol::ClientCapabilities capabilities = {},
              std::optional<protocol::Implementation> client_info = std::nullopt);

    /// This device's id; replies are addressed to it.
    const transport::DeviceId& self_device_id() const { return correlator_.self_device_id(); }
    /// How requests and replies are addressed.
    transport::CorrelationMode mode() const { return correlator_.mode(); }

    /// Topic filter to subscribe to so handle_message() receives replies.
    String reply_topic_filter() const { return correlator_.reply_topic_filter(); }

    /**
     * Checks whether a topic carries replies for this client, without reading the payload.
     * @param topic The topic of an inbound message.
     * @return True if the message should go to handle_message().
     */
    bool owns_topic(std::string_view topic) const { return correlator_.owns_reply_topic(topic); }

    /**
     * Calls a tool on another device; the simplest way to call one.
     * @param target_device_id Device that hosts the tool.
     * @param tool_name The tool's name.
     * @param arguments An object, e.g. mcp::args().set("on", true); null means no arguments.
     * @param timeout How long to wait before resolving with LocalFailure::Timeout.
     * @param transport Where to publish the request.
     * @param on_result Called once with the outcome; also called (CapacityExceeded) if too many calls are pending.
     * @return False if nothing could be sent: bad arguments, an invalid target, a full pending table, or too large.
     */
    [[nodiscard]] bool call_tool(std::string_view target_device_id, std::string_view tool_name, json::Value arguments,
                                 std::chrono::milliseconds timeout, transport::ITransport& transport,
                                 ToolCallback on_result);

    /**
     * Prepares any request, leaving the publish to the caller.
     * @param request The request; its id and `_meta` are filled in here.
     * @param target_device_id Device the request is for.
     * @param timeout How long to wait before resolving with LocalFailure::Timeout.
     * @param on_response Called once with the outcome.
     * @return The message to publish, its payload valid until the next call(); nullopt if nothing was registered.
     */
    [[nodiscard]] std::optional<transport::MqttPublish> call(
        jsonrpc::Request& request, std::string_view target_device_id, std::chrono::milliseconds timeout,
        transport::RequestCorrelator::ResponseCallback on_response);

    /**
     * Sends any request; a refused publish resolves the call with LocalFailure::TransportError.
     * @param request The request; its id and `_meta` are filled in here.
     * @param target_device_id Device the request is for.
     * @param timeout How long to wait before resolving with LocalFailure::Timeout.
     * @param transport Where to publish the request.
     * @param on_response Called once with the outcome.
     * @return False if nothing was sent, e.g. for an invalid target or a request too large to send.
     */
    [[nodiscard]] bool call(jsonrpc::Request& request, std::string_view target_device_id,
                            std::chrono::milliseconds timeout, transport::ITransport& transport,
                            transport::RequestCorrelator::ResponseCallback on_response);

    /**
     * Withdraws a pending call, resolving it with LocalFailure::Cancelled.
     * @param id The request id.
     * @return False if the call was not pending.
     */
    bool cancel(const jsonrpc::Id& id) { return correlator_.fail_pending(id, transport::LocalFailure::Cancelled); }

    /**
     * Feeds an inbound reply in; McpNode does this for you.
     * @param message A message received on reply_topic_filter().
     * @return True if it resolved a pending call.
     */
    bool handle_message(const transport::MqttMessage& message) { return correlator_.handle_incoming(message); }

    /// Resolves every call whose deadline has passed with LocalFailure::Timeout.
    void expire_timeouts() { correlator_.expire_timeouts(); }

    /**
     * Call this from your run loop: expires timed-out calls and reports how long you may sleep.
     * @return Time until the next deadline (rounded up), or nullopt if none; cap it so new calls are noticed.
     */
    std::optional<std::chrono::milliseconds> tick();

    /**
     * Fails a call whose publish you made yourself (after call() without a transport) and that was refused.
     * @param id The request id.
     * @param reason The failure to report.
     * @return False if the call was not pending.
     */
    bool fail_pending(const jsonrpc::Id& id, transport::LocalFailure reason = transport::LocalFailure::TransportError) {
        return correlator_.fail_pending(id, reason);
    }

    /// Number of calls still awaiting a reply.
    size_t pending_count() const { return correlator_.pending_count(); }

private:
    transport::RequestCorrelator correlator_;
    protocol::ClientCapabilities capabilities_;
    std::optional<protocol::Implementation> client_info_;
    // Holds the serialized request between building and publishing it.
    Payload request_payload_;
};

}  // namespace mcp::node
