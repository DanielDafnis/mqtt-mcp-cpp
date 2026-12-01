// SPDX-License-Identifier: Apache-2.0
#pragma once
// Maps JSON-RPC method names to handlers and calls them. Transport-independent; handlers receive an
// already-validated RequestContext.

#include <string>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/jsonrpc/types.hpp"
#include "mcp/protocol/request_context.hpp"
#include "mcp/protocol/types.hpp"

namespace mcp::core {

// Every method name McpServer registers must fit; the longest is "resources/templates/list".
static_assert(MCP_MAX_METHOD_NAME_LEN >= 24, "MCP_MAX_METHOD_NAME_LEN must fit resources/templates/list");

/// A routing table from method name to handler; every McpServer owns one.
class Dispatcher {
public:
    /// Handles one request and returns its response.
    using Handler = Function<jsonrpc::Response(const protocol::RequestContext&, const jsonrpc::Request&)>;
    /// Handles one notification; there is no response.
    using NotificationHandler = Function<void(const jsonrpc::Notification&)>;

    /**
     * Adds or replaces the handler for a request method.
     * @param method The method name, e.g. "tools/call"; at most MCP_MAX_METHOD_NAME_LEN characters.
     * @param handler Runs for each request with that method.
     * @param required_capabilities Requests from clients missing any of these are rejected with -32021.
     * @return False for a name over MCP_MAX_METHOD_NAME_LEN, or a new method once MCP_MAX_METHODS are registered.
     */
    bool register_method(std::string_view method, Handler handler,
                         protocol::ClientCapabilitySet required_capabilities = {});

    /**
     * Adds or replaces the handler for a notification method.
     * @param method The method name; at most MCP_MAX_METHOD_NAME_LEN characters.
     * @param handler Runs for each notification with that method.
     * @return False for a name over MCP_MAX_METHOD_NAME_LEN, or a new method once MCP_MAX_METHODS are registered.
     */
    bool register_notification(std::string_view method, NotificationHandler handler);

    /**
     * Runs the handler for a request, after checking required capabilities.
     * @param context The request's already-validated context.
     * @param request The request.
     * @return The handler's response, or a MethodNotFound / -32021 error.
     */
    jsonrpc::Response dispatch(const protocol::RequestContext& context, const jsonrpc::Request& request) const;

    /**
     * Runs the handler for a notification; unknown methods are ignored.
     * @param notification The notification.
     */
    void dispatch(const jsonrpc::Notification& notification) const;

private:
#ifdef MCP_PROFILE_EMBEDDED
    using MethodName = detail::static_string<MCP_MAX_METHOD_NAME_LEN>;
#else
    using MethodName = std::string;
#endif

    struct Entry {
        Handler handler;
        protocol::ClientCapabilitySet required_capabilities;
    };

    Map<MethodName, Entry, MCP_MAX_METHODS> handlers_;
    Map<MethodName, NotificationHandler, MCP_MAX_METHODS> notification_handlers_;
};

}  // namespace mcp::core
