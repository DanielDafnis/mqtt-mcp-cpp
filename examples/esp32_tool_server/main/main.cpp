// SPDX-License-Identifier: Apache-2.0
// An MCP tool server on an ESP32: joins WiFi, connects to a broker, and serves two LED tools. With a peer set
// in menuconfig it also calls that peer's "echo" tool, to show a device making calls of its own.
// Build from this directory: idf.py set-target esp32 && idf.py menuconfig && idf.py build flash monitor.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>

#include <driver/gpio.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>
#include <mqtt_client.h>
#include <nvs_flash.h>

#include "mcp/mcp.hpp"
#include "mcp/port/esp_idf.hpp"
#include "mcp/port/esp_idf_message_task.hpp"

namespace {

constexpr char kTag[] = "esp32_tool_server";
constexpr gpio_num_t kLedPin = GPIO_NUM_2;
constexpr EventBits_t kWifiConnectedBit = 1 << 0;
// The request path on esp-mqtt's task measures about 13 KB with -fstack-usage; the rest is margin for tool
// handlers. The run loop logs how much was never used, so this can be trimmed on a real board.
constexpr int kMqttTaskStackBytes = 16384;

EventGroupHandle_t g_wifi_event_group;
bool g_led_state = false;

// The calls this device makes. Counted on the esp-mqtt task and logged from app_main, hence atomic.
struct PeerCalls {
    std::atomic<uint32_t> sent{0};
    std::atomic<uint32_t> answered{0};
    std::atomic<uint32_t> failed{0};
    std::atomic<uint32_t> not_sent{0};
    std::atomic<int64_t> posted_at_us{0};
};
PeerCalls g_peer_calls;

void wifi_event_handler(void*, esp_event_base_t event_base, int32_t event_id, void*) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(kTag, "WiFi disconnected -- retrying");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(g_wifi_event_group, kWifiConnectedBit);
    }
}

// Standard ESP-IDF WiFi station bring-up; the library leaves networking to the application.
// Blocks until an IP address is obtained.
void wifi_connect_blocking() {
    g_wifi_event_group = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_config));
    ESP_ERROR_CHECK(
        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, nullptr, nullptr));
    ESP_ERROR_CHECK(
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, nullptr, nullptr));

    wifi_config_t wifi_config = {};
    std::strncpy(reinterpret_cast<char*>(wifi_config.sta.ssid), CONFIG_MCP_EXAMPLE_WIFI_SSID,
                 sizeof(wifi_config.sta.ssid) - 1);
    std::strncpy(reinterpret_cast<char*>(wifi_config.sta.password), CONFIG_MCP_EXAMPLE_WIFI_PASSWORD,
                 sizeof(wifi_config.sta.password) - 1);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(kTag, "connecting to WiFi SSID \"%s\"...", CONFIG_MCP_EXAMPLE_WIFI_SSID);
    xEventGroupWaitBits(g_wifi_event_group, kWifiConnectedBit, pdFALSE, pdTRUE, portMAX_DELAY);
    ESP_LOGI(kTag, "WiFi connected");
}

// Forwards esp-mqtt's connect/disconnect events to ConnectionManager. The C event API has no lambda
// captures, so the manager arrives through the void* argument.
void mqtt_lifecycle_event_handler(void* handler_args, esp_event_base_t, int32_t event_id, void*) {
    auto* connection_manager = static_cast<mcp::transport::ConnectionManager*>(handler_args);
    if (event_id == MQTT_EVENT_CONNECTED) {
        connection_manager->on_connected();
    } else if (event_id == MQTT_EVENT_DISCONNECTED) {
        connection_manager->on_disconnected();
    }
}

