// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/meta.hpp"

namespace mcp::protocol {

void set_meta(json::Value& params, std::string_view key, json::Value value) {
    if (!params.is_object()) {
        params = json::Value::make_object();
    }
    json::Value meta = params.get("_meta").value_or(json::Value::make_object());
    if (!meta.is_object()) {
        meta = json::Value::make_object();
    }
    meta.set(key, std::move(value));
    params.set("_meta", std::move(meta));
}

json::Value build_request_meta(std::string_view protocol_version, const ClientCapabilities& capabilities,
                               const std::optional<Implementation>& client_info) {
    json::Value meta = json::Value::make_object();
    meta.set(meta_key::kProtocolVersion, json::Value(std::string(protocol_version)));
    meta.set(meta_key::kClientCapabilities, to_json(capabilities));
    if (client_info) {
        meta.set(meta_key::kClientInfo, to_json(*client_info));
    }
    return meta;
}

void inject_request_meta(jsonrpc::Request& request, std::string_view protocol_version,
                         const ClientCapabilities& capabilities, const std::optional<Implementation>& client_info) {
    if (!request.params || !request.params->is_object()) {
        request.params = json::Value::make_object();
    }
    request.params->set("_meta", build_request_meta(protocol_version, capabilities, client_info));
}

}  // namespace mcp::protocol
