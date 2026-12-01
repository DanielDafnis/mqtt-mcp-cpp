// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
#include <memory>
#include <string>

#include "fake/fake_transport.hpp"
#include "mcp/transport/connection_manager.hpp"
#include "test_util.hpp"

using mcp::test::FakeTransport;
using mcp::transport::ConnectionManager;
using mcp::transport::ConnectionState;
using mcp::transport::MqttMessage;
using mcp::transport::MqttPublish;

namespace {

MqttPublish retained(const char* topic, std::string_view payload) {
    MqttPublish publish;
    publish.topic = mcp::String(topic);
    publish.payload = payload;
    publish.retain = true;
    return publish;
}

void test_state_follows_the_application() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    MCP_CHECK(manager->state() == ConnectionState::kDisconnected);
    manager->on_connected();
    MCP_CHECK(manager->state() == ConnectionState::kReady);
    manager->on_disconnected();
    MCP_CHECK(manager->state() == ConnectionState::kDisconnected);
}

void test_messages_reach_the_handler() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    int delivered = 0;
    manager->set_message_handler([&delivered](const MqttMessage&) { ++delivered; });
    MCP_CHECK(inner.has_handler());
    auto message = std::make_unique<MqttMessage>();
    inner.deliver(*message);
    MCP_CHECK(delivered == 1);
}

void test_subscriptions_are_replayed() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    manager->subscribe("a/b");
    manager->subscribe("c/d");
    manager->subscribe("a/b");
    MCP_CHECK(manager->tracked_filters().size() == 2);
    manager->unsubscribe("c/d");
    MCP_CHECK(manager->tracked_filters().size() == 1);

    inner.subscribed.clear();
    manager->on_connected();
    MCP_CHECK(inner.subscribed.size() == 1);
    MCP_CHECK(inner.subscribed[0] == "a/b");

    manager->on_disconnected();
    inner.subscribed.clear();
    manager->on_connected();
    MCP_CHECK(inner.subscribed.size() == 1);
}

void test_filter_limit_counts_rejections() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner, 2);
    MCP_CHECK(manager->max_filters() == 2);
    manager->subscribe("a");
    manager->subscribe("b");
    manager->subscribe("c");
    MCP_CHECK(manager->tracked_filters().size() == 2);
    MCP_CHECK(manager->rejected_subscribe_count() == 1);
}

void test_retained_publishes_are_replayed_and_ordinary_ones_are_not() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    manager->on_connected();
    manager->publish(retained("doc/1", "one"));
    MqttPublish ordinary;
    ordinary.topic = mcp::String("reply/1");
    ordinary.payload = "reply";
    manager->publish(ordinary);
    MCP_CHECK(inner.published.size() == 2);
    MCP_CHECK(manager->connect_publish_count() == 1);

    manager->on_disconnected();

    inner.published.clear();
    manager->on_connected();
    MCP_CHECK(inner.published.size() == 1);
    MCP_CHECK(inner.published[0].topic == "doc/1");
    MCP_CHECK(inner.published[0].payload == "one");
    MCP_CHECK(inner.published[0].retain);
}

void test_a_new_retained_value_replaces_the_old_one() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    manager->publish(retained("doc/1", "old"));
    manager->publish(retained("doc/1", "new"));
    MCP_CHECK(manager->connect_publish_count() == 1);
    inner.published.clear();
    manager->on_connected();
    MCP_CHECK(inner.published.size() == 1);
    MCP_CHECK(inner.published[0].payload == "new");
}

void test_every_field_survives_the_store() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    MqttPublish publish = retained("doc/1", "body");
    publish.qos = 1;
    publish.response_topic = mcp::String("reply/here");
    publish.correlation_data = mcp::String("corr");
    publish.message_expiry_interval = std::chrono::seconds(90);
    publish.user_properties.add("k", "v");
    MCP_CHECK(manager->add_connect_publish(publish));

    const std::optional<MqttPublish> stored = manager->connect_publish(0);
    MCP_CHECK(stored.has_value());
    MCP_CHECK(std::string_view(stored->topic) == "doc/1");
    MCP_CHECK(stored->payload == "body");
    MCP_CHECK(stored->qos == 1);
    MCP_CHECK(stored->retain);
    MCP_CHECK(std::string_view(*stored->response_topic) == "reply/here");
    MCP_CHECK(std::string_view(*stored->correlation_data) == "corr");
    MCP_CHECK(stored->message_expiry_interval == std::chrono::seconds(90));
    MCP_CHECK(stored->user_properties.size() == 1);
    MCP_CHECK(stored->user_properties[0].key == "k");
    MCP_CHECK(stored->user_properties[0].value == "v");
    MCP_CHECK(!manager->connect_publish(1).has_value());
}

void test_store_overflow_is_counted_and_still_sent() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    const std::string large(MCP_CONNECT_PUBLISH_BYTES, 'x');
    MCP_CHECK(manager->publish(retained("doc/large", large)));
    MCP_CHECK(manager->rejected_connect_publish_count() == 1);
    MCP_CHECK(manager->connect_publish_count() == 0);
    MCP_CHECK(inner.published.size() == 1);
}

