// SPDX-License-Identifier: Apache-2.0
// The retained resources and prompts documents, and the subscriptions/listen grants they make possible.
#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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

constexpr char kResourcesTopic[] = "mcp/device-a/resources";
constexpr char kPromptsTopic[] = "mcp/device-a/prompts";
constexpr char kAllListChanges[] =
    R"("notifications":{"toolsListChanged":true,"resourcesListChanged":true,"promptsListChanged":true,)"
    R"("resourceSubscriptions":["sensor://temp"]},)";

struct Fixture {
    FakeClock clock;
    FakeTransport transport;
    std::unique_ptr<mcp::ConnectionManager> manager;
    std::unique_ptr<mcp::McpNode> node;

    Fixture() {
        manager = std::make_unique<mcp::ConnectionManager>(transport);
        mcp::Implementation info;
        info.name = "test-node";
        info.version = "1.0";
        node = std::make_unique<mcp::McpNode>(mcp::test::kServerId, mcp::CorrelationMode::Mqtt5Properties, *manager,
                                              clock, info);
    }

    void start_connected() {
        MCP_CHECK(node->start());
        manager->on_connected();
    }

    size_t count_published(std::string_view topic) const {
        return static_cast<size_t>(std::count_if(transport.published.begin(), transport.published.end(),
                                                 [topic](const SentPublish& sent) { return sent.topic == topic; }));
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

    // Sends a request through the node and returns the reply's text.
    std::string ask(std::string_view id, std::string_view method, std::string_view params = "") {
        transport.published.clear();
        transport.deliver(message_for(request_json(id, method, params)));
        return transport.published.empty() ? std::string() : transport.published.back().payload;
    }

    Value granted(std::string_view id) {
        return *Value::parse(ask(id, "subscriptions/listen", kAllListChanges)).get("result")->get("notifications");
    }
};

bool flag(const Value& notifications, const char* key) {
    std::optional<Value> value = notifications.get(key);
    return value && value->is_bool() && value->as_bool();
}

// An incoming document as the broker delivers it.
mcp::transport::MqttMessage document_message(std::string_view topic, std::string_view payload) {
    mcp::transport::MqttMessage message;
    message.topic = mcp::String(topic);
    message.payload.assign(payload);
    return message;
}

void test_nothing_installed_grants_no_catalogue() {
    Fixture fixture;
    fixture.start_connected();
    const Value notifications = fixture.granted("1");
    MCP_CHECK(!flag(notifications, "toolsListChanged"));
    MCP_CHECK(!flag(notifications, "resourcesListChanged"));
    MCP_CHECK(!flag(notifications, "promptsListChanged"));
    MCP_CHECK(notifications.get("resourceSubscriptions")->size() == 0);
    MCP_CHECK(fixture.find_published(kResourcesTopic) == nullptr);
    MCP_CHECK(fixture.find_published(kPromptsTopic) == nullptr);
}

// Each grant depends on the server declaring listChanged for that catalogue, not on the capability alone.
void test_a_capability_without_list_changed_is_not_granted() {
    Fixture fixture;
    Value bare = Value::make_object();
    fixture.node->server().capabilities().resources = bare;
    fixture.node->server().capabilities().prompts = bare;
    Value declined = Value::make_object();
    declined.set("listChanged", Value(false));
    fixture.node->server().capabilities().tools = declined;
    fixture.start_connected();
    const Value notifications = fixture.granted("1");
    MCP_CHECK(!flag(notifications, "toolsListChanged"));
    MCP_CHECK(!flag(notifications, "resourcesListChanged"));
    MCP_CHECK(!flag(notifications, "promptsListChanged"));
}

void test_document_routing_ignores_other_devices_topics() {
    Fixture fixture;
    fixture.start_connected();
    std::vector<std::string> resources_from;
    std::vector<std::string> prompts_from;
    fixture.node->subscribe_resources(
        [&](const mcp::String& device, const Value&) { resources_from.emplace_back(std::string_view(device)); });
    fixture.node->subscribe_prompts(
        [&](const mcp::String& device, const Value&) { prompts_from.emplace_back(std::string_view(device)); });

    const auto& subscribed = fixture.transport.subscribed;
    MCP_CHECK(std::find(subscribed.begin(), subscribed.end(), "mcp/+/resources") != subscribed.end());
    MCP_CHECK(std::find(subscribed.begin(), subscribed.end(), "mcp/+/prompts") != subscribed.end());

    MCP_CHECK(fixture.node->route(document_message("mcp/peer-1/resources", R"({"resources":[]})")));
    MCP_CHECK(fixture.node->route(document_message("mcp/peer-2/prompts", R"({"prompts":[]})")));
    // Empty (cleared) and non-object payloads are routed but not reported.
    MCP_CHECK(fixture.node->route(document_message("mcp/peer-3/resources", "")));
    MCP_CHECK(fixture.node->route(document_message("mcp/peer-3/prompts", "[1,2]")));
    // A resource-update topic is not a resources document.
    MCP_CHECK(!fixture.node->route(document_message("mcp/peer-1/res/temp", R"({"resources":[]})")));

    MCP_CHECK(resources_from == std::vector<std::string>{"peer-1"});
    MCP_CHECK(prompts_from == std::vector<std::string>{"peer-2"});
}

#ifdef MCP_ENABLE_RESOURCES

mcp::protocol::ResourceHandler reading(std::string text) {
    return [text](const mcp::RequestContext&, std::string_view uri) {
        return mcp::protocol::ResourceResult::text(uri, text);
    };
}

void add_resource(mcp::protocol::ResourceRegistry& registry, const char* uri, const char* name) {
    mcp::protocol::Resource resource;
    resource.uri = uri;
    resource.name = name;
    MCP_CHECK(registry.register_resource(std::move(resource), reading("21.5")));
}

void test_resources_document_is_published_on_connect() {
    Fixture fixture;
    mcp::protocol::ResourceRegistry registry;
    add_resource(registry, "sensor://temp", "temperature");
    MCP_CHECK(fixture.node->install_resources(registry));
    MCP_CHECK(fixture.node->start());
    MCP_CHECK(fixture.transport.published.empty());

    fixture.manager->on_connected();
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 1);
    const SentPublish* document = fixture.find_published(kResourcesTopic);
    MCP_CHECK(document != nullptr && document->retain);
    MCP_CHECK(document != nullptr && contains(document->payload, "sensor://temp"));
}

