// Wind high above the ground (species plan N18), the atmosphere of whales in the air. Port of the
// prototype `tools/analysis/whale_analysis/wind.py`: one wind speed (a slow swell and gusts shared
// by both ears, a little turbulence of each ear's own) drives a broad low rush, a hiss that comes up
// in gusts and three narrow whistles at edges. The level is the long-term stereo RMS whatever the
// gust control says. Accumulating, block-size independent, deterministic per seed, no allocation.
#pragma once

#include <whale_engine/control_clock.hpp>
#include <whale_engine/random.hpp>
#include <whale_engine/slow_noise.hpp>
#include <whale_engine/smoothed_value.hpp>
#include <whale_engine/state_variable_filter.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace whale_engine {

// A level at or under this value switches the wind off (process() leaves the buffers alone).
inline constexpr double WIND_SILENT_DB = -120.0;
inline constexpr std::size_t WIND_WHISTLES = 3;

struct WindSettings {
    double level_db = WIND_SILENT_DB;   // long-term stereo RMS in dBFS
    double gust = 0.15;                 // 0 = steady, 1 = stormy (N18b: default 0.5 -> 0.15)
};

class Wind {
public:
    void prepare(double sample_rate, std::uint64_t seed);
    // New level and gust, reached within 0.2 s.
    void set(const WindSettings& settings);
    // Adds `samples` of stereo wind.
    void process(float* left, float* right, int samples);

private:
    // One filtered part of the wind and its amplitude, ramped between control ticks.
    struct Part {
        StateVariableFilter filter{};
        double gain = 0.0;
        double step = 0.0;
        // Aims the ramp at `target` for the next control block.
        void aim(double target);
        // Current amplitude; moves the ramp on.
        double next_gain();
    };
    struct Ear {
        SlowNoise own{};
        StateVariableFilter low_cut{};
        Part body{};
        Part hiss{};
    };
    struct Whistle {
        SlowNoise wander{};
        Part part{};
    };

    // Sets the slow noises to the current gust.
    void _configure_gust();
    // Moves speed, filters and amplitudes one control tick on.
    void _control_tick();
    // Renders the next control block into the buffers.
    void _render_block();

    double sample_rate_ = 48000.0;
    WindSettings settings_{};
    Random speed_random_{0};
    Random noise_random_{0};
    SmoothedValue level_{};   // linear gain
    SmoothedValue gust_{};
    SlowNoise swell_{};
    SlowNoise gusts_{};
    std::array<Ear, 2> ears_{};
    std::array<Whistle, WIND_WHISTLES> whistles_{};
    std::array<std::array<float, CONTROL_BLOCK_SIZE>, 2> buffer_{};
    int read_ = CONTROL_BLOCK_SIZE;   // position in the buffers; at the end = empty
};

}  // namespace whale_engine
