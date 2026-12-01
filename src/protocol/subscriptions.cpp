// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/subscriptions.hpp"

#include <optional>
#include <variant>

#include "mcp/protocol/meta.hpp"

namespace mcp::protocol {

namespace {

// Converts a request id to JSON.
json::Value id_to_json(const jsonrpc::Id& id) {
    if (std::holds_alternative<int64_t>(id)) {
        return {std::get<int64_t>(id)};
    }
    if (std::holds_alternative<String>(id)) {
        return {std::string(std::get<String>(id))};
    }
    return {nullptr};
}

// True if a capability object sets listChanged to true; declaring the capability alone promises nothing.
bool declares_list_changed(const std::optional<json::Value>& capability) {
    if (!capability || !capability->is_object()) {
        return false;
    }
    std::optional<json::Value> list_changed = capability->get("listChanged");
    return list_changed && list_changed->is_bool() && list_changed->as_bool();
}

}  // namespace

json::Value to_json(const SubscriptionFilter& filter) {
    json::Value obj = json::Value::make_object();
    obj.set("toolsListChanged", json::Value(filter.tools_list_changed));
    obj.set("promptsListChanged", json::Value(filter.prompts_list_changed));
    obj.set("resourcesListChanged", json::Value(filter.resources_list_changed));
    json::Value uris = json::Value::make_array();
    for (const auto& uri : filter.resource_subscriptions) {
        uris.push_back(json::Value(std::string(uri)));
    }
    obj.set("resourceSubscriptions", uris);
    return obj;
}

SubscriptionFilter subscription_filter_from_json(const json::Value& value) {
    SubscriptionFilter filter;
    if (auto v = value.get("toolsListChanged"); v && v->is_bool()) {
        filter.tools_list_changed = v->as_bool();
    }
    if (auto v = value.get("promptsListChanged"); v && v->is_bool()) {
        filter.prompts_list_changed = v->as_bool();
    }
    if (auto v = value.get("resourcesListChanged"); v && v->is_bool()) {
        filter.resources_list_changed = v->as_bool();
    }
    if (auto v = value.get("resourceSubscriptions"); v && v->is_array()) {
        for (size_t i = 0; i < v->size(); ++i) {
            json::Value const entry = v->at(i);
            if (entry.is_string()) {
                filter.resource_subscriptions.emplace_back(entry.as_string());
            }
        }
    }
    return filter;
}

MethodHandler make_subscriptions_listen_handler(const ServerCapabilities& capabilities) {
    return [&capabilities](const RequestContext&, const jsonrpc::Request& request) -> jsonrpc::Response {
        if (!request.params || !request.params->is_object()) {
            return jsonrpc::Response::failure(request.id, jsonrpc::Error{jsonrpc::error_code::InvalidParams,
                                                                         "params must be an object", std::nullopt});
        }
        std::optional<json::Value> notifications = request.params->get("notifications");
        if (!notifications || !notifications->is_object()) {
            return jsonrpc::Response::failure(
                request.id, jsonrpc::Error{jsonrpc::error_code::InvalidParams, "params.notifications must be an object",
                                           std::nullopt});
        }

        SubscriptionFilter const requested = subscription_filter_from_json(*notifications);
        SubscriptionFilter granted;
        // A list change is granted only when the server declares listChanged for that catalogue: its retained
        // document is what delivers the change. Resource subscriptions have no delivery, so they are never granted.
        granted.tools_list_changed = requested.tools_list_changed && declares_list_changed(capabilities.tools);
        granted.resources_list_changed =
            requested.resources_list_changed && declares_list_changed(capabilities.resources);
        granted.prompts_list_changed = requested.prompts_list_changed && declares_list_changed(capabilities.prompts);

        json::Value result = json::Value::make_object();
        result.set("notifications", to_json(granted));
        set_meta(result, meta_key::kSubscriptionId, id_to_json(request.id));
        return jsonrpc::Response::success(request.id, result);
    };
}

}  // namespace mcp::protocol
