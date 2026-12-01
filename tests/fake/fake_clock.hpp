// SPDX-License-Identifier: Apache-2.0
#pragma once
// A clock tests move by hand, so expiry is checked without waiting.

#include <chrono>

#include "mcp/transport/clock.hpp"

namespace mcp::test {

class FakeClock : public transport::IClock {
public:
    std::chrono::steady_clock::time_point now() const override { return now_; }
    void advance(std::chrono::milliseconds amount) { now_ += amount; }

private:
    std::chrono::steady_clock::time_point now_{std::chrono::hours(1)};
};

}  // namespace mcp::test
