// SPDX-License-Identifier: Apache-2.0
#include <sdkconfig.h>

// Built only where the header can be included; see its #error for the esp-mqtt settings it needs.
#if defined(CONFIG_MQTT_EVENT_QUEUE_SIZE) && CONFIG_MQTT_EVENT_QUEUE_SIZE >= 2

#include <limits>
#include <utility>

#include "mcp/port/esp_idf_message_task.hpp"

namespace mcp::port::esp_idf {

namespace {
constexpr auto kUserEvent = static_cast<esp_mqtt_event_id_t>(MQTT_USER_EVENT);

class Lock {
public:
    explicit Lock(SemaphoreHandle_t mutex) : mutex_(mutex) { xSemaphoreTake(mutex_, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mutex_); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

private:
    SemaphoreHandle_t mutex_;
};
}  // namespace

MessageTask::MessageTask(esp_mqtt_client_handle_t client)
    : client_(client), mutex_(xSemaphoreCreateMutexStatic(&mutex_storage_)) {
    esp_mqtt_client_register_event(client_, kUserEvent, &MessageTask::event_handler_thunk, this);
}

MessageTask::~MessageTask() {
    esp_mqtt_client_unregister_event(client_, kUserEvent, &MessageTask::event_handler_thunk);
}

bool MessageTask::post(Job job) {
    {
        const Lock lock(mutex_);
        if (count_ == MCP_MAX_POSTED_JOBS) {
            return false;
        }
        jobs_[(first_ + count_) % MCP_MAX_POSTED_JOBS] = std::move(job);
        ++count_;
    }
    request_drain();
    return true;
}

size_t MessageTask::pending() const {
    const Lock lock(mutex_);
    return count_;
}

void MessageTask::request_tick(TickFunction tick, void* target) {
    {
        const Lock lock(mutex_);
        tick_ = tick;
        tick_target_ = target;
        tick_due_ = true;
    }
    request_drain();
}

void MessageTask::request_drain() {
    {
        const Lock lock(mutex_);
        if (drain_requested_) {
            return;
        }
        drain_requested_ = true;
    }
    // At most one of these events is ever queued, so esp-mqtt always has a free slot for its own event.
    esp_mqtt_event_t event = {};
    event.event_id = kUserEvent;
    event.client = client_;
    if (esp_mqtt_dispatch_custom_event(client_, &event) != ESP_OK) {
        // The queue was full. The jobs stay, and the next post() or run_tick() asks again.
        const Lock lock(mutex_);
        drain_requested_ = false;
    }
}

void MessageTask::event_handler_thunk(void* handler_args, esp_event_base_t /*base*/, int32_t /*event_id*/,
                                      void* /*event_data*/) {
    static_cast<MessageTask*>(handler_args)->drain();
}

void MessageTask::drain() {
    TickFunction tick = nullptr;
    void* tick_target = nullptr;
    {
        const Lock lock(mutex_);
        drain_requested_ = false;
        if (tick_due_) {
            tick = tick_;
            tick_target = tick_target_;
            tick_due_ = false;
        }
    }
    // Runs at most a full table, so a job that posts another cannot keep the esp-mqtt task from its own work.
    bool more = false;
    for (size_t ran = 0; ran < MCP_MAX_POSTED_JOBS; ++ran) {
        Job job;
        {
            const Lock lock(mutex_);
            if (count_ == 0) {
                break;
            }
            job = std::move(jobs_[first_]);
            first_ = (first_ + 1) % MCP_MAX_POSTED_JOBS;
            --count_;
            more = count_ > 0;
        }
        job();
    }
    // After the jobs, so a call one of them just made is counted in the wait.
    if (tick != nullptr) {
        const std::optional<std::chrono::milliseconds> wait = tick(tick_target);
        const auto capped = wait && wait->count() > std::numeric_limits<int32_t>::max()
                                ? std::numeric_limits<int32_t>::max()
                                : (wait ? static_cast<int32_t>(wait->count()) : -1);
        last_wait_ms_.store(capped);
    }
    if (more) {
        request_drain();
    }
}

}  // namespace mcp::port::esp_idf

#endif
