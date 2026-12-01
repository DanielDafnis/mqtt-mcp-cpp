// SPDX-License-Identifier: Apache-2.0
#pragma once
// A fixed-size ring of variable-length key/value records, oldest first, with no heap use.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string_view>
#include <type_traits>

namespace mcp::detail {

/**
 * N bytes of storage holding variable-length records (key, value, timestamp); when full, the oldest are dropped.
 * @tparam N Total bytes of storage, headers included; one record can never be larger than this.
 */
template <std::size_t N>
class record_ring {
    static_assert(N <= 0xFFFFFFFFu, "record_ring: N must fit in 32 bits");
    // Lengths use 16 bits when the whole ring fits in 64 KB, which keeps headers small on MCUs.
    using length_type = std::conditional_t<(N <= 0xFFFFu), std::uint16_t, std::uint32_t>;

public:
    /// Bytes of bookkeeping stored in front of every record.
    static constexpr std::size_t kHeaderBytes = 2 * sizeof(length_type) + sizeof(std::int64_t) + 1;
    static_assert(N > kHeaderBytes, "record_ring: N must leave room for at least one record");

    /// A writable area for one record's value, open until commit() or cancel().
    struct Reservation {
        /// Where to write the value; null when reserve() failed.
        char* data = nullptr;
        /// How many bytes may be written at data.
        std::size_t capacity = 0;
        /// True when the reservation succeeded.
        explicit operator bool() const noexcept { return data != nullptr; }
    };

    record_ring() noexcept = default;
    // Not copyable or movable: an open Reservation points into this object's storage.
    record_ring(const record_ring&) = delete;
    record_ring& operator=(const record_ring&) = delete;

    /// Total bytes of storage, N.
    static constexpr std::size_t capacity_bytes() noexcept { return N; }

    /**
     * The largest value a record can ever hold, reached when the ring is empty.
     * @param key_size Length of the record's key.
     * @return The byte limit, or 0 when the key alone does not fit.
     */
    static constexpr std::size_t max_value_size(std::size_t key_size) noexcept {
        if (key_size > kMaxLength || key_size > N - kHeaderBytes) {
            return 0;
        }
        const std::size_t room = N - kHeaderBytes - key_size;
        return room < kMaxLength ? room : kMaxLength;
    }

    /// Number of live records (removed and expired ones are not counted).
    std::size_t size() const noexcept { return live_; }
    /// True when there is no live record.
    bool empty() const noexcept { return live_ == 0; }

    /// Bytes from the oldest record to the newest, including removed records not yet reclaimed.
    std::size_t used_bytes() const noexcept {
        if (count_ == 0) {
            return 0;
        }
        const std::size_t head = head_;
        const std::size_t tail = tail_;
        return head > tail ? head - tail : N - tail + head;
    }

    /**
     * Opens space for a new record, dropping the oldest records (live or not) until it fits.
     * @param key The new record's key; copied immediately, so it may point anywhere, including into this ring.
     * @param min_value_size The least value space the caller needs.
     * @return The value area, possibly larger than asked; empty when it can never fit or a reservation is open.
     */
    Reservation reserve(std::string_view key, std::size_t min_value_size) noexcept {
        if (pending_ || key.size() > kMaxLength || key.size() > N - kHeaderBytes ||
            min_value_size > N - kHeaderBytes - key.size() || min_value_size > kMaxLength) {
            return {};
        }
        const std::size_t need = kHeaderBytes + key.size() + min_value_size;

        Space space;
        while (!find_space(need, space)) {
            drop_oldest();
        }

        // memmove, not memcpy: `key` may overlap the area being written.
        if (!key.empty()) {
            std::memmove(buffer_ + space.start + kHeaderBytes, key.data(), key.size());
        }
        const std::size_t room = space.contiguous - kHeaderBytes - key.size();

        pending_ = true;
        pending_start_ = static_cast<length_type>(space.start);
        pending_wrap_ = space.wrap;
        pending_key_size_ = static_cast<length_type>(key.size());
        pending_capacity_ = static_cast<length_type>(room < kMaxLength ? room : kMaxLength);
        return Reservation{buffer_ + space.start + kHeaderBytes + key.size(), pending_capacity_};
    }

