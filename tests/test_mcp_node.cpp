// SPDX-License-Identifier: Apache-2.0
// The full chain a device runs: transport, then ConnectionManager, then McpNode, then the reply going back out.
#include <algorithm>
#include <memory>
#include <string>

#include "fake/fake_clock.hpp"
#include "fake/fake_transport.hpp"
#include "fake/requests.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::json::Value;
using mcp::test::contains;
using mcp::test::FakeClock;
using mcp::test::FakeTransport;
using mcp::test::message_for;
using mcp::test::request_json;
using mcp::test::SentPublish;

namespace {

struct Fixture {
    FakeClock clock;
    FakeTransport transport;
    std::unique_ptr<mcp::ConnectionManager> manager;
    std::unique_ptr<mcp::McpNode> node;
    int calls = 0;

    Fixture() {
        manager = std::make_unique<mcp::ConnectionManager>(transport);
        mcp::Implementation info;
        info.name = "test-node";
        info.version = "1.0";
        node = std::make_unique<mcp::McpNode>(mcp::test::kServerId, mcp::CorrelationMode::Mqtt5Properties, *manager,
                                              clock, info);
    }

    void add_toggle() {
        MCP_CHECK(node->add_tool("toggle", "Toggles.", [this] {
            ++calls;
            return "ok";
        }));
    }

    size_t count_published(std::string_view topic) const {
        return static_cast<size_t>(std::count_if(transport.published.begin(), transport.published.end(),
                                                 [topic](const SentPublish& sent) { return sent.topic == topic; }));
    }

    size_t count_subscribed(std::string_view filter) const {
        return static_cast<size_t>(std::count(transport.subscribed.begin(), transport.subscribed.end(), filter));
    }

