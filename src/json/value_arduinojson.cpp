// SPDX-License-Identifier: Apache-2.0

#include "mcp/json/value.hpp"

#include "mcp/config.hpp"

// Small 16-slot variant pools instead of the default 128/256: an MCP message needs only tens of slots and
// every Value owns its own document.
#define ARDUINOJSON_POOL_CAPACITY 16
#include <ArduinoJson.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <new>
#include <utility>

namespace mcp::json {

namespace {

static_assert(MCP_JSON_VALUE_POOL > 0 && MCP_JSON_CHUNK_POOL > 0, "JSON pools need at least one slot each");

// A fixed set of equal-sized slots claimed through an atomic bitmap, so any thread may allocate and free. When
// every slot is taken, callers fall back to the heap and the fallback is counted.
template <size_t SlotBytes, size_t Count>
class SlotPool {
public:
    constexpr SlotPool() = default;

    void* allocate() noexcept {
        for (size_t word = 0; word < kWords; ++word) {
            const uint32_t usable = usable_bits(word);
            uint32_t taken = used_[word].load(std::memory_order_relaxed);
            while ((~taken & usable) != 0) {
                const uint32_t free_bits = ~taken & usable;
                const uint32_t bit = free_bits & (~free_bits + 1U);
                if (used_[word].compare_exchange_weak(taken, taken | bit, std::memory_order_acquire,
                                                      std::memory_order_relaxed)) {
                    record_in_use();
                    return storage_ + (word * 32 + bit_index(bit)) * SlotBytes;
                }
            }
        }
        fallbacks_.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }

    // Compares addresses as integers, since comparing pointers into different objects is unspecified.
    bool owns(const void* ptr) const noexcept {
        const auto begin =
            reinterpret_cast<std::uintptr_t>(storage_);  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto address =
            reinterpret_cast<std::uintptr_t>(ptr);  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
        return address >= begin && address < begin + sizeof(storage_);
    }

    void release(void* ptr) noexcept {
        const auto offset = static_cast<size_t>(static_cast<unsigned char*>(ptr) - storage_);
        const size_t slot = offset / SlotBytes;
        used_[slot / 32].fetch_and(~(uint32_t{1} << (slot % 32)), std::memory_order_release);
        in_use_.fetch_sub(1, std::memory_order_relaxed);
    }

    size_t in_use() const noexcept { return in_use_.load(std::memory_order_relaxed); }
    size_t peak() const noexcept { return peak_.load(std::memory_order_relaxed); }
    size_t fallbacks() const noexcept { return fallbacks_.load(std::memory_order_relaxed); }

private:
    static constexpr size_t kWords = (Count + 31) / 32;

    // Bits past Count in the last word are never handed out.
    static constexpr uint32_t usable_bits(size_t word) {
        const size_t remaining = Count - word * 32;
        return remaining >= 32 ? 0xFFFFFFFFU : (uint32_t{1} << remaining) - 1U;
    }

    static size_t bit_index(uint32_t bit) {
        size_t index = 0;
        while ((bit >>= 1U) != 0) {
            ++index;
        }
        return index;
    }

    void record_in_use() noexcept {
        const size_t now = in_use_.fetch_add(1, std::memory_order_relaxed) + 1;
        size_t peak = peak_.load(std::memory_order_relaxed);
        while (now > peak && !peak_.compare_exchange_weak(peak, now, std::memory_order_relaxed)) {
        }
    }

    alignas(std::max_align_t) unsigned char storage_[SlotBytes * Count] = {};
    std::atomic<uint32_t> used_[kWords] = {};
    std::atomic<size_t> in_use_{0};
    std::atomic<size_t> peak_{0};
    std::atomic<size_t> fallbacks_{0};
};

// The arena's standard chunk, and its pool slot: the chunk header plus that many bytes of data.
constexpr size_t kChunkBytes = 512;
constexpr size_t kChunkSlotBytes = kChunkBytes + 64;
SlotPool<kChunkSlotBytes, MCP_JSON_CHUNK_POOL> g_chunk_pool;

// Per-Value arena that grows in heap chunks, capped at MCP_MAX_PAYLOAD_BYTES in total. Each block records its
// size, since ArduinoJson doesn't always reallocate its most recent block.
class ChunkedArenaAllocator : public ArduinoJson::Allocator {
public:
    ChunkedArenaAllocator() = default;
    ChunkedArenaAllocator(const ChunkedArenaAllocator&) = delete;
    ChunkedArenaAllocator& operator=(const ChunkedArenaAllocator&) = delete;
    ChunkedArenaAllocator(ChunkedArenaAllocator&&) = delete;
    ChunkedArenaAllocator& operator=(ChunkedArenaAllocator&&) = delete;
    virtual ~ChunkedArenaAllocator() {
        while (head_ != nullptr) {
            Chunk* next = head_->next;
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            auto* raw = reinterpret_cast<unsigned char*>(head_);
            head_->~Chunk();
            if (g_chunk_pool.owns(raw)) {
                g_chunk_pool.release(raw);
            } else {
                delete[] raw;
            }
            head_ = next;
        }
    }

