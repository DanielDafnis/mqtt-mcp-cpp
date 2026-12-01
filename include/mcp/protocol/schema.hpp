// SPDX-License-Identifier: Apache-2.0
#pragma once
// Builds and checks tool schemas using a small JSON Schema subset: basic types, enum, required, description and
// items. Other keywords ($ref, oneOf, patterns, bounds...) aren't supported; validate those in the handler.

#include <optional>
#include <string>
#include <string_view>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"

namespace mcp::protocol {

// Schema fragments for single values and arrays, used as property or items schemas.
namespace schema {

/**
 * Schema for a string value.
 * @param description Shown to callers; optional.
 * @return The schema fragment.
 */
json::Value string_schema(std::optional<std::string_view> description = std::nullopt);

/**
 * Schema for a whole-number value.
 * @param description Shown to callers; optional.
 * @return The schema fragment.
 */
json::Value integer_schema(std::optional<std::string_view> description = std::nullopt);

/**
 * Schema for a numeric value that may have a fractional part.
 * @param description Shown to callers; optional.
 * @return The schema fragment.
 */
json::Value number_schema(std::optional<std::string_view> description = std::nullopt);

/**
 * Schema for a true/false value.
 * @param description Shown to callers; optional.
 * @return The schema fragment.
 */
json::Value boolean_schema(std::optional<std::string_view> description = std::nullopt);

/**
 * Schema for an array.
 * @param items Schema every element must match.
 * @param description Shown to callers; optional.
 * @return The schema fragment.
 */
json::Value array_schema(json::Value items, std::optional<std::string_view> description = std::nullopt);

/**
 * Schema for a string restricted to a fixed set of values.
 * @param values The allowed values; at most MCP_MAX_SCHEMA_PROPERTIES.
 * @param description Shown to callers; optional.
 * @return The schema fragment.
 */
json::Value enum_schema(const Vector<String, MCP_MAX_SCHEMA_PROPERTIES>& values,
                        std::optional<std::string_view> description = std::nullopt);

}  // namespace schema

/// Builds a `type: "object"` schema, the form a tool's input and output schemas must have.
class SchemaBuilder {
public:
    /// Starts an object schema with no properties.
    SchemaBuilder();

    /**
     * Sets the schema's description.
     * @param text The description.
     * @return This builder, for chaining.
     */
    SchemaBuilder& description(std::string_view text);

    /**
     * Adds a property.
     * @param name The property (argument) name.
     * @param property_schema Its schema, e.g. schema::string_schema().
     * @param is_required Whether callers must supply it.
     * @return This builder, for chaining.
     */
    SchemaBuilder& property(std::string_view name, json::Value property_schema, bool is_required = false);

    /**
     * Adds a property callers must supply; past MCP_MAX_SCHEMA_PROPERTIES of them, the builder overflows.
     * @param name The property (argument) name; one longer than MCP_MAX_TOPIC_LEN overflows the builder.
     * @param property_schema Its schema, e.g. mcp::boolean().
     * @return This builder, for chaining.
     */
    SchemaBuilder& required(std::string_view name, json::Value property_schema);

    /**
     * Adds a property callers may leave out.
     * @param name The property (argument) name.
     * @param property_schema Its schema, e.g. mcp::integer().
     * @return This builder, for chaining.
     */
    SchemaBuilder& optional(std::string_view name, json::Value property_schema);

    /// The finished schema, or null if overflowed(); add_tool() refuses a null schema.
    json::Value build() const;

    /// True if a required property could not be kept, so the schema would accept calls that omit it.
    bool overflowed() const { return overflowed_; }

private:
    json::Value schema_;
    json::Value properties_;
    Vector<String, MCP_MAX_SCHEMA_PROPERTIES> required_;
    bool overflowed_ = false;
};

/**
 * Checks a value against a schema; depth follows the schema's nesting, so untrusted input can't exhaust the stack.
 * @param schema A well-formed schema built with this file's helpers.
 * @param value The value to check.
 * @return An error message if invalid, or nullopt if valid.
 */
std::optional<String> validate_against_schema(const json::Value& schema, const json::Value& value);

}  // namespace mcp::protocol