// Prints how much heap is left; the largest free block matters too, since one allocation needs it contiguous.
void log_heap(const char* stage) {
    ESP_LOGI(kTag, "%s: free heap %u B, lowest ever %u B, largest free block %u B", stage,
             static_cast<unsigned>(esp_get_free_heap_size()), static_cast<unsigned>(esp_get_minimum_free_heap_size()),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
}

// Prints the least free stack each task has had; ESP-IDF counts stack in bytes.
void log_stacks() {
    ESP_LOGI(kTag, "main task stack never used: %u B", static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    if (TaskHandle_t mqtt_task = xTaskGetHandle("mqtt_task")) {
        ESP_LOGI(kTag, "esp-mqtt task stack never used: %u B",
                 static_cast<unsigned>(uxTaskGetStackHighWaterMark(mqtt_task)));
    }
}

// Allocates a long-lived object once at startup. They are too big for app_main's stack, and as static data
// they wouldn't fit the ESP32-S2's static RAM segment, while the heap can use the rest of the chip's RAM.
template <class T, class... Args>
T* create_once(const char* name, Args&&... args) {
    T* object = new (std::nothrow) T(std::forward<Args>(args)...);
    if (object == nullptr) {
        ESP_LOGE(kTag, "not enough heap for %s (%u B)", name, static_cast<unsigned>(sizeof(T)));
        abort();
    }
    ESP_LOGI(kTag, "%s: %u B", name, static_cast<unsigned>(sizeof(T)));
    return object;
}

// A refused tool would simply be missing from the device, so its result is logged.
void log_if_refused(const char* name, mcp::AddToolResult added) {
    if (!added) {
        ESP_LOGE(kTag, "tool \"%s\" was refused: %s", name, to_string(added.error()));
    }
}

// Kept out of app_main so the schema and tool temporaries are freed before its run loop.
void add_tools(mcp::McpNode& node) {
    log_if_refused("set_led", node.add_tool("set_led", "Turns the LED on or off.",
                                            mcp::schema().required("on", mcp::boolean("true = on, false = off")),
                                            [](const mcp::ToolArgs& args) {
                                                g_led_state = args.get_bool("on");
                                                gpio_set_level(kLedPin, g_led_state ? 1 : 0);
                                                return g_led_state ? "on" : "off";
                                            }));
    log_if_refused("gpio_toggle",
                   node.add_tool("gpio_toggle", R"(Toggles the LED and reports its new state ("on" or "off").)", [] {
                       g_led_state = !g_led_state;
                       gpio_set_level(kLedPin, g_led_state ? 1 : 0);
                       return g_led_state ? "on" : "off";
                   }));
}

// Calls the peer's "echo" tool. Runs on the esp-mqtt task, the only one that may use the node once the MQTT
// client has started; app_main posts it there through MessageTask.
void call_peer(mcp::McpNode& node) {
    const bool sent = node.call_tool(
        CONFIG_MCP_EXAMPLE_PEER_DEVICE, "echo", mcp::args().set("text", "hello from the ESP32"),
        std::chrono::seconds(3), [](const mcp::ToolCallResult& result) {
            const auto elapsed_ms = static_cast<int>((esp_timer_get_time() - g_peer_calls.posted_at_us) / 1000);
            if (result.ok()) {
                ++g_peer_calls.answered;
                ESP_LOGI(kTag, "peer replied \"%s\" %d ms after the call was posted", result.text().c_str(),
                         elapsed_ms);
            } else {
                ++g_peer_calls.failed;
                ESP_LOGW(kTag, "peer call failed after %d ms: %s", elapsed_ms, result.error_message().c_str());
            }
        });
    if (sent) {
        ++g_peer_calls.sent;
    } else {
        ++g_peer_calls.not_sent;
        ESP_LOGW(kTag, "the call to \"%s\" could not be sent", CONFIG_MCP_EXAMPLE_PEER_DEVICE);
    }
}

}  // namespace

extern "C" void app_main() {
    esp_err_t nvs_result = nvs_flash_init();
    if (nvs_result == ESP_ERR_NVS_NO_FREE_PAGES || nvs_result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_result = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_result);

    log_heap("before WiFi");
    wifi_connect_blocking();
    log_heap("after WiFi");

    gpio_reset_pin(kLedPin);
    gpio_set_direction(kLedPin, GPIO_MODE_OUTPUT);

    // This device's MQTT address; ids read from NVS or Kconfig should go through DeviceId::make().
    const mcp::DeviceId device_id("esp32-tool-server");
    // esp-mqtt needs a NUL-terminated client id that outlives the client; app_main never returns.
    const std::string client_id(device_id.view());
    const auto* offline_presence =
        create_once<mcp::transport::MqttPublish>("offline presence", mcp::node::presence_offline(device_id.view()));

    esp_mqtt_client_config_t mqtt_config = {};
    mqtt_config.broker.address.uri = CONFIG_MCP_EXAMPLE_BROKER_URI;
    mqtt_config.session.protocol_ver = MQTT_PROTOCOL_V_5;
    mqtt_config.credentials.client_id = client_id.c_str();
    mqtt_config.session.last_will.topic = offline_presence->topic.c_str();
    mqtt_config.session.last_will.msg = offline_presence->payload.data();
    mqtt_config.session.last_will.msg_len = static_cast<int>(offline_presence->payload.size());
    mqtt_config.session.last_will.qos = offline_presence->qos;
    mqtt_config.session.last_will.retain = offline_presence->retain ? 1 : 0;
    // Requests are parsed and handled on esp-mqtt's task, so its stack must hold the whole request path.
    mqtt_config.task.stack_size = kMqttTaskStackBytes;

    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&mqtt_config);
    auto* message_task = create_once<mcp::port::esp_idf::MessageTask>("MessageTask", client);

    auto* transport = create_once<mcp::port::esp_idf::EspMqttTransport>("EspMqttTransport", client);
    if (CONFIG_MCP_EXAMPLE_BROKER_MAX_PACKET_SIZE > 0) {
        transport->set_broker_maximum_packet_size(CONFIG_MCP_EXAMPLE_BROKER_MAX_PACKET_SIZE);
    }
    auto* connection_manager = create_once<mcp::ConnectionManager>("ConnectionManager", *transport);
    esp_mqtt_client_register_event(client, MQTT_EVENT_CONNECTED, &mqtt_lifecycle_event_handler, connection_manager);
    esp_mqtt_client_register_event(client, MQTT_EVENT_DISCONNECTED, &mqtt_lifecycle_event_handler, connection_manager);

    mcp::Implementation server_info;
    server_info.name = "esp32-tool-server";
    server_info.version = "0.1.0";
    server_info.description = "mqtt-mcp-cpp example: controls an LED on real hardware";

    static mcp::SteadyClock clock;
    auto* node = create_once<mcp::McpNode>("McpNode", device_id, mcp::CorrelationMode::Mqtt5Properties,
                                           *connection_manager, clock, server_info);
    add_tools(*node);

    // Start the node before the MQTT client, so its handler and retained publishes are registered before the
    // first MQTT_EVENT_CONNECTED; ConnectionManager replays them once the connection is up.
    if (const mcp::CatalogueResult started = node->start(); !started) {
        ESP_LOGE(kTag, "a list is too large to publish: %s", to_string(started.error()));
    }
    ESP_ERROR_CHECK(esp_mqtt_client_start(client));
    log_heap("after start");

    ESP_LOGI(kTag, "esp32-tool-server listening as \"%s\" (%s)", client_id.c_str(), CONFIG_MCP_EXAMPLE_BROKER_URI);

    // The run loop. Once the MQTT client has started, the node belongs to the esp-mqtt task, so this loop only
    // posts work to it: tick() through run_tick(), and the optional call to a peer as a job.
    constexpr auto kMaxWait = std::chrono::milliseconds(200);
    constexpr auto kHeapLogInterval = std::chrono::seconds(60);
    const bool calls_peer = CONFIG_MCP_EXAMPLE_PEER_DEVICE[0] != '\0';
#ifdef CONFIG_MCP_EXAMPLE_PEER_CALL_INTERVAL_MS
    constexpr auto kPeerCallInterval = std::chrono::milliseconds(CONFIG_MCP_EXAMPLE_PEER_CALL_INTERVAL_MS);
#else
    constexpr auto kPeerCallInterval = std::chrono::milliseconds(5000);
#endif
    auto next_heap_log = std::chrono::steady_clock::now() + kHeapLogInterval;
    auto next_peer_call = std::chrono::steady_clock::now() + kPeerCallInterval;
    while (true) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= next_heap_log) {
            log_heap("running");
            log_stacks();
            if (calls_peer) {
                ESP_LOGI(kTag, "peer calls: %u sent, %u answered, %u failed, %u not sent",
                         static_cast<unsigned>(g_peer_calls.sent), static_cast<unsigned>(g_peer_calls.answered),
                         static_cast<unsigned>(g_peer_calls.failed), static_cast<unsigned>(g_peer_calls.not_sent));
            }
            next_heap_log += kHeapLogInterval;
        }
        if (calls_peer && now >= next_peer_call) {
            g_peer_calls.posted_at_us = esp_timer_get_time();
            if (!message_task->post([node] { call_peer(*node); })) {
                ++g_peer_calls.not_sent;
                ESP_LOGW(kTag, "the esp-mqtt task has not run the earlier jobs yet; skipping this call");
            }
            next_peer_call += kPeerCallInterval;
        }
        const auto wait = std::min(message_task->run_tick(*node).value_or(kMaxWait), kMaxWait);
        // At least one RTOS tick, so a sub-tick wait still yields to idle.
        vTaskDelay(std::max<TickType_t>(1, pdMS_TO_TICKS(wait.count())));
    }
}
