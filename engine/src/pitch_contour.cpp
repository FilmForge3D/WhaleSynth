// PitchContour: breakpoint interpolation and the modulations on top of it.
#include <whale_engine/pitch_contour.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Jitter retargets every 50 ms: slow enough to sound like wobble, not like noise.
constexpr double JITTER_RETARGET_S = 0.05;
// Edges of the repetition gate: 8 ms is click-free above 100 Hz and short enough for 10 figures a second.
constexpr double GATE_RAMP_S = 0.008;
constexpr double LARGEST_GAP = 0.9;

double _segment_value(const Breakpoint& from, const Breakpoint& to, double fraction) {
    switch (from.shape_to_next) {
        case CurveShape::linear: {
            const double from_ratio = std::exp2(from.semitones / 12.0);
            const double to_ratio = std::exp2(to.semitones / 12.0);
            return 12.0 * std::log2(from_ratio + (to_ratio - from_ratio) * fraction);
        }
        case CurveShape::bezier: {
            // Control points (0, 0, 1, 1) reduce the cubic Bézier to 3t² − 2t³: monotone.
            const double eased = fraction * fraction * (3.0 - 2.0 * fraction);
            return from.semitones + (to.semitones - from.semitones) * eased;
        }
        case CurveShape::overshoot: {
            // Back-ease-out 1 + (c+1)(t-1)^3 + c(t-1)^2; c = 1.70158 is the standard constant
            // that peaks at 10 % past the target (Penner easing equations).
            constexpr double BACK = 1.70158;
            const double late = fraction - 1.0;
            const double eased = 1.0 + (BACK + 1.0) * late * late * late + BACK * late * late;
            return from.semitones + (to.semitones - from.semitones) * eased;
        }
        case CurveShape::exponential:
            break;
    }
    return from.semitones + (to.semitones - from.semitones) * fraction;
}

}  // namespace

double semitones_to_hz(double base_hz, double semitones) {
    return base_hz * std::exp2(semitones / 12.0);
}

double curve_semitones(std::span<const Breakpoint> points, double time) {
    if (points.empty()) {
        return 0.0;
    }
    const double clamped = std::clamp(time, 0.0, 1.0);
    if (clamped <= points.front().time) {
        return points.front().semitones;
    }
    for (std::size_t index = 1; index < points.size(); ++index) {
        const Breakpoint& to = points[index];
        if (clamped > to.time) {
            continue;
        }
        const Breakpoint& from = points[index - 1];
        const double width = to.time - from.time;
        const double fraction = width > 0.0 ? (clamped - from.time) / width : 1.0;
        return _segment_value(from, to, fraction);
    }
    return points.back().semitones;
}

double loop_time(double time, int repeat_count) {
    if (repeat_count <= 1) {
        return time;
    }
    const double clamped = std::clamp(time, 0.0, 1.0);
    if (clamped >= 1.0) {
        return 1.0;
    }
    const double phase = clamped * repeat_count;
    return phase - std::floor(phase);
}

LoopPosition loop_position(double time, int repeat_count, double tempo) {
    if (repeat_count <= 1) return {0, std::clamp(time, 0.0, 1.0), 1.0};
    const double clamped = std::clamp(time, 0.0, 1.0);
    if (tempo == 1.0) {
        const int index = std::min(static_cast<int>(std::floor(clamped * repeat_count)), repeat_count - 1);
        return {index, loop_time(time, repeat_count), 1.0 / repeat_count};
    }
    // Loop k lasts first * shrink^k; the lengths sum to 1 (geometric series), so the start of
    // loop k is first * (1 - shrink^k) / (1 - shrink), solved here for k.
    const double shrink = 1.0 / tempo;
    const double first = (1.0 - shrink) / (1.0 - std::pow(shrink, repeat_count));
    const double remaining = 1.0 - clamped * (1.0 - shrink) / first;
    const int index = std::clamp(static_cast<int>(std::floor(std::log(remaining) / std::log(shrink))), 0, repeat_count - 1);
    const double begin = first * (1.0 - std::pow(shrink, index)) / (1.0 - shrink);
    const double length = first * std::pow(shrink, index);
    return {index, std::clamp((clamped - begin) / length, 0.0, 1.0), length};
}

