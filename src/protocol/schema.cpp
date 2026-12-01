// SPDX-License-Identifier: Apache-2.0
#include "mcp/protocol/schema.hpp"

#include <string>

namespace mcp::protocol {

namespace {

json::Value scalar_schema(const char* type, std::optional<std::string_view> description) {
    json::Value v = json::Value::make_object();
    v.set("type", json::Value(type));
    if (description) {
        v.set("description", json::Value(std::string(*description)));
    }
    return v;
}

}  // namespace

namespace schema {

json::Value string_schema(std::optional<std::string_view> description) { return scalar_schema("string", description); }

json::Value integer_schema(std::optional<std::string_view> description) {
    return scalar_schema("integer", description);
}

json::Value number_schema(std::optional<std::string_view> description) { return scalar_schema("number", description); }

json::Value boolean_schema(std::optional<std::string_view> description) {
    return scalar_schema("boolean", description);
}

json::Value array_schema(json::Value items, std::optional<std::string_view> description) {
    json::Value v = scalar_schema("array", description);
    v.set("items", std::move(items));
    return v;
}

json::Value enum_schema(const Vector<String, MCP_MAX_SCHEMA_PROPERTIES>& values,
                        std::optional<std::string_view> description) {
    json::Value v = scalar_schema("string", description);
    json::Value enum_array = json::Value::make_array();
    for (auto& value : values) {
        enum_array.push_back(json::Value(std::string(value)));
    }
    v.set("enum", enum_array);
    return v;
}

}  // namespace schema

SchemaBuilder::SchemaBuilder() : schema_(json::Value::make_object()), properties_(json::Value::make_object()) {
    schema_.set("type", json::Value("object"));
}

SchemaBuilder& SchemaBuilder::description(std::string_view text) {
    schema_.set("description", json::Value(std::string(text)));
    return *this;
}

SchemaBuilder& SchemaBuilder::property(std::string_view name, json::Value property_schema, bool is_required) {
    if (is_required) {
        // Dropping or cutting a required name would quietly loosen the schema, so the builder refuses to build.
        if (required_.size() >= MCP_MAX_SCHEMA_PROPERTIES || name.size() > MCP_MAX_TOPIC_LEN) {
            overflowed_ = true;
            return *this;
        }
        required_.emplace_back(name);
    }
    properties_.set(name, std::move(property_schema));
    return *this;
}

SchemaBuilder& SchemaBuilder::required(std::string_view name, json::Value property_schema) {
    return property(name, std::move(property_schema), true);
}

SchemaBuilder& SchemaBuilder::optional(std::string_view name, json::Value property_schema) {
    return property(name, std::move(property_schema), false);
}

json::Value SchemaBuilder::build() const {
    if (overflowed_) {
        return {};
    }
    json::Value result = schema_;
    result.set("properties", properties_);
    if (!required_.empty()) {
        json::Value required_array = json::Value::make_array();
        for (const auto& name : required_) {
            required_array.push_back(json::Value(std::string(name)));
        }
        result.set("required", required_array);
    }
    return result;
}

// One pass over the schema subset schema.hpp documents; splitting it would
// scatter a single recursive walk across helpers that each re-check type.
// NOLINTNEXTLINE(readability-function-cognitive-complexity)
std::optional<String> validate_against_schema(const json::Value& schema, const json::Value& value) {
    if (!schema.is_object()) {
        return std::nullopt;
    }
    auto type_val = schema.get("type");
    const std::string_view type = (type_val && type_val->is_string()) ? type_val->as_string() : std::string_view();

    if (type == "object") {
        if (!value.is_object()) {
            return String("expected an object");
        }
        if (auto required = schema.get("required"); required && required->is_array()) {
            for (size_t i = 0; i < required->size(); ++i) {
                json::Value const item = required->at(i);
                if (item.is_string() && !value.contains(item.as_string())) {
                    String msg("missing required property \"");
                    msg += item.as_string();
                    msg += "\"";
                    return msg;
                }
            }
        }
        if (auto properties = schema.get("properties"); properties && properties->is_object()) {
            for (size_t i = 0; i < properties->size(); ++i) {
                const std::string_view key = properties->key_at(i);
                auto property_value = value.get(key);
                if (!property_value) {
                    continue;
                }
                auto property_schema = properties->get(key);
                if (!property_schema) {
                    continue;
                }
                if (auto error = validate_against_schema(*property_schema, *property_value)) {
                    String msg("property \"");
                    msg += key;
                    msg += "\": ";
                    msg += *error;
                    return msg;
                }
            }
        }
        return std::nullopt;
    }

    if (type == "array") {
        if (!value.is_array()) {
            return String("expected an array");
        }
        if (auto items = schema.get("items")) {
            for (size_t i = 0; i < value.size(); ++i) {
                if (auto error = validate_against_schema(*items, value.at(i))) {
                    String msg("item ");
                    msg += std::to_string(i);
                    msg += ": ";
                    msg += *error;
                    return msg;
                }
            }
        }
        return std::nullopt;
    }

    if (type == "string") {
        if (!value.is_string()) {
            return String("expected a string");
        }
        if (auto enum_val = schema.get("enum"); enum_val && enum_val->is_array()) {
            bool found = false;
            for (size_t i = 0; i < enum_val->size() && !found; ++i) {
                json::Value const item = enum_val->at(i);
                found = item.is_string() && item.as_string() == value.as_string();
            }
            if (!found) {
                return String("value is not one of the allowed enum values");
            }
        }
        return std::nullopt;
    }

    if (type == "integer") {
        return value.is_integer() ? std::nullopt : std::make_optional(String("expected an integer"));
    }
    if (type == "number") {
        return value.is_number() ? std::nullopt : std::make_optional(String("expected a number"));
    }
    if (type == "boolean") {
        return value.is_bool() ? std::nullopt : std::make_optional(String("expected a boolean"));
    }

    // Unknown or missing type: nothing more to check.
    return std::nullopt;
}

}  // namespace mcp::protocol
