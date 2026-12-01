// SPDX-License-Identifier: Apache-2.0
// The smallest useful device: an ESP32 that lets any MCP client on the same broker switch an LED on a GPIO.
// Tools: set_led {"on": bool}, toggle_led, get_led. From a PC: tool_client esp32-led set_led '{"on":true}'.
// Build from this directory: idf.py set-target esp32s2 && idf.py menuconfig && idf.py build flash monitor.

#include <cstdlib>
#include <cstring>
#include <new>
#include <optional>
#include <string>
#include <utility>

#include <driver/gpio.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>
#include <mqtt_client.h>
#include <nvs_flash.h>

#include "mcp/mcp.hpp"
#include "mcp/port/esp_idf.hpp"

namespace {

constexpr char kTag[] = "esp32_led";
constexpr auto kLedPin = static_cast<gpio_num_t>(CONFIG_MCP_EXAMPLE_LED_GPIO);
#ifdef CONFIG_MCP_EXAMPLE_LED_ACTIVE_LOW
constexpr bool kActiveLow = true;
#else
constexpr bool kActiveLow = false;
#endif
constexpr EventBits_t kWifiConnectedBit = 1 << 0;
// Requests are parsed and the tools run on esp-mqtt's task, so its stack holds the whole request path.
constexpr int kMqttTaskStackBytes = 16384;

EventGroupHandle_t g_wifi_event_group;
// Only the tools touch it, and they all run on esp-mqtt's task, so it needs no lock.
bool g_led_on = false;

void set_led(bool on) {
    g_led_on = on;
    gpio_set_level(kLedPin, (on != kActiveLow) ? 1 : 0);
    ESP_LOGI(kTag, "LED %s", on ? "on" : "off");
}

const char* led_state() { return g_led_on ? "on" : "off"; }

void wifi_event_handler(void*, esp_event_base_t event_base, int32_t event_id, void*) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(kTag, "WiFi disconnected, retrying");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(g_wifi_event_group, kWifiConnectedBit);
    }
}

// Standard ESP-IDF station bring-up, which the library leaves to the application. Returns once there is an IP.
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

    ESP_LOGI(kTag, "connecting to WiFi \"%s\"", CONFIG_MCP_EXAMPLE_WIFI_SSID);
    xEventGroupWaitBits(g_wifi_event_group, kWifiConnectedBit, pdFALSE, pdTRUE, portMAX_DELAY);
    ESP_LOGI(kTag, "WiFi connected");
}

// Tells ConnectionManager when the broker connection comes and goes, so it can resubscribe and republish.
void mqtt_lifecycle_event_handler(void* handler_args, esp_event_base_t, int32_t event_id, void*) {
    auto* connection_manager = static_cast<mcp::transport::ConnectionManager*>(handler_args);
    if (event_id == MQTT_EVENT_CONNECTED) {
        connection_manager->on_connected();
    } else if (event_id == MQTT_EVENT_DISCONNECTED) {
        connection_manager->on_disconnected();
    }
}

// These objects live as long as the device runs; they are too big for app_main's stack.
template <class T, class... Args>
T* create_once(const char* name, Args&&... args) {
    T* object = new (std::nothrow) T(std::forward<Args>(args)...);
    if (object == nullptr) {
        ESP_LOGE(kTag, "not enough heap for %s (%u B)", name, static_cast<unsigned>(sizeof(T)));
        abort();
    }
    return object;
}

void log_if_refused(const char* name, mcp::AddToolResult added) {
    if (!added) {
        ESP_LOGE(kTag, "tool \"%s\" was refused: %s", name, to_string(added.error()));
    }
}

// Kept out of app_main so the schema temporaries are freed before its run loop. Each reply is the LED's state.
void add_tools(mcp::McpNode& node) {
    log_if_refused("set_led", node.add_tool("set_led", R"(Turns the LED on or off. Replies "on" or "off".)",
                                            mcp::schema().required("on", mcp::boolean("true = on, false = off")),
                                            [](const mcp::ToolArgs& args) {
                                                set_led(args.get_bool("on"));
                                                return led_state();
                                            }));
    log_if_refused("toggle_led",
                   node.add_tool("toggle_led", R"(Toggles the LED. Replies its new state, "on" or "off".)", [] {
                       set_led(!g_led_on);
                       return led_state();
                   }));
    log_if_refused("get_led",
                   node.add_tool("get_led", R"(Reports the LED's state, "on" or "off", without changing it.)",
                                 [] { return led_state(); }));
}

}  // namespace

