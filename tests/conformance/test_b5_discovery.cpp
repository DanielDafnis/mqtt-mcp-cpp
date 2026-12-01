// SPDX-License-Identifier: Apache-2.0
// Binding section 5, discovery and presence: the retained documents, their shape, and when they are published.
#include <optional>
#include <string>

#include "conformance.hpp"

using mcp::json::Value;
using mcp::test::as_delivered;
using mcp::test::contains;
using mcp::test::Device;
using mcp::test::SentPublish;

namespace {

constexpr char kPresence[] = "mcp/device-a/presence";
constexpr char kCapability[] = "mcp/device-a/capability";
constexpr char kTools[] = "mcp/device-a/tools";

// [B5.1] The presence document has exactly the five fields, and a reader accepts another protocol version.
void test_b5_1_presence_document_shape() {
    Device device;
    device.start_connected();
    const Value document = Value::parse(device.last_on(kPresence)->payload);
    MCP_CONFORM("B5.1", document.is_object() && document.size() == 5);
    MCP_CONFORM("B5.1", document.get("deviceId")->as_string() == "device-a");
    MCP_CONFORM("B5.1", document.get("componentType")->as_string() == "server");
    MCP_CONFORM("B5.1", document.get("implementation")->get("name")->as_string() == "device-a");
    MCP_CONFORM("B5.1", document.get("implementation")->get("version")->as_string() == "1.0");
    MCP_CONFORM("B5.1", document.get("protocolVersion")->as_string() == "2026-07-28");
    MCP_CONFORM("B5.1", document.get("capabilityTopic")->as_string() == kCapability);

    const char* other_version =
        R"({"deviceId":"peer","componentType":"client","implementation":{"name":"p","version":"2"},)"
        R"("protocolVersion":"2099-01-01","capabilityTopic":"mcp/peer/capability"})";
    const auto parsed = mcp::protocol::parse_presence_document(Value::parse(other_version));
    MCP_CONFORM("B5.1", parsed.has_value() && parsed->protocol_version == "2099-01-01");
    MCP_CONFORM("B5.1", parsed.has_value() && parsed->component_type == mcp::protocol::ComponentType::Client);

    const char* bad_role =
        R"({"deviceId":"peer","componentType":"gateway","implementation":{"name":"p","version":"2"},)"
        R"("protocolVersion":"2026-07-28","capabilityTopic":"mcp/peer/capability"})";
    MCP_CONFORM("B5.1", !mcp::protocol::parse_presence_document(Value::parse(bad_role)).has_value());
}

// [B5.2] Presence is retained, QoS 1, on the presence topic, with the role as a user property.
void test_b5_2_presence_publish() {
    Device device;
    device.start_connected();
    const SentPublish* presence = device.last_on(kPresence);
    MCP_CONFORM("B5.2", presence != nullptr && presence->retain && presence->qos == 1);
    MCP_CONFORM("B5.2", presence->user_properties.size() == 1);
    MCP_CONFORM("B5.2", presence->user_properties.front().first == "mcp-component-type");
    MCP_CONFORM("B5.2", presence->user_properties.front().second ==
                            Value::parse(presence->payload).get("componentType")->as_string());
}

// [B5.3] A subscriber to every presence topic also sees its own document, and that is not a fault.
void test_b5_3_a_node_observes_its_own_presence() {
    Device device;
    std::string seen;
    device.node->subscribe_presence(
        [&seen](const mcp::protocol::PeerPresence& presence) { seen = std::string(presence.device_id); });
    device.start_connected();
    MCP_CONFORM("B5.3", device.node->route(as_delivered(*device.last_on(kPresence))));
    MCP_CONFORM("B5.3", seen == "device-a");
}

// [B5.4] A document whose deviceId disagrees with its topic does no harm; the topic is the address.
void test_b5_4_self_reported_device_id_is_not_trusted() {
    Device device;
    int seen = 0;
    std::string last;
    device.node->subscribe_presence([&](const mcp::protocol::PeerPresence& presence) {
        ++seen;
        last = std::string(presence.device_id);
    });
    device.start_connected();

    mcp::transport::MqttMessage spoofed;
    spoofed.topic = "mcp/peer-1/presence";
    spoofed.payload.assign(
        R"({"deviceId":"device-a","componentType":"server","implementation":{"name":"x","version":"1"},)"
        R"("protocolVersion":"2026-07-28","capabilityTopic":"mcp/device-a/capability"})");
    MCP_CONFORM("B5.4", device.node->route(spoofed));
    MCP_CONFORM("B5.4", seen == 0);

    mcp::transport::MqttMessage honest;
    honest.topic = "mcp/peer-1/presence";
    honest.payload.assign(
        R"({"deviceId":"peer-1","componentType":"server","implementation":{"name":"x","version":"1"},)"
        R"("protocolVersion":"2026-07-28","capabilityTopic":"mcp/peer-1/capability"})");
    MCP_CONFORM("B5.4", device.node->route(honest));
    MCP_CONFORM("B5.4", seen == 1 && last == "peer-1");
}

// [B5.5] Going offline is an empty retained publish; a reader must cope with the empty delivery.
void test_b5_5_offline_is_an_empty_retained_presence() {
    const mcp::transport::MqttPublish offline = mcp::node::presence_offline("device-a");
    MCP_CONFORM("B5.5", offline.topic == kPresence && offline.payload.empty() && offline.retain);

    Device device;
    int seen = 0;
    device.node->subscribe_presence([&seen](const mcp::protocol::PeerPresence&) { ++seen; });
    device.start_connected();
    mcp::transport::MqttMessage empty;
    empty.topic = "mcp/peer-1/presence";
    MCP_CONFORM("B5.5", device.node->route(empty));
    MCP_CONFORM("B5.5", seen == 0);
}

// [B5.6] and [B5.12] Presence, capability and tools documents are published again on every reconnect.
void test_b5_6_and_b5_12_documents_are_republished_on_reconnect() {
    Device device;
    MCP_CHECK(device.node->add_tool("ping", "Replies.", [] { return "pong"; }));
    device.start_connected();
    const std::string presence = device.last_on(kPresence)->payload;
    const std::string capability = device.last_on(kCapability)->payload;
    const std::string tools = device.last_on(kTools)->payload;

    device.manager->on_disconnected();
    device.manager->on_connected();
    MCP_CONFORM("B5.6", device.count_on(kPresence) == 2);
    MCP_CONFORM("B5.6", device.last_on(kPresence)->payload == presence && device.last_on(kPresence)->retain);
    MCP_CONFORM("B5.12", device.count_on(kCapability) == 2 && device.last_on(kCapability)->payload == capability);
    MCP_CONFORM("B5.12", device.count_on(kTools) == 2 && device.last_on(kTools)->payload == tools);
}

// [B5.7] The capability document always; the tools document only once a tool exists.
void test_b5_7_tools_document_only_with_tools() {
    Device bare;
    bare.start_connected();
    MCP_CONFORM("B5.7", bare.count_on(kCapability) == 1 && bare.last_on(kCapability)->retain);
    MCP_CONFORM("B5.7", bare.count_on(kTools) == 0);

    Device with_tool;
    MCP_CHECK(with_tool.node->add_tool("ping", "Replies.", [] { return "pong"; }));
    with_tool.start_connected();
    MCP_CONFORM("B5.7", with_tool.count_on(kCapability) == 1);
    MCP_CONFORM("B5.7", with_tool.count_on(kTools) == 1 && with_tool.last_on(kTools)->retain);
}

// [B5.8] and [B5.9] Each document is the live result's bytes, with no JSON-RPC envelope around it.
void test_b5_8_and_b5_9_documents_match_the_live_result() {
    Device device;
    MCP_CHECK(device.node->add_tool("ping", "Replies.", mcp::schema().required("on", mcp::boolean()),
                                    [](const mcp::ToolArgs&) { return "pong"; }));
    device.start_connected();
    const std::string capability = device.last_on(kCapability)->payload;
    const std::string tools = device.last_on(kTools)->payload;

    MCP_CONFORM("B5.8", contains(device.ask_text("1", "server/discover"), "\"result\":" + capability));
    MCP_CONFORM("B5.8", contains(device.ask_text("2", "tools/list"), "\"result\":" + tools));

    for (const std::string& document : {capability, tools}) {
        const Value parsed = Value::parse(document);
        MCP_CONFORM("B5.9", parsed.is_object());
        MCP_CONFORM("B5.9", !parsed.contains("jsonrpc") && !parsed.contains("id") && !parsed.contains("result"));
        MCP_CONFORM("B5.9", parsed.contains("ttlMs") && parsed.contains("cacheScope"));
    }
    MCP_CONFORM("B5.9", Value::parse(capability).contains("supportedVersions"));
    MCP_CONFORM("B5.9", Value::parse(tools).contains("tools"));
}

Value cacheable(std::int64_t ttl_ms, const char* scope) {
    Value result = Value::make_object();
    result.set("ttlMs", Value(ttl_ms)).set("cacheScope", Value(scope));
    return result;
}

// [B5.10] A retained document carries no message expiry, whatever its ttlMs, so the broker never drops it.
void test_b5_10_documents_do_not_expire() {
    mcp::Payload buffer;
    using mcp::node::retained_result_publish;
    MCP_CONFORM("B5.10", !retained_result_publish("t", cacheable(60000, "public"), buffer).message_expiry_interval);
    MCP_CONFORM("B5.10", !retained_result_publish("t", cacheable(999, "public"), buffer).message_expiry_interval);

    Device device;
    device.start_connected();
    const SentPublish* capability = device.last_on(kCapability);
    MCP_CONFORM("B5.10", !capability->message_expiry_interval);
    MCP_CONFORM("B5.10", Value::parse(capability->payload).contains("ttlMs"));
}

// [B5.11] A private result is never retained: the publish is empty, which also clears an older document.
void test_b5_11_private_scope_is_not_retained() {
    mcp::Payload buffer;
    const mcp::transport::MqttPublish hidden =
        mcp::node::retained_result_publish("mcp/device-a/tools", cacheable(60000, "private"), buffer);
    MCP_CONFORM("B5.11", hidden.retain && hidden.payload.empty());
    const mcp::transport::MqttPublish shown =
        mcp::node::retained_result_publish("mcp/device-a/tools", cacheable(60000, "public"), buffer);
    MCP_CONFORM("B5.11", shown.retain && !shown.payload.empty());
}

// [B5.13] A catalogue change is followed by a new document, and publishing again is always allowed.
void test_b5_13_documents_are_republished_on_change() {
    Device device;
    MCP_CHECK(device.node->add_tool("ping", "Replies.", [] { return "pong"; }));
    device.start_connected();
    MCP_CONFORM("B5.13", device.count_on(kTools) == 1 && !contains(device.last_on(kTools)->payload, "second"));

    MCP_CHECK(device.node->add_tool("second", "Added later.", [] { return "ok"; }));
    MCP_CONFORM("B5.13", device.count_on(kTools) == 2 && contains(device.last_on(kTools)->payload, "second"));
    MCP_CONFORM("B5.13", device.count_on(kCapability) == 2);

    const std::string before = device.last_on(kTools)->payload;
    MCP_CONFORM("B5.13", static_cast<bool>(device.node->publish_capabilities()));
    MCP_CONFORM("B5.13", device.count_on(kTools) == 3 && device.last_on(kTools)->payload == before);
}

// [B5.14] Resources and prompts documents: retained, published even when empty, and only for a declared capability.
void test_b5_14_resources_and_prompts_documents() {
    Device bare;
    bare.start_connected();
    MCP_CONFORM("B5.14", bare.count_on("mcp/device-a/resources") == 0);
    MCP_CONFORM("B5.14", bare.count_on("mcp/device-a/prompts") == 0);

#ifdef MCP_ENABLE_RESOURCES
    {
        Device device;
        mcp::protocol::ResourceRegistry registry;
        MCP_CHECK(device.node->install_resources(registry));
        device.start_connected();
        const SentPublish* empty_list = device.last_on("mcp/device-a/resources");
        MCP_CONFORM("B5.14", empty_list != nullptr && empty_list->retain && empty_list->qos == 1);
        MCP_CONFORM("B5.14", Value::parse(empty_list->payload).get("resources")->size() == 0);

        mcp::protocol::Resource resource;
        resource.uri = "sensor://temp";
        resource.name = "temperature";
        MCP_CHECK(registry.register_resource(std::move(resource), [](const mcp::RequestContext&, std::string_view uri) {
            return mcp::protocol::ResourceResult::text(uri, "21.5");
        }));
        MCP_CONFORM("B5.14", static_cast<bool>(device.node->publish_capabilities()));
        const std::string document = device.last_on("mcp/device-a/resources")->payload;
        MCP_CONFORM("B5.14", contains(document, "sensor://temp") && !contains(document, "\"jsonrpc\""));
        MCP_CONFORM("B5.14", contains(device.ask_text("3", "resources/list"), "\"result\":" + document));
    }
#endif
#ifdef MCP_ENABLE_PROMPTS
    {
        Device device;
        mcp::protocol::PromptRegistry registry;
        mcp::protocol::Prompt prompt;
        prompt.name = "status_report";
        MCP_CHECK(registry.register_prompt(std::move(prompt), [](const mcp::RequestContext&, const Value&) {
            return mcp::protocol::PromptResult::single(mcp::protocol::Role::User, "Report.");
        }));
        MCP_CHECK(device.node->install_prompts(registry));
        device.start_connected();
        const SentPublish* document = device.last_on("mcp/device-a/prompts");
        MCP_CONFORM("B5.14", document != nullptr && document->retain && document->qos == 1);
        MCP_CONFORM("B5.14", contains(device.ask_text("4", "prompts/list"), "\"result\":" + document->payload));
    }
#endif
}

}  // namespace

int main() {
    test_b5_1_presence_document_shape();
    test_b5_2_presence_publish();
    test_b5_3_a_node_observes_its_own_presence();
    test_b5_4_self_reported_device_id_is_not_trusted();
    test_b5_5_offline_is_an_empty_retained_presence();
    test_b5_6_and_b5_12_documents_are_republished_on_reconnect();
    test_b5_7_tools_document_only_with_tools();
    test_b5_8_and_b5_9_documents_match_the_live_result();
    test_b5_10_documents_do_not_expire();
    test_b5_11_private_scope_is_not_retained();
    test_b5_13_documents_are_republished_on_change();
    test_b5_14_resources_and_prompts_documents();
    return mcp::test::summarize();
}
