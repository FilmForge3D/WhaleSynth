// ControlClock and SmoothedValue: control values independent of the host block size.
#include <whale_engine/control_clock.hpp>
#include <whale_engine/smoothed_value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

using whale_engine::ControlClock;
using whale_engine::SmoothedValue;

namespace {

constexpr int TOTAL_SAMPLES = 48000;

// Runs a host loop in blocks of `block_size` and records the control value at every tick.
// The target changes at tick 10 and tick 200, as a renderer would on parameter events.
std::vector<double> _control_values(int block_size) {
    ControlClock clock;
    SmoothedValue value;
    value.set_ramp_ticks(16);
    value.reset(1.0);
    std::vector<double> recorded;
    int done = 0;
    while (done < TOTAL_SAMPLES) {
        int left_in_block = std::min(block_size, TOTAL_SAMPLES - done);
        while (left_in_block > 0) {
            if (clock.is_at_tick()) {
                const auto tick = clock.tick_count();
                if (tick == 10) value.set_target(5.0);
                if (tick == 200) value.set_target(-2.0);
                recorded.push_back(value.advance_tick());
            }
            const int chunk = std::min(left_in_block, clock.samples_to_next_tick());
            clock.advance(chunk);
            left_in_block -= chunk;
            done += chunk;
        }
    }
    return recorded;
}

}  // namespace

TEST_CASE("Control values are identical for host block sizes 1, 64, 512 and 1013") {
    const std::vector<double> reference = _control_values(1);
    CHECK(reference.size() == TOTAL_SAMPLES / whale_engine::CONTROL_BLOCK_SIZE);
    for (const int block_size : {64, 512, 1013}) {
        CAPTURE(block_size);
        CHECK(_control_values(block_size) == reference);
    }
}

TEST_CASE("Smoothed value ramps linearly, lands on the target and resets") {
    SmoothedValue value;
    value.set_ramp_ticks(4);
    value.reset(0.0);
    value.set_target(1.0);
    CHECK(value.advance_tick() == 0.25);
    CHECK(value.advance_tick() == 0.5);
    value.advance_tick();
    CHECK(value.advance_tick() == 1.0);
    CHECK(value.advance_tick() == 1.0);
    value.set_target(3.0);
    value.advance_tick();
    value.reset(-1.0);
    CHECK(value.advance_tick() == -1.0);
    CHECK(value.target() == -1.0);
}

TEST_CASE("Control clock counts ticks across large advances") {
    ControlClock clock;
    CHECK(clock.is_at_tick());
    clock.advance(100);
    CHECK(clock.tick_count() == 3);
    CHECK(clock.samples_to_next_tick() == 28);
    clock.reset();
    CHECK(clock.tick_count() == 0);
}
