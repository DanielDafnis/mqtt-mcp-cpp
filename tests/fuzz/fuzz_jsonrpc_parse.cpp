// SPDX-License-Identifier: Apache-2.0
// libFuzzer target: jsonrpc::parse() and json::Value::parse() on raw bytes, the first code to see network input.
// A message that parses must serialize again, and parse to the same kind of message.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"
#include "mcp/jsonrpc/message.hpp"

// libFuzzer fixes this entry point's name.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data), size);

    const mcp::json::Value value = mcp::json::Value::parse(text);
    if (value.is_object()) {
        static_cast<void>(value.dump());
    }

    const mcp::jsonrpc::ParsedMessage parsed = mcp::jsonrpc::parse(text);
    mcp::Payload again;
    bool serialized = false;
    switch (parsed.kind()) {
        case mcp::jsonrpc::MessageKind::Request:
            serialized = mcp::jsonrpc::serialize_to(*parsed.request(), again);
            break;
        case mcp::jsonrpc::MessageKind::Notification:
            serialized = mcp::jsonrpc::serialize_to(*parsed.notification(), again);
            break;
        case mcp::jsonrpc::MessageKind::Response:
            serialized = mcp::jsonrpc::serialize_to(*parsed.response(), again);
            break;
        case mcp::jsonrpc::MessageKind::Invalid:
            return 0;
    }
    // Re-serializing can only fail by not fitting, and what fits must read back as the same kind. The ArduinoJson
    // backend's memory use depends on content as well as length, so a read-back may run out of JSON memory; that
    // must be reported as such and nothing else.
    if (serialized) {
        const mcp::jsonrpc::ParsedMessage again_parsed = mcp::jsonrpc::parse(again);
        const bool out_of_memory =
            again_parsed.kind() == mcp::jsonrpc::MessageKind::Invalid && again_parsed.parse_error() != nullptr &&
            std::string_view(again_parsed.parse_error()->message) == "message exceeds JSON capacity";
        if (again_parsed.kind() != parsed.kind() && !out_of_memory) {
            std::abort();
        }
    }
    return 0;
}
