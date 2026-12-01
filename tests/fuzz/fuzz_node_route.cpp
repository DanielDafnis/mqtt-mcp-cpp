// SPDX-License-Identifier: Apache-2.0
// libFuzzer target: everything a device does with an inbound message, through McpNode::route(). The first byte
// picks the topic (a request, a reply to a pending call, or a peer's presence or catalogue document) and the rest
// is the payload. The node serves a tool, a resource, a template and a prompt, and keeps a call pending.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "fake/fake_clock.hpp"
#include "fake/fake_transport.hpp"
#include "mcp/mcp.hpp"

namespace {

mcp::Implementation fuzz_info() {
    mcp::Implementation info;
    info.name = "fuzz";
    info.version = "1";
    return info;
}

// McpNode is not movable, so the fixture builds everything in place once.
struct Fixture {
    mcp::test::FakeClock clock;
    mcp::test::FakeTransport transport;
    mcp::McpNode node{mcp::DeviceId("fuzz"), mcp::CorrelationMode::Mqtt5Properties, transport, clock, fuzz_info()};
#ifdef MCP_ENABLE_RESOURCES
    mcp::protocol::ResourceRegistry resources;
#endif
#ifdef MCP_ENABLE_PROMPTS
    mcp::protocol::PromptRegistry prompts;
#endif

    Fixture() {
        static_cast<void>(node.add_tool(
            "sum", "Adds two integers.",
            mcp::schema()
                .required("a", mcp::integer())
                .optional("b", mcp::integer())
                .optional("tags", mcp::array_of(mcp::text())),
            [](const mcp::ToolArgs& args) { return std::to_string(args.get_int("a") + args.get_int("b")); }));
#ifdef MCP_ENABLE_RESOURCES
        mcp::protocol::Resource resource;
        resource.uri = "sensor://temp";
        resource.name = "temperature";
        static_cast<void>(
            resources.register_resource(std::move(resource), [](const mcp::RequestContext&, std::string_view uri) {
                return mcp::protocol::ResourceResult::text(uri, "1");
            }));
        mcp::protocol::ResourceTemplate tmpl;
        tmpl.uri_template = "log://{id}";
        tmpl.name = "log";
        static_cast<void>(
            resources.register_template(std::move(tmpl), [](const mcp::RequestContext&, std::string_view uri) {
                return mcp::protocol::ResourceResult::text(uri, "e");
            }));
        static_cast<void>(node.install_resources(resources));
#endif
#ifdef MCP_ENABLE_PROMPTS
        mcp::protocol::Prompt prompt;
        prompt.name = "report";
        mcp::protocol::PromptArgument argument;
        argument.name = "room";
        argument.required = true;
        prompt.arguments.push_back(argument);
        static_cast<void>(
            prompts.register_prompt(std::move(prompt), [](const mcp::RequestContext&, const mcp::json::Value&) {
                return mcp::protocol::PromptResult::single(mcp::protocol::Role::User, "Report.");
            }));
        static_cast<void>(node.install_prompts(prompts));
#endif
        node.subscribe_presence([](const mcp::protocol::PeerPresence&) {});
        node.subscribe_tools([](const mcp::String&, const mcp::json::Value&) {});
        static_cast<void>(node.start());
    }

    // Keeps one call waiting, so fuzzed replies can match it.
    void keep_a_call_pending() {
        if (node.tick().has_value()) {
            return;
        }
        static_cast<void>(node.call_tool("peer", "sum", mcp::args().set("a", 1), std::chrono::hours(1),
                                         [](const mcp::ToolCallResult& result) {
                                             static_cast<void>(result.text());
                                             static_cast<void>(result.error_message());
                                             static_cast<void>(result.structured_content());
                                         }));
    }
};

const char* const kTopics[] = {
    "mcp/fuzz/rpc/request", "mcp/fuzz/rpc/response", "mcp/peer/presence", "mcp/peer/tools", "mcp/peer/capability",
};

}  // namespace

// libFuzzer fixes this entry point's name.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static Fixture fixture;
    if (size == 0) {
        return 0;
    }
    fixture.keep_a_call_pending();
    fixture.transport.published.clear();

    const char* topic = kTopics[data[0] % (sizeof(kTopics) / sizeof(kTopics[0]))];
    mcp::transport::MqttMessage message;
    message.topic = topic;
    message.payload.assign(std::string_view(reinterpret_cast<const char*>(data + 1), size - 1));
    if (data[0] % 2 == 0) {
        message.response_topic = mcp::String("mcp/peer/rpc/response");
        message.correlation_data = mcp::String("c");
    }
    static_cast<void>(fixture.node.route(message));
    // Time moves on, so the de-duplication window and pending calls expire as they would on a device.
    fixture.clock.advance(std::chrono::seconds(1));
    return 0;
}
