// SPDX-License-Identifier: Apache-2.0
#pragma once
// subscriptions/listen, answered with a single reply instead of a held-open stream, since MQTT topics already
// deliver updates. List changes are granted through the retained catalogue topics; resource subscriptions aren't.

#include <string>

#include "mcp/config.hpp"
#include "mcp/protocol/request_context.hpp"
#include "mcp/protocol/types.hpp"

namespace mcp::protocol {

/// The subscriptions/listen method name.
constexpr const char* kSubscriptionsListenMethod = "subscriptions/listen";

/// Which notifications a client asks for, and which the server grants in its reply.
struct SubscriptionFilter {
    /// Changes to the tools list, delivered through the retained tools document.
    bool tools_list_changed = false;
    /// Changes to the prompts list, delivered through the retained prompts document.
    bool prompts_list_changed = false;
    /// Changes to the resources list, delivered through the retained resources document.
    bool resources_list_changed = false;
    /// Resource URIs to watch; never granted by this library.
    Vector<String, MCP_MAX_RESOURCE_SUBSCRIPTIONS> resource_subscriptions;
};

/// The JSON form of a SubscriptionFilter.
json::Value to_json(const SubscriptionFilter& filter);

/**
 * Parses a filter object; missing or wrongly-typed fields become false or empty.
 * @param value Must be an object.
 * @return The filter.
 */
SubscriptionFilter subscription_filter_from_json(const json::Value& value);

/**
 * Builds the subscriptions/listen handler; McpServer registers it automatically.
 * @param capabilities Read live on each call; must outlive the handler.
 * @return The handler, which grants only what the server can deliver and answers -32602 for bad params.
 */
MethodHandler make_subscriptions_listen_handler(const ServerCapabilities& capabilities);

}  // namespace mcp::protocol
