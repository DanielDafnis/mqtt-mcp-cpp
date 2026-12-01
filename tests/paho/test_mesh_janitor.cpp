// SPDX-License-Identifier: Apache-2.0
// The janitor's decisions, which are binding item B5.20: which retained documents may be cleared, and when.

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "../../examples/mesh_janitor/janitor.hpp"
#include "test_util.hpp"

namespace {

using mesh_janitor::Janitor;
using std::chrono::hours;
using std::chrono::minutes;
using std::chrono::seconds;

const Janitor::TimePoint kStart{};

mcp::transport::MqttMessage message(const char* topic, const char* payload) {
    mcp::transport::MqttMessage out;
    out.topic = topic;
    out.payload.assign(std::string_view(payload));
    out.retain = true;
    return out;
}

bool contains(const std::vector<std::string>& topics, const char* topic) {
    return std::find(topics.begin(), topics.end(), topic) != topics.end();
}

// An online device's documents are never cleared, however long it has been running.
void test_online_device_is_left_alone() {
    Janitor janitor{hours(1)};
    janitor.on_message(message("mcp/lamp/presence", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/tools", "{}"), kStart);
    MCP_CONFORM("B5.20", janitor.sweep(kStart + hours(100)).empty());
    MCP_CONFORM("B5.20", janitor.shutdown(kStart + hours(100)).empty());
}

// Once presence is cleared, the documents go after the grace period and not before.
void test_offline_device_is_cleared_after_the_grace_period() {
    Janitor janitor{hours(1)};
    janitor.on_message(message("mcp/lamp/presence", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/capability", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/tools", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/presence", ""), kStart + minutes(10));

    MCP_CONFORM("B5.20", janitor.sweep(kStart + minutes(69)).empty());
    const std::vector<std::string> cleared = janitor.sweep(kStart + minutes(70));
    MCP_CONFORM("B5.20", cleared.size() == 2);
    MCP_CONFORM("B5.20", contains(cleared, "mcp/lamp/capability") && contains(cleared, "mcp/lamp/tools"));
    MCP_CHECK(janitor.tracked() == 0);
    MCP_CHECK(janitor.sweep(kStart + hours(5)).empty());
}

// A device that comes back within the grace period keeps its documents.
void test_reconnect_cancels_the_clear() {
    Janitor janitor{hours(1)};
    janitor.on_message(message("mcp/lamp/presence", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/tools", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/presence", ""), kStart + minutes(1));
    janitor.on_message(message("mcp/lamp/presence", "{}"), kStart + minutes(30));
    MCP_CONFORM("B5.20", janitor.sweep(kStart + hours(10)).empty());
}

// At start-up the broker may replay a document before its presence; the document alone is not proof of absence.
void test_document_seen_before_presence() {
    Janitor janitor{hours(1)};
    janitor.on_message(message("mcp/lamp/tools", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/presence", "{}"), kStart + seconds(1));
    MCP_CHECK(janitor.sweep(kStart + hours(2)).empty());

    // With no presence at all, the device counts as offline since the janitor first saw its document.
    janitor.on_message(message("mcp/ghost/prompts", "{}"), kStart);
    janitor.on_message(message("mcp/ghost/resources", "{}"), kStart);
    const std::vector<std::string> cleared = janitor.sweep(kStart + hours(1));
    MCP_CHECK(cleared.size() == 2);
    MCP_CHECK(contains(cleared, "mcp/ghost/prompts") && contains(cleared, "mcp/ghost/resources"));
}

// A clean shutdown clears every offline device, but not one whose presence may still be on its way.
void test_shutdown_clears_offline_devices() {
    Janitor janitor{hours(24)};
    janitor.on_message(message("mcp/lamp/presence", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/tools", "{}"), kStart);
    janitor.on_message(message("mcp/old/tools", "{}"), kStart);
    janitor.on_message(message("mcp/new/tools", "{}"), kStart + seconds(55));

    const std::vector<std::string> cleared = janitor.shutdown(kStart + seconds(60));
    MCP_CONFORM("B5.20", cleared.size() == 1 && contains(cleared, "mcp/old/tools"));
}

// The janitor's own clears come back as empty messages, and other topics pass through; neither creates state.
void test_ignores_what_it_does_not_track() {
    Janitor janitor{hours(1)};
    janitor.on_message(message("mcp/lamp/tools", ""), kStart);
    janitor.on_message(message("mcp/lamp/presence", ""), kStart);
    janitor.on_message(message("mcp/lamp/rpc/request", "{}"), kStart);
    janitor.on_message(message("mcp/bad id/tools", "{}"), kStart);
    janitor.on_message(message("other/topic", "{}"), kStart);
    MCP_CHECK(janitor.tracked() == 0);

    // A device that cleared its own document has nothing left to remove.
    janitor.on_message(message("mcp/lamp/tools", "{}"), kStart);
    janitor.on_message(message("mcp/lamp/tools", ""), kStart + seconds(1));
    MCP_CHECK(janitor.tracked() == 0);
}

}  // namespace

int main() {
    test_online_device_is_left_alone();
    test_offline_device_is_cleared_after_the_grace_period();
    test_reconnect_cancels_the_clear();
    test_document_seen_before_presence();
    test_shutdown_clears_offline_devices();
    test_ignores_what_it_does_not_track();
    return mcp::test::summarize();
}
