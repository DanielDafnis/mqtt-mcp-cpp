// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/result.hpp"

namespace mcp::protocol {

void stamp_result(json::Value& result, const std::optional<Implementation>& server_info) {
    if (!result.is_object()) {
        return;
    }
    if (!result.contains("resultType")) {
        result.set("resultType", json::Value(std::string(to_string(ResultType::Complete))));
    }
    if (server_info && !result.contains("_meta")) {
        json::Value meta = json::Value::make_object();
        meta.set(meta_key::kServerInfo, to_json(*server_info));
        result.set("_meta", meta);
    } else if (server_info) {
        json::Value meta = result.get("_meta").value_or(json::Value::make_object());
        if (meta.is_object() && !meta.contains(meta_key::kServerInfo)) {
            meta.set(meta_key::kServerInfo, to_json(*server_info));
            result.set("_meta", meta);
        }
    }
}

void set_cacheable_fields(json::Value& result, std::chrono::milliseconds ttl, CacheScope scope) {
    if (!result.is_object()) {
        return;
    }
    result.set("ttlMs", json::Value(static_cast<int64_t>(ttl.count())));
    result.set("cacheScope", json::Value(std::string(to_string(scope))));
}

}  // namespace mcp::protocol
