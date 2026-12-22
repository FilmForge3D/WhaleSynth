// Waves of a stormy sea around the boat. Port of the prototype
// `tools/analysis/whale_analysis/waves.py`: a rush of rolling waves heard from above, breaking waves
// that throw up spray in a strong storm, and the dull rumble of the same waves under water. The
// three go into separate outputs because the boat's microphones hear them under different
// conditions. Accumulating, block-size independent, deterministic per seed, no allocation.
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

// A level at or under this value switches the waves off (process() leaves the buffers alone).
inline constexpr double WAVES_SILENT_DB = -120.0;
// Breaking waves sounding at once; a further one is left out.
inline constexpr std::size_t MAX_BREAKERS = 8;

struct WaveSettings {
    double level_db = WAVES_SILENT_DB;   // long-term stereo RMS of the rush in dBFS before its low cut (0.6-1.1 dB); the rest hangs on it
    double storm = 0.0;                  // 0 = calm swell, 1 = storm: denser waves, breakers, spray
};

// Share of the full spray at strength `storm`: 0 up to a threshold, 1 in a strong storm. The picture
// uses it too, so that spray is seen when it is heard.
double spray_share(double storm);

struct WaveOutput {
    float* left = nullptr;
    float* right = nullptr;
};

class Waves {
public:
    void prepare(double sample_rate, std::uint64_t seed);
    // New level and strength, reached within half a second.
    void set(const WaveSettings& settings);
    // Adds `samples` to the rush (air), the breakers with their spray (air) and the rumble (water).
    void process(const WaveOutput& rush, const WaveOutput& surf, const WaveOutput& rumble, int samples);

private:
    // A filter and its amplitude, ramped between control ticks.
    struct Part {
        StateVariableFilter filter{};
        double gain = 0.0;
        double step = 0.0;
        // Aims at noise of `power` through a filter that lets `bandwidth` (share of white noise) pass.
        void aim(double power, double bandwidth);
        double next_gain();
    };
    struct Ear {
        SlowNoise own{};
        StateVariableFilter low_cut{};
        Part rush{};
        Part rumble{};
    };
    // One breaking wave on its way.
    struct Breaker {
        struct Side {
            StateVariableFilter low_cut{};
            Part surf{};
            Part spray{};
            Part rumble{};
            double pan = 1.0;   // of the noise both ears share
        };
        bool is_active = false;
        double time_s = 0.0;
        double rise_s = 1.0;
        double fall_s = 1.0;
        double strength = 1.0;
        std::array<Side, 2> sides{};
    };

    void _start_breaker();
    void _aim_breaker(Breaker& breaker, double level_power, double storm);
    // Moves swell, breakers, filters and amplitudes one control tick on.
    void _control_tick();
    // Renders the next control block into the buffers.
    void _render_block();

    double sample_rate_ = 48000.0;
    WaveSettings settings_{};
    Random motion_random_{0};
    Random noise_random_{0};
    SmoothedValue level_{};   // linear gain
    SmoothedValue storm_{};
    SlowNoise swell_{};
    std::array<Ear, 2> ears_{};
    std::array<Breaker, MAX_BREAKERS> breakers_{};
    double wait_s_ = 0.0;   // until the next breaker
    using Buffer = std::array<std::array<float, CONTROL_BLOCK_SIZE>, 2>;
    Buffer rush_{};
    Buffer surf_{};
    Buffer rumble_{};
    int read_ = CONTROL_BLOCK_SIZE;   // position in the buffers; at the end = empty
};

}  // namespace whale_engine