void test_publish_reports_the_transport_result() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    MqttPublish ordinary;
    ordinary.topic = mcp::String("t");
    ordinary.payload = "p";
    MCP_CHECK(manager->publish(ordinary));
    inner.publish_result = false;
    MCP_CHECK(!manager->publish(ordinary));
}

void test_nothing_tracked_is_sent_before_the_first_connect() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    manager->subscribe("a/b");
    MCP_CHECK(manager->publish(retained("doc/1", "one")));
    MCP_CHECK(inner.subscribed.empty());
    MCP_CHECK(inner.published.empty());

    manager->on_connected();
    MCP_CHECK(inner.subscribed.size() == 1);
    MCP_CHECK(inner.subscribed[0] == "a/b");
    MCP_CHECK(inner.published.size() == 1);
    MCP_CHECK(inner.published[0].topic == "doc/1");
}

void test_tracked_items_go_out_at_once_while_ready() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    manager->on_connected();
    manager->subscribe("a/b");
    MCP_CHECK(manager->publish(retained("doc/1", "one")));
    MCP_CHECK(inner.subscribed.size() == 1);
    MCP_CHECK(inner.published.size() == 1);
    MCP_CHECK(manager->tracked_filters().size() == 1);
    MCP_CHECK(manager->connect_publish_count() == 1);
}

void test_changes_while_disconnected_are_sent_once_on_reconnect() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    manager->on_connected();
    manager->publish(retained("doc/1", "old"));
    manager->on_disconnected();
    inner.published.clear();

    manager->publish(retained("doc/1", "new"));
    manager->subscribe("late/filter");
    MCP_CHECK(inner.published.empty());
    MCP_CHECK(inner.subscribed.empty());

    manager->on_connected();
    MCP_CHECK(inner.published.size() == 1);
    MCP_CHECK(inner.published[0].payload == "new");
    MCP_CHECK(inner.subscribed.size() == 1);
}

void test_a_filter_past_the_limit_is_sent_at_once_in_any_state() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner, 1);
    manager->subscribe("tracked");
    manager->subscribe("untracked");
    MCP_CHECK(manager->rejected_subscribe_count() == 1);
    MCP_CHECK(inner.subscribed.size() == 1);
    MCP_CHECK(inner.subscribed[0] == "untracked");

    inner.subscribed.clear();
    manager->on_connected();
    MCP_CHECK(inner.subscribed.size() == 1);
    MCP_CHECK(inner.subscribed[0] == "tracked");
}

void test_a_repeated_subscribe_is_not_sent_before_connect() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    manager->subscribe("a/b");
    manager->subscribe("a/b");
    MCP_CHECK(inner.subscribed.empty());
    manager->on_connected();
    MCP_CHECK(inner.subscribed.size() == 1);
}

void test_unsubscribe_is_forwarded_while_disconnected() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    manager->subscribe("a/b");
    manager->unsubscribe("a/b");
    MCP_CHECK(inner.unsubscribed.size() == 1);
    MCP_CHECK(manager->tracked_filters().empty());
    manager->on_connected();
    MCP_CHECK(inner.subscribed.empty());
}

void test_a_held_retained_publish_ignores_the_port_result() {
    FakeTransport inner;
    inner.publish_result = false;
    auto manager = std::make_unique<ConnectionManager>(inner);
    MCP_CHECK(manager->publish(retained("doc/1", "one")));
    manager->on_connected();
    MCP_CHECK(!manager->publish(retained("doc/1", "two")));
}

void test_an_ordinary_publish_is_forwarded_while_disconnected() {
    FakeTransport inner;
    auto manager = std::make_unique<ConnectionManager>(inner);
    MqttPublish ordinary;
    ordinary.topic = mcp::String("reply/1");
    ordinary.payload = "reply";
    MCP_CHECK(manager->publish(ordinary));
    MCP_CHECK(inner.published.size() == 1);
    manager->on_connected();
    MCP_CHECK(inner.published.size() == 1);
}

}  // namespace

int main() {
    test_state_follows_the_application();
    test_messages_reach_the_handler();
    test_subscriptions_are_replayed();
    test_filter_limit_counts_rejections();
    test_retained_publishes_are_replayed_and_ordinary_ones_are_not();
    test_a_new_retained_value_replaces_the_old_one();
    test_every_field_survives_the_store();
    test_store_overflow_is_counted_and_still_sent();
    test_publish_reports_the_transport_result();
    test_nothing_tracked_is_sent_before_the_first_connect();
    test_tracked_items_go_out_at_once_while_ready();
    test_changes_while_disconnected_are_sent_once_on_reconnect();
    test_a_filter_past_the_limit_is_sent_at_once_in_any_state();
    test_a_repeated_subscribe_is_not_sent_before_connect();
    test_unsubscribe_is_forwarded_while_disconnected();
    test_a_held_retained_publish_ignores_the_port_result();
    test_an_ordinary_publish_is_forwarded_while_disconnected();
    return mcp::test::summarize();
}
