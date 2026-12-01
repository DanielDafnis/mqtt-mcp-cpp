// SPDX-License-Identifier: Apache-2.0
#pragma once
// A fixed-capacity vector with no heap use; mcp::Vector in the embedded profile.

#include <cstddef>
#include <initializer_list>
#include <new>
#include <type_traits>
#include <utility>

namespace mcp::detail {

/// A vector of at most N elements stored inline; adding past N fails instead of allocating.
template <class T, std::size_t N>
class static_vector {
    static_assert(std::is_nothrow_move_constructible_v<T>,
                  "static_vector requires a nothrow-move-constructible T: "
                  "the copy/move paths below have no rollback if construction throws");

public:
    using value_type = T;
    using iterator = T*;
    using const_iterator = const T*;

    static_vector() noexcept = default;

    static_vector(std::initializer_list<T> init) noexcept(std::is_nothrow_copy_constructible_v<T>) {
        for (const auto& v : init) {
            push_back(v);
        }
    }

    static_vector(const static_vector& other) noexcept(std::is_nothrow_copy_constructible_v<T>) {
        for (const auto& v : other) {
            push_back(v);
        }
    }
    static_vector(static_vector&& other) noexcept(std::is_nothrow_move_constructible_v<T>) {
        for (auto& v : other) {
            push_back(std::move(v));
        }
        other.clear();
    }
    static_vector& operator=(const static_vector& other) noexcept(std::is_nothrow_copy_constructible_v<T>) {
        if (this != &other) {
            clear();
            for (const auto& v : other) {
                push_back(v);
            }
        }
        return *this;
    }
    static_vector& operator=(static_vector&& other) noexcept(std::is_nothrow_move_constructible_v<T>) {
        if (this != &other) {
            clear();
            for (auto& v : other) {
                push_back(std::move(v));
            }
            other.clear();
        }
        return *this;
    }
    ~static_vector() { clear(); }

    static constexpr std::size_t capacity() { return N; }
    std::size_t size() const noexcept { return size_; }
    bool empty() const noexcept { return size_ == 0; }
    /// True when no more elements fit.
    bool full() const noexcept { return size_ == N; }

    /// Appends a copy; returns false (and changes nothing) when full.
    bool push_back(const T& value) { return emplace_back(value); }
    /// Appends by move; returns false (and changes nothing) when full.
    bool push_back(T&& value) { return emplace_back(std::move(value)); }

    /**
     * Constructs an element at the end.
     * @param args Constructor arguments for T.
     * @return False (nothing constructed, container unchanged) when full.
     */
    template <class... A>
    bool emplace_back(A&&... args) {
        if (size_ == N) {
            return false;
        }
        ::new (static_cast<void*>(ptr(size_))) T(std::forward<A>(args)...);
        ++size_;
        return true;
    }

    void pop_back() noexcept {
        if (size_ == 0) {
            return;
        }
        --size_;
        ptr(size_)->~T();
    }

    // Single-element erase, in terms of the range overload below.
    iterator erase(iterator pos) noexcept(std::is_nothrow_move_assignable_v<T>) { return erase(pos, pos + 1); }

    iterator erase(iterator first, iterator last) noexcept(std::is_nothrow_move_assignable_v<T>) {
        if (first == last) {
            return first;
        }
        iterator write = first;
        for (iterator read = last; read != end(); ++read, ++write) {
            *write = std::move(*read);
        }
        for (iterator it = write; it != end(); ++it) {
            it->~T();
        }
        size_ = static_cast<std::size_t>(write - begin());
        return first;
    }

    void clear() noexcept {
        for (std::size_t i = 0; i < size_; ++i) {
            ptr(i)->~T();
        }
        size_ = 0;
    }

    T& operator[](std::size_t i) noexcept { return *ptr(i); }
    const T& operator[](std::size_t i) const noexcept { return *ptr(i); }
    T& front() noexcept { return *ptr(0); }
    T& back() noexcept { return *ptr(size_ - 1); }

    iterator begin() noexcept { return ptr(0); }
    iterator end() noexcept { return ptr(size_); }
    const_iterator begin() const noexcept { return ptr(0); }
    const_iterator end() const noexcept { return ptr(size_); }

private:
    T* ptr(std::size_t i) noexcept { return reinterpret_cast<T*>(&storage_) + i; }
    const T* ptr(std::size_t i) const noexcept { return reinterpret_cast<const T*>(&storage_) + i; }

    std::aligned_storage_t<sizeof(T) * (N == 0 ? 1 : N), alignof(T)> storage_;
    std::size_t size_ = 0;
};

}  // namespace mcp::detail
