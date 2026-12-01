// SPDX-License-Identifier: Apache-2.0
// Every tool add_tool() accepts must appear in tools/list and the retained document; one that doesn't fit is refused.
#include <memory>
#include <string>
#include <vector>

#include "fake/fake_clock.hpp"
#include "fake/fake_transport.hpp"
#include "fake/requests.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::test::contains;
using mcp::test::FakeClock;
using mcp::test::FakeTransport;
using mcp::test::message_for;
using mcp::test::request_json;
using mcp::test::SentPublish;

namespace {

constexpr char kToolsTopic[] = "mcp/device-a/tools";

mcp::Implementation info() {
    mcp::Implementation implementation;
    implementation.name = "test-node";
    implementation.version = "1.0";
    return implementation;
}

std::string tool_name(int index) { return "tool_" + std::to_string(index) + "_"; }

// Unique text, because ArduinoJson stores identical strings once and that would hide the real cost.
std::string description(int index, std::size_t length) {
    std::string text = "tool " + std::to_string(index) + " ";
    while (text.size() < length) {
        text.push_back(static_cast<char>('a' + (text.size() * 7 + static_cast<std::size_t>(index)) % 26));
    }
    return text;
}

struct Fixture {
    FakeClock clock;
    FakeTransport transport;
    std::unique_ptr<mcp::McpNode> node;
    int next_id = 1000;

    Fixture() {
        node = std::make_unique<mcp::McpNode>(mcp::test::kServerId, mcp::CorrelationMode::Mqtt5Properties, transport,
                                              clock, info());
    }

    mcp::AddToolResult add(int index, std::size_t description_length) {
        return node->add_tool(
            tool_name(index), description(index, description_length),
            mcp::schema().required("on", mcp::boolean("flag")).optional("level", mcp::integer("0-100")),
            [] { return "ok"; });
    }

    // Adds tools until one is refused or none are left to try; returns how many were accepted.
    int fill(std::size_t description_length, int limit = MCP_MAX_TOOLS) {
        int accepted = 0;
        while (accepted < limit && add(accepted, description_length)) {
            ++accepted;
        }
        return accepted;
    }

    std::string last_tools_document() const {
        std::string document;
        for (const SentPublish& sent : transport.published) {
            if (sent.topic == kToolsTopic) {
                document = sent.payload;
            }
        }
        return document;
    }

    std::string tools_list() {
        const auto message = std::make_unique<mcp::transport::MqttMessage>(
            message_for(request_json(std::to_string(next_id++), "tools/list")));
        const auto reply = node->server().handle_message(*message);
        return reply ? std::string(reply->payload) : std::string();
    }
};

void check_lists_exactly(const std::string& text, int count) {
    for (int index = 0; index < count; ++index) {
        MCP_CHECK(contains(text, tool_name(index)));
    }
    MCP_CHECK(!contains(text, tool_name(count)));
}

void test_every_accepted_tool_is_listed_at_every_size() {
    for (const std::size_t length :
         {std::size_t{30}, std::size_t{120}, std::size_t{250}, std::size_t{MCP_MAX_DESCRIPTION_LEN}}) {
        Fixture fixture;
        const int accepted = fixture.fill(length);
        MCP_CHECK(accepted > 0);
        MCP_CHECK(fixture.node->start());
        const std::string list = fixture.tools_list();
        MCP_CHECK(!contains(list, "\"error\""));
        check_lists_exactly(list, accepted);
        check_lists_exactly(fixture.last_tools_document(), accepted);
    }
}

void test_limit_is_reached_and_the_refused_tool_is_not_served() {
    Fixture fixture;
    const int accepted = fixture.fill(MCP_MAX_DESCRIPTION_LEN);
    MCP_CHECK(accepted < MCP_MAX_TOOLS);

    const auto call = std::make_unique<mcp::transport::MqttMessage>(
        message_for(request_json("2", "tools/call", "\"name\":\"" + tool_name(accepted) + "\",")));
    const auto refused = fixture.node->server().handle_message(*call);
    MCP_CHECK(refused && contains(refused->payload, "-32602"));

    const auto earlier = std::make_unique<mcp::transport::MqttMessage>(
        message_for(request_json("3", "tools/call", "\"name\":\"" + tool_name(0) + "\",\"arguments\":{\"on\":true},")));
    const auto served = fixture.node->server().handle_message(*earlier);
    MCP_CHECK(served && contains(served->payload, "\"text\":\"ok\""));
}

void test_a_refusal_leaves_room_for_a_tool_that_fits() {
    Fixture fixture;
    MCP_CHECK(fixture.add(0, 30));
    mcp::json::Value oversized = mcp::json::Value::make_object();
    oversized.set("type", "object");
    oversized.set("description", std::string(MCP_MAX_PAYLOAD_BYTES + 100, 'x'));
    // The text overflows the payload or, with ArduinoJson, the JSON memory first.
    const mcp::AddToolError error = fixture.node->add_tool("oversized", "o", oversized, [] { return "ok"; }).error();
    MCP_CHECK(error == mcp::AddToolError::ListTooLarge || error == mcp::AddToolError::JsonMemoryFull);
    MCP_CHECK(fixture.node->add_tool("small", "s", [] { return "ok"; }));
    const std::string list = fixture.tools_list();
    MCP_CHECK(contains(list, "small"));
    MCP_CHECK(!contains(list, "oversized"));
    MCP_CHECK(contains(list, tool_name(0)));
}

void test_a_refused_replacement_keeps_the_old_tool() {
    Fixture fixture;
    const int accepted = fixture.fill(MCP_MAX_DESCRIPTION_LEN / 2);
    MCP_CHECK(accepted > 1);
    const std::string kept = description(0, MCP_MAX_DESCRIPTION_LEN / 2);
    // Use up the space a replacement could grow into, then ask for one that can't fit.
    int filler = 0;
    while (filler < MCP_MAX_TOOLS &&
           fixture.node->add_tool("filler_" + std::to_string(filler), "f", [] { return "ok"; })) {
        ++filler;
    }
    MCP_CHECK(!fixture.add(0, MCP_MAX_DESCRIPTION_LEN));
    MCP_CHECK(contains(fixture.tools_list(), kept));
}

void test_a_refused_tool_republishes_nothing() {
    Fixture fixture;
    MCP_CHECK(fixture.node->start());
    const int accepted = fixture.fill(MCP_MAX_DESCRIPTION_LEN);
    MCP_CHECK(accepted < MCP_MAX_TOOLS);
    const std::size_t published = fixture.transport.published.size();
    MCP_CHECK(!fixture.add(accepted, MCP_MAX_DESCRIPTION_LEN));
    MCP_CHECK(fixture.transport.published.size() == published);
}

}  // namespace

int main() {
    test_every_accepted_tool_is_listed_at_every_size();
    test_limit_is_reached_and_the_refused_tool_is_not_served();
    test_a_refusal_leaves_room_for_a_tool_that_fits();
    test_a_refused_replacement_keeps_the_old_tool();
    test_a_refused_tool_republishes_nothing();
    return mcp::test::summarize();
}
