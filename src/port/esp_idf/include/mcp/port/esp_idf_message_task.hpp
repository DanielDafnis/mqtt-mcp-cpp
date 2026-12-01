// SPDX-License-Identifier: Apache-2.0
#pragma once
// Runs application code on the esp-mqtt task. A started node may only be used from that task, so a device that
// calls other devices, or changes its catalogue while running, posts that work here from app_main.

#include <sdkconfig.h>

#if !defined(CONFIG_MQTT_EVENT_QUEUE_SIZE) || CONFIG_MQTT_EVENT_QUEUE_SIZE < 2
#error \
    "MessageTask needs CONFIG_MQTT_USE_CUSTOM_CONFIG=y and CONFIG_MQTT_EVENT_QUEUE_SIZE=2 or more: with esp-mqtt's default queue of one event, a posted job leaves no room for esp-mqtt's own event and its task freezes"
#endif

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <mqtt_client.h>

#include "mcp/config.hpp"

#ifndef MCP_MAX_POSTED_JOBS
/// Most jobs MessageTask holds while they wait for the esp-mqtt task; post() refuses more.
#define MCP_MAX_POSTED_JOBS 4
#endif

namespace mcp::port::esp_idf {

/// Hands jobs from any task to the esp-mqtt task, without a lock in the node and without using the heap.
class MessageTask {
public:
    /// Code to run on the esp-mqtt task; what it captures must fit 64 bytes.
    using Job = Function<void()>;

    /**
     * Registers with a client; create it before esp_mqtt_client_start().
     * @param client From esp_mqtt_client_init(); not owned, must outlive this.
     */
    explicit MessageTask(esp_mqtt_client_handle_t client);

    /// Unregisters from the client; jobs still waiting are dropped.
    ~MessageTask();

    MessageTask(const MessageTask&) = delete;
    MessageTask& operator=(const MessageTask&) = delete;

    /**
     * Queues a job for the esp-mqtt task; callable from any task. The job must not wait for an MQTT reply.
     * @param job Runs once, within CONFIG_MQTT_POLL_READ_TIMEOUT_MS while the client is connected.
     * @return False, queuing nothing, when MCP_MAX_POSTED_JOBS jobs are already waiting.
     */
    [[nodiscard]] bool post(Job job);

    /**
     * Asks for node.tick() to run on the esp-mqtt task; call it from the application's run loop.
     * @param node Anything with McpNode's tick(); must outlive this.
     * @return The wait the latest tick() reported; nullopt before the first one, or when no call is pending.
     */
    template <class Node>
    std::optional<std::chrono::milliseconds> run_tick(Node& node) {
        request_tick([](void* target) { return static_cast<Node*>(target)->tick(); }, &node);
        const int32_t wait_ms = last_wait_ms_.load();
        return wait_ms < 0 ? std::nullopt : std::optional<std::chrono::milliseconds>(wait_ms);
    }

    /// Jobs waiting to run.
    size_t pending() const;

private:
    using TickFunction = std::optional<std::chrono::milliseconds> (*)(void* target);

    static void event_handler_thunk(void* handler_args, esp_event_base_t base, int32_t event_id, void* event_data);
    void request_tick(TickFunction tick, void* target);
    // Posts the one esp-mqtt event that makes its task call drain(), unless one is already waiting.
    void request_drain();
    void drain();

    esp_mqtt_client_handle_t client_;
    // Guards everything below; held only to move a job in or out, never while a job or esp-mqtt runs.
    StaticSemaphore_t mutex_storage_;
    SemaphoreHandle_t mutex_;
    Job jobs_[MCP_MAX_POSTED_JOBS];
    size_t first_ = 0;
    size_t count_ = 0;
    bool drain_requested_ = false;
    TickFunction tick_ = nullptr;
    void* tick_target_ = nullptr;
    bool tick_due_ = false;
    std::atomic<int32_t> last_wait_ms_{-1};
};

}  // namespace mcp::port::esp_idf
