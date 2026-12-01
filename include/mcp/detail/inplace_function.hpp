// SPDX-License-Identifier: Apache-2.0
#pragma once
// A move-only std::function replacement with inline storage; mcp::Function in the embedded profile.

#include <cstddef>
#include <type_traits>
#include <utility>

namespace mcp::detail {

template <class Signature, std::size_t StorageSize = 64, std::size_t StorageAlign = alignof(std::max_align_t)>
class inplace_function;

/// A callable stored inline; one larger than StorageSize bytes is a compile error, never a heap allocation.
template <class Ret, class... Args, std::size_t StorageSize, std::size_t StorageAlign>
class inplace_function<Ret(Args...), StorageSize, StorageAlign> {
public:
    inplace_function() noexcept = default;

    template <class F, class = std::enable_if_t<!std::is_same_v<std::decay_t<F>, inplace_function>>>
    inplace_function(F&& f) noexcept {  // NOLINT(google-explicit-constructor)
        using T = std::decay_t<F>;
        static_assert(sizeof(T) <= StorageSize, "callable too large for inplace_function's inline storage");
        static_assert(alignof(T) <= StorageAlign, "callable overaligned for inplace_function's inline storage");
        if constexpr (std::is_lvalue_reference_v<F>) {
            static_assert(std::is_nothrow_copy_constructible_v<T>,
                          "callable must be nothrow-copy-constructible when constructed from an lvalue");
        } else {
            static_assert(std::is_nothrow_move_constructible_v<T>, "callable must be nothrow-move-constructible");
        }
        ::new (static_cast<void*>(&storage_)) T(std::forward<F>(f));
        vtable_ = vtable_for<T>();
    }

    inplace_function(const inplace_function&) = delete;
    inplace_function& operator=(const inplace_function&) = delete;

    inplace_function(inplace_function&& other) noexcept { move_from(other); }
    inplace_function& operator=(inplace_function&& other) noexcept {
        if (this != &other) {
            reset();
            move_from(other);
        }
        return *this;
    }

    ~inplace_function() { reset(); }

    explicit operator bool() const noexcept { return vtable_ != nullptr; }

    Ret operator()(Args... args) const {
        return vtable_->invoke(const_cast<void*>(static_cast<const void*>(&storage_)), std::forward<Args>(args)...);
    }

private:
    struct VTable {
        Ret (*invoke)(void*, Args...);
        void (*move)(void*, void*);
        void (*destroy)(void*);
    };

    template <class T>
    static Ret invoke_impl(void* storage, Args... args) {
        return (*static_cast<T*>(storage))(std::forward<Args>(args)...);
    }
    template <class T>
    static void move_impl(void* from, void* to) {
        ::new (to) T(std::move(*static_cast<T*>(from)));
        static_cast<T*>(from)->~T();
    }
    template <class T>
    static void destroy_impl(void* storage) {
        static_cast<T*>(storage)->~T();
    }
    template <class T>
    static const VTable* vtable_for() {
        static constexpr VTable vt{&invoke_impl<T>, &move_impl<T>, &destroy_impl<T>};
        return &vt;
    }

    void move_from(inplace_function& other) noexcept {
        if (other.vtable_) {
            other.vtable_->move(&other.storage_, &storage_);
            vtable_ = other.vtable_;
            other.vtable_ = nullptr;
        }
    }
    void reset() noexcept {
        if (vtable_) {
            vtable_->destroy(&storage_);
            vtable_ = nullptr;
        }
    }

    alignas(StorageAlign) unsigned char storage_[StorageSize];
    const VTable* vtable_ = nullptr;
};

}  // namespace mcp::detail
