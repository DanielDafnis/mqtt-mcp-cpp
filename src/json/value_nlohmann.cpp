// SPDX-License-Identifier: Apache-2.0

#include "mcp/json/value.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <optional>
#include <stdexcept>

namespace mcp::json {

struct Value::Impl {
    nlohmann::json j;

    Impl() : j(nullptr) {}
    explicit Impl(nlohmann::json value) : j(std::move(value)) {}
};

namespace {

Type type_of(const nlohmann::json& j) {
    switch (j.type()) {
        case nlohmann::json::value_t::null:
            return Type::Null;
        case nlohmann::json::value_t::boolean:
            return Type::Bool;
        case nlohmann::json::value_t::number_integer:
            return Type::Integer;
        case nlohmann::json::value_t::number_unsigned:
            return Type::Integer;
        case nlohmann::json::value_t::number_float:
            return Type::Double;
        case nlohmann::json::value_t::string:
            return Type::String;
        case nlohmann::json::value_t::array:
            return Type::Array;
        case nlohmann::json::value_t::object:
        default:
            return Type::Object;
    }
}

}  // namespace

Value::Value() : impl_(std::make_unique<Impl>()) {}
Value::Value(std::nullptr_t) : impl_(std::make_unique<Impl>()) {}
Value::Value(bool value) : impl_(std::make_unique<Impl>(nlohmann::json(value))) {}
Value::Value(int value) : impl_(std::make_unique<Impl>(nlohmann::json(static_cast<int64_t>(value)))) {}
Value::Value(int64_t value) : impl_(std::make_unique<Impl>(nlohmann::json(value))) {}
Value::Value(double value) : impl_(std::make_unique<Impl>(nlohmann::json(value))) {}
Value::Value(const char* value) : impl_(std::make_unique<Impl>(nlohmann::json(std::string(value)))) {}
Value::Value(std::string value) : impl_(std::make_unique<Impl>(nlohmann::json(std::move(value)))) {}

Value::Value(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Value::Value(const Value& other) : impl_(std::make_unique<Impl>(*other.impl_)) {}
Value::Value(Value&& other) noexcept = default;

Value& Value::operator=(const Value& other) {
    if (this != &other) {
        impl_ = std::make_unique<Impl>(*other.impl_);
    }
    return *this;
}

Value& Value::operator=(Value&& other) noexcept = default;
Value::~Value() = default;

Value Value::make_array() { return Value(std::make_unique<Impl>(nlohmann::json::array())); }

Value Value::make_object() { return Value(std::make_unique<Impl>(nlohmann::json::object())); }

Value Value::parse(std::string_view text, std::string* error_out, bool* out_of_memory) {
    if (out_of_memory != nullptr) {
        *out_of_memory = false;
    }
    // `text` may not be null-terminated, so parse it as an iterator range.
    nlohmann::json parsed = nlohmann::json::parse(text.begin(), text.end(), /*cb=*/nullptr, /*allow_exceptions=*/false);
    if (parsed.is_discarded()) {
        if (error_out != nullptr) {
            *error_out = "invalid JSON";
        }
        return {};
    }
    return Value(std::make_unique<Impl>(std::move(parsed)));
}

std::optional<Value> Value::parse_member(std::string_view text, std::string_view key) {
    const Value whole = parse(text);
    if (!whole.is_object()) {
        return std::nullopt;
    }
    return whole.get(key);
}

Type Value::type() const { return type_of(impl_->j); }

bool Value::as_bool() const { return impl_->j.get<bool>(); }

int64_t Value::as_integer() const { return impl_->j.get<int64_t>(); }

double Value::as_double() const { return impl_->j.get<double>(); }

std::string_view Value::as_string() const { return impl_->j.get_ref<const std::string&>(); }

bool Value::contains(std::string_view key) const { return impl_->j.is_object() && impl_->j.contains(std::string(key)); }

std::optional<Value> Value::get(std::string_view key) const {
    if (!impl_->j.is_object()) {
        return std::nullopt;
    }
    auto it = impl_->j.find(std::string(key));
    if (it == impl_->j.end()) {
        return std::nullopt;
    }
    return Value(std::make_unique<Impl>(*it));
}

Value& Value::set(std::string_view key, Value value) {
    if (!impl_->j.is_object()) {
        impl_->j = nlohmann::json::object();
    }
    impl_->j[std::string(key)] = std::move(value.impl_->j);
    return *this;
}

std::vector<std::string> Value::keys() const {
    std::vector<std::string> result;
    if (impl_->j.is_object()) {
        result.reserve(impl_->j.size());
        for (auto it = impl_->j.begin(); it != impl_->j.end(); ++it) {
            result.push_back(it.key());
        }
    }
    return result;
}

std::string_view Value::key_at(size_t index) const {
    if (!impl_->j.is_object() || index >= impl_->j.size()) {
        return {};
    }
    auto it = impl_->j.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(index));
    return it.key();
}

size_t Value::size() const { return impl_->j.size(); }

Value Value::at(size_t index) const { return Value(std::make_unique<Impl>(impl_->j.at(index))); }

void Value::push_back(Value value) {
    if (!impl_->j.is_array()) {
        impl_->j = nlohmann::json::array();
    }
    impl_->j.push_back(std::move(value.impl_->j));
}

std::string Value::dump() const { return impl_->j.dump(); }

size_t Value::dump_to(char* buffer, size_t buffer_size) const {
    const std::string serialized = impl_->j.dump();
    // Include the terminating NUL when it fits, as the ArduinoJson backend does.
    const size_t copy_len = std::min(buffer_size, serialized.size() + 1);
    if (copy_len > 0) {
        std::memcpy(buffer, serialized.c_str(), copy_len);
    }
    return serialized.size();
}

bool Value::overflowed() const { return false; }

// This backend allocates through nlohmann::json itself and has no pools.
PoolStats pool_stats() { return {}; }

}  // namespace mcp::json
