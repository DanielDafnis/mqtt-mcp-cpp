// SPDX-License-Identifier: Apache-2.0
#pragma once
// Random-number source for JSON-RPC request ids, injectable so an MCU can use its hardware RNG and tests can
// use a fixed seed. Not cryptographic: it only makes ids hard to guess blindly; see SECURITY.md.

#include <cstdint>
#include <string_view>

namespace mcp::transport {

/// A source of random 64-bit values; implement it to use a hardware RNG.
class IRandom {
public:
    virtual ~IRandom() = default;

    /**
     * The next random value.
     * @return A value spread across the full 64-bit range.
     */
    virtual uint64_t next() = 0;
};

/// The SplitMix64 generator: tiny, portable and allocation-free, identical on desktop and MCU.
class SplitMix64Random : public IRandom {
public:
    /**
     * Creates a generator.
     * @param seed The starting state; see seed_from().
     */
    explicit SplitMix64Random(uint64_t seed) : state_(seed) {}

    uint64_t next() override {
        state_ += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

private:
    uint64_t state_;
};

/**
 * Builds a seed so devices flashed with the same image still produce different ids.
 * @param tick A time or tick count; a reboot at the same tick repeats the sequence.
 * @param device_id This device's id.
 * @return The seed.
 */
inline uint64_t seed_from(uint64_t tick, std::string_view device_id) {
    uint64_t hash = 0xCBF29CE484222325ULL;
    for (char c : device_id) {
        hash ^= static_cast<uint64_t>(static_cast<unsigned char>(c));
        hash *= 0x100000001B3ULL;
    }
    return SplitMix64Random{hash ^ tick}.next();
}

}  // namespace mcp::transport
