// SPDX-License-Identifier: Apache-2.0
// Measures the library's RAM use on a real ESP32 with no WiFi or broker: requests are handed straight to the
// node through a local transport. Results are "PROBE ..." lines on the serial console.
// Build from this directory: idf.py set-target esp32s2 && idf.py build flash monitor.

#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string_view>

#include <driver/gpio.h>
#include <esp_attr.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>

#include "mcp/mcp.hpp"
#include "mcp/port/esp_idf.hpp"

namespace {

std::atomic<std::uint32_t> g_allocations{0};

}  // namespace

// Counts C++ allocations, so "no heap use per request" is measured rather than assumed.
void* operator new(std::size_t size) {
    ++g_allocations;
    void* memory = std::malloc(size == 0 ? 1 : size);
    if (memory == nullptr) {
        abort();
    }
    return memory;
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    ++g_allocations;
    return std::malloc(size == 0 ? 1 : size);
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

using mcp::transport::MqttMessage;
using mcp::transport::MqttPublish;

constexpr char kTag[] = "PROBE";
constexpr char kSelf[] = "ram-probe";
constexpr char kMeta[] =
    "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\","
    "\"io.modelcontextprotocol/clientCapabilities\":{}}";
constexpr gpio_num_t kLedPin = GPIO_NUM_2;
// The same stack esp32_tool_server gives esp-mqtt's task, which is where requests run there.
constexpr int kRequestTaskStackBytes = 16384;
constexpr std::uint32_t kStateMagic = 0x4D435052;
constexpr std::size_t kRequestBytes = MCP_MAX_PAYLOAD_BYTES + 64;

// Survives esp_restart() and deep sleep, which is how this firmware moves between its stages.
RTC_NOINIT_ATTR std::uint32_t g_state_magic;
RTC_NOINIT_ATTR std::uint32_t g_stage;

// Stands in for the MQTT client: messages go straight to the node and replies are kept for checking.
class LocalTransport : public mcp::transport::ITransport {
public:
    bool publish(const MqttPublish& message) override {
        if (message.retain) {
            ++retained_publishes;
            return true;
        }
        ++replies;
        reply_size = message.payload.size() < sizeof(reply) ? message.payload.size() : sizeof(reply) - 1;
        std::memcpy(reply, message.payload.data(), reply_size);
        reply[reply_size] = '\0';
        return true;
    }
    void subscribe(std::string_view) override {}
    void unsubscribe(std::string_view) override {}
    void set_message_handler(mcp::transport::MessageHandler handler) override { handler_ = std::move(handler); }
    void deliver(const MqttMessage& message) { handler_(message); }

    std::uint32_t replies = 0;
    std::uint32_t retained_publishes = 0;
    std::size_t reply_size = 0;
    char reply[MCP_MAX_PAYLOAD_BYTES + 1] = {};

private:
    mcp::transport::MessageHandler handler_;
};

struct Probe {
    LocalTransport* transport = nullptr;
    mcp::ConnectionManager* connection_manager = nullptr;
    mcp::McpNode* node = nullptr;
    MqttMessage* message = nullptr;
    char* request = nullptr;
    char* saved_reply = nullptr;
    std::uint32_t handler_calls = 0;
    std::uint32_t next_id = 1;
    std::uint32_t passed = 0;
    std::uint32_t failed = 0;
    bool led = false;
    std::size_t big_text_bytes = 0;
    std::size_t read_bytes = 0;
    std::uint32_t read_calls = 0;
};

Probe g_probe;
mcp::SteadyClock g_clock;

void log_heap(const char* stage) {
    ESP_LOGI(kTag, "heap %s: free=%u min_free=%u largest_block=%u", stage,
             static_cast<unsigned>(esp_get_free_heap_size()), static_cast<unsigned>(esp_get_minimum_free_heap_size()),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
}

void log_pools(const char* stage) {
    const mcp::json::PoolStats stats = mcp::json::pool_stats();
    ESP_LOGI(kTag, "pools %s: values=%u/%u peak chunks=%u/%u peak heap_fallbacks=%u", stage,
             static_cast<unsigned>(stats.values_in_use), static_cast<unsigned>(stats.values_peak),
             static_cast<unsigned>(stats.chunks_in_use), static_cast<unsigned>(stats.chunks_peak),
             static_cast<unsigned>(stats.heap_fallbacks));
}

void check(const char* name, bool passed) {
    if (passed) {
        ++g_probe.passed;
    } else {
        ++g_probe.failed;
    }
    ESP_LOGI(kTag, "%s %s", passed ? "PASS" : "FAIL", name);
}

template <class T, class... Args>
T* create_once(const char* name, Args&&... args) {
    T* object = new (std::nothrow) T(std::forward<Args>(args)...);
    if (object == nullptr) {
        ESP_LOGE(kTag, "not enough heap for %s (%u B)", name, static_cast<unsigned>(sizeof(T)));
        abort();
    }
    ESP_LOGI(kTag, "size %s=%u", name, static_cast<unsigned>(sizeof(T)));
    return object;
}

// A refused tool would make every later measurement meaningless, so it stops the probe.
void require_added(const char* name, mcp::AddToolResult added) {
    if (!added) {
        ESP_LOGE(kTag, "tool \"%s\" was refused: %s", name, to_string(added.error()));
        abort();
    }
}

void add_tools(mcp::McpNode& node) {
    require_added("set_led", node.add_tool("set_led", "Turns the LED on or off.",
                                           mcp::schema().required("on", mcp::boolean("true = on, false = off")),
                                           [](const mcp::ToolArgs& args) {
                                               ++g_probe.handler_calls;
                                               g_probe.led = args.get_bool("on");
                                               gpio_set_level(kLedPin, g_probe.led ? 1 : 0);
                                               return g_probe.led ? "on" : "off";
                                           }));
    require_added(
        "big", node.add_tool("big", "Returns g_probe.big_text_bytes of text, for finding where replies stop fitting.",
                             [](const mcp::ToolArgs&) {
                                 return mcp::ToolResult::text(std::string(g_probe.big_text_bytes, 'x'));
                             }));
    require_added(
        "read", node.add_tool("read", "Records how much of its \"s\" argument arrived.", [](const mcp::ToolArgs& args) {
            const auto text = args.raw().get("s");
            g_probe.read_bytes = text && text->is_string() ? text->as_string().size() : 0;
            ++g_probe.read_calls;
            return "ok";
        }));
    require_added("gpio_toggle",
                  node.add_tool("gpio_toggle", R"(Toggles the LED and reports its new state ("on" or "off").)", [] {
                      ++g_probe.handler_calls;
                      g_probe.led = !g_probe.led;
                      gpio_set_level(kLedPin, g_probe.led ? 1 : 0);
                      return g_probe.led ? "on" : "off";
                  }));
}

// Builds the same objects as esp32_tool_server, in the same order, so the heap numbers are comparable.
void build_node() {
    log_heap("before objects");
    ESP_LOGI(kTag, "size EspMqttTransport=%u", static_cast<unsigned>(sizeof(mcp::port::esp_idf::EspMqttTransport)));
    g_probe.transport = create_once<LocalTransport>("LocalTransport");
    g_probe.connection_manager = create_once<mcp::ConnectionManager>("ConnectionManager", *g_probe.transport);

    mcp::Implementation server_info;
    server_info.name = "esp32-ram-probe";
    server_info.version = "0.1.0";
    const mcp::DeviceId device_id(kSelf);
    g_probe.node = create_once<mcp::McpNode>("McpNode", device_id, mcp::CorrelationMode::Mqtt5Properties,
                                             *g_probe.connection_manager, g_clock, server_info);
    g_probe.message = create_once<MqttMessage>("MqttMessage");
    g_probe.request = static_cast<char*>(std::malloc(kRequestBytes));
    g_probe.saved_reply = static_cast<char*>(std::malloc(MCP_MAX_PAYLOAD_BYTES + 1));
    if (g_probe.request == nullptr || g_probe.saved_reply == nullptr) {
        abort();
    }
    add_tools(*g_probe.node);
    if (const mcp::CatalogueResult started = g_probe.node->start(); !started) {
        ESP_LOGE(kTag, "a list is too large to publish: %s", to_string(started.error()));
        abort();
    }
    g_probe.connection_manager->on_connected();
    log_heap("after objects");
    log_pools("after objects");
    ESP_LOGI(kTag, "stack main never used=%u", static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}

void set_addressing(std::string_view requester) {
    using mcp::transport::topic::request;
    using mcp::transport::topic::response;
    g_probe.message->topic = request(kSelf, requester, mcp::CorrelationMode::Mqtt5Properties);
    g_probe.message->response_topic = response(requester, kSelf, mcp::CorrelationMode::Mqtt5Properties);
    g_probe.message->correlation_data = mcp::String("probe");
}

// Delivers raw payload bytes; true if the node published a reply.
bool deliver_raw(std::string_view payload, std::string_view requester = "client-1") {
    set_addressing(requester);
    g_probe.message->payload.assign(payload);
    const std::uint32_t before = g_probe.transport->replies;
    g_probe.transport->deliver(*g_probe.message);
    return g_probe.transport->replies != before;
}

// `id` is the JSON text of the request id. `params` is empty or ends in a comma.
bool call(const char* id, const char* method, const char* params, std::string_view requester = "client-1") {
    const int written =
        std::snprintf(g_probe.request, kRequestBytes, R"({"jsonrpc":"2.0","id":%s,"method":"%s","params":{%s%s}})", id,
                      method, params, kMeta);
    return deliver_raw(std::string_view(g_probe.request, static_cast<std::size_t>(written)), requester);
}

bool call_fresh(const char* method, const char* params, std::string_view requester = "client-1") {
    char id[12];
    std::snprintf(id, sizeof(id), "%" PRIu32, g_probe.next_id++);
    return call(id, method, params, requester);
}

bool reply_contains(const char* text) { return std::strstr(g_probe.transport->reply, text) != nullptr; }

// Runs `job` on a new task with the esp-mqtt stack size and reports the deepest stack it reached.
struct Job {
    void (*function)(const void*);
    const void* argument;
    TaskHandle_t waiter;
    std::uint32_t never_used;
};

void job_task(void* raw) {
    auto* job = static_cast<Job*>(raw);
    job->function(job->argument);
    job->never_used = uxTaskGetStackHighWaterMark(nullptr);
    xTaskNotifyGive(job->waiter);
    vTaskSuspend(nullptr);
}

void run_job(const char* name, void (*function)(const void*), const void* argument = nullptr) {
    Job job{function, argument, xTaskGetCurrentTaskHandle(), 0};
    TaskHandle_t task = nullptr;
    if (xTaskCreate(job_task, "probe_job", kRequestTaskStackBytes, &job, 5, &task) != pdPASS) {
        ESP_LOGE(kTag, "no heap for the job task");
        abort();
    }
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    ESP_LOGI(kTag, "stack %s: used=%u of %d never_used=%u", name,
             static_cast<unsigned>(kRequestTaskStackBytes - job.never_used), kRequestTaskStackBytes,
             static_cast<unsigned>(job.never_used));
    vTaskDelete(task);
    // The idle task frees a deleted task's memory, so give it a turn before the next heap reading.
    vTaskDelay(pdMS_TO_TICKS(20));
}

struct RequestKind {
    const char* name;
    const char* method;
    const char* params;
};

const RequestKind kRequestKinds[] = {
    {"server/discover", "server/discover", ""},
    {"tools/list", "tools/list", ""},
    {"subscriptions/listen", "subscriptions/listen", R"("notifications":{"toolsListChanged":true},)"},
    {"tools/call set_led", "tools/call", R"("name":"set_led","arguments":{"on":true},)"},
    {"tools/call gpio_toggle", "tools/call", R"("name":"gpio_toggle",)"},
};

void measure_kind(const void* raw) {
    const auto* kind = static_cast<const RequestKind*>(raw);
    constexpr int kRepeats = 100;
    const bool replied = call_fresh(kind->method, kind->params);
    check(kind->name, replied && !reply_contains("\"error\""));

    const std::uint32_t allocations_before = g_allocations;
    const std::uint32_t heap_before = esp_get_free_heap_size();
    const std::int64_t time_before = esp_timer_get_time();
    for (int i = 0; i < kRepeats; ++i) {
        call_fresh(kind->method, kind->params);
    }
    const std::int64_t elapsed = esp_timer_get_time() - time_before;
    const std::uint32_t allocations = g_allocations - allocations_before;
    ESP_LOGI(kTag, "request %s: reply=%u B avg_time=%" PRId64 " us new_per_100=%" PRIu32 " heap_change=%" PRId32 " B",
             kind->name, static_cast<unsigned>(g_probe.transport->reply_size), elapsed / kRepeats, allocations,
             static_cast<std::int32_t>(esp_get_free_heap_size()) - static_cast<std::int32_t>(heap_before));
    log_pools(kind->name);
    vTaskDelay(1);
}

constexpr char kSetLed[] = R"("name":"set_led","arguments":{"on":true},)";

void check_reply_cache(const void*) {
    constexpr char kId[] = "900000";
    call(kId, "tools/call", kSetLed);
    const std::uint32_t calls = g_probe.handler_calls;
    std::memcpy(g_probe.saved_reply, g_probe.transport->reply, g_probe.transport->reply_size + 1);

    const bool replied = call(kId, "tools/call", kSetLed);
    check("cache: a repeat is answered", replied);
    check("cache: a repeat does not run the handler", g_probe.handler_calls == calls);
    check("cache: a repeat gets identical bytes", std::strcmp(g_probe.saved_reply, g_probe.transport->reply) == 0);

    call(kId, "tools/call", kSetLed, "client-2");
    check("cache: another requester with the same id runs", g_probe.handler_calls == calls + 1);
    call(R"("900000")", "tools/call", kSetLed);
    check("cache: string id \"1\" and number id 1 differ", g_probe.handler_calls == calls + 2);

    // Overflows the window, which must evict the oldest reply and not grow.
    const std::uint32_t heap_before = esp_get_free_heap_size();
    for (int i = 0; i < 200; ++i) {
        call_fresh("tools/call", kSetLed);
        if (i % 20 == 0) {
            vTaskDelay(1);
        }
    }
    check("cache: flooding does not change free heap", esp_get_free_heap_size() == heap_before);
    const std::uint32_t after_flood = g_probe.handler_calls;
    call(kId, "tools/call", kSetLed);
    check("cache: an evicted request runs again", g_probe.handler_calls == after_flood + 1);

    const std::uint32_t before_wait = g_probe.handler_calls;
    call(kId, "tools/call", kSetLed);
    check("cache: repeat before expiry does not run", g_probe.handler_calls == before_wait);
    ESP_LOGI(kTag, "waiting 31 s for the reply cache to expire...");
    vTaskDelay(pdMS_TO_TICKS(31000));
    call(kId, "tools/call", kSetLed);
    check("cache: an expired request runs again", g_probe.handler_calls == before_wait + 1);
}

void check_bad_input(const void*) {
    const std::uint32_t heap_before = esp_get_free_heap_size();

    check("bad input: invalid JSON gets no reply (binding B3.2)", !deliver_raw("{not json"));
    check("bad input: empty payload gets no reply (binding B3.2)", !deliver_raw(""));

    const bool no_meta = deliver_raw(R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{}})");
    check("bad input: missing _meta gets -32602", no_meta && reply_contains("-32602"));

    const bool bad_version = deliver_raw(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"1999-01-01","io.modelcontextprotocol/clientCapabilities":{}}}})");
    check("bad input: unsupported version gets an error", bad_version && reply_contains("\"error\""));

    const bool unknown_method = call_fresh("no/such/method", "");
    check("bad input: unknown method gets -32601", unknown_method && reply_contains("-32601"));

    const bool unknown_tool = call_fresh("tools/call", R"("name":"nope",)");
    check("bad input: unknown tool gets an error", unknown_tool && reply_contains("\"error\""));

    const std::uint32_t calls = g_probe.handler_calls;
    call_fresh("tools/call", R"("name":"set_led","arguments":{"on":"yes"},)");
    check("bad input: wrong argument type does not run the handler", g_probe.handler_calls == calls);

    // Deep nesting is the classic stack attack on a recursive parser; this task's stack reading covers it.
    std::memset(g_probe.request, '[', 2000);
    deliver_raw(std::string_view(g_probe.request, 2000));
    check("bad input: 2000 nested arrays did not crash", true);

    // More members than the pools hold, which shows whether a hostile request can reach the heap.
    std::size_t used = static_cast<std::size_t>(
        std::snprintf(g_probe.request, kRequestBytes, R"({"jsonrpc":"2.0","id":3,"method":"tools/list","params":{)"));
    for (int i = 0; used < MCP_MAX_PAYLOAD_BYTES - 400; ++i) {
        used += static_cast<std::size_t>(
            std::snprintf(g_probe.request + used, kRequestBytes - used, R"("k%d":[1,2,3,{"a":{}}],)", i));
    }
    used += static_cast<std::size_t>(std::snprintf(g_probe.request + used, kRequestBytes - used, "%s}}", kMeta));
    const bool big_request = deliver_raw(std::string_view(g_probe.request, used));
    ESP_LOGI(kTag, "large request of %u B: replied=%d", static_cast<unsigned>(used), big_request ? 1 : 0);
    log_pools("after large request");

    std::memset(g_probe.request, ' ', MCP_MAX_PAYLOAD_BYTES + 1);
    const bool oversized = deliver_raw(std::string_view(g_probe.request, MCP_MAX_PAYLOAD_BYTES + 1));
    check("bad input: oversized payload gets -32600", oversized && reply_contains("-32600"));

    set_addressing("client-1");
    g_probe.message->response_topic.reset();
    g_probe.message->payload.assign(std::string_view("{}"));
    const std::uint32_t replies = g_probe.transport->replies;
    g_probe.transport->deliver(*g_probe.message);
    check("bad input: no response topic gets no reply", g_probe.transport->replies == replies);

    check("bad input: free heap is unchanged", esp_get_free_heap_size() == heap_before);
}

