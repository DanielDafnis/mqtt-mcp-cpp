// SPDX-License-Identifier: Apache-2.0
#include "mcp/core/dispatcher.hpp"

#include "mcp/config.hpp"
#include "mcp/protocol/types.hpp"

namespace mcp::core {

namespace {

// Finds a method by name. A name longer than the limit can't be registered, so it is never looked up: in the
// embedded profile it would be truncated and could match a registered prefix.
template <class Name, class Table>
auto find_method(const Table& table, std::string_view method) {
    if (method.size() > MCP_MAX_METHOD_NAME_LEN) {
        return table.end();
    }
    return table.find(Name(method));
}

}  // namespace

bool Dispatcher::register_method(std::string_view method, Handler handler,
                                 protocol::ClientCapabilitySet required_capabilities) {
    if (method.size() > MCP_MAX_METHOD_NAME_LEN) {
        return false;
    }
    MethodName const key(method);
    if (handlers_.find(key) == handlers_.end() && handlers_.size() >= MCP_MAX_METHODS) {
        return false;
    }
    handlers_.insert_or_assign(key, Entry{std::move(handler), required_capabilities});
    return true;
}

bool Dispatcher::register_notification(std::string_view method, NotificationHandler handler) {
    if (method.size() > MCP_MAX_METHOD_NAME_LEN) {
        return false;
    }
    MethodName const key(method);
    if (notification_handlers_.find(key) == notification_handlers_.end() &&
        notification_handlers_.size() >= MCP_MAX_METHODS) {
        return false;
    }
    notification_handlers_.insert_or_assign(key, std::move(handler));
    return true;
}

jsonrpc::Response Dispatcher::dispatch(const protocol::RequestContext& context, const jsonrpc::Request& request) const {
    auto it = find_method<MethodName>(handlers_, request.method);
    if (it == handlers_.end()) {
        String msg("method not found: ");
        msg += request.method;
        return jsonrpc::Response::failure(
            request.id, jsonrpc::Error{jsonrpc::error_code::MethodNotFound, std::move(msg), std::nullopt});
    }

    protocol::ClientCapabilitySet missing;
    for (protocol::ClientCapability capability : protocol::kAllClientCapabilities) {
        if (it->second.required_capabilities.contains(capability) && !context.client_capabilities.has(capability)) {
            missing.insert(capability);
        }
    }
    if (!missing.empty()) {
        json::Value required = json::Value::make_array();
        for (protocol::ClientCapability capability : protocol::kAllClientCapabilities) {
            if (missing.contains(capability)) {
                required.push_back(json::Value(std::string(protocol::to_string(capability))));
            }
        }
        json::Value data = json::Value::make_object();
        data.set("requiredCapabilities", required);
        String msg("missing required client capability for method: ");
        msg += request.method;
        return jsonrpc::Response::failure(
            request.id, jsonrpc::Error{protocol::error_code::MissingRequiredClientCapability, std::move(msg), data});
    }

    return it->second.handler(context, request);
}

void Dispatcher::dispatch(const jsonrpc::Notification& notification) const {
    auto it = find_method<MethodName>(notification_handlers_, notification.method);
    if (it != notification_handlers_.end()) {
        it->second(notification);
    }
}

}  // namespace mcp::core
