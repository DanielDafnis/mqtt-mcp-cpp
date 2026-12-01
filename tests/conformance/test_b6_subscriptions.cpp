// SPDX-License-Identifier: Apache-2.0
// Binding section 6, subscriptions/listen: one reply that says what is granted, and grants only what is delivered.
#include <optional>
#include <string>

#include "conformance.hpp"
#include "mcp/node/subscriptions.hpp"

using mcp::json::Value;
using mcp::test::contains;
using mcp::test::Device;
using mcp::test::request_json;
using mcp::test::SentPublish;

namespace {

constexpr char kAll[] =
    R"("notifications":{"toolsListChanged":true,"resourcesListChanged":true,"promptsListChanged":true,)"
    R"("resourceSubscriptions":["sensor://temp"]},)";

Value result_of(const std::string& reply) {
    const std::optional<Value> result = Value::parse(reply).get("result");
    return result ? *result : Value();
}

Value granted(Device& device, std::string_view id, std::string_view params = kAll) {
    const std::optional<Value> notifications =
        result_of(device.ask_text(id, "subscriptions/listen", params)).get("notifications");
    return notifications ? *notifications : Value();
}

bool flag(const Value& notifications, const char* key) {
    const std::optional<Value> value = notifications.get(key);
    return value && value->is_bool() && value->as_bool();
}

// [B6.1] and [B6.2] One request, one reply, whose subscription id is the request's own id.
void test_b6_1_and_b6_2_one_reply_carrying_the_subscription_id() {
    Device device;
    device.start_connected();
    const std::size_t before = device.transport.published.size();
    const std::optional<SentPublish> reply = device.ask(request_json(R"("listen-7")", "subscriptions/listen", kAll));
    MCP_CONFORM("B6.1", device.transport.published.size() == before + 1);
    MCP_CONFORM("B6.1", reply.has_value() && !contains(reply->payload, "notifications/subscriptions/acknowledged"));
    // A later tick or catalogue publish never sends anything more on the reply topic.
    MCP_CHECK(device.node->add_tool("ping", "Replies.", [] { return "pong"; }));
    MCP_CONFORM("B6.1", device.count_on("mcp/client-1/rpc/response") == 1);

    const Value result = result_of(reply->payload);
    const std::optional<Value> meta = result.get("_meta");
    MCP_CONFORM("B6.2", meta && meta->get("io.modelcontextprotocol/subscriptionId")->as_string() == "listen-7");
    const Value numeric = result_of(device.ask_text("42", "subscriptions/listen", kAll));
    MCP_CONFORM("B6.2", numeric.get("_meta")->get("io.modelcontextprotocol/subscriptionId")->as_integer() == 42);
}

// [B6.3] The reply echoes all four filter fields, false or empty when not granted.
void test_b6_3_all_four_fields_are_echoed() {
    Device device;
    device.start_connected();
    const Value notifications = granted(device, "1", R"("notifications":{},)");
    MCP_CONFORM("B6.3", notifications.is_object() && notifications.size() == 4);
    for (const char* key : {"toolsListChanged", "resourcesListChanged", "promptsListChanged"}) {
        const std::optional<Value> value = notifications.get(key);
        MCP_CONFORM("B6.3", value && value->is_bool() && !value->as_bool());
    }
    MCP_CONFORM("B6.3", notifications.get("resourceSubscriptions")->is_array());
    MCP_CONFORM("B6.3", notifications.get("resourceSubscriptions")->size() == 0);
}

// [B6.4] toolsListChanged needs both the request and a declared tools.listChanged: true.
void test_b6_4_tools_list_changed_needs_the_declaration() {
    Device plain;
    plain.node->server().capabilities().tools = Value::make_object();
    plain.start_connected();
    MCP_CONFORM("B6.4", !flag(granted(plain, "1"), "toolsListChanged"));

    Device declaring;
    MCP_CHECK(declaring.node->add_tool("ping", "Replies.", [] { return "pong"; }));
    declaring.start_connected();
    MCP_CONFORM("B6.4", flag(granted(declaring, "2"), "toolsListChanged"));
    MCP_CONFORM("B6.4",
                !flag(granted(declaring, "3", R"("notifications":{"toolsListChanged":false},)"), "toolsListChanged"));
    // The promise is kept through the retained tools document.
    MCP_CONFORM("B6.4", declaring.count_on("mcp/device-a/tools") == 1);
}

// [B6.5] Nothing for resources or prompts without the capability; resource subscriptions are never granted.
void test_b6_5_no_grant_without_the_capability() {
    Device device;
    device.start_connected();
    const Value notifications = granted(device, "1");
    MCP_CONFORM("B6.5", !flag(notifications, "resourcesListChanged"));
    MCP_CONFORM("B6.5", !flag(notifications, "promptsListChanged"));
    MCP_CONFORM("B6.5", notifications.get("resourceSubscriptions")->size() == 0);
#ifdef MCP_ENABLE_RESOURCES
    Device with_resources;
    mcp::protocol::ResourceRegistry registry;
    MCP_CHECK(with_resources.node->install_resources(registry));
    with_resources.start_connected();
    MCP_CONFORM("B6.5", granted(with_resources, "2").get("resourceSubscriptions")->size() == 0);
    MCP_CONFORM("B6.5", !with_resources.node->server().capabilities().resources->get("subscribe")->as_bool());
#endif
}

// [B6.6] A resource update is a notification on mcp/<device>/res/<id>, carrying the URI and no subscription id.
void test_b6_6_resource_update_shape() {
    mcp::Payload buffer;
    const std::optional<mcp::transport::MqttPublish> update =
        mcp::node::resource_update_notification("device-a", "temp", "sensor://temp", buffer);
    MCP_CONFORM("B6.6", update.has_value() && update->topic == "mcp/device-a/res/temp");
    const mcp::jsonrpc::ParsedMessage parsed = mcp::jsonrpc::parse(update->payload);
    MCP_CONFORM("B6.6", parsed.kind() == mcp::jsonrpc::MessageKind::Notification);
    MCP_CONFORM("B6.6", parsed.notification()->method == "notifications/resources/updated");
    MCP_CONFORM("B6.6", parsed.notification()->params->get("uri")->as_string() == "sensor://temp");
    MCP_CONFORM("B6.6", !contains(update->payload, "subscriptionId"));
    MCP_CONFORM("B6.6", !update->retain && update->qos == 1);
}

// [B6.7] No capability gates the method itself: asking for everything still succeeds.
void test_b6_7_the_method_always_succeeds() {
    Device device;
    device.start_connected();
    const std::string reply = device.ask_text("1", "subscriptions/listen", kAll);
    MCP_CONFORM("B6.7", contains(reply, "\"result\"") && !contains(reply, "\"error\""));
}

// [B6.8] Resource and prompt list changes follow the same rule as tools, and come with their documents.
void test_b6_8_resource_and_prompt_list_changes() {
    Device bare;
    bare.node->server().capabilities().resources = Value::make_object();
    bare.node->server().capabilities().prompts = Value::make_object();
    bare.start_connected();
    const Value none = granted(bare, "1");
    MCP_CONFORM("B6.8", !flag(none, "resourcesListChanged") && !flag(none, "promptsListChanged"));
#if defined(MCP_ENABLE_RESOURCES) && defined(MCP_ENABLE_PROMPTS)
    Device device;
    mcp::protocol::ResourceRegistry resources;
    mcp::protocol::PromptRegistry prompts;
    MCP_CHECK(device.node->install_resources(resources));
    MCP_CHECK(device.node->install_prompts(prompts));
    device.start_connected();
    const Value both = granted(device, "2");
    MCP_CONFORM("B6.8", flag(both, "resourcesListChanged") && flag(both, "promptsListChanged"));
    MCP_CONFORM("B6.8", device.count_on("mcp/device-a/resources") == 1);
    MCP_CONFORM("B6.8", device.count_on("mcp/device-a/prompts") == 1);
    const Value unasked = granted(device, "3", R"("notifications":{"toolsListChanged":true},)");
    MCP_CONFORM("B6.8", !flag(unasked, "resourcesListChanged") && !flag(unasked, "promptsListChanged"));
#endif
}

}  // namespace

int main() {
    test_b6_1_and_b6_2_one_reply_carrying_the_subscription_id();
    test_b6_3_all_four_fields_are_echoed();
    test_b6_4_tools_list_changed_needs_the_declaration();
    test_b6_5_no_grant_without_the_capability();
    test_b6_6_resource_update_shape();
    test_b6_7_the_method_always_succeeds();
    test_b6_8_resource_and_prompt_list_changes();
    return mcp::test::summarize();
}