// Finds the largest tool result that gets through; past it the reply must be an error, never a blank success.
void check_large_results(const void*) {
    const std::uint32_t heap_before = esp_get_free_heap_size();
    bool all_whole_or_refused = true;
    std::size_t largest_carried = 0;
    for (std::size_t size = 250; size <= MCP_MAX_PAYLOAD_BYTES + 500; size += 250) {
        g_probe.big_text_bytes = size;
        call_fresh("tools/call", R"("name":"big",)");
        const bool refused = reply_contains("-32603");
        const bool carried = g_probe.transport->reply_size > size;
        all_whole_or_refused = all_whole_or_refused && (refused || carried);
        if (carried && !refused) {
            largest_carried = size;
        }
        ESP_LOGI(kTag, "large result: text=%u reply=%u %s", static_cast<unsigned>(size),
                 static_cast<unsigned>(g_probe.transport->reply_size), refused ? "refused" : "carried");
    }
    ESP_LOGI(kTag, "large result: largest carried=%u of limit %u", static_cast<unsigned>(largest_carried),
             static_cast<unsigned>(MCP_MAX_PAYLOAD_BYTES));
    check("large result: whole or refused at every size", all_whole_or_refused);
    // How long one string can be in JSON this device receives; a parse needs more memory than the text's length.
    std::size_t largest_parsed = 0;
    for (std::size_t size = 100; size + 16 < MCP_MAX_PAYLOAD_BYTES; size += 100) {
        std::memset(g_probe.request, 'x', size + 16);
        std::memcpy(g_probe.request, "{\"a\":\"", 6);
        std::memcpy(g_probe.request + 6 + size, "\"}", 2);
        if (mcp::json::Value::parse(std::string_view(g_probe.request, 8 + size)).is_object()) {
            largest_parsed = size;
        }
    }
    ESP_LOGI(kTag, "large inbound: longest string parsed=%u", static_cast<unsigned>(largest_parsed));
    log_pools("after large results");
    check("large result: free heap is unchanged", esp_get_free_heap_size() == heap_before);
}

