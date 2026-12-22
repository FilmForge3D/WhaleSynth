// Stereo placer: sine/cosine panorama, far channel read later from a short delay line.
#include <whale_engine/stereo_placer.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double GLIDE_S = 0.05;

}  // namespace

void StereoPlacer::prepare(double sample_rate) {
    sample_rate_ = sample_rate;
    smoothing_ = 1.0 - std::exp(-1.0 / (GLIDE_S * sample_rate));
    line_.assign(static_cast<std::size_t>(std::ceil(MAX_INTERAURAL_DELAY_S * sample_rate)) + 4, 0.0F);
    reset(target_);
}

void StereoPlacer::reset(double pan) {
    target_ = pan_ = std::clamp(pan, -1.0, 1.0);
    _update_gains();
    std::fill(line_.begin(), line_.end(), 0.0F);
    write_ = 0;
}

void StereoPlacer::_update_gains() {
    const double angle = (pan_ + 1.0) * std::numbers::pi / 4.0;
    left_gain_ = std::cos(angle);
    right_gain_ = std::sin(angle);
}

void StereoPlacer::set_pan(double pan) { target_ = std::clamp(pan, -1.0, 1.0); }

double StereoPlacer::_read(double delay_samples) const {
    const auto whole = static_cast<std::size_t>(delay_samples);
    const double fraction = delay_samples - static_cast<double>(whole);
    const std::size_t size = line_.size();
    const std::size_t first = (write_ + size - whole) % size;
    const std::size_t second = (first + size - 1) % size;
    return line_[first] + fraction * (line_[second] - line_[first]);
}

void StereoPlacer::process(float input, float& left, float& right) {
    const double before = pan_;
    pan_ += (target_ - pan_) * smoothing_;
    if (pan_ != before) _update_gains();
    line_[write_] = input;
    const double delay = std::abs(pan_) * MAX_INTERAURAL_DELAY_S * sample_rate_;
    const double near = static_cast<double>(input);
    const double far = _read(delay);
    left = static_cast<float>(left_gain_ * (pan_ > 0.0 ? far : near));
    right = static_cast<float>(right_gain_ * (pan_ > 0.0 ? near : far));
    write_ = (write_ + 1) % line_.size();
}

}  // namespace whale_engine
