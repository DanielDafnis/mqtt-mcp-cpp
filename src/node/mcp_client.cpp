// SPDX-License-Identifier: Apache-2.0
#include "mcp/node/mcp_client.hpp"

namespace mcp::node {

namespace {

const char* describe(transport::LocalFailure failure) {
    switch (failure) {
        case transport::LocalFailure::Timeout:
            return "timed out waiting for a reply";
        case transport::LocalFailure::TransportError:
            return "the request could not be sent";
        case transport::LocalFailure::MalformedReply:
            return "the reply could not be parsed";
        case transport::LocalFailure::Cancelled:
            return "the call was cancelled";
        case transport::LocalFailure::CapacityExceeded:
            return "too many calls are already pending";
    }
    return "local failure";
}

}  // namespace

const json::Value* ToolCallResult::result() const {
    const auto* response = std::get_if<jsonrpc::Response>(&outcome_);
    if (response == nullptr || response->is_error() || !response->result) {
        return nullptr;
    }
    return &*response->result;
}

bool ToolCallResult::ok() const { return result() != nullptr && !is_tool_error(); }

bool ToolCallResult::is_tool_error() const {
    const json::Value* r = result();
    if (r == nullptr) {
        return false;
    }
    const auto flag = r->get("isError");
    return flag && flag->is_bool() && flag->as_bool();
}

std::optional<transport::LocalFailure> ToolCallResult::failure() const {
    if (const auto* failure = std::get_if<transport::LocalFailure>(&outcome_)) {
        return *failure;
    }
    return std::nullopt;
}

const jsonrpc::Error* ToolCallResult::rpc_error() const {
    const auto* response = std::get_if<jsonrpc::Response>(&outcome_);
    return response != nullptr && response->error ? &*response->error : nullptr;
}

String ToolCallResult::text() const {
    const json::Value blocks = content();
    for (size_t i = 0; i < blocks.size(); ++i) {
        const json::Value block = blocks.at(i);
        const auto type = block.get("type");
        const auto text = block.get("text");
        if (type && type->is_string() && type->as_string() == "text" && text && text->is_string()) {
            return String(text->as_string());
        }
    }
    return {};
}

json::Value ToolCallResult::content() const {
    if (const json::Value* r = result()) {
        if (auto blocks = r->get("content"); blocks && blocks->is_array()) {
            return *blocks;
        }
    }
    return json::Value::make_array();
}

std::optional<json::Value> ToolCallResult::structured_content() const {
    const json::Value* r = result();
    return r != nullptr ? r->get("structuredContent") : std::nullopt;
}

String ToolCallResult::error_message() const {
    if (const auto local = failure()) {
        return {describe(*local)};
    }
    if (const jsonrpc::Error* error = rpc_error()) {
        return error->message;
    }
    if (is_tool_error()) {
        return text();
    }
    return {};
}

McpClient::McpClient(const transport::DeviceId& self_device_id, transport::CorrelationMode mode,
                     const transport::IClock& clock, protocol::ClientCapabilities capabilities,
                     std::optional<protocol::Implementation> client_info)
    : correlator_(self_device_id, mode, clock),
      capabilities_(std::move(capabilities)),
      client_info_(std::move(client_info)) {}

std::optional<transport::MqttPublish> McpClient::call(jsonrpc::Request& request, std::string_view target_device_id,
                                                      std::chrono::milliseconds timeout,
                                                      transport::RequestCorrelator::ResponseCallback on_response) {
    protocol::inject_request_meta(request, protocol::kProtocolVersion, capabilities_, client_info_);

    std::optional<jsonrpc::Id> id = correlator_.begin_request(target_device_id, timeout, std::move(on_response));
    if (!id) {
        return std::nullopt;
    }
    request.id = *id;
    std::optional<transport::MqttPublish> publish =
        correlator_.build_publish(request, target_device_id, request_payload_);
    if (!publish) {
        // The request lost data or doesn't fit. Sending it could run a tool with missing arguments.
        correlator_.fail_pending(*id, transport::LocalFailure::CapacityExceeded);
    } else {
        // Let the broker drop the request if it isn't delivered before the timeout. Rounded up to whole seconds so a
        // short timeout never becomes zero.
        publish->message_expiry_interval = std::chrono::ceil<std::chrono::seconds>(timeout);
    }
    return publish;
}

bool McpClient::call(jsonrpc::Request& request, std::string_view target_device_id, std::chrono::milliseconds timeout,
                     transport::ITransport& transport, transport::RequestCorrelator::ResponseCallback on_response) {
    std::optional<transport::MqttPublish> publish = call(request, target_device_id, timeout, std::move(on_response));
    if (!publish) {
        return false;
    }
    if (!transport.publish(*publish)) {
        correlator_.fail_pending(request.id, transport::LocalFailure::TransportError);
    }
    return true;
}

bool McpClient::call_tool(std::string_view target_device_id, std::string_view tool_name, json::Value arguments,
                          std::chrono::milliseconds timeout, transport::ITransport& transport, ToolCallback on_result) {
    if (arguments.is_null()) {
        arguments = json::Value::make_object();
    }
    if (!arguments.is_object()) {
        return false;
    }
    json::Value params = json::Value::make_object();
    params.set("name", json::Value(std::string(tool_name))).set("arguments", std::move(arguments));

    jsonrpc::Request request;
    request.method = "tools/call";
    request.params = std::move(params);
    return call(request, target_device_id, timeout, transport,
                [callback = std::move(on_result)](transport::RequestCorrelator::Outcome outcome) {
                    callback(ToolCallResult(std::move(outcome)));
                });
}

std::optional<std::chrono::milliseconds> McpClient::tick() {
    correlator_.expire_timeouts();
    const auto deadline = correlator_.next_deadline();
    if (!deadline) {
        return std::nullopt;
    }
    // A callback fired above may have run long enough to pass the next deadline.
    const auto remaining = *deadline - correlator_.clock().now();
    if (remaining <= std::chrono::steady_clock::duration::zero()) {
        return std::chrono::milliseconds::zero();
    }
    return std::chrono::ceil<std::chrono::milliseconds>(remaining);
}

}  // namespace mcp::node
