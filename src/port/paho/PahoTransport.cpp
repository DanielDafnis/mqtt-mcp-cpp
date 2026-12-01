// SPDX-License-Identifier: Apache-2.0
#include "mcp/port/paho.hpp"

#include <algorithm>

#include <mqtt/callback.h>
#include <mqtt/exception.h>
#include <mqtt/message.h>
#include <mqtt/properties.h>

namespace mcp::port::paho {

namespace {
constexpr int kDefaultQos = 1;
}  // namespace

// Receives Paho messages (on Paho's thread) and converts them to MqttMessage, including the MQTT 5 properties.
// Uses the transport's current handler at delivery time, so it can be replaced later.
class PahoTransport::Listener : public virtual mqtt::callback {
public:
    explicit Listener(transport::MessageHandler& handler) : handler_(handler) {}

    void message_arrived(mqtt::const_message_ptr msg) override {
        if (!handler_) {
            return;
        }
        transport::MqttMessage message;
        // assign() is needed because mcp::String doesn't convert implicitly from std::string.
        message.topic.assign(msg->get_topic());
        message.payload.assign(msg->get_payload_str());
        const mqtt::properties& props = msg->get_properties();
        if (props.contains(mqtt::property::RESPONSE_TOPIC)) {
            message.response_topic = mcp::String(mqtt::get<std::string>(props, mqtt::property::RESPONSE_TOPIC));
        }
        if (props.contains(mqtt::property::CORRELATION_DATA)) {
            message.correlation_data = mcp::String(mqtt::get<std::string>(props, mqtt::property::CORRELATION_DATA));
        }
        message.retain = msg->is_retained();
        // Read at most kMaxInboundUserProperties, since a peer can attach any number.
        const size_t user_property_count =
            std::min(props.count(mqtt::property::USER_PROPERTY), transport::kMaxInboundUserProperties);
        for (size_t i = 0; i < user_property_count; ++i) {
            auto pair = mqtt::get<mqtt::string_pair>(props, mqtt::property::USER_PROPERTY, i);
            message.user_properties.add(std::get<0>(pair), std::get<1>(pair));
        }
        handler_(message);
    }

private:
    transport::MessageHandler& handler_;
};

mqtt::connect_options build_connect_options(const ConnectSettings& settings) {
    mqtt::properties props;
    props.add(mqtt::property(mqtt::property::SESSION_EXPIRY_INTERVAL,
                             static_cast<uint32_t>(settings.session_expiry_interval.count())));
    // 0 isn't a valid value, so leave the property out, which means no limit.
    if (settings.maximum_packet_size != 0) {
        props.add(mqtt::property(mqtt::property::MAXIMUM_PACKET_SIZE, settings.maximum_packet_size));
    }

    mqtt::connect_options_builder builder;
    builder.mqtt_version(MQTTVERSION_5)
        .clean_start(settings.clean_start)
        .keep_alive_interval(settings.keep_alive_interval)
        .properties(props);

    if (settings.automatic_reconnect) {
        builder.automatic_reconnect(settings.reconnect_min_interval, settings.reconnect_max_interval);
    }

    if (settings.will) {
        builder.will(mqtt::message(std::string(settings.will->topic), settings.will->payload.data(),
                                   settings.will->payload.size(), settings.will->qos, settings.will->retain));
    }
    return builder.finalize();
}

bool broker_supports_mqtt5(const mqtt::connect_response& response) {
    return response.get_mqtt_version() >= MQTTVERSION_5;
}

std::optional<uint32_t> broker_maximum_packet_size(const mqtt::connect_response& response) {
    const mqtt::properties& props = response.get_properties();
    if (!props.contains(mqtt::property::MAXIMUM_PACKET_SIZE)) {
        return std::nullopt;
    }
    return mqtt::get<uint32_t>(props, mqtt::property::MAXIMUM_PACKET_SIZE);
}

PahoTransport::PahoTransport(mqtt::async_client& client)
    : client_(client), listener_(std::make_unique<Listener>(handler_)) {
    client_.set_callback(*listener_);
}

PahoTransport::~PahoTransport() { client_.disable_callbacks(); }

bool PahoTransport::publish(const transport::MqttPublish& message) {
    if (broker_limit_ && transport::encoded_publish_size(message) > *broker_limit_) {
        return false;
    }
    try {
        mqtt::properties props;
        if (message.response_topic) {
            props.add(mqtt::property(mqtt::property::RESPONSE_TOPIC, std::string(*message.response_topic)));
        }
        if (message.correlation_data) {
            props.add(mqtt::property(mqtt::property::CORRELATION_DATA, std::string(*message.correlation_data)));
        }
        if (message.message_expiry_interval) {
            props.add(mqtt::property(mqtt::property::MESSAGE_EXPIRY_INTERVAL,
                                     static_cast<int32_t>(message.message_expiry_interval->count())));
        }
        for (const auto& user_property : message.user_properties) {
            props.add(mqtt::property(mqtt::property::USER_PROPERTY, std::string(user_property.key),
                                     std::string(user_property.value)));
        }
        auto msg = mqtt::message::create(std::string(message.topic), message.payload.data(), message.payload.size(),
                                         message.qos, message.retain, props);
        client_.publish(msg);
        return true;
    } catch (const mqtt::exception&) {
        // Never let a Paho exception escape; report failure as false.
        return false;
    }
}

// Paho throws while disconnected. Swallow it: ConnectionManager replays every subscription once reconnected.
void PahoTransport::subscribe(std::string_view topic_filter) {
    try {
        client_.subscribe(std::string(topic_filter), kDefaultQos);
    } catch (const mqtt::exception&) {
    }
}

void PahoTransport::unsubscribe(std::string_view topic_filter) {
    try {
        client_.unsubscribe(std::string(topic_filter));
    } catch (const mqtt::exception&) {
    }
}

void PahoTransport::set_message_handler(transport::MessageHandler handler) { handler_ = std::move(handler); }

Inbox::Inbox(transport::ConnectionManager& connection_manager, size_t capacity)
    : connection_manager_(connection_manager), capacity_(capacity) {}

transport::MessageHandler Inbox::handler() {
    return [this](const transport::MqttMessage& message) {
        Event event;
        event.message = message;
        push(std::move(event));
    };
}

void Inbox::on_connected() {
    Event event;
    event.kind = Event::Kind::Connected;
    push(std::move(event));
}

void Inbox::on_disconnected() {
    Event event;
    event.kind = Event::Kind::Disconnected;
    push(std::move(event));
}

void Inbox::push(Event event) {
    {
        const std::scoped_lock lock(mutex_);
        // A connection change is never dropped: missing one would leave the subscriptions unrestored.
        if (event.kind == Event::Kind::Message && events_.size() >= capacity_) {
            ++dropped_;
            return;
        }
        events_.push_back(std::move(event));
    }
    ready_.notify_one();
}

bool Inbox::wait(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex_);
    return ready_.wait_for(lock, timeout, [this] { return !events_.empty(); });
}

size_t Inbox::dropped() const {
    const std::scoped_lock lock(mutex_);
    return dropped_;
}

}  // namespace mcp::port::paho