    void* allocate(size_t size) override { return bump(size); }

    // Individual frees are no-ops; every chunk goes when the Value does.
    void deallocate(void* /*ptr*/) override {}

    void* reallocate(void* ptr, size_t new_size) override {
        if (ptr == nullptr) {
            return bump(new_size);
        }
        BlockHeader* header = header_before(ptr);
        if (is_last_block(ptr)) {
            // The most recent block can shrink or grow in place, which is what
            // lets ArduinoJson's shrinkToFit() hand pool memory back.
            const long long delta =
                static_cast<long long>(align_up(new_size)) - static_cast<long long>(align_up(header->size));
            if (delta <= 0 || (static_cast<size_t>(delta) <= head_->capacity - head_->used &&
                               static_cast<size_t>(delta) <= MCP_MAX_PAYLOAD_BYTES - requested_)) {
                head_->used = static_cast<size_t>(static_cast<long long>(head_->used) + delta);
                requested_ = static_cast<size_t>(static_cast<long long>(requested_) + delta);
                header->size = new_size;
                return ptr;
            }
        }
        if (new_size <= header->size) {
            header->size = new_size;
            return ptr;
        }
        void* new_ptr = bump(new_size);
        if (new_ptr == nullptr) {
            return nullptr;
        }
        std::memcpy(new_ptr, ptr, header->size);
        return new_ptr;
    }

private:
    struct BlockHeader {
        size_t size;
    };
    struct Chunk {
        Chunk* next;
        size_t capacity;
        size_t used;
    };
    static size_t align_up(size_t n) {
        const size_t alignment = alignof(std::max_align_t);
        return (n + alignment - 1) / alignment * alignment;
    }

    static unsigned char* data_of(Chunk* chunk) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        return reinterpret_cast<unsigned char*>(chunk) + align_up(sizeof(Chunk));
    }

    // Returns null when the arena is full; ArduinoJson turns that into its overflow flag, reported by parse().
    void* bump(size_t size) {
        const size_t total = align_up(sizeof(BlockHeader)) + align_up(size);
        if (total > MCP_MAX_PAYLOAD_BYTES - requested_) {
            return nullptr;
        }
        if (head_ == nullptr || total > head_->capacity - head_->used) {
            const size_t capacity = total > kChunkBytes ? total : kChunkBytes;
            // A standard-size chunk comes from the pool; a larger one, or one past the pool, from the heap.
            unsigned char* raw = nullptr;
            if (align_up(sizeof(Chunk)) + capacity <= kChunkSlotBytes) {
                raw = static_cast<unsigned char*>(g_chunk_pool.allocate());
            }
            if (raw == nullptr) {
                raw = new (std::nothrow) unsigned char[align_up(sizeof(Chunk)) + capacity];
            }
            if (raw == nullptr) {
                return nullptr;
            }
            head_ = new (raw) Chunk{head_, capacity, 0};
        }
        unsigned char* block = data_of(head_) + head_->used;
        head_->used += total;
        requested_ += total;
        auto* header = reinterpret_cast<BlockHeader*>(block);
        header->size = size;
        return block + align_up(sizeof(BlockHeader));
    }

    bool is_last_block(void* ptr) const {
        if (head_ == nullptr) {
            return false;
        }
        const BlockHeader* header = header_before(ptr);
        return static_cast<unsigned char*>(ptr) + align_up(header->size) == data_of(head_) + head_->used;
    }

    static BlockHeader* header_before(void* ptr) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        return reinterpret_cast<BlockHeader*>(reinterpret_cast<unsigned char*>(ptr) - align_up(sizeof(BlockHeader)));
    }

    Chunk* head_ = nullptr;
    size_t requested_ = 0;
};

