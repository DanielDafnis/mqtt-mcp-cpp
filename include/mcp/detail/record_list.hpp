// SPDX-License-Identifier: Apache-2.0
#pragma once
// A fixed-size list of variable-length key/value records, packed back to back with no heap use.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string_view>
#include <type_traits>

namespace mcp::detail {

/**
 * N bytes holding key/value records in insertion order; a record that doesn't fit is refused, never evicted.
 * @tparam N Total bytes of storage, headers included.
 */
template <std::size_t N>
class record_list {
    static_assert(N <= 0xFFFFFFFFu, "record_list: N must fit in 32 bits");
    // Lengths use 16 bits when the whole list fits in 64 KB, which keeps headers small on MCUs.
    using length_type = std::conditional_t<(N <= 0xFFFFu), std::uint16_t, std::uint32_t>;

public:
    /// Bytes of bookkeeping stored in front of every record.
    static constexpr std::size_t kHeaderBytes = 2 * sizeof(length_type);
    static_assert(N > kHeaderBytes, "record_list: N must leave room for at least one record");

    /// One stored record; both views point into the list and are valid until it next changes.
    struct Record {
        std::string_view key;
        std::string_view value;
    };

    /// Iterates the records in insertion order; a replaced record keeps its position.
    class const_iterator {
    public:
        const_iterator(const record_list* list, std::size_t offset) : list_(list), offset_(offset) {}
        Record operator*() const { return list_->record_at(offset_); }
        const_iterator& operator++() {
            offset_ += list_->record_bytes(offset_);
            return *this;
        }
        bool operator==(const const_iterator& other) const { return offset_ == other.offset_; }
        bool operator!=(const const_iterator& other) const { return offset_ != other.offset_; }

    private:
        const record_list* list_;
        std::size_t offset_;
    };

    record_list() noexcept = default;
    // Not copyable: callers hold views into the storage.
    record_list(const record_list&) = delete;
    record_list& operator=(const record_list&) = delete;

    /// Total bytes of storage, N.
    static constexpr std::size_t capacity_bytes() noexcept { return N; }
    /// Number of records.
    std::size_t size() const noexcept { return count_; }
    bool empty() const noexcept { return count_ == 0; }
    /// Bytes in use, headers included.
    std::size_t used_bytes() const noexcept { return used_; }

    /**
     * Stores a record, replacing the value of an existing record with the same key in place.
     * @param key The record's key; must not point into this list.
     * @param value The record's value; must not point into this list.
     * @return False, leaving the list unchanged, when it would not fit or a view points into this list.
     */
    bool assign(std::string_view key, std::string_view value) noexcept { return assign(key, {value}); }

    /**
     * Stores a record whose value is several parts joined together, so the caller needs no buffer to join them.
     * @param key The record's key; must not point into this list.
     * @param value_parts The value's parts, in order; none may point into this list.
     * @return False, leaving the list unchanged, when it would not fit or a view points into this list.
     */
    bool assign(std::string_view key, std::initializer_list<std::string_view> value_parts) noexcept {
        std::size_t value_size = 0;
        for (std::string_view part : value_parts) {
            if (overlaps(part) || part.size() > kMaxLength) {
                return false;
            }
            value_size += part.size();
        }
        if (overlaps(key) || key.size() > kMaxLength || value_size > kMaxLength) {
            return false;
        }
        const std::size_t new_bytes = kHeaderBytes + key.size() + value_size;
        const std::optional<std::size_t> existing = offset_of(key);
        const std::size_t old_bytes = existing ? record_bytes(*existing) : 0;
        if (new_bytes > N || std::size_t{used_} - old_bytes > N - new_bytes) {
            return false;
        }

        std::size_t at = used_;
        if (existing) {
            // Moves the records after this one so the new value fits exactly.
            at = *existing;
            const std::size_t after = at + old_bytes;
            if (after < used_) {
                std::memmove(buffer_ + at + new_bytes, buffer_ + after, used_ - after);
            }
            used_ = static_cast<length_type>(std::size_t{used_} - old_bytes + new_bytes);
        } else {
            used_ = static_cast<length_type>(std::size_t{used_} + new_bytes);
            ++count_;
        }
        write_length(at, key.size());
        write_length(at + sizeof(length_type), value_size);
        std::size_t write_at = at + kHeaderBytes;
        copy_in(write_at, key);
        write_at += key.size();
        for (std::string_view part : value_parts) {
            copy_in(write_at, part);
            write_at += part.size();
        }
        return true;
    }

    /**
     * Looks up a record.
     * @param key The key to find.
     * @return A view of its value, valid until the list next changes; nullopt when absent.
     */
    std::optional<std::string_view> find(std::string_view key) const noexcept {
        const std::optional<std::size_t> offset = offset_of(key);
        if (!offset) {
            return std::nullopt;
        }
        return record_at(*offset).value;
    }

    /**
     * Removes a record and closes the gap it leaves.
     * @param key The key to remove.
     * @return False when no record has that key.
     */
    bool remove(std::string_view key) noexcept {
        const std::optional<std::size_t> offset = offset_of(key);
        if (!offset) {
            return false;
        }
        const std::size_t bytes = record_bytes(*offset);
        const std::size_t after = *offset + bytes;
        if (after < used_) {
            std::memmove(buffer_ + *offset, buffer_ + after, used_ - after);
        }
        used_ = static_cast<length_type>(std::size_t{used_} - bytes);
        --count_;
        return true;
    }

    /// Removes every record.
    void clear() noexcept {
        used_ = 0;
        count_ = 0;
    }

    const_iterator begin() const noexcept { return const_iterator(this, 0); }
    const_iterator end() const noexcept { return const_iterator(this, used_); }

private:
    static constexpr std::size_t kMaxLength = std::numeric_limits<length_type>::max();

    std::size_t read_length(std::size_t at) const noexcept {
        length_type length = 0;
        std::memcpy(&length, buffer_ + at, sizeof(length));
        return length;
    }

    void write_length(std::size_t at, std::size_t length) noexcept {
        const auto value = static_cast<length_type>(length);
        std::memcpy(buffer_ + at, &value, sizeof(value));
    }

    void copy_in(std::size_t at, std::string_view text) noexcept {
        if (!text.empty()) {
            std::memcpy(buffer_ + at, text.data(), text.size());
        }
    }

    std::size_t record_bytes(std::size_t at) const noexcept {
        return kHeaderBytes + read_length(at) + read_length(at + sizeof(length_type));
    }

    Record record_at(std::size_t at) const noexcept {
        const std::size_t key_size = read_length(at);
        const std::size_t value_size = read_length(at + sizeof(length_type));
        const char* key = buffer_ + at + kHeaderBytes;
        return Record{std::string_view(key, key_size), std::string_view(key + key_size, value_size)};
    }

    std::optional<std::size_t> offset_of(std::string_view key) const noexcept {
        for (std::size_t at = 0; at < used_; at += record_bytes(at)) {
            if (record_at(at).key == key) {
                return at;
            }
        }
        return std::nullopt;
    }

    // Compares addresses as integers, since comparing pointers into different objects is unspecified.
    bool overlaps(std::string_view text) const noexcept {
        if (text.empty()) {
            return false;
        }
        const auto begin =
            reinterpret_cast<std::uintptr_t>(buffer_);  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto first =
            reinterpret_cast<std::uintptr_t>(text.data());  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
        return first < begin + N && first + text.size() > begin;
    }

    char buffer_[N] = {};
    length_type used_ = 0;
    length_type count_ = 0;
};

}  // namespace mcp::detail