// The retained document is the bare result a live resources/list returns, byte for byte.
void test_resources_document_matches_the_live_result() {
    Fixture fixture;
    mcp::protocol::ResourceRegistry registry;
    add_resource(registry, "sensor://temp", "temperature");
    MCP_CHECK(fixture.node->install_resources(registry));
    fixture.start_connected();
    const std::string retained = fixture.find_published(kResourcesTopic)->payload;
    MCP_CHECK(Value::parse(retained).get("resources")->size() == 1);
    MCP_CHECK(!contains(retained, "\"jsonrpc\""));

    const std::string reply = fixture.ask("7", "resources/list");
    MCP_CHECK(contains(reply, "\"result\":" + retained));
}

void test_resources_installed_after_start_are_published() {
    Fixture fixture;
    fixture.start_connected();
    MCP_CHECK(fixture.find_published(kResourcesTopic) == nullptr);

    mcp::protocol::ResourceRegistry registry;
    add_resource(registry, "sensor://temp", "temperature");
    MCP_CHECK(fixture.node->install_resources(registry));
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 1);
    // The capability document is republished too, now declaring resources.listChanged.
    const SentPublish* capability = fixture.find_published("mcp/device-a/capability");
    MCP_CHECK(capability != nullptr);
    const Value resources = *Value::parse(capability->payload).get("capabilities")->get("resources");
    MCP_CHECK(resources.get("listChanged")->as_bool());
    MCP_CHECK(!resources.get("subscribe")->as_bool());
}

void test_publish_capabilities_carries_a_changed_registry() {
    Fixture fixture;
    mcp::protocol::ResourceRegistry registry;
    add_resource(registry, "sensor://temp", "temperature");
    MCP_CHECK(fixture.node->install_resources(registry));
    fixture.start_connected();

    add_resource(registry, "sensor://humidity", "humidity");
    MCP_CHECK(fixture.node->publish_capabilities());
    const SentPublish* document = fixture.find_published(kResourcesTopic);
    MCP_CHECK(document != nullptr && contains(document->payload, "sensor://humidity"));
    MCP_CHECK(Value::parse(document->payload).get("resources")->size() == 2);

    // The latest document is the one replayed after a reconnect.
    fixture.manager->on_disconnected();
    fixture.transport.published.clear();
    fixture.manager->on_connected();
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 1);
    MCP_CHECK(contains(fixture.find_published(kResourcesTopic)->payload, "sensor://humidity"));
}

void test_resources_list_changed_is_granted() {
    Fixture fixture;
    mcp::protocol::ResourceRegistry registry;
    MCP_CHECK(fixture.node->install_resources(registry));
    fixture.start_connected();
    const Value notifications = fixture.granted("1");
    MCP_CHECK(flag(notifications, "resourcesListChanged"));
    MCP_CHECK(!flag(notifications, "promptsListChanged"));
    MCP_CHECK(!flag(notifications, "toolsListChanged"));
    // Per-resource updates have no delivery, so a subscription is never granted.
    MCP_CHECK(notifications.get("resourceSubscriptions")->size() == 0);
}

// An installed registry with nothing in it still declares the capability, so its empty list is published.
void test_an_empty_resource_registry_publishes_an_empty_list() {
    Fixture fixture;
    mcp::protocol::ResourceRegistry registry;
    MCP_CHECK(fixture.node->install_resources(registry));
    fixture.start_connected();
    const SentPublish* document = fixture.find_published(kResourcesTopic);
    MCP_CHECK(document != nullptr);
    MCP_CHECK(document != nullptr && Value::parse(document->payload).get("resources")->size() == 0);
}

