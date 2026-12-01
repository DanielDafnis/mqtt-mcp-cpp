// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/discover.hpp"

#include "mcp/protocol/result.hpp"

namespace mcp::protocol {

json::Value build_discover_result(const Vector<String, 4>& supported_versions, const ServerCapabilities& capabilities,
                                  const std::optional<String>& instructions) {
    json::Value result = json::Value::make_object();

    json::Value versions = json::Value::make_array();
    for (const auto& v : supported_versions) {
        versions.push_back(json::Value(std::string(v)));
    }
    result.set("supportedVersions", versions);
    result.set("capabilities", to_json(capabilities));
    if (instructions) {
        result.set("instructions", json::Value(std::string(*instructions)));
    }
    return result;
}

MethodHandler make_discover_handler(const ServerCapabilities& capabilities, const std::optional<String>& instructions,
                                    std::chrono::milliseconds ttl) {
    return [&capabilities, &instructions, ttl](const RequestContext&,
                                               const jsonrpc::Request& request) -> jsonrpc::Response {
        json::Value result = build_discover_result({kProtocolVersion}, capabilities, instructions);
        set_cacheable_fields(result, ttl, CacheScope::Public);
        return jsonrpc::Response::success(request.id, result);
    };
}

}  // namespace mcp::protocol
