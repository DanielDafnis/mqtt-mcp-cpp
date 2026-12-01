// SPDX-License-Identifier: Apache-2.0
// Inbox hands messages and connection changes from Paho's threads to one thread, in order, and bounded. No broker.
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "fake/fake_transport.hpp"
#include "mcp/port/paho.hpp"
#include "mcp/transport/connection_manager.hpp"
#include "test_util.hpp"

using mcp::port::paho::Inbox;
using mcp::test::FakeTransport;
using mcp::transport::ConnectionManager;
using mcp::transport::MqttMessage;

namespace {

MqttMessage message(const std::string& topic) {
    MqttMessage out;
    out.topic = topic;
    return out;
}

std::vector<std::string> drain_topics(Inbox& inbox) {
    std::vector<std::string> topics;
    inbox.drain([&topics](const MqttMessage& received) { topics.emplace_back(received.topic); });
    return topics;
}

void test_messages_arrive_in_order_on_the_draining_thread() {
    FakeTransport transport;
    ConnectionManager manager(transport);
    Inbox inbox(manager);
    const mcp::transport::MessageHandler handler = inbox.handler();

    std::thread sender([&handler] {
        for (int index = 0; index < 100; ++index) {
            handler(message("t/" + std::to_string(index)));
        }
    });
    sender.join();

    const std::thread::id drainer = std::this_thread::get_id();
    std::vector<std::string> topics;
    bool on_drainer = true;
    const size_t handled = inbox.drain([&](const MqttMessage& received) {
        topics.emplace_back(received.topic);
        on_drainer = on_drainer && std::this_thread::get_id() == drainer;
    });
    MCP_CHECK(handled == 100);
    MCP_CHECK(on_drainer);
    MCP_CHECK(topics.size() == 100);
    MCP_CHECK(topics.front() == "t/0");
    MCP_CHECK(topics.back() == "t/99");
    MCP_CHECK(inbox.drain([](const MqttMessage&) {}) == 0);
}

// A reconnect has to reach ConnectionManager on the application's thread, in order with the messages around it.
void test_connection_changes_are_replayed_from_drain() {
    FakeTransport transport;
    ConnectionManager manager(transport);
    Inbox inbox(manager);
    manager.subscribe("a/b");
    MCP_CHECK(transport.subscribed.empty());

    inbox.on_connected();
    MCP_CHECK(transport.subscribed.empty());
    MCP_CHECK(drain_topics(inbox).empty());
    MCP_CHECK(transport.subscribed == std::vector<std::string>{"a/b"});

    inbox.on_disconnected();
    inbox.on_connected();
    drain_topics(inbox);
    MCP_CHECK(transport.subscribed.size() == 2);
}

void test_a_full_inbox_drops_messages_but_never_a_connection_change() {
    FakeTransport transport;
    ConnectionManager manager(transport);
    Inbox inbox(manager, 2);
    const mcp::transport::MessageHandler handler = inbox.handler();
    manager.subscribe("a/b");

    handler(message("t/0"));
    handler(message("t/1"));
    handler(message("t/2"));
    inbox.on_connected();
    MCP_CHECK(inbox.dropped() == 1);
    MCP_CHECK(drain_topics(inbox) == (std::vector<std::string>{"t/0", "t/1"}));
    MCP_CHECK(transport.subscribed.size() == 1);

    // Room again once drained.
    handler(message("t/3"));
    MCP_CHECK(drain_topics(inbox) == std::vector<std::string>{"t/3"});
    MCP_CHECK(inbox.dropped() == 1);
}

void test_wait_returns_early_when_something_is_queued() {
    FakeTransport transport;
    ConnectionManager manager(transport);
    Inbox inbox(manager);
    const mcp::transport::MessageHandler handler = inbox.handler();

    MCP_CHECK(!inbox.wait(std::chrono::milliseconds(10)));

    std::thread sender([&handler] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        handler(message("t/0"));
    });
    const auto started = std::chrono::steady_clock::now();
    MCP_CHECK(inbox.wait(std::chrono::seconds(10)));
    MCP_CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(5));
    sender.join();
    // Still true until drained, so a loop that waits then drains never sleeps on a full inbox.
    MCP_CHECK(inbox.wait(std::chrono::milliseconds(0)));
    MCP_CHECK(drain_topics(inbox).size() == 1);
}

void test_connect_options_reconnect_by_default() {
    mcp::port::paho::ConnectSettings settings;
    MCP_CHECK(settings.automatic_reconnect);
    MCP_CHECK(mcp::port::paho::build_connect_options(settings).get_automatic_reconnect());

    settings.automatic_reconnect = false;
    MCP_CHECK(!mcp::port::paho::build_connect_options(settings).get_automatic_reconnect());
}

}  // namespace

int main() {
    test_messages_arrive_in_order_on_the_draining_thread();
    test_connection_changes_are_replayed_from_drain();
    test_a_full_inbox_drops_messages_but_never_a_connection_change();
    test_wait_returns_early_when_something_is_queued();
    test_connect_options_reconnect_by_default();
    return mcp::test::summarize();
}