// True if anything other than whitespace follows the first JSON value in `text`. ArduinoJson ignores trailing
// content, so parse() uses this to reject a payload holding more than one value.
bool has_trailing_content_after_first_value(std::string_view text) {
    size_t i = 0;
    auto is_ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    auto skip_ws = [&]() {
        while (i < text.size() && is_ws(text[i])) {
            ++i;
        }
    };
    auto skip_string = [&]() {
        // Precondition: text[i] == '"'.
        ++i;
        while (i < text.size() && text[i] != '"') {
            i += (text[i] == '\\' && i + 1 < text.size()) ? 2 : 1;
        }
        if (i < text.size()) {
            ++i;  // closing quote
        }
    };

    skip_ws();
    if (i >= text.size()) {
        return false;
    }

    if (text[i] == '{' || text[i] == '[') {
        int depth = 0;
        do {
            if (text[i] == '"') {
                skip_string();
                continue;
            }
            if (text[i] == '{' || text[i] == '[') {
                ++depth;
            } else if (text[i] == '}' || text[i] == ']') {
                --depth;
            }
            ++i;
        } while (i < text.size() && depth > 0);
    } else if (text[i] == '"') {
        skip_string();
    } else {
        // number / true / false / null: runs until a JSON delimiter.
        while (i < text.size() && !is_ws(text[i]) && text[i] != ',' && text[i] != '}' && text[i] != ']') {
            ++i;
        }
    }

    skip_ws();
    return i < text.size();
}

Type type_of(ArduinoJson::JsonDocument& doc) {
    // Check integer before double: ArduinoJson stores them as distinct types, matching the nlohmann backend.
    if (doc.isNull()) {
        return Type::Null;
    }
    if (doc.is<bool>()) {
        return Type::Bool;
    }
    if (doc.is<int64_t>()) {
        return Type::Integer;
    }
    if (doc.is<double>()) {
        return Type::Double;
    }
    if (doc.is<const char*>()) {
        return Type::String;
    }
    if (doc.is<ArduinoJson::JsonArrayConst>()) {
        return Type::Array;
    }
    if (doc.is<ArduinoJson::JsonObjectConst>()) {
        return Type::Object;
    }
    return Type::Null;
}

}  // namespace

namespace {

// Mirrors Value::Impl's layout, so the pool can be sized here without naming the private type.
struct ImplLayout {
    ChunkedArenaAllocator allocator;
    ArduinoJson::JsonDocument doc;
    bool lost_data;
};

constexpr size_t kImplSlotBytes =
    (sizeof(ImplLayout) + alignof(std::max_align_t) - 1) / alignof(std::max_align_t) * alignof(std::max_align_t);
SlotPool<kImplSlotBytes, MCP_JSON_VALUE_POOL> g_value_pool;

}  // namespace

struct Value::Impl {
    // Every Value's state comes from a fixed pool, so building and dropping values doesn't fragment the heap.
    static void* operator new(size_t size);
    static void operator delete(void* ptr) noexcept;

    // Declared before doc, because doc uses the allocator while it is destroyed.
    ChunkedArenaAllocator allocator;
    ArduinoJson::JsonDocument doc{&allocator};
    // ArduinoJson's overflow flag belongs to one document and a copy doesn't inherit it, so this carries it along.
    bool lost_data = false;

    void note_write(bool source_lost_data = false) { lost_data = lost_data || source_lost_data || doc.overflowed(); }
};

void* Value::Impl::operator new(size_t size) {
    static_assert(sizeof(Impl) <= kImplSlotBytes, "ImplLayout must match Value::Impl");
    if (size <= kImplSlotBytes) {
        if (void* slot = g_value_pool.allocate()) {
            return slot;
        }
    }
    return ::operator new(size);
}

void Value::Impl::operator delete(void* ptr) noexcept {
    if (g_value_pool.owns(ptr)) {
        g_value_pool.release(ptr);
    } else {
        ::operator delete(ptr);
    }
}

PoolStats pool_stats() {
    PoolStats stats;
    stats.values_in_use = g_value_pool.in_use();
    stats.values_peak = g_value_pool.peak();
    stats.chunks_in_use = g_chunk_pool.in_use();
    stats.chunks_peak = g_chunk_pool.peak();
    stats.heap_fallbacks = g_value_pool.fallbacks() + g_chunk_pool.fallbacks();
    return stats;
}

Value::Value() : impl_(std::make_unique<Impl>()) {}
Value::Value(std::nullptr_t) : impl_(std::make_unique<Impl>()) {}

Value::Value(bool value) : impl_(std::make_unique<Impl>()) { impl_->doc.set(value); }