    const SentPublish* find_published(std::string_view topic) const {
        const SentPublish* found = nullptr;
        for (const SentPublish& sent : transport.published) {
            if (sent.topic == topic) {
                found = &sent;
            }
        }
        return found;
    }
};

void test_start_subscribes_and_announces() {
    Fixture fixture;
    fixture.add_toggle();
    MCP_CHECK(fixture.node->start());
    fixture.manager->on_connected();

    const auto& subscribed = fixture.transport.subscribed;
    MCP_CHECK(std::find(subscribed.begin(), subscribed.end(), "mcp/device-a/rpc/request") != subscribed.end());

    const SentPublish* presence = fixture.find_published("mcp/device-a/presence");
    MCP_CHECK(presence != nullptr);
    MCP_CHECK(presence->retain);
    MCP_CHECK(contains(presence->payload, "test-node"));

    const SentPublish* capability = fixture.find_published("mcp/device-a/capability");
    MCP_CHECK(capability != nullptr);
    MCP_CHECK(capability->retain);
    MCP_CHECK(Value::parse(capability->payload).is_object());

    const SentPublish* tools = fixture.find_published("mcp/device-a/tools");
    MCP_CHECK(tools != nullptr);
    MCP_CHECK(tools->retain);
    MCP_CHECK(contains(tools->payload, "toggle"));
}

// A node started before its client connects, as on the ESP32, sends each subscription and document exactly once.
void test_start_before_connect_sends_everything_once() {
    Fixture fixture;
    fixture.add_toggle();
    MCP_CHECK(fixture.node->start());
    MCP_CHECK(fixture.transport.subscribed.empty());
    MCP_CHECK(fixture.transport.published.empty());

    fixture.manager->on_connected();
    MCP_CHECK(fixture.count_subscribed("mcp/device-a/rpc/request") == 1);
    MCP_CHECK(fixture.count_subscribed("mcp/device-a/rpc/response") == 1);
    MCP_CHECK(fixture.count_published("mcp/device-a/presence") == 1);
    MCP_CHECK(fixture.count_published("mcp/device-a/capability") == 1);
    MCP_CHECK(fixture.count_published("mcp/device-a/tools") == 1);
    MCP_CHECK(fixture.transport.published.size() == 3);
}

void test_no_tools_means_no_tools_document() {
    Fixture fixture;
    MCP_CHECK(fixture.node->start());
    fixture.manager->on_connected();
    MCP_CHECK(fixture.find_published("mcp/device-a/tools") == nullptr);
    MCP_CHECK(fixture.find_published("mcp/device-a/capability") != nullptr);
}

void test_adding_a_tool_after_start_republishes() {
    Fixture fixture;
    MCP_CHECK(fixture.node->start());
    fixture.manager->on_connected();
    fixture.add_toggle();
    const SentPublish* tools = fixture.find_published("mcp/device-a/tools");
    MCP_CHECK(tools != nullptr);
    MCP_CHECK(contains(tools->payload, "toggle"));
}

void test_a_tool_added_while_disconnected_is_announced_on_reconnect() {
    Fixture fixture;
    MCP_CHECK(fixture.node->start());
    fixture.manager->on_connected();
    fixture.manager->on_disconnected();
    fixture.transport.published.clear();

    fixture.add_toggle();
    MCP_CHECK(fixture.transport.published.empty());

    fixture.manager->on_connected();
    MCP_CHECK(fixture.count_published("mcp/device-a/tools") == 1);
    const SentPublish* tools = fixture.find_published("mcp/device-a/tools");
    MCP_CHECK(tools != nullptr && contains(tools->payload, "toggle"));
}

// Replies are not retained, so they go to the port in any state, as before.
void test_a_reply_is_forwarded_while_disconnected() {
    Fixture fixture;
    fixture.add_toggle();
    MCP_CHECK(fixture.node->start());
    fixture.transport.deliver(message_for(request_json("1", "tools/call", R"("name":"toggle",)")));
    MCP_CHECK(fixture.calls == 1);
    MCP_CHECK(fixture.transport.published.size() == 1);
    MCP_CHECK(fixture.transport.published[0].topic == "mcp/client-1/rpc/response");
}

void test_a_request_reaches_the_tool_and_the_reply_goes_out() {
    Fixture fixture;
    fixture.add_toggle();
    MCP_CHECK(fixture.node->start());
    fixture.manager->on_connected();
    fixture.transport.published.clear();

    fixture.transport.deliver(message_for(request_json("1", "tools/call", R"("name":"toggle",)")));
    MCP_CHECK(fixture.calls == 1);
    MCP_CHECK(fixture.transport.published.size() == 1);
    const SentPublish& reply = fixture.transport.published[0];
    MCP_CHECK(reply.topic == "mcp/client-1/rpc/response");
    MCP_CHECK(reply.correlation_data == std::string("corr-1"));
    MCP_CHECK(!reply.retain);
}

void test_a_redelivery_goes_out_again_without_running() {
    Fixture fixture;
    fixture.add_toggle();
    MCP_CHECK(fixture.node->start());
    fixture.transport.published.clear();
    const auto message = message_for(request_json("1", "tools/call", R"("name":"toggle",)"));
    fixture.transport.deliver(message);
    fixture.transport.deliver(message);
    MCP_CHECK(fixture.calls == 1);
    MCP_CHECK(fixture.transport.published.size() == 2);
    MCP_CHECK(fixture.transport.published[0].payload == fixture.transport.published[1].payload);
}

void test_reconnect_replays_subscriptions_and_documents() {
    Fixture fixture;
    fixture.add_toggle();
    MCP_CHECK(fixture.node->start());
    fixture.manager->on_connected();
    fixture.manager->on_disconnected();
    fixture.transport.subscribed.clear();
    fixture.transport.published.clear();

    fixture.manager->on_connected();
    const auto& subscribed = fixture.transport.subscribed;
    MCP_CHECK(std::find(subscribed.begin(), subscribed.end(), "mcp/device-a/rpc/request") != subscribed.end());
    MCP_CHECK(fixture.count_published("mcp/device-a/presence") == 1);
    MCP_CHECK(fixture.count_published("mcp/device-a/capability") == 1);
    MCP_CHECK(fixture.count_published("mcp/device-a/tools") == 1);
}

void test_route_reports_unmatched_topics() {
    Fixture fixture;
    MCP_CHECK(fixture.node->start());
    auto message = std::make_unique<mcp::transport::MqttMessage>();
    message->topic = mcp::String("somewhere/else");
    MCP_CHECK(!fixture.node->route(*message));
    MCP_CHECK(fixture.node->route(message_for(request_json("1", "tools/list"))));
}

}  // namespace

int main() {
    test_start_subscribes_and_announces();
    test_start_before_connect_sends_everything_once();
    test_no_tools_means_no_tools_document();
    test_adding_a_tool_after_start_republishes();
    test_a_tool_added_while_disconnected_is_announced_on_reconnect();
    test_a_reply_is_forwarded_while_disconnected();
    test_a_request_reaches_the_tool_and_the_reply_goes_out();
    test_a_redelivery_goes_out_again_without_running();
    test_reconnect_replays_subscriptions_and_documents();
    test_route_reports_unmatched_topics();
    return mcp::test::summarize();
}
