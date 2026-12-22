// HarmonicCourse implementation.
#include <whale_engine/harmonic_course.hpp>

#include <whale_engine/control_clock.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

// Time constant that hides the level step between two joined units; short against any course.
constexpr double SMOOTHING_S = 0.01;
// -90 dB is inaudible under every song; +9 dB keeps flicker peaks inside the voice's headroom.
constexpr double MIN_GAIN_DB = -90.0;
constexpr double MAX_GAIN_DB = 9.0;

double _gain(double db) { return std::pow(10.0, std::clamp(db, MIN_GAIN_DB, MAX_GAIN_DB) / 20.0); }

}  // namespace

bool CourseSettings::is_active() const {
    return level.count > 0 || overtones.count > 0 || flicker_db > 0.0 || level_flicker_db > 0.0;
}

double course_db(const CourseCurve& curve, double time) {
    if (curve.count == 0) return 0.0;
    if (time <= curve.points[0].time) return curve.points[0].db;
    for (int index = 1; index < curve.count; ++index) {
        const CoursePoint& from = curve.points[static_cast<std::size_t>(index - 1)];
        const CoursePoint& to = curve.points[static_cast<std::size_t>(index)];
        if (time < to.time) return from.db + (to.db - from.db) * (time - from.time) / (to.time - from.time);
    }
    return curve.points[static_cast<std::size_t>(curve.count - 1)].db;
}

void HarmonicCourse::prepare(double sample_rate, std::uint64_t seed) {
    random_ = Random(seed);
    const double tick_s = control_block_seconds(sample_rate);
    tick_rate_hz_ = 1.0 / tick_s;
    glide_ = 1.0 - std::exp(-tick_s / SMOOTHING_S);
    gains_.fill(1.0);
    level_ = 1.0;
    configured_hz_ = 0.0;
    is_shaping_ = false;
    is_first_ = true;
}

void HarmonicCourse::advance(const CourseSettings& settings, double time) {
    const bool is_active = settings.is_active();
    if (!is_active && !is_shaping_) {
        is_first_ = false;
        return;
    }
    const bool is_flickering = settings.flicker_db > 0.0 || settings.level_flicker_db > 0.0;
    if (is_flickering && configured_hz_ != settings.flicker_hz) {
        for (SlowNoise& noise : flicker_) {
            noise.configure(settings.flicker_hz, tick_rate_hz_, 1.0);
            noise.start(random_);
        }
        configured_hz_ = settings.flicker_hz;
    }
    const auto noise = [&](std::size_t index) { return is_flickering ? flicker_[index].next(random_) : 0.0; };
    const double glide = is_first_ ? 1.0 : glide_;
    level_ += (_gain(course_db(settings.level, time) + settings.level_flicker_db * noise(0)) - level_) * glide;
    const double overtones_db = course_db(settings.overtones, time);
    for (std::size_t index = 1; index < gains_.size(); ++index) {
        const double weight = 1.0 + settings.overtone_spread * std::log2(0.5 * (static_cast<double>(index) + 1.0));
        const double target = _gain(overtones_db * weight + settings.flicker_db * noise(index));
        gains_[index] += (target - gains_[index]) * glide;
    }
    is_shaping_ = true;
    is_first_ = false;
}

}  // namespace whale_engine
