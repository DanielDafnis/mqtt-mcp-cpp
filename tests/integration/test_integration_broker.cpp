// SPDX-License-Identifier: Apache-2.0
// End-to-end behaviour through a real MQTT 5 broker: calls in both correlation modes, retained discovery,
// redelivered requests, timeouts with message expiry, and recovery after the connection drops.
#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "broker.hpp"
#include "test_util.hpp"

using mcp::test::BrokerDevice;
using mcp::test::contains;
using mcp::test::unique_id;
using namespace std::chrono_literals;

namespace {

// Pumps both devices until `done` or the limit; the test thread is the only one that touches either node.
bool pump_both(BrokerDevice& a, BrokerDevice& b, const std::function<bool()>& done,
               std::chrono::milliseconds limit = 5s) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        a.pump(10ms);
        b.pump(10ms);
    }
    return done();
}

void add_echo(BrokerDevice& server, std::atomic<int>* calls = nullptr) {
    MCP_CHECK(server.node.add_tool("echo", "Echoes text.", mcp::schema().required("text", mcp::text()),
                                   [calls](const mcp::ToolArgs& args) {
                                       if (calls != nullptr) {
                                           ++*calls;
                                       }
                                       return args.get_string("text");
                                   }));
}

void test_round_trip_in_both_modes() {
    for (const mcp::CorrelationMode mode : {mcp::CorrelationMode::Mqtt5Properties, mcp::CorrelationMode::TopicPair}) {
        const std::string suffix = mode == mcp::CorrelationMode::TopicPair ? "-tp" : "";
        BrokerDevice server(unique_id("server" + suffix), mode);
        BrokerDevice client(unique_id("client" + suffix), mode);
        add_echo(server);
        MCP_CHECK(server.connect() && server.start());
        MCP_CHECK(client.connect() && client.start());
        std::this_thread::sleep_for(200ms);

        std::optional<std::string> reply;
        MCP_CHECK(client.node.call_tool(server.id, "echo", mcp::args().set("text", "over the broker"), 3s,
                                        [&reply](const mcp::ToolCallResult& result) {
                                            reply = result.ok() ? std::string(result.text()) : "failed";
                                        }));
        MCP_CHECK(pump_both(server, client, [&] { return reply.has_value(); }));
        MCP_CHECK(reply == std::string("over the broker"));
        server.clear_retained();
        client.clear_retained();
    }
}

void test_a_late_peer_discovers_from_retained_documents() {
    BrokerDevice server(unique_id("retained"));
    add_echo(server);
    MCP_CHECK(server.connect() && server.start());
    server.pump_until([] { return false; }, 300ms);

    BrokerDevice watcher(unique_id("watcher"));
    std::vector<std::string> presence;
    std::optional<std::string> tools;
    watcher.node.subscribe_presence(
        [&](const mcp::protocol::PeerPresence& peer) { presence.emplace_back(peer.device_id); });
    watcher.node.subscribe_tools([&](const mcp::String& device, const mcp::json::Value& document) {
        if (std::string(device) == server.id) {
            tools = document.dump();
        }
    });
    MCP_CHECK(watcher.connect() && watcher.start());
    MCP_CHECK(watcher.pump_until([&] { return tools.has_value(); }));
    MCP_CHECK(tools && contains(*tools, "\"echo\""));
    MCP_CHECK(std::find(presence.begin(), presence.end(), server.id) != presence.end());
    server.clear_retained();
    watcher.clear_retained();
}

