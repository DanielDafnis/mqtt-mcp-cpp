// SPDX-License-Identifier: Apache-2.0
#pragma once
// A JSON value whose backing library is chosen at build time (MCP_JSON_BACKEND); no backend type ever appears
// in this header, so swapping backends needs no change to code that uses it.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mcp::json {

/// The kind of value a json::Value holds.
enum class Type {
    Null,
    Bool,
    Integer,
    Double,
    String,
    Array,
    Object,
};

/// A JSON value: null, bool, number, string, array or object. Copies are deep.
class Value {
public:
    /// Creates a null value.
    Value();
    /// Creates a null value.
    Value(std::nullptr_t);  // NOLINT(google-explicit-constructor)
    /// Creates a boolean value.
    Value(bool value);  // NOLINT(google-explicit-constructor)
    /// Creates an integer value.
    Value(int value);  // NOLINT(google-explicit-constructor)
    /// Creates an integer value.
    Value(int64_t value);  // NOLINT(google-explicit-constructor)
    /// Creates a floating-point value.
    Value(double value);  // NOLINT(google-explicit-constructor)
    /// Creates a string value by copying `value`.
    Value(const char* value);  // NOLINT(google-explicit-constructor)
    /// Creates a string value.
    Value(std::string value);  // NOLINT(google-explicit-constructor)

    /// Deep copy.
    Value(const Value& other);
    /// Takes over the other value, leaving it null.
    Value(Value&& other) noexcept;
    /// Deep copy.
    Value& operator=(const Value& other);
    /// Takes over the other value, leaving it null.
    Value& operator=(Value&& other) noexcept;
    ~Value();

    /// Creates an empty array.
    static Value make_array();
    /// Creates an empty object.
    static Value make_object();

    /**
     * Parses JSON text.
     * @param text The JSON text; it need not be null-terminated.
     * @param error_out If non-null, receives a human-readable message when parsing fails.
     * @param out_of_memory If non-null, set to true when the failure was lack of memory, not bad JSON; else false.
     * @return The parsed value, or a null value if `text` could not be parsed.
     */
    static Value parse(std::string_view text, std::string* error_out = nullptr, bool* out_of_memory = nullptr);

    /**
     * Reads one top-level member of JSON text too large to parse whole, keeping only that member in memory.
     * @param text The JSON text; it need not be null-terminated.
     * @param key The member's name.
     * @return The member; nullopt if it is absent or `text` is not a well-formed object.
     */
    static std::optional<Value> parse_member(std::string_view text, std::string_view key);

    /// The kind of value held.
    Type type() const;
    /// True for JSON null.
    bool is_null() const { return type() == Type::Null; }
    /// True for true or false.
    bool is_bool() const { return type() == Type::Bool; }
    /// True for a whole number.
    bool is_integer() const { return type() == Type::Integer; }
    /// True for a number the backend stores as floating point.
    bool is_double() const { return type() == Type::Double; }
    /// True for both integers and doubles.
    bool is_number() const { return is_integer() || is_double(); }
    /// True for a string.
    bool is_string() const { return type() == Type::String; }
    /// True for an array.
    bool is_array() const { return type() == Type::Array; }
    /// True for an object.
    bool is_object() const { return type() == Type::Object; }

    /// The boolean held; check is_bool() first.
    bool as_bool() const;
    /// The integer held; check is_integer() first.
    int64_t as_integer() const;
    /// The number held as a double; check is_number() first.
    double as_double() const;

    /**
     * The string held; check is_string() first.
     * @return A view into this value's storage, valid only while this value is alive and unchanged.
     */
    std::string_view as_string() const;

    /**
     * Checks whether an object has a key; safe to call on untrusted input of any type.
     * @param key The key to look for.
     * @return False if this is not an object or the key is missing.
     */
    bool contains(std::string_view key) const;

    /**
     * Looks up an object member; safe to call on untrusted input of any type.
     * @param key The key to look for.
     * @return A copy of the member, or nullopt if this is not an object or the key is missing.
     */
    std::optional<Value> get(std::string_view key) const;

    /**
     * Sets an object member, turning a non-object into an empty object first.
     * @param key The key to set; an existing member is replaced.
     * @param value The value to store.
     * @return This value, so calls can be chained: v.set("a", 1).set("b", 2).
     */
    Value& set(std::string_view key, Value value);

    /**
     * The keys of an object, in the backend's iteration order. Allocates; prefer key_at() on embedded targets.
     * @return The keys, or an empty vector if this is not an object.
     */
    std::vector<std::string> keys() const;

    /**
     * The key at a position in an object's iteration order.
     * @param index Position, from 0 to size() - 1.
     * @return The key, or an empty view if this is not an object or `index` is out of range.
     */
    std::string_view key_at(size_t index) const;

    /// Number of elements of an array or members of an object.
    size_t size() const;

    /**
     * An array element.
     * @param index Position, from 0 to size() - 1.
     * @return A copy of the element.
     */
    Value at(size_t index) const;

    /**
     * Appends to an array, turning a non-array into an empty array first.
     * @param value The element to append.
     */
    void push_back(Value value);

    /**
     * Serializes to compact JSON text. Allocates; prefer dump_to() on embedded targets.
     * @return The JSON text.
     */
    std::string dump() const;

    /**
     * Serializes to compact JSON text in a caller-supplied buffer.
     * @param buffer Destination; receives at most `buffer_size` bytes.
     * @param buffer_size Size of `buffer` in bytes.
     * @return Bytes the full text needs; larger than `buffer_size` means the output was truncated.
     */
    size_t dump_to(char* buffer, size_t buffer_size) const;

    /**
     * Reports whether this value, or anything copied into it, ran out of memory; the lost data can't be recovered.
     * @return True when the contents are incomplete and must not be sent; always false with an unbounded backend.
     */
    bool overflowed() const;

private:
    // Each backend's .cpp defines Impl around its own JSON type, so this header never names one.
    struct Impl;
    std::unique_ptr<Impl> impl_;

    explicit Value(std::unique_ptr<Impl> impl);
};

/// How much of the embedded JSON backend's fixed pools is in use; all zero with a backend that has none.
struct PoolStats {
    /// Values whose state sits in the value pool right now.
    size_t values_in_use = 0;
    /// The most values the pool has held at once.
    size_t values_peak = 0;
    /// Arena chunks taken from the chunk pool right now.
    size_t chunks_in_use = 0;
    /// The most chunks the pool has lent out at once.
    size_t chunks_peak = 0;
    /// Allocations that found their pool full and used the heap instead; zero means no heap use after init.
    size_t heap_fallbacks = 0;
};

/**
 * Reads the JSON pools' counters, for sizing MCP_JSON_VALUE_POOL and MCP_JSON_CHUNK_POOL.
 * @return The counters; safe to call from any thread.
 */
PoolStats pool_stats();

}  // namespace mcp::json