    /**
     * Stores the open reservation as a record; an older live record with the same key is removed.
     * @param value_size Bytes actually written at Reservation::data.
     * @param timestamp The record's time, compared by expire().
     * @return False, closing the reservation without storing it, when none is open or value_size exceeds its capacity.
     */
    bool commit(std::size_t value_size, std::int64_t timestamp) noexcept {
        if (!pending_) {
            return false;
        }
        pending_ = false;
        if (value_size > pending_capacity_) {
            return false;
        }

        const std::string_view key(buffer_ + pending_start_ + kHeaderBytes, pending_key_size_);
        mark_dead_if([&](const Header&, std::string_view record_key) { return record_key == key; });

        if (count_ == 0) {
            // Everything older went away while the reservation was open: this record becomes the oldest.
            tail_ = pending_start_;
        } else if (pending_wrap_ && N - std::size_t{head_} >= kHeaderBytes) {
            // A record that wrapped leaves a marker at the old head, unless fewer than kHeaderBytes remain there.
            write_header(head_, Header{0, 0, 0, kWrap});
        }
        write_header(pending_start_, Header{pending_key_size_, static_cast<length_type>(value_size), timestamp, kLive});
        head_ = static_cast<length_type>(std::size_t{pending_start_} + kHeaderBytes + pending_key_size_ + value_size);
        ++count_;
        ++live_;
        reclaim_front();
        return true;
    }

    /// Closes the open reservation without storing anything; records it dropped stay dropped.
    void cancel() noexcept { pending_ = false; }

    /**
     * Looks up the live record with this key.
     * @param key The key to match exactly.
     * @return A view of its value inside the ring, valid until the next reserve(), remove(), expire() or clear().
     */
    std::optional<std::string_view> find(std::string_view key) const noexcept {
        std::optional<std::string_view> found;
        visit([&](std::size_t pos, const Header& header) {
            if (header.state == kLive && key_at(pos, header) == key) {
                found = std::string_view(buffer_ + pos + kHeaderBytes + header.key_size, header.value_size);
            }
        });
        return found;
    }

    /**
     * Removes the live record with this key; its space is reused once every older record is gone too.
     * @param key The key to match exactly.
     * @return True when a record was removed.
     */
    bool remove(std::string_view key) noexcept {
        const std::size_t removed =
            mark_dead_if([&](const Header&, std::string_view record_key) { return record_key == key; });
        reclaim_front();
        return removed != 0;
    }

    /**
     * Removes every live record whose age has reached max_age.
     * @param now The current time, in the same unit as the timestamps given to commit().
     * @param max_age Records with now - timestamp >= max_age are removed.
     * @return The number of records removed.
     */
    std::size_t expire(std::int64_t now, std::int64_t max_age) noexcept {
        const std::size_t removed =
            mark_dead_if([&](const Header& header, std::string_view) { return now - header.timestamp >= max_age; });
        reclaim_front();
        return removed;
    }

    /// Drops every record and any open reservation.
    void clear() noexcept {
        head_ = tail_ = count_ = live_ = 0;
        pending_ = false;
    }

    /**
     * Walks the storage and checks every record is in bounds and the counters agree; meant for tests.
     * @return True when the internal state is consistent.
     */
    bool check_invariants() const noexcept {
        if (count_ == 0) {
            return head_ == tail_ && head_ <= N && live_ == 0;
        }
        std::size_t pos = tail_;
        std::size_t live = 0;
        bool wrapped = false;
        for (std::size_t i = 0; i < count_; ++i) {
            const std::size_t at = resolve(pos);
            if (at != pos) {
                if (wrapped || at != 0) {
                    return false;
                }
                wrapped = true;
            }
            if (N - at < kHeaderBytes) {
                return false;
            }
            const Header header = read_header(at);
            if (header.state != kLive && header.state != kDead) {
                return false;
            }
            const std::size_t record_size = kHeaderBytes + header.key_size + header.value_size;
            if (record_size > N - at) {
                return false;
            }
            pos = at + record_size;
            // After wrapping, records must stay below the oldest one.
            if (wrapped && pos > tail_) {
                return false;
            }
            live += header.state == kLive ? 1 : 0;
        }
        return pos == head_ && live == live_;
    }

private:
    static constexpr std::size_t kMaxLength = std::numeric_limits<length_type>::max();
    static constexpr std::uint8_t kLive = 1;
    static constexpr std::uint8_t kDead = 2;
    static constexpr std::uint8_t kWrap = 3;

    // Field offsets in the packed on-buffer header.
    static constexpr std::size_t kKeySizeOffset = 0;
    static constexpr std::size_t kValueSizeOffset = sizeof(length_type);
    static constexpr std::size_t kTimestampOffset = 2 * sizeof(length_type);
    static constexpr std::size_t kStateOffset = kTimestampOffset + sizeof(std::int64_t);

    struct Header {
        length_type key_size;
        length_type value_size;
        std::int64_t timestamp;
        std::uint8_t state;
    };

    struct Space {
        std::size_t start = 0;
        std::size_t contiguous = 0;
        bool wrap = false;
    };

