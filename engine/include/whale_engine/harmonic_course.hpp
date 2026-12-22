// Course of a voice's level and of its overtones over one unit (species plan N12d). In the
// recordings overtones set in later than the fundamental, flicker and fade earlier, and one of two
// voices may start late; a fixed spectrum cannot show that. Two breakpoint curves in dB over the
// unit's normalised time: one for the whole voice, one for harmonics 2..n (higher ones follow it
// more strongly with the spread), plus slow random flicker of every overtone and of the voice.
// Advances once per control tick; the sources ramp the gains across the block. Off = unity,
// and a voice without a course renders bit-identically to before.
#pragma once

#include <whale_engine/random.hpp>
#include <whale_engine/slow_noise.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace whale_engine {

inline constexpr int MAX_COURSE_POINTS = 8;
// Harmonics a course can shape (the oscillator bank's MAX_PARTIALS).
inline constexpr int MAX_COURSE_HARMONICS = 32;

struct CoursePoint {
    double time = 0.0;   // 0..1 of the unit's sounding part
    double db = 0.0;
};

// Breakpoints joined by straight lines in dB; no points = 0 dB throughout.
struct CourseCurve {
    std::array<CoursePoint, MAX_COURSE_POINTS> points{};
    int count = 0;
};

struct CourseSettings {
    CourseCurve level{};             // the whole voice
    CourseCurve overtones{};         // harmonics 2..n, on top of the spectrum's levels
    double overtone_spread = 0.0;    // harmonic n follows the curve (1 + spread x log2(n / 2)) times
    double flicker_db = 0.0;         // sd of each overtone's own slow level noise
    double level_flicker_db = 0.0;   // sd of the voice's slow level noise
    double flicker_hz = 6.0;         // corner of both noises

    // True when any part of the course does something.
    [[nodiscard]] bool is_active() const;
};

// Level of `curve` at `time` in dB; the end values hold outside the points.
double course_db(const CourseCurve& curve, double time);

// Linear gain per harmonic; index 0 (the fundamental) is always 1.
using HarmonicGains = std::array<double, MAX_COURSE_HARMONICS>;

class HarmonicCourse {
public:
    // Sets the sample rate and the random stream; the next advance() starts without smoothing.
    void prepare(double sample_rate, std::uint64_t seed);

    // Moves to normalised time `time`; steps between joined units are smoothed over about 10 ms.
    void advance(const CourseSettings& settings, double time);

    // Gains for the sources, null while the course is and was inactive.
    [[nodiscard]] const HarmonicGains* gains() const { return is_shaping_ ? &gains_ : nullptr; }

    // Linear level of the whole voice.
    [[nodiscard]] double level() const { return level_; }

private:
    Random random_{0};
    double tick_rate_hz_ = 1500.0;
    double glide_ = 1.0;
    HarmonicGains gains_{};
    double level_ = 1.0;
    std::array<SlowNoise, MAX_COURSE_HARMONICS> flicker_{};   // index 0 = the voice level's noise
    double configured_hz_ = 0.0;
    bool is_shaping_ = false;
    bool is_first_ = true;
};

}  // namespace whale_engine
