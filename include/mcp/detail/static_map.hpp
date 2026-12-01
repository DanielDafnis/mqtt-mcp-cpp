// SPDX-License-Identifier: Apache-2.0
#pragma once
// A fixed-capacity map with no heap use; mcp::Map in the embedded profile.

#include <cstddef>
#include <functional>
#include <utility>

#include "mcp/detail/static_vector.hpp"

namespace mcp::detail {

/// A map of at most N entries stored inline and searched linearly; inserting past N fails.
template <class Key, class T, std::size_t N, class KeyEqual = std::equal_to<Key>>
class static_map {
public:
    using value_type = std::pair<Key, T>;
    using iterator = typename static_vector<value_type, N>::iterator;
    using const_iterator = typename static_vector<value_type, N>::const_iterator;

    static constexpr std::size_t capacity() { return N; }
    std::size_t size() const noexcept { return entries_.size(); }
    bool empty() const noexcept { return entries_.empty(); }

    iterator begin() noexcept { return entries_.begin(); }
    iterator end() noexcept { return entries_.end(); }
    const_iterator begin() const noexcept { return entries_.begin(); }
    const_iterator end() const noexcept { return entries_.end(); }

    iterator find(const Key& key) noexcept {
        for (auto it = begin(); it != end(); ++it) {
            if (KeyEqual{}(it->first, key)) {
                return it;
            }
        }
        return end();
    }
    const_iterator find(const Key& key) const noexcept {
        for (auto it = begin(); it != end(); ++it) {
            if (KeyEqual{}(it->first, key)) {
                return it;
            }
        }
        return end();
    }
    bool contains(const Key& key) const noexcept { return find(key) != end(); }

    /**
     * Inserts an entry, or replaces the value of an existing key.
     * @param key The key.
     * @param value The value.
     * @return False if the key is new and the map is full.
     */
    bool insert_or_assign(const Key& key, T value) {
        auto it = find(key);
        if (it != end()) {
            it->second = std::move(value);
            return true;
        }
        return entries_.push_back(value_type(key, std::move(value)));
    }

    /// Removes the entry for `key`; returns false if there was none.
    bool erase(const Key& key) noexcept(std::is_nothrow_move_assignable_v<value_type>) { return erase_at(find(key)); }

    iterator erase(const_iterator it) noexcept(std::is_nothrow_move_assignable_v<value_type>) {
        const auto i = static_cast<std::size_t>(it - entries_.begin());
        erase_at(entries_.begin() + static_cast<std::ptrdiff_t>(i));
        return entries_.begin() + static_cast<std::ptrdiff_t>(i);
    }

private:
    bool erase_at(iterator it) noexcept(std::is_nothrow_move_assignable_v<value_type>) {
        if (it == end()) {
            return false;
        }
        for (auto next = it + 1; next != end(); ++it, ++next) {
            *it = std::move(*next);
        }
        entries_.pop_back();
        return true;
    }

    static_vector<value_type, N> entries_;
};

}  // namespace mcp::detail