// Finds the longest string a full request can carry; past it the caller must be told, with its own id.
void check_large_requests(const void*) {
    const std::uint32_t heap_before = esp_get_free_heap_size();
    bool all_delivered_or_refused = true;
    std::size_t largest_delivered = 0;
    for (std::size_t size = 100; size + 300 < MCP_MAX_PAYLOAD_BYTES; size += 100) {
        std::string params = R"("name":"read","arguments":{"s":")";
        params.append(size, 'x');
        params += R"("},)";
        const std::uint32_t calls = g_probe.read_calls;
        const bool replied = call_fresh("tools/call", params.c_str());
        if (g_probe.read_calls != calls && g_probe.read_bytes == size) {
            largest_delivered = size;
        } else if (g_probe.read_calls != calls || !replied || !reply_contains("exceeds JSON capacity")) {
            all_delivered_or_refused = false;
        }
        vTaskDelay(1);
    }
    ESP_LOGI(kTag, "large request: longest string delivered=%u of limit %u", static_cast<unsigned>(largest_delivered),
             static_cast<unsigned>(MCP_MAX_PAYLOAD_BYTES));
    check("large request: delivered whole or refused with its id", all_delivered_or_refused);
    check("large request: free heap is unchanged", esp_get_free_heap_size() == heap_before);
}