#endif  // MCP_ENABLE_RESOURCES

#ifdef MCP_ENABLE_PROMPTS

void add_prompt(mcp::protocol::PromptRegistry& registry, const char* name) {
    mcp::protocol::Prompt prompt;
    prompt.name = name;
    MCP_CHECK(registry.register_prompt(std::move(prompt), [](const mcp::RequestContext&, const Value&) {
        return mcp::protocol::PromptResult::single(mcp::protocol::Role::User, "Report the temperature.");
    }));
}

void test_prompts_document_is_published_and_matches_the_live_result() {
    Fixture fixture;
    mcp::protocol::PromptRegistry registry;
    add_prompt(registry, "status_report");
    MCP_CHECK(fixture.node->install_prompts(registry));
    fixture.start_connected();

    MCP_CHECK(fixture.count_published(kPromptsTopic) == 1);
    const SentPublish* document = fixture.find_published(kPromptsTopic);
    MCP_CHECK(document != nullptr && document->retain);
    const std::string retained = document->payload;
    MCP_CHECK(contains(retained, "status_report"));

    const std::string reply = fixture.ask("8", "prompts/list");
    MCP_CHECK(contains(reply, "\"result\":" + retained));
}

void test_prompts_installed_after_start_are_published_and_granted() {
    Fixture fixture;
    fixture.start_connected();
    MCP_CHECK(!flag(fixture.granted("1"), "promptsListChanged"));

    mcp::protocol::PromptRegistry registry;
    add_prompt(registry, "status_report");
    MCP_CHECK(fixture.node->install_prompts(registry));
    MCP_CHECK(fixture.count_published(kPromptsTopic) == 1);

    const Value notifications = fixture.granted("2");
    MCP_CHECK(flag(notifications, "promptsListChanged"));
    MCP_CHECK(!flag(notifications, "resourcesListChanged"));
}

void test_a_changed_prompt_registry_is_republished() {
    Fixture fixture;
    mcp::protocol::PromptRegistry registry;
    add_prompt(registry, "status_report");
    MCP_CHECK(fixture.node->install_prompts(registry));
    fixture.start_connected();

    add_prompt(registry, "diagnose");
    MCP_CHECK(fixture.node->publish_capabilities());
    MCP_CHECK(fixture.count_published(kPromptsTopic) == 2);
    MCP_CHECK(contains(fixture.find_published(kPromptsTopic)->payload, "diagnose"));
}

#endif  // MCP_ENABLE_PROMPTS

#if defined(MCP_ENABLE_RESOURCES) && defined(MCP_ENABLE_PROMPTS)
void test_every_catalogue_is_granted_and_replayed_together() {
    Fixture fixture;
    MCP_CHECK(fixture.node->add_tool("toggle", "Toggles.", [] { return "ok"; }));
    mcp::protocol::ResourceRegistry resources;
    add_resource(resources, "sensor://temp", "temperature");
    mcp::protocol::PromptRegistry prompts;
    add_prompt(prompts, "status_report");
    MCP_CHECK(fixture.node->install_resources(resources));
    MCP_CHECK(fixture.node->install_prompts(prompts));
    fixture.start_connected();

    const Value notifications = fixture.granted("1");
    MCP_CHECK(flag(notifications, "toolsListChanged"));
    MCP_CHECK(flag(notifications, "resourcesListChanged"));
    MCP_CHECK(flag(notifications, "promptsListChanged"));

    fixture.manager->on_disconnected();
    fixture.transport.published.clear();
    fixture.manager->on_connected();
    MCP_CHECK(fixture.count_published("mcp/device-a/presence") == 1);
    MCP_CHECK(fixture.count_published("mcp/device-a/capability") == 1);
    MCP_CHECK(fixture.count_published("mcp/device-a/tools") == 1);
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 1);
    MCP_CHECK(fixture.count_published(kPromptsTopic) == 1);
    MCP_CHECK(fixture.transport.published.size() == 5);
}
#endif

}  // namespace

int main() {
    test_nothing_installed_grants_no_catalogue();
    test_a_capability_without_list_changed_is_not_granted();
    test_document_routing_ignores_other_devices_topics();
#ifdef MCP_ENABLE_RESOURCES
    test_resources_document_is_published_on_connect();
    test_resources_document_matches_the_live_result();
    test_resources_installed_after_start_are_published();
    test_publish_capabilities_carries_a_changed_registry();
    test_resources_list_changed_is_granted();
    test_an_empty_resource_registry_publishes_an_empty_list();
#endif
#ifdef MCP_ENABLE_PROMPTS
    test_prompts_document_is_published_and_matches_the_live_result();
    test_prompts_installed_after_start_are_published_and_granted();
    test_a_changed_prompt_registry_is_republished();
#endif
#if defined(MCP_ENABLE_RESOURCES) && defined(MCP_ENABLE_PROMPTS)
    test_every_catalogue_is_granted_and_replayed_together();
#endif
    return mcp::test::summarize();
}