extern "C" void app_main() {
    esp_err_t nvs_result = nvs_flash_init();
    if (nvs_result == ESP_ERR_NVS_NO_FREE_PAGES || nvs_result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_result = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_result);

    if (!GPIO_IS_VALID_OUTPUT_GPIO(kLedPin)) {
        ESP_LOGE(kTag, "GPIO %d cannot drive an output on this chip; pick another in menuconfig", kLedPin);
        abort();
    }
    gpio_reset_pin(kLedPin);
    gpio_set_direction(kLedPin, GPIO_MODE_OUTPUT);
    set_led(false);

    wifi_connect_blocking();

    const std::optional<mcp::DeviceId> device_id = mcp::DeviceId::make(CONFIG_MCP_EXAMPLE_DEVICE_ID);
    if (!device_id) {
        ESP_LOGE(kTag, "\"%s\" is not a valid device id; use letters, digits, '-' and '_'",
                 CONFIG_MCP_EXAMPLE_DEVICE_ID);
        abort();
    }
    // On the heap, not app_main's stack, so they outlive app_main for the MQTT client.
    const auto* client_id = create_once<std::string>("client id", device_id->view());
    const auto* offline_presence =
        create_once<mcp::transport::MqttPublish>("offline presence", mcp::node::presence_offline(device_id->view()));

    esp_mqtt_client_config_t mqtt_config = {};
    mqtt_config.broker.address.uri = CONFIG_MCP_EXAMPLE_BROKER_URI;
    mqtt_config.session.protocol_ver = MQTT_PROTOCOL_V_5;
    mqtt_config.credentials.client_id = client_id->c_str();
    // If the board loses power, the broker publishes "offline" for it, so clients stop calling it.
    mqtt_config.session.last_will.topic = offline_presence->topic.c_str();
    mqtt_config.session.last_will.msg = offline_presence->payload.data();
    mqtt_config.session.last_will.msg_len = static_cast<int>(offline_presence->payload.size());
    mqtt_config.session.last_will.qos = offline_presence->qos;
    mqtt_config.session.last_will.retain = offline_presence->retain ? 1 : 0;
    mqtt_config.task.stack_size = kMqttTaskStackBytes;

    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&mqtt_config);
    auto* transport = create_once<mcp::port::esp_idf::EspMqttTransport>("EspMqttTransport", client);
    auto* connection_manager = create_once<mcp::ConnectionManager>("ConnectionManager", *transport);
    esp_mqtt_client_register_event(client, MQTT_EVENT_CONNECTED, &mqtt_lifecycle_event_handler, connection_manager);
    esp_mqtt_client_register_event(client, MQTT_EVENT_DISCONNECTED, &mqtt_lifecycle_event_handler, connection_manager);

    mcp::Implementation server_info;
    server_info.name = "esp32-led";
    server_info.version = "0.1.0";
    server_info.description = "mqtt-mcp-cpp example: switches an LED on a GPIO";

    static mcp::SteadyClock clock;
    auto* node = create_once<mcp::McpNode>("McpNode", *device_id, mcp::CorrelationMode::Mqtt5Properties,
                                           *connection_manager, clock, server_info);
    add_tools(*node);

    // The node starts before the MQTT client, so its subscriptions and retained documents are in place for the
    // first connection.
    if (const mcp::CatalogueResult started = node->start(); !started) {
        ESP_LOGE(kTag, "a list is too large to publish: %s", to_string(started.error()));
    }
    ESP_ERROR_CHECK(esp_mqtt_client_start(client));
    ESP_LOGI(kTag, "\"%s\" is ready on %s; LED on GPIO %d", client_id->c_str(), CONFIG_MCP_EXAMPLE_BROKER_URI,
             CONFIG_MCP_EXAMPLE_LED_GPIO);

    // From here on the node belongs to esp-mqtt's task, which runs the tools. A device that only serves tools
    // never calls tick(), so app_main has nothing left to do and returns, freeing its stack.
}
