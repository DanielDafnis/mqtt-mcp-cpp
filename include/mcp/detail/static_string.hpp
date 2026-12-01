// SPDX-License-Identifier: Apache-2.0
#pragma once
// A fixed-capacity string with no heap use; mcp::String and mcp::Payload in the embedded profile.

#include <cstddef>
#include <cstring>
#include <string_view>

namespace mcp::detail {

/// A string of at most N characters stored inline; longer input is truncated and flagged, never allocated.
template <std::size_t N>
class static_string {
public:
    static constexpr std::size_t capacity() { return N; }

    static_string() noexcept = default;
    static_string(std::string_view text) noexcept { assign(text); }  // NOLINT(google-explicit-constructor)
    static_string(const char* text) noexcept
        : static_string(std::string_view(text)) {}  // NOLINT(google-explicit-constructor)

    static_string(const static_string&) noexcept = default;
    static_string(static_string&&) noexcept = default;
    static_string& operator=(const static_string&) noexcept = default;
    static_string& operator=(static_string&&) noexcept = default;
    ~static_string() = default;

    /**
     * Replaces the contents, truncating to N characters.
     * @param text The new contents.
     * @return False if `text` had to be truncated.
     */
    bool assign(std::string_view text) noexcept {
        const std::size_t n = text.size() > N ? N : text.size();
        if (n > 0) {
            std::memmove(data_, text.data(), n);
        }
        len_ = n;
        data_[len_] = '\0';
        overflowed_ = text.size() > N;
        return !overflowed_;
    }

    /**
     * Appends text, truncating at N characters.
     * @param text The text to append.
     * @return False if the string has overflowed since the last assign().
     */
    bool append(std::string_view text) noexcept {
        const std::size_t room = N - len_;
        const std::size_t n = text.size() > room ? room : text.size();
        if (n > 0) {
            std::memmove(data_ + len_, text.data(), n);
        }
        len_ += n;
        data_[len_] = '\0';
        if (text.size() > n) {
            overflowed_ = true;
        }
        return !overflowed_;
    }
    static_string& operator+=(std::string_view text) noexcept {
        append(text);
        return *this;
    }

    std::size_t size() const noexcept { return len_; }
    bool empty() const noexcept { return len_ == 0; }
    /// True if the most recent assign() (or constructor), or any append() since, had to truncate.
    bool overflowed() const noexcept { return overflowed_; }

    /// The buffer, for writing up to N characters directly; follow with commit().
    char* data_for_direct_write() noexcept { return data_; }
    /**
     * Sets the length after writing through data_for_direct_write().
     * @param written Characters needed; more than N marks the string as overflowed.
     */
    void commit(std::size_t written) noexcept {
        len_ = written > N ? N : written;
        data_[len_] = '\0';
        overflowed_ = written > N;
    }

    const char* c_str() const noexcept { return data_; }
    const char* data() const noexcept { return data_; }
    std::string_view view() const noexcept { return std::string_view(data_, len_); }
    operator std::string_view() const noexcept { return view(); }  // NOLINT(google-explicit-constructor)

    friend bool operator==(const static_string& a, const static_string& b) noexcept { return a.view() == b.view(); }
    friend bool operator!=(const static_string& a, const static_string& b) noexcept { return !(a == b); }
    friend bool operator==(const static_string& a, std::string_view b) noexcept { return a.view() == b; }
    friend bool operator==(std::string_view a, const static_string& b) noexcept { return a == b.view(); }
    friend bool operator!=(const static_string& a, std::string_view b) noexcept { return !(a == b); }
    friend bool operator!=(std::string_view a, const static_string& b) noexcept { return !(a == b); }
    friend bool operator==(const static_string& a, const char* b) noexcept { return a.view() == std::string_view(b); }
    friend bool operator==(const char* a, const static_string& b) noexcept { return std::string_view(a) == b.view(); }
    friend bool operator!=(const static_string& a, const char* b) noexcept { return !(a == b); }
    friend bool operator!=(const char* a, const static_string& b) noexcept { return !(a == b); }

private:
    char data_[N + 1] = {};
    std::size_t len_ = 0;
    bool overflowed_ = false;
};

}  // namespace mcp::detail
