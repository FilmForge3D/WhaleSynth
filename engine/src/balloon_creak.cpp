// Stick-slip timing and the skin's resonances.
#include <whale_engine/balloon_creak.hpp>

#include <whale_engine/control_clock.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Zeros of the Bessel functions of an ideal round membrane, relative to the lowest.
constexpr std::array<double, 6> MEMBRANE_RATIOS = {1.0, 1.593, 2.136, 2.296, 2.653, 2.918};
constexpr double MODE_STEP_DB = -2.5;        // each higher mode a little weaker (by ear, N17)
constexpr double JERK_S = 0.0012;            // length of a jerk: energy up to about 1.5 kHz
constexpr double EDGE_SHARE = 0.18;          // of the duration to swell in and die away
constexpr double WANDER_TIME_S = 0.25;       // how long the rate keeps a drift
constexpr double WANDER_OCTAVES = 0.8;       // drift (sd) at irregularity 1
constexpr double INTERVAL_SPREAD = 0.6;      // sd of ln(interval) at irregularity 1
// N17b: drive 1 pushes a slip of level_db 12 dB into tanh, enough to square it off (by ear).
constexpr double MAX_DRIVE_DB = 12.0;
constexpr double HIGH_PASS_QUALITY = 0.7071;   // Butterworth, no peak at the corner

}  // namespace

void BalloonCreak::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    random_ = Random(seed);
    skin_.prepare(sample_rate);
    high_pass_.prepare(sample_rate);
    elapsed_ = duration_samples_ = next_slip_ = 0.0;
    jerk_length_ = jerk_position_ = std::max(2, static_cast<int>(std::lround(JERK_S * sample_rate)));
    started_ = 0;
}

void BalloonCreak::start(const CreakSettings& settings, double duration_s) {
    settings_ = settings;
    elapsed_ = 0.0;
    duration_samples_ = std::round(std::max(0.0, duration_s) * sample_rate_);
    next_slip_ = 0.0;
    stuck_share_ = 1.0;
    wander_ = 0.0;
    jerk_position_ = jerk_length_;
    high_pass_.reset();
    if (settings.high_pass_hz > 0.0) high_pass_.set(settings.high_pass_hz, HIGH_PASS_QUALITY);
    drive_reference_ = std::pow(10.0, settings.level_db / 20.0);
    drive_gain_ = std::pow(10.0, MAX_DRIVE_DB * std::clamp(settings.drive, 0.0, 1.0) / 20.0);
    BodySettings skin;
    skin.base_hz = settings.skin_hz;
    skin.mode_count = MEMBRANE_RATIOS.size();
    for (std::size_t index = 0; index < MEMBRANE_RATIOS.size(); ++index) {
        skin.modes[index] = {MEMBRANE_RATIOS[index], settings.decay_s / MEMBRANE_RATIOS[index], MODE_STEP_DB * static_cast<double>(index)};
    }
    // A jerk is a Hann pulse without a carrier: its spectrum starts at L/2, twice a click's.
    skin_.start(skin, 1.0, 2.0 * JERK_S);
}

void BalloonCreak::_control_tick() {
    const double progress = std::min(elapsed_ / std::max(duration_samples_, 1.0), 1.0);
    const double keep = std::exp(-control_block_seconds(sample_rate_) / WANDER_TIME_S);
    const double spread = WANDER_OCTAVES * settings_.irregularity;
    wander_ = wander_ * keep + spread * std::sqrt(1.0 - keep * keep) * random_.normal(0.0, 1.0);
    slip_rate_hz_ = settings_.rate_hz * std::pow(settings_.rate_end_hz / settings_.rate_hz, progress) * std::exp2(wander_);
    const double edge = std::min({progress / EDGE_SHARE, (1.0 - progress) / EDGE_SHARE, 1.0});
    edge_gain_ = std::sin(0.5 * std::numbers::pi * edge);
    skin_.set_base_hz(settings_.skin_hz * std::exp2(settings_.stretch_semitones * progress / 12.0));
}

void BalloonCreak::_slip() {
    ++started_;
    // The stored tension grows with the time stuck, its energy with the square of that.
    jerk_amplitude_ = std::pow(10.0, settings_.level_db / 20.0) * std::min(stuck_share_, 3.0) * edge_gain_;
    jerk_position_ = 0;
    const double spread = INTERVAL_SPREAD * settings_.irregularity;
    // Log-normal with mean 1, so irregularity leaves the mean rate alone.
    stuck_share_ = std::exp(random_.normal(0.0, 1.0) * spread - 0.5 * spread * spread);
    next_slip_ += std::max(stuck_share_ / slip_rate_hz_ * sample_rate_, static_cast<double>(jerk_length_));
}

float BalloonCreak::_jerk() {
    if (jerk_position_ >= jerk_length_) return 0.0f;
    const double phase = static_cast<double>(++jerk_position_) / static_cast<double>(jerk_length_ + 1);
    return static_cast<float>(jerk_amplitude_ * 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * phase)));
}

float BalloonCreak::_colour(float value) {
    if (settings_.high_pass_hz > 0.0) value = high_pass_.process(value).high;
    if (settings_.drive <= 0.0) return value;
    // tanh around the slip level, scaled so a slip of exactly that level keeps its amplitude.
    const double reference = drive_reference_;
    return static_cast<float>(reference * std::tanh(drive_gain_ * value / reference) / std::tanh(drive_gain_));
}

void BalloonCreak::render(float* output, int samples) {
    const bool is_coloured = settings_.high_pass_hz > 0.0 || settings_.drive > 0.0;
    for (int sample = 0; sample < samples; ++sample) {
        const bool is_scheduling = elapsed_ < duration_samples_;
        if (is_scheduling && static_cast<std::int64_t>(elapsed_) % CONTROL_BLOCK_SIZE == 0) _control_tick();
        if (is_scheduling && elapsed_ >= next_slip_) _slip();
        const float jerk = _jerk();
        if (!is_coloured) {
            skin_.render(nullptr, &jerk, &output[sample], 1);
        } else {
            float value = 0.0f;
            skin_.render(nullptr, &jerk, &value, 1);
            output[sample] += _colour(value);
        }
        elapsed_ += 1.0;
    }
}

}  // namespace whale_engine
