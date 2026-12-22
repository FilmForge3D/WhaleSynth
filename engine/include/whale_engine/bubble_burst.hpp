// The whale's bubble unit (plan G7): for the unit's duration, bubbles start as a Poisson process
// whose rate swells as a bell to `rate_per_s` in the middle (mean about a third of it), each a BubbleRing (the ambience's bubble sound) with a radius drawn
// log-uniformly from radius_low_mm up to a bound that grows with the bell towards radius_peak_mm, pitch at Minnaert and power growing with r^2 as
// in the ambience. Mono, so the voice sends it through distance, echo and pan like its calls; not
// transposed, the bubbles already sound in the audible range. Deterministic per seed, block-size
// independent, no allocation after prepare().
#pragma once

#include <whale_engine/bubble_ring.hpp>
#include <whale_engine/random.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace whale_engine {

// Rings sounding at once. A ring lasts at most 0.4 s, so the loader's top rate of 100 per second
// keeps about 40 in flight; a full pool skips the new bubble.
inline constexpr std::size_t BUBBLE_BURST_MAX_RINGS = 64;

// Bubble part of a unit (profile unit entry "bubbles"); `is_active` false = an ordinary call.
struct BubbleSettings {
    bool is_active = false;
    double rate_per_s = 20.0;   // peak rate in the middle of the unit
    double radius_low_mm = 2.0;
    double radius_high_mm = 6.0;
    // Upper radius at the dense middle (H7: much air at once = large, low bubbles); the upper bound
    // moves log-wise from radius_high_mm at the edges to this with the bell. 0 = radius_high_mm.
    double radius_peak_mm = 0.0;
    double level_db = -20.0;   // first-period power of a bubble at radius_low_mm, dB re full scale
};

class BubbleBurst {
public:
    void prepare(double sample_rate, std::uint64_t seed);
    // Schedules bubbles of `settings` for `duration_s`; with `is_audible` false it draws the same
    // bubbles but adds nothing (G7 switch off = silence of the same length).
    void start(const BubbleSettings& settings, double duration_s, bool is_audible);
    // Adds `samples` samples of the sounding rings to `output`.
    void render(float* output, int samples);
    // True while new bubbles may still start (the unit's duration has not passed).
    [[nodiscard]] bool is_running() const { return elapsed_ < duration_samples_; }
    // Diagnostics since prepare(): bubbles started (also inaudible ones), bubbles skipped for a full pool.
    [[nodiscard]] std::uint64_t bubbles_started() const { return started_; }
    [[nodiscard]] std::uint64_t bubbles_dropped() const { return dropped_; }

private:
    struct Ring {
        int remaining = 0;   // 0 = slot free
        BubbleRing ring{};
        double amplitude = 0.0;
    };

    void _spawn(double bell_share);
    void _render_rings(float* output, int samples);

    double sample_rate_ = 48000.0;
    Random random_{0};
    BubbleSettings settings_{};
    bool is_audible_ = true;
    double elapsed_ = 0.0;            // samples since start() (whole numbers)
    double duration_samples_ = 0.0;
    double next_start_ = 0.0;         // sample (since start) of the next bubble
    std::uint64_t started_ = 0;
    std::uint64_t dropped_ = 0;
    std::array<Ring, BUBBLE_BURST_MAX_RINGS> rings_{};
};

}  // namespace whale_engine