    // Headers are copied byte-wise, so records need no alignment and no padding.
    Header read_header(std::size_t pos) const noexcept {
        Header header{};
        std::memcpy(&header.key_size, buffer_ + pos + kKeySizeOffset, sizeof(header.key_size));
        std::memcpy(&header.value_size, buffer_ + pos + kValueSizeOffset, sizeof(header.value_size));
        std::memcpy(&header.timestamp, buffer_ + pos + kTimestampOffset, sizeof(header.timestamp));
        std::memcpy(&header.state, buffer_ + pos + kStateOffset, sizeof(header.state));
        return header;
    }

    void write_header(std::size_t pos, const Header& header) noexcept {
        std::memcpy(buffer_ + pos + kKeySizeOffset, &header.key_size, sizeof(header.key_size));
        std::memcpy(buffer_ + pos + kValueSizeOffset, &header.value_size, sizeof(header.value_size));
        std::memcpy(buffer_ + pos + kTimestampOffset, &header.timestamp, sizeof(header.timestamp));
        std::memcpy(buffer_ + pos + kStateOffset, &header.state, sizeof(header.state));
    }

    void write_state(std::size_t pos, std::uint8_t state) noexcept {
        std::memcpy(buffer_ + pos + kStateOffset, &state, sizeof(state));
    }

    std::string_view key_at(std::size_t pos, const Header& header) const noexcept {
        return std::string_view(buffer_ + pos + kHeaderBytes, header.key_size);
    }

    // Where the record expected at `pos` really starts: 0 if the end of storage or a wrap marker is there.
    std::size_t resolve(std::size_t pos) const noexcept {
        if (N - pos < kHeaderBytes || read_header(pos).state == kWrap) {
            return 0;
        }
        return pos;
    }

    // Calls f(position, header) for every record, oldest first; stops early if a header points out of bounds.
    template <class F>
    void visit(F&& f) const noexcept {
        std::size_t pos = tail_;
        for (std::size_t i = 0; i < count_; ++i) {
            pos = resolve(pos);
            const Header header = read_header(pos);
            const std::size_t record_size = kHeaderBytes + header.key_size + header.value_size;
            if (record_size > N - pos) {
                return;
            }
            f(pos, header);
            pos += record_size;
        }
    }

    // Marks every live record matching pred(header, key) as dead; returns how many.
    template <class Pred>
    std::size_t mark_dead_if(Pred&& pred) noexcept {
        std::size_t marked = 0;
        visit([&](std::size_t pos, const Header& header) {
            if (header.state == kLive && pred(header, key_at(pos, header))) {
                write_state(pos, kDead);
                ++marked;
            }
        });
        live_ = static_cast<length_type>(live_ - marked);
        return marked;
    }

    // Finds `need` contiguous free bytes: after the newest record, or wrapped to the start of storage.
    bool find_space(std::size_t need, Space& space) noexcept {
        if (count_ == 0) {
            head_ = tail_ = 0;
            space = Space{0, N, false};
            return true;
        }
        const std::size_t head = head_;
        const std::size_t tail = tail_;
        if (head > tail) {
            if (N - head >= need) {
                space = Space{head, N - head, false};
                return true;
            }
            if (tail >= need) {
                space = Space{0, tail, true};
                return true;
            }
            return false;
        }
        // Wrapped (or exactly full when head == tail): the only free run is between them.
        if (tail - head >= need) {
            space = Space{head, tail - head, false};
            return true;
        }
        return false;
    }

    // Removes the oldest record whatever its state; only called with count_ > 0.
    void drop_oldest() noexcept {
        const std::size_t pos = resolve(tail_);
        const Header header = read_header(pos);
        if (header.state == kLive) {
            --live_;
        }
        --count_;
        if (count_ == 0) {
            // Stay put rather than rewinding to 0, so an open reservation's position remains valid.
            tail_ = head_;
            return;
        }
        tail_ = static_cast<length_type>(resolve(pos + kHeaderBytes + header.key_size + header.value_size));
    }

    // Frees the space of dead records at the old end, stopping at the first live one.
    void reclaim_front() noexcept {
        while (count_ > 0 && read_header(resolve(tail_)).state == kDead) {
            drop_oldest();
        }
    }

    // Positions and counts never exceed N, so they share the header's length type.
    char buffer_[N];
    length_type head_ = 0;
    length_type tail_ = 0;
    // Records stored, removed ones included, and how many of them are live.
    length_type count_ = 0;
    length_type live_ = 0;
    length_type pending_start_ = 0;
    length_type pending_key_size_ = 0;
    length_type pending_capacity_ = 0;
    bool pending_ = false;
    bool pending_wrap_ = false;
};

}  // namespace mcp::detail
