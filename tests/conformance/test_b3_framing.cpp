// SPDX-License-Identifier: Apache-2.0
// Binding section 3, message framing: one JSON-RPC message per publish, and a payload ceiling checked first.
#include <optional>
#include <string>

#include "conformance.hpp"

using mcp::test::contains;
using mcp::test::Device;
using mcp::test::request_json;
using mcp::test::SentPublish;

namespace {

struct Server : Device {
    int calls = 0;
    Server() {
        MCP_CHECK(node->add_tool("count", "Counts its calls.", [this] {
            ++calls;
            return "ok";
        }));
        start_connected();
    }
};

const char kCall[] = R"("name":"count","arguments":{},)";

// [B3.1] One message per publish, in both directions; a batch is not a message.
void test_b3_1_one_message_per_publish() {
    Server server;
    const std::optional<SentPublish> reply = server.ask(request_json("1", "tools/call", kCall));
    MCP_CONFORM("B3.1", reply.has_value());
    const mcp::jsonrpc::ParsedMessage parsed = mcp::jsonrpc::parse(reply->payload);
    MCP_CONFORM("B3.1", parsed.kind() == mcp::jsonrpc::MessageKind::Response);
    MCP_CONFORM("B3.1", server.calls == 1);

    // A JSON array of two requests is not processed as two requests, and gets no reply.
    const std::string batch =
        "[" + request_json("2", "tools/call", kCall) + "," + request_json("3", "tools/call", kCall) + "]";
    MCP_CONFORM("B3.1", !server.ask(batch).has_value());
    MCP_CONFORM("B3.1", server.calls == 1);

    // What a client sends is one request, too.
    Device client("client-1");
    client.start_connected();
    client.transport.published.clear();
    MCP_CHECK(client.node->call_tool("device-a", "count", mcp::args(), std::chrono::seconds(1),
                                     [](const mcp::ToolCallResult&) {}));
    MCP_CONFORM("B3.1", client.transport.published.size() == 1);
    MCP_CONFORM("B3.1", mcp::jsonrpc::parse(client.transport.published.back().payload).kind() ==
                            mcp::jsonrpc::MessageKind::Request);
}

// [B3.2] A payload that is not JSON gets no reply and no partial recovery, and does no damage.
void test_b3_2_unparseable_payload_is_discarded() {
    Server server;
    for (const std::string& bad :
         {std::string("{bad"), std::string("\xff\xfe\xfd"), std::string(""), std::string("not json at all"),
          std::string(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"count")"),
          // Valid JSON with no id to answer is discarded too.
          std::string("{}"), std::string("[]"), std::string("1"), std::string(R"({"id":null,"method":"m"})")}) {
        MCP_CONFORM("B3.2", !server.ask(bad).has_value());
    }
    MCP_CONFORM("B3.2", server.calls == 0);
    // An invalid message whose id can be read still gets an error the requester can match.
    const std::optional<SentPublish> invalid = server.ask(R"({"jsonrpc":"1.0","id":9,"method":"m"})");
    MCP_CONFORM("B3.2",
                invalid.has_value() && contains(invalid->payload, "-32600") && contains(invalid->payload, R"("id":9)"));
    // The next well-formed request is answered as usual.
    MCP_CONFORM("B3.2", contains(server.ask_text("5", "tools/call", kCall), "\"ok\""));
    MCP_CONFORM("B3.2", server.calls == 1);
}

// [B3.3] A payload over the ceiling is refused with -32600 before it is parsed.
void test_b3_3_oversized_payload_is_refused_before_parsing() {
    Server server;
    std::string params = R"("name":"count","arguments":{"pad":")";
    params.append(MCP_MAX_PAYLOAD_BYTES, 'x');
    params += R"("},)";
    const std::string oversized = request_json("7", "tools/call", params);
    MCP_CONFORM("B3.3", oversized.size() > MCP_MAX_PAYLOAD_BYTES);
    const std::optional<SentPublish> reply = server.ask(oversized);
    MCP_CONFORM("B3.3", reply.has_value() && contains(reply->payload, "-32600"));
    MCP_CONFORM("B3.3", server.calls == 0);

    // Not JSON at all, and still -32600: the length check comes before the parser.
    const std::optional<SentPublish> garbage = server.ask(std::string(MCP_MAX_PAYLOAD_BYTES + 1, '{'));
    MCP_CONFORM("B3.3", garbage.has_value() && contains(garbage->payload, "-32600"));

    // The largest payload that is still allowed passes the length check. (Whether it then fits JSON memory is a
    // separate limit; the ArduinoJson backend may refuse it with a different error.)
    std::string padded = R"("name":"count","arguments":{},"pad":")";
    const std::size_t envelope = request_json("8", "tools/call", padded + R"(",)").size();
    padded.append(MCP_MAX_PAYLOAD_BYTES - envelope, 'x');
    padded += R"(",)";
    const std::string at_limit = request_json("8", "tools/call", padded);
    MCP_CONFORM("B3.3", at_limit.size() == MCP_MAX_PAYLOAD_BYTES);
    const std::optional<SentPublish> accepted = server.ask(at_limit);
    MCP_CONFORM("B3.3", accepted.has_value() && !contains(accepted->payload, "exceeds MCP_MAX_PAYLOAD_BYTES"));
}

// [B3.4] A message never spans publishes, and a publish never carries two messages.
void test_b3_4_no_split_and_no_concatenation() {
    Server server;
    // Two requests concatenated in one payload are not processed.
    const std::string two = request_json("1", "tools/call", kCall) + request_json("2", "tools/call", kCall);
    const std::optional<SentPublish> reply = server.ask(two);
    MCP_CONFORM("B3.4", server.calls == 0);
    MCP_CONFORM("B3.4", !reply.has_value() || !contains(reply->payload, "\"result\""));

    // A result too large for one publish is refused whole, in one publish, rather than split.
    Device big;
    MCP_CHECK(big.node->add_tool("big", "Returns more than fits.",
                                 [] { return mcp::ToolResult::text(std::string(MCP_MAX_PAYLOAD_BYTES + 100, 'x')); }));
    big.start_connected();
    const std::size_t before = big.transport.published.size();
    const std::optional<SentPublish> refused =
        big.ask(request_json("9", "tools/call", R"("name":"big","arguments":{},)"));
    MCP_CONFORM("B3.4", big.transport.published.size() == before + 1);
    MCP_CONFORM("B3.4", refused.has_value() && refused->payload.size() <= MCP_MAX_PAYLOAD_BYTES);
    MCP_CONFORM("B3.4", refused.has_value() &&
                            mcp::jsonrpc::parse(refused->payload).kind() == mcp::jsonrpc::MessageKind::Response);
}

}  // namespace

int main() {
    test_b3_1_one_message_per_publish();
    test_b3_2_unparseable_payload_is_discarded();
    test_b3_3_oversized_payload_is_refused_before_parsing();
    test_b3_4_no_split_and_no_concatenation();
    return mcp::test::summarize();
}
