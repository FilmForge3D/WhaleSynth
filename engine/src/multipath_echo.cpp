// Multipath echo: one circular delay line, linear-interpolated taps.
#include <whale_engine/multipath_echo.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Geometry in the spirit of a whale at 20–50 m depth heard from 100 m to several km: path
// differences of tens of milliseconds near, a few milliseconds far (synthesis §3). Gains are
// the reflection loss times the extra spreading; the surface reflects almost fully.
constexpr double NEAR_SURFACE_DELAY_S = 0.060;
constexpr double FAR_SURFACE_DELAY_S = 0.012;
constexpr double NEAR_BOTTOM_DELAY_S = 0.110;
constexpr double FAR_BOTTOM_DELAY_S = 0.025;
constexpr double NEAR_SURFACE_GAIN = 0.35;
constexpr double FAR_SURFACE_GAIN = 0.7;
constexpr double BOTTOM_GAIN_FACTOR = 0.6;     // relative to the surface echo (bottom absorbs)
constexpr double MULTIPLE_GAIN_FACTOR = 0.45;  // each further reflection
// Drift: the direct path delay wanders by up to 2 ms at 0.05 Hz, a Doppler shift of
// 2π·0.05·0.002 ≈ 0.06 % ≈ 1 cent: audible as life, not as vibrato.
constexpr double DRIFT_DEPTH_S = 0.002;

// Air: two slopes about 130 m and 290 m behind the listener, i.e. 0.76 s and 1.7 s of detour at
// 343 m/s: late enough to hear as separate answers across an empty landscape, the second weaker.
// They do not move with the distance control, because a jump would click in the long tail.
constexpr Echo NEAR_SLOPE_ECHO = {0.76, 0.16};
constexpr Echo FAR_SLOPE_ECHO = {1.70, 0.08};

double _between(double near, double far, double distance) { return near + (far - near) * distance; }

}  // namespace

MultipathSettings multipath_for_distance(double distance, Medium medium) {
    MultipathSettings settings;
    if (medium == Medium::air) {
        settings.echoes[0] = NEAR_SLOPE_ECHO;
        settings.echoes[1] = FAR_SLOPE_ECHO;
        settings.echo_count = 2;
        return settings;   // no drift: in air the Doppler stage carries the movement
    }
    const double d = std::clamp(distance, 0.0, 1.0);
    const double surface_delay = _between(NEAR_SURFACE_DELAY_S, FAR_SURFACE_DELAY_S, d);
    const double surface_gain = _between(NEAR_SURFACE_GAIN, FAR_SURFACE_GAIN, d);
    const double bottom_delay = _between(NEAR_BOTTOM_DELAY_S, FAR_BOTTOM_DELAY_S, d);
    settings.echoes[0] = {surface_delay, -surface_gain};
    settings.echoes[1] = {bottom_delay, surface_gain * BOTTOM_GAIN_FACTOR};
    // Further paths: surface + bottom (one surface reflection, so inverted) and twice the
    // bottom (no surface reflection, positive).
    settings.echoes[2] = {surface_delay + bottom_delay, -surface_gain * BOTTOM_GAIN_FACTOR * MULTIPLE_GAIN_FACTOR};
    settings.echoes[3] = {2.0 * bottom_delay, surface_gain * BOTTOM_GAIN_FACTOR * BOTTOM_GAIN_FACTOR * MULTIPLE_GAIN_FACTOR};
    settings.echo_count = d < 0.5 ? 2 : (d < 0.8 ? 3 : 4);
    settings.drift_depth_s = DRIFT_DEPTH_S;
    return settings;
}

void MultipathEcho::prepare(double sample_rate, double max_delay_s) {
    sample_rate_ = sample_rate;
    line_.assign(static_cast<std::size_t>(std::ceil((max_delay_s + 2.0 * DRIFT_DEPTH_S) * sample_rate)) + 4, 0.0F);
    reset();
}

void MultipathEcho::reset() {
    std::fill(line_.begin(), line_.end(), 0.0F);
    write_ = 0;
    drift_phase_ = 0.0;
}

void MultipathEcho::set(const MultipathSettings& settings) {
    settings_ = settings;
    settings_.echo_count = std::min(settings.echo_count, MAX_ECHOES);
    // The direct path sits behind the drift depth, so the drift never needs a negative delay.
    drift_base_samples_ = settings_.drift_depth_s * sample_rate_;
}

double MultipathEcho::_read(double delay_samples) const {
    const double clamped = std::clamp(delay_samples, 0.0, static_cast<double>(line_.size() - 2));
    const auto whole = static_cast<std::size_t>(clamped);
    const double fraction = clamped - static_cast<double>(whole);
    const std::size_t size = line_.size();
    const std::size_t first = write_ >= whole ? write_ - whole : write_ + size - whole;
    const std::size_t second = first == 0 ? size - 1 : first - 1;
    return line_[first] + fraction * (line_[second] - line_[first]);
}

float MultipathEcho::process(float input) {
    line_[write_] = input;
    drift_phase_ += settings_.drift_rate_hz / sample_rate_;
    drift_phase_ -= std::floor(drift_phase_);
    const double direct_delay =
        drift_base_samples_ > 0.0 ? drift_base_samples_ * (1.0 + std::sin(2.0 * std::numbers::pi * drift_phase_)) : 0.0;
    double output = _read(direct_delay);
    for (std::size_t index = 0; index < settings_.echo_count; ++index) {
        const Echo& echo = settings_.echoes[index];
        output += echo.gain * _read(drift_base_samples_ + echo.delay_s * sample_rate_);
    }
    if (++write_ == line_.size()) write_ = 0;
    return static_cast<float>(output);
}

}  // namespace whale_engine