double contour_semitones(const ContourSettings& settings, double time) {
    const std::span<const Breakpoint> points(settings.points.data(), settings.point_count);
    if (settings.repeat_count <= 1) return curve_semitones(points, time);
    const LoopPosition loop = loop_position(time, settings.repeat_count, settings.repeat_tempo);
    return curve_semitones(points, loop.phase) + settings.repeat_step_semitones * loop.index;
}

double repeat_gate(const ContourSettings& settings, double time) {
    if (settings.repeat_gap <= 0.0 || settings.repeat_count <= 1) return 1.0;
    const LoopPosition loop = loop_position(time, settings.repeat_count, settings.repeat_tempo);
    const double length_s = loop.length * settings.duration_s;
    const double sounding_s = (1.0 - std::min(settings.repeat_gap, LARGEST_GAP)) * length_s;
    const double ramp_s = std::min(GATE_RAMP_S, 0.25 * sounding_s);
    const double into_s = loop.phase * length_s;
    // The unit's own attack opens the first figure.
    const double rise = loop.index == 0 ? 1.0 : into_s / ramp_s;
    return std::clamp(std::min(rise, (sounding_s - into_s) / ramp_s), 0.0, 1.0);
}

void PitchContour::start(const ContourSettings& settings, std::uint64_t seed) {
    update(settings);
    random_ = Random(seed);
    elapsed_s_ = 0.0;
    vibrato_phase_ = 0.0;
    jitter_ = 0.0;
    jitter_target_ = 0.0;
    jump_left_s_ = 0.0;
}

void PitchContour::update(const ContourSettings& settings) {
    settings_ = settings;
    settings_.point_count = std::clamp<std::size_t>(settings_.point_count, 1, MAX_BREAKPOINTS);
    settings_.repeat_count = std::clamp(settings_.repeat_count, 1, MAX_CONTOUR_REPEATS);
}

double PitchContour::curve_hz() const {
    return semitones_to_hz(settings_.base_hz, contour_semitones(settings_, _time()));
}

double PitchContour::gate() const { return repeat_gate(settings_, _time()); }

double PitchContour::_time() const { return settings_.duration_s > 0.0 ? elapsed_s_ / settings_.duration_s : 1.0; }

double PitchContour::elapsed_s() const { return elapsed_s_; }

double PitchContour::advance(double seconds) {
    const double previous = elapsed_s_;
    elapsed_s_ += seconds;

    // Jitter: new random target on each retarget boundary, first-order glide towards it.
    if (std::floor(previous / JITTER_RETARGET_S) != std::floor(elapsed_s_ / JITTER_RETARGET_S)) {
        jitter_target_ = random_.uniform(-1.0, 1.0) * settings_.jitter_fraction;
    }
    const double glide = std::min(1.0, seconds / JITTER_RETARGET_S);
    jitter_ += (jitter_target_ - jitter_) * glide;

    // Register jumps: Poisson-style start chance per step, then hold.
    if (jump_left_s_ > 0.0) {
        jump_left_s_ -= seconds;
    } else if (random_.uniform() < settings_.jump_rate_per_s * seconds) {
        jump_left_s_ = settings_.jump_hold_s;
    }
    const double jump = jump_left_s_ > 0.0 ? settings_.jump_semitones : 0.0;

    // Vibrato fades in over vibrato_fade_s and out over the same time before the end.
    vibrato_phase_ += 2.0 * std::numbers::pi * settings_.vibrato_rate_hz * seconds;
    const double fade_s = std::max(settings_.vibrato_fade_s, 1e-6);
    const double fade_in = std::clamp(elapsed_s_ / fade_s, 0.0, 1.0);
    const double fade_out = std::clamp((settings_.duration_s - elapsed_s_) / fade_s, 0.0, 1.0);
    const double vibrato = settings_.vibrato_depth_semitones * std::min(fade_in, fade_out) * std::sin(vibrato_phase_);

    return curve_hz() * std::exp2((vibrato + jump) / 12.0) * (1.0 + jitter_);
}

}  // namespace whale_engine
