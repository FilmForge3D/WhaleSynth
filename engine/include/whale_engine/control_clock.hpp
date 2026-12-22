// Fixed control-rate grid: control values update every 32 samples, counted from the
// start of rendering and independent of how the host slices its audio blocks. A renderer
// splits each host block at the grid lines, so any block size yields identical control values.
#pragma once

#include <cstdint>

namespace whale_engine {

// 32 samples = 0.67 ms at 48 kHz: glides stay smooth, control work stays cheap.
inline constexpr int CONTROL_BLOCK_SIZE = 32;

// Tracks the position inside the current control block.
class ControlClock {
public:
    // Back to sample 0: the next sample is a control tick.
    void reset();

    // True when the next sample starts a new control block (control values are due).
    bool is_at_tick() const;

    // Samples left until the next tick, 1..CONTROL_BLOCK_SIZE.
    int samples_to_next_tick() const;

    // Moves forward by `samples`, which may cross any number of ticks.
    void advance(int samples);

    // Number of ticks passed since reset (the tick at sample 0 counts once advanced past).
    std::uint64_t tick_count() const;

private:
    int offset_ = 0;
    std::uint64_t ticks_ = 0;
};

// Duration of one control block in seconds at `sample_rate`.
inline double control_block_seconds(double sample_rate) {
    return CONTROL_BLOCK_SIZE / sample_rate;
}

}  // namespace whale_engine
