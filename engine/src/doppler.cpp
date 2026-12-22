// Doppler: critically damped path follower, cubic-interpolated delay line.
#include <whale_engine/doppler.hpp>

#include <whale_engine/control_clock.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

// Time constant of the path follower: smooths a control that arrives in host blocks, and lags a
// steady movement by 0.3 s without changing its speed.
constexpr double FOLLOW_S = 0.15;
// Fastest movement that sounds as a pitch bend: 60 m/s is about 3 semitones in air.
constexpr double MAX_SPEED = 60.0;
// A path this far from its follower was moved by hand, not by swimming: even at MAX_SPEED the
// follower lags by only 18 m.
constexpr double JUMP_M = 60.0;
constexpr double FADE_S = 0.05;
// The interpolation reads one sample newer than the delay; one more keeps rounding away from it.
constexpr double MIN_DELAY = 2.0;

}  // namespace

void Doppler::prepare(double sample_rate, double max_path_m, double min_sound_speed) {
    sample_rate_ = sample_rate;
    fade_step_ = 1.0 / (FADE_S * sample_rate);
    line_.assign(static_cast<std::size_t>(std::ceil(max_path_m / min_sound_speed * sample_rate)) + 8, 0.0F);
    reset();
}

void Doppler::reset() {
    std::fill(line_.begin(), line_.end(), 0.0F);
    write_ = 0;
    tick_ = 0;
    snap();
}

void Doppler::snap() {
    position_m_ = target_m_;
    velocity_ = 0.0;
    delay_ = is_on_ ? _path_delay() : 0.0;
    delay_step_ = 0.0;
    fade_ = 0.0;
}

void Doppler::set_on(bool is_on) {
    if (is_on == is_on_) return;
    is_on_ = is_on;
    _jump();
}

double Doppler::_path_delay() const {
    // Before prepare() the line is empty; reset() then takes the real path.
    const double longest = std::max(MIN_DELAY, static_cast<double>(line_.size()) - 4.0);
    return std::clamp(position_m_ / sound_speed_ * sample_rate_, MIN_DELAY, longest);
}

void Doppler::_jump() {
    const double before = delay_;
    snap();
    old_delay_ = before;
    fade_ = 1.0;
}

void Doppler::_advance_tick() {
    delay_step_ = 0.0;
    if (!is_on_ || fade_ > 0.0) return;
    if (std::abs(target_m_ - position_m_) > JUMP_M) return _jump();
    const double seconds = control_block_seconds(sample_rate_);
    const double acceleration = (target_m_ - position_m_) / (FOLLOW_S * FOLLOW_S) - 2.0 * velocity_ / FOLLOW_S;
    velocity_ = std::clamp(velocity_ + acceleration * seconds, -MAX_SPEED, MAX_SPEED);
    position_m_ += velocity_ * seconds;
    delay_step_ = (_path_delay() - delay_) / CONTROL_BLOCK_SIZE;
}

double Doppler::_read(double delay_samples) const {
    if (delay_samples < 1.0) return line_[write_];   // the direct signal, while switching on or off
    const std::size_t size = line_.size();
    const auto whole = static_cast<std::size_t>(delay_samples);
    const double t = delay_samples - static_cast<double>(whole);
    const std::size_t at = write_ + size - whole;
    const double newer = line_[(at + 1) % size];
    const double first = line_[at % size];
    const double second = line_[(at - 1) % size];
    const double older = line_[(at - 2) % size];
    // Catmull-Rom spline through the four neighbours.
    const double linear = 0.5 * (second - newer);
    const double square = newer - 2.5 * first + 2.0 * second - 0.5 * older;
    const double cube = 0.5 * (older - newer) + 1.5 * (first - second);
    return ((cube * t + square) * t + linear) * t + first;
}

float Doppler::process(float input) {
    if (tick_ == 0) _advance_tick();
    tick_ = (tick_ + 1) % CONTROL_BLOCK_SIZE;
    line_[write_] = input;
    float output = input;
    if (is_on_ || fade_ > 0.0) {
        delay_ += delay_step_;
        double mixed = _read(delay_);
        if (fade_ > 0.0) {
            mixed += fade_ * (_read(old_delay_) - mixed);
            fade_ = std::max(0.0, fade_ - fade_step_);
        }
        output = static_cast<float>(mixed);
    }
    if (++write_ == line_.size()) write_ = 0;
    return output;
}

}  // namespace whale_engine