void check_many_clients(const void*) {
    const std::uint32_t heap_before = esp_get_free_heap_size();
    for (int round = 0; round < 10; ++round) {
        for (int client = 0; client < 50; ++client) {
            char requester[16];
            std::snprintf(requester, sizeof(requester), "client-%d", client);
            call_fresh("tools/call", kSetLed, requester);
        }
        vTaskDelay(1);
    }
    ESP_LOGI(kTag, "50 clients x 10: heap_change=%" PRId32 " B",
             static_cast<std::int32_t>(esp_get_free_heap_size()) - static_cast<std::int32_t>(heap_before));
    check("50 clients: free heap is unchanged", esp_get_free_heap_size() == heap_before);
}

// Runs forever, so it can be left going overnight: fragmentation shows as a shrinking largest block.
void soak_forever(const void*) {
    constexpr std::int64_t kLogIntervalUs = 60LL * 1000 * 1000;
    std::uint64_t requests = 0;
    std::int64_t next_log = esp_timer_get_time();
    while (true) {
        for (const RequestKind& kind : kRequestKinds) {
            call_fresh(kind.method, kind.params);
            ++requests;
        }
        deliver_raw("{not json");
        call_fresh("no/such/method", "");
        requests += 2;
        vTaskDelay(1);
        if (esp_timer_get_time() >= next_log) {
            ESP_LOGI(kTag, "soak: uptime=%" PRId64 " s requests=%" PRIu64 " stack_never_used=%u",
                     esp_timer_get_time() / 1000000, requests,
                     static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
            log_heap("soak");
            log_pools("soak");
            next_log += kLogIntervalUs;
        }
    }
}

void measure_wifi_driver() {
    const std::uint32_t before = esp_get_free_heap_size();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&config));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    vTaskDelay(pdMS_TO_TICKS(500));
    ESP_LOGI(kTag, "wifi driver started, never connected: heap_cost=%" PRIu32 " B",
             before - static_cast<std::uint32_t>(esp_get_free_heap_size()));
    log_heap("wifi driver started");
    ESP_ERROR_CHECK(esp_wifi_stop());
}

