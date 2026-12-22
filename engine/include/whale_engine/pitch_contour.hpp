// Pitch contour of one unit (synthesis §2.1): a breakpoint curve over the unit's duration
// plus vibrato, jitter and register jumps. The curve is in semitones relative to a base
// frequency; the modulations act on top of it. Advanced once per control tick.
#pragma once

#include <whale_engine/random.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace whale_engine {

// How a segment travels from one breakpoint to the next.
enum class CurveShape : std::uint8_t {
    linear,       // straight line in Hz
    exponential,  // straight line in semitones (constant musical speed)
    bezier,       // cubic Bézier ease-in-out in semitones (slow start and end)
    overshoot,    // N4: fast start, passes the target by ~10 % of the step, settles onto it
};

// One support point: normalised time 0..1 within the unit and pitch in semitones.
struct Breakpoint {
    double time = 0.0;
    double semitones = 0.0;
    CurveShape shape_to_next = CurveShape::exponential;
};

// Synthesis §2.1: 2–6 breakpoints per whale unit; N4 raises it to 16 for dolphin signature
// whistles, whose contours need about 10–16 points.
inline constexpr std::size_t MAX_BREAKPOINTS = 16;

// N4: most loops of one contour in a unit (signature whistles repeat 2–10 loops). N13a: 64 for
// seal trills and cascades (a 13 s trill at 5 figures per second).
inline constexpr int MAX_CONTOUR_REPEATS = 64;

// Everything the contour needs for one unit.
struct ContourSettings {
    std::array<Breakpoint, MAX_BREAKPOINTS> points{};
    std::size_t point_count = 2;
    double base_hz = 200.0;
    double duration_s = 1.0;
    double vibrato_rate_hz = 4.0;       // synthesis §2.1: 2–6 Hz
    double vibrato_depth_semitones = 0.0;
    double vibrato_fade_s = 0.3;        // fade in at the start and out at the end
    double jitter_fraction = 0.003;     // synthesis §2.1: 0.1–1 %
    double jump_rate_per_s = 0.0;       // expected register jumps per second
    double jump_semitones = 12.0;
    double jump_hold_s = 0.15;
    int repeat_count = 1;               // N4: the curve runs this many times over duration_s
    // N13a repetition with drift (Weddell cascade, walrus ou-ou, grey whale pong-pong):
    double repeat_step_semitones = 0.0; // each loop is shifted by this much against the one before
    double repeat_tempo = 1.0;          // each loop's rate against the one before (1.05 = 5 % faster)
    double repeat_gap = 0.0;            // silent share at the end of each loop, 0..0.9
};

// Value of the breakpoint curve at normalised time `time` (clamped to 0..1), in semitones.
double curve_semitones(std::span<const Breakpoint> points, double time);

// N4: normalised time within the current loop when the curve runs `repeat_count` times over
// 0..1 (clamped); 1 at the very end, and `time` itself for one loop.
double loop_time(double time, int repeat_count);

// N13a: which loop of a repeated contour a normalised time falls into.
struct LoopPosition {
    int index = 0;        // 0 .. repeat_count - 1
    double phase = 0.0;   // 0..1 within the loop
    double length = 1.0;  // the loop's length as a share of the unit
};

// Loop at normalised time `time`; with tempo 1 all loops are equally long (as loop_time).
LoopPosition loop_position(double time, int repeat_count, double tempo);

// Pitch of the whole contour (loops and drift, no modulation) at normalised time, in semitones.
double contour_semitones(const ContourSettings& settings, double time);

// Level 0..1 of the repetition gate at normalised time: 1 in a figure, 0 in the gap behind it,
// with short ramps; always 1 without a gap.
double repeat_gate(const ContourSettings& settings, double time);

// Frequency of a unit's pitch over time, one value per control tick.
class PitchContour {
public:
    // Starts a unit; `seed` drives jitter and jump decisions, so a seed repeats exactly.
    void start(const ContourSettings& settings, std::uint64_t seed);

    // Replaces the settings mid-unit, keeping time, phases and random state (live tweaking).
    void update(const ContourSettings& settings);

    // Advances by `seconds` and returns the frequency in Hz at the new position.
    double advance(double seconds);

    // Time since start in seconds.
    double elapsed_s() const;

    // Frequency of the plain breakpoint curve (no vibrato, jitter, jumps) at the current time.
    double curve_hz() const;

    // Repetition gate at the current time (repeat_gate).
    double gate() const;

private:
    double _time() const;   // normalised time 0..1

    ContourSettings settings_{};
    Random random_{0};
    double elapsed_s_ = 0.0;
    double vibrato_phase_ = 0.0;
    double jitter_ = 0.0;          // current jitter, fraction of the frequency
    double jitter_target_ = 0.0;
    double jump_left_s_ = 0.0;     // remaining hold time of an active jump
};

// Converts semitones relative to `base_hz` into Hz.
double semitones_to_hz(double base_hz, double semitones);

}  // namespace whale_engine
