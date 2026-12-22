// Slow granular delay (species plan N19, structure choice NS4): the star whale's space. The voice
// runs into a buffer of 8 s; long, soft grains read it back from scattered delays, some of them
// shifted in pitch, and part of their sum goes into the buffer again, so a call dissolves into a
// cloud. Sits in WhaleVoice between the renderer and the propagation, so it affects one whale only.
// With mix 0 it passes the signal through bit-identically and costs nothing. Mono, own random
// numbers, per-sample state only (block-size independent), no allocation after prepare().
#pragma once

#include <whale_engine/random.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace whale_engine {

inline constexpr double GRANULAR_BUFFER_S = 8.0;
// Grains sounding at once: the loader's top density x longest grain is 20/s x 2 s = 40, and the
// uneven starts (down to half the mean interval) stay below twice the mean only briefly.
inline constexpr std::size_t GRANULAR_MAX_GRAINS = 64;

// Profile entry "environment.grains".
struct GranularSettings {
    double mix = 0.0;               // 0 = off, 1 = grains only (equal-power crossfade)
    double length_s = 0.8;          // of a grain (Hann window)
    double density_per_s = 5.0;     // grains started per second
    double delay_s = 1.5;           // shortest delay a grain reads from
    double spread_s = 2.5;          // each grain adds 0..spread to it
    double feedback = 0.4;          // 0..0.95, share of the grains that enters the buffer again
    double shift_semitones = 0.0;   // pitch of the shifted grains
    double shift_share = 0.0;       // 0..1: how many grains are shifted
};

class GranularDelay {
public:
    // Allocates the buffer.
    void prepare(double sample_rate, std::uint64_t seed);
    // New settings from the next grain on; the mix glides there.
    void set(const GranularSettings& settings);
    // Replaces `samples` samples by dry plus grains.
    void process(float* signal, int samples);
    // Diagnostics: grains since prepare().
    [[nodiscard]] std::uint64_t grains_started() const { return started_; }

private:
    struct Grain {
        double position = 0.0;   // in the buffer, samples since it was first written
        double step = 1.0;       // playing speed
        int age = 0;
        int length = 0;          // 0 = slot free
    };

    // Starts a grain and draws the time of the next one.
    void _start_grain();
    // Sum of all grains at the current sample.
    double _next_grains();
    // Buffer value at `position`, 0 before its first sample.
    double _read(double position) const;

    double sample_rate_ = 48000.0;
    Random random_{0};
    GranularSettings settings_{};
    std::vector<float> buffer_;
    std::int64_t written_ = 0;        // samples written since the effect came on
    double until_next_grain_ = 0.0;
    double mix_ = 0.0;
    double mix_step_ = 0.0;           // most the mix moves per sample
    std::array<Grain, GRANULAR_MAX_GRAINS> grains_{};
    std::uint64_t started_ = 0;
};

}  // namespace whale_engine