void set_stage(std::uint32_t stage) {
    g_state_magic = kStateMagic;
    g_stage = stage;
}

}  // namespace

extern "C" void app_main() {
    const esp_reset_reason_t reason = esp_reset_reason();
    const bool same_run = g_state_magic == kStateMagic && (reason == ESP_RST_SW || reason == ESP_RST_DEEPSLEEP);
    const std::uint32_t stage = same_run ? g_stage : 0;
    ESP_LOGI(kTag, "boot: stage=%u reset_reason=%d", static_cast<unsigned>(stage), static_cast<int>(reason));

    esp_err_t nvs_result = nvs_flash_init();
    if (nvs_result == ESP_ERR_NVS_NO_FREE_PAGES || nvs_result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_result = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_result);

    gpio_reset_pin(kLedPin);
    gpio_set_direction(kLedPin, GPIO_MODE_OUTPUT);
    build_node();

    switch (stage) {
        case 0:
            for (const RequestKind& kind : kRequestKinds) {
                run_job(kind.name, measure_kind, &kind);
            }
            log_heap("after request kinds");
            run_job("reply cache", check_reply_cache);
            log_heap("after reply cache");
            run_job("bad input", check_bad_input);
            log_heap("after bad input");
            run_job("large results", check_large_results);
            log_heap("after large results");
            run_job("large requests", check_large_requests);
            log_heap("after large requests");
            run_job("many clients", check_many_clients);
            log_heap("after many clients");
            ESP_LOGI(kTag, "checks: passed=%u failed=%u", static_cast<unsigned>(g_probe.passed),
                     static_cast<unsigned>(g_probe.failed));
            ESP_LOGI(kTag, "restarting, to compare the heap after a reboot...");
            set_stage(1);
            vTaskDelay(pdMS_TO_TICKS(200));
            esp_restart();
            break;
        case 1:
            ESP_LOGI(kTag, "deep sleep for 2 s, to compare the heap after waking...");
            set_stage(2);
            vTaskDelay(pdMS_TO_TICKS(200));
            esp_deep_sleep(2 * 1000 * 1000);
            break;
        case 2:
            measure_wifi_driver();
            set_stage(3);
            vTaskDelay(pdMS_TO_TICKS(200));
            esp_restart();
            break;
        default:
            ESP_LOGI(kTag, "soak running; it logs once a minute and never ends");
            run_job("soak", soak_forever);
            break;
    }
}
