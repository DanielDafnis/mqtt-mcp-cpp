// SPDX-License-Identifier: Apache-2.0
#pragma once
// Monotonic time source used by the core instead of steady_clock directly, so an MCU can supply a hardware
// timer and tests can control "now".

#include <chrono>

namespace mcp::transport {

/// A monotonic clock; implement it to supply your own time source.
class IClock {
public:
    virtual ~IClock() = default;

    /**
     * The current time.
     * @return A monotonic time point; only differences between calls are meaningful.
     */
    virtual std::chrono::steady_clock::time_point now() const = 0;
};

/// The default clock for desktop and SBC builds: std::chrono::steady_clock.
class SteadyClock : public IClock {
public:
    std::chrono::steady_clock::time_point now() const override { return std::chrono::steady_clock::now(); }
};

}  // namespace mcp::transport