Value::Value(int value) : impl_(std::make_unique<Impl>()) { impl_->doc.set(static_cast<int64_t>(value)); }

Value::Value(int64_t value) : impl_(std::make_unique<Impl>()) { impl_->doc.set(value); }

Value::Value(double value) : impl_(std::make_unique<Impl>()) { impl_->doc.set(value); }

Value::Value(const char* value) : impl_(std::make_unique<Impl>()) {
    // ArduinoJson copies a `const char*` into the arena itself, so no intermediate std::string is needed.
    impl_->doc.set(value);
    impl_->note_write();
}

Value::Value(std::string value) : impl_(std::make_unique<Impl>()) {
    impl_->doc.set(value);
    impl_->note_write();
}

Value::Value(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Value::Value(const Value& other) : impl_(std::make_unique<Impl>()) {
    impl_->doc.set(other.impl_->doc);
    impl_->note_write(other.impl_->lost_data);
}

Value::Value(Value&& other) noexcept = default;

Value& Value::operator=(const Value& other) {
    if (this != &other) {
        impl_ = std::make_unique<Impl>();
        impl_->doc.set(other.impl_->doc);
        impl_->note_write(other.impl_->lost_data);
    }
    return *this;
}

Value& Value::operator=(Value&& other) noexcept = default;
Value::~Value() = default;

Value Value::make_array() {
    auto impl = std::make_unique<Impl>();
    impl->doc.to<ArduinoJson::JsonArray>();
    return Value(std::move(impl));
}

Value Value::make_object() {
    auto impl = std::make_unique<Impl>();
    impl->doc.to<ArduinoJson::JsonObject>();
    return Value(std::move(impl));
}

Value Value::parse(std::string_view text, std::string* error_out, bool* out_of_memory) {
    if (out_of_memory != nullptr) {
        *out_of_memory = false;
    }
    auto impl = std::make_unique<Impl>();
    // Uses the pointer-and-length overload, since `text` may not be null-terminated; strings are copied into the
    // document rather than pointing into `text`.
    ArduinoJson::DeserializationError err = ArduinoJson::deserializeJson(impl->doc, text.data(), text.size());
    if (!err && has_trailing_content_after_first_value(text)) {
        err = ArduinoJson::DeserializationError::InvalidInput;
    }
    if (err) {
        if (error_out != nullptr) {
            *error_out = err.c_str();
        }
        if (out_of_memory != nullptr) {
            *out_of_memory = err == ArduinoJson::DeserializationError::NoMemory;
        }
        return Value();
    }
    // ArduinoJson flags arena exhaustion instead of failing, so report it as a parse error rather than lose data.
    if (impl->doc.overflowed()) {
        if (error_out != nullptr) {
            *error_out = "JSON document exceeded capacity";
        }
        if (out_of_memory != nullptr) {
            *out_of_memory = true;
        }
        return Value();
    }
    return Value(std::move(impl));
}

namespace {
// Copies `key` into a null-terminated stack buffer for ArduinoJson's lookup APIs; keys longer than
// MCP_MAX_TOPIC_LEN are truncated.
const char* key_cstr(std::string_view key, char (&buf)[MCP_MAX_TOPIC_LEN + 1]) {
    const size_t n = key.size() < MCP_MAX_TOPIC_LEN ? key.size() : MCP_MAX_TOPIC_LEN;
    std::memcpy(buf, key.data(), n);
    buf[n] = '\0';
    return buf;
}
}  // namespace

std::optional<Value> Value::parse_member(std::string_view text, std::string_view key) {
    char buf[MCP_MAX_TOPIC_LEN + 1];
    const auto filter = std::make_unique<Impl>();
    filter->doc[key_cstr(key, buf)] = true;

    // The filter makes ArduinoJson skip everything else without storing it, however large that is.
    auto impl = std::make_unique<Impl>();
    const ArduinoJson::DeserializationError err = ArduinoJson::deserializeJson(
        impl->doc, text.data(), text.size(), ArduinoJson::DeserializationOption::Filter(filter->doc));
    if (err || impl->doc.overflowed() || has_trailing_content_after_first_value(text)) {
        return std::nullopt;
    }
    return Value(std::move(impl)).get(key);
}

Type Value::type() const { return type_of(impl_->doc); }

bool Value::as_bool() const { return impl_->doc.as<bool>(); }

int64_t Value::as_integer() const { return impl_->doc.as<int64_t>(); }

double Value::as_double() const { return impl_->doc.as<double>(); }

std::string_view Value::as_string() const {
    // Points into this Value's own document; valid only while the Value is alive.
    const char* s = impl_->doc.as<const char*>();
    return s != nullptr ? std::string_view(s) : std::string_view();
}

bool Value::contains(std::string_view key) const {
    if (!impl_->doc.is<ArduinoJson::JsonObjectConst>()) {
        return false;
    }
    char buf[MCP_MAX_TOPIC_LEN + 1];
    // A missing key reads as an unbound variant and an explicit null as a bound one; is<T>() can't tell them apart.
    return !impl_->doc.as<ArduinoJson::JsonObjectConst>()[key_cstr(key, buf)].isUnbound();
}

std::optional<Value> Value::get(std::string_view key) const {
    if (!impl_->doc.is<ArduinoJson::JsonObjectConst>()) {
        return std::nullopt;
    }
    char buf[MCP_MAX_TOPIC_LEN + 1];
    const ArduinoJson::JsonVariantConst child = impl_->doc.as<ArduinoJson::JsonObjectConst>()[key_cstr(key, buf)];
    if (child.isUnbound()) {
        return std::nullopt;
    }
    // Deep-copies the child into its own document, like the nlohmann backend.
    auto child_impl = std::make_unique<Impl>();
    child_impl->doc.set(child);
    child_impl->note_write(impl_->lost_data);
    return Value(std::move(child_impl));
}

Value& Value::set(std::string_view key, Value value) {
    if (!impl_->doc.is<ArduinoJson::JsonObjectConst>()) {
        // Turns a non-object into an empty object first, like the nlohmann backend.
        impl_->doc.to<ArduinoJson::JsonObject>();
    }
    char buf[MCP_MAX_TOPIC_LEN + 1];
    impl_->doc[key_cstr(key, buf)].set(value.impl_->doc.as<ArduinoJson::JsonVariantConst>());
    impl_->note_write(value.impl_->lost_data);
    return *this;
}

std::vector<std::string> Value::keys() const {
    std::vector<std::string> result;
    if (!impl_->doc.is<ArduinoJson::JsonObjectConst>()) {
        return result;
    }
    ArduinoJson::JsonObjectConst obj = impl_->doc.as<ArduinoJson::JsonObjectConst>();
    result.reserve(obj.size());
    // Keys are returned literally, in insertion order.
    for (ArduinoJson::JsonPairConst kvp : obj) {
        result.emplace_back(kvp.key().c_str());
    }
    return result;
}

std::string_view Value::key_at(size_t index) const {
    if (!impl_->doc.is<ArduinoJson::JsonObjectConst>()) {
        return {};
    }
    size_t i = 0;
    for (const ArduinoJson::JsonPairConst kvp : impl_->doc.as<ArduinoJson::JsonObjectConst>()) {
        if (i++ == index) {
            return kvp.key().c_str();
        }
    }
    return {};
}

size_t Value::size() const { return impl_->doc.size(); }

Value Value::at(size_t index) const {
    auto child_impl = std::make_unique<Impl>();
    if (impl_->doc.is<ArduinoJson::JsonArrayConst>()) {
        ArduinoJson::JsonArrayConst arr = impl_->doc.as<ArduinoJson::JsonArrayConst>();
        if (index < arr.size()) {
            child_impl->doc.set(arr[index]);
        }
    }
    child_impl->note_write(impl_->lost_data);
    // Returns null for an out-of-range index instead of throwing like nlohmann's at().
    return Value(std::move(child_impl));
}

void Value::push_back(Value value) {
    if (!impl_->doc.is<ArduinoJson::JsonArrayConst>()) {
        impl_->doc.to<ArduinoJson::JsonArray>();
    }
    impl_->doc.add(value.impl_->doc.as<ArduinoJson::JsonVariantConst>());
    impl_->note_write(value.impl_->lost_data);
}

bool Value::overflowed() const { return impl_->lost_data; }

std::string Value::dump() const {
    std::string out;
    ArduinoJson::serializeJson(impl_->doc, out);
    return out;
}

size_t Value::dump_to(char* buffer, size_t buffer_size) const {
    // Serializes straight into `buffer` with no heap use. On truncation, measures the full length without
    // allocating, so the return value is always the full required size.
    const size_t written = ArduinoJson::serializeJson(impl_->doc, buffer, buffer_size);
    return written < buffer_size ? written : ArduinoJson::measureJson(impl_->doc);
}

}  // namespace mcp::json