// A raw client sends one request twice, as a QoS 1 redelivery would: one handler run, two identical replies.
void test_a_redelivered_request_runs_once() {
    BrokerDevice server(unique_id("dedup"));
    std::atomic<int> calls{0};
    add_echo(server, &calls);
    MCP_CHECK(server.connect() && server.start());

    const std::string me = unique_id("raw");
    const std::string reply_topic = "mcp/" + me + "/rpc/response";
    mqtt::async_client raw(mcp::test::broker_uri(), me, mqtt::create_options(MQTTVERSION_5));
    std::mutex mutex;
    std::vector<std::string> replies;
    raw.set_message_callback([&](mqtt::const_message_ptr message) {
        const std::lock_guard<std::mutex> lock(mutex);
        replies.push_back(message->get_payload_str());
    });
    raw.connect(mcp::port::paho::build_connect_options({}))->wait();
    raw.subscribe(reply_topic, 1)->wait();

    const std::string request =
        R"({"jsonrpc":"2.0","id":"same-id","method":"tools/call","params":{"name":"echo","arguments":{"text":"x"},)"
        R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
        R"("io.modelcontextprotocol/clientCapabilities":{}}}})";
    mqtt::properties props;
    props.add(mqtt::property(mqtt::property::RESPONSE_TOPIC, reply_topic));
    props.add(mqtt::property(mqtt::property::CORRELATION_DATA, std::string("c-1")));
    for (int copy = 0; copy < 2; ++copy) {
        raw.publish(mqtt::message::create("mcp/" + server.id + "/rpc/request", request, 1, false, props))->wait();
    }
    const auto count = [&] {
        const std::lock_guard<std::mutex> lock(mutex);
        return replies.size();
    };
    MCP_CHECK(server.pump_until([&] { return count() == 2; }));
    MCP_CHECK(calls == 1);
    {
        const std::lock_guard<std::mutex> lock(mutex);
        MCP_CHECK(replies.size() == 2 && replies[0] == replies[1]);
    }
    raw.disconnect()->wait();
    server.clear_retained();
}

// Nobody serves the target: the call times out locally, and the request carried a message expiry.
void test_a_call_to_an_absent_device_times_out_with_expiry() {
    const std::string absent = unique_id("absent");
    mqtt::async_client spy(mcp::test::broker_uri(), unique_id("spy"), mqtt::create_options(MQTTVERSION_5));
    std::atomic<int> expiry{-1};
    spy.set_message_callback([&expiry](mqtt::const_message_ptr message) {
        const mqtt::properties& props = message->get_properties();
        if (props.contains(mqtt::property::MESSAGE_EXPIRY_INTERVAL)) {
            expiry = static_cast<int>(mqtt::get<uint32_t>(props, mqtt::property::MESSAGE_EXPIRY_INTERVAL));
        }
    });
    spy.connect(mcp::port::paho::build_connect_options({}))->wait();
    spy.subscribe("mcp/" + absent + "/rpc/request", 1)->wait();

    BrokerDevice client(unique_id("caller"));
    MCP_CHECK(client.connect() && client.start());
    std::optional<mcp::LocalFailure> failure;
    const auto started = std::chrono::steady_clock::now();
    MCP_CHECK(client.node.call_tool(absent, "echo", mcp::args().set("text", "x"), 1500ms,
                                    [&failure](const mcp::ToolCallResult& result) { failure = result.failure(); }));
    MCP_CHECK(client.pump_until([&] { return failure.has_value(); }));
    MCP_CHECK(failure == mcp::LocalFailure::Timeout);
    MCP_CHECK(std::chrono::steady_clock::now() - started >= 1500ms);
    MCP_CHECK(expiry == 2);
    spy.disconnect()->wait();
    client.clear_retained();
}

// The connection drops and comes back: ConnectionManager restores subscriptions, and calls work again.
void test_calls_work_again_after_a_reconnect() {
    BrokerDevice server(unique_id("reconnect"));
    BrokerDevice client(unique_id("reconnect-client"));
    add_echo(server);
    MCP_CHECK(server.connect() && server.start());
    MCP_CHECK(client.connect() && client.start());

    // A clean start drops the broker's session, so only the replay can bring the subscriptions back.
    server.client.disconnect()->wait();
    server.inbox.on_disconnected();
    server.client.connect(mcp::port::paho::build_connect_options({}))->wait();
    server.inbox.on_connected();
    server.pump(50ms);
    std::this_thread::sleep_for(200ms);

    std::optional<std::string> reply;
    MCP_CHECK(client.node.call_tool(
        server.id, "echo", mcp::args().set("text", "again"), 3s,
        [&reply](const mcp::ToolCallResult& result) { reply = result.ok() ? std::string(result.text()) : "failed"; }));
    MCP_CHECK(pump_both(server, client, [&] { return reply.has_value(); }));
    MCP_CHECK(reply == std::string("again"));
    server.clear_retained();
    client.clear_retained();
}

}  // namespace

int main() {
    test_round_trip_in_both_modes();
    test_a_late_peer_discovers_from_retained_documents();
    test_a_redelivered_request_runs_once();
    test_a_call_to_an_absent_device_times_out_with_expiry();
    test_calls_work_again_after_a_reconnect();
    return mcp::test::summarize();
}
