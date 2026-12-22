// Grain scheduling, reading and the bounded feedback loop.
#include <whale_engine/granular_delay.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double MIX_GLIDE_S = 0.5;        // from 0 to 1, so a profile change does not click
constexpr double INTERVAL_SPREAD = 0.5;    // grain intervals lie within +- this share of the mean
constexpr double MARGIN_SAMPLES = 2.0;     // between a fast grain's end and the write position

}  // namespace

void GranularDelay::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    random_ = Random(seed);
    buffer_.assign(static_cast<std::size_t>(std::ceil(GRANULAR_BUFFER_S * sample_rate)), 0.0f);
    grains_.fill({});
    written_ = 0;
    until_next_grain_ = 0.0;
    mix_ = 0.0;
    mix_step_ = 1.0 / (MIX_GLIDE_S * sample_rate);
    started_ = 0;
}

void GranularDelay::set(const GranularSettings& settings) { settings_ = settings; }

void GranularDelay::_start_grain() {
    ++started_;
    const double mean_interval = sample_rate_ / std::max(settings_.density_per_s, 0.01);
    until_next_grain_ += mean_interval * random_.uniform(1.0 - INTERVAL_SPREAD, 1.0 + INTERVAL_SPREAD);
    const double delay_s = settings_.delay_s + settings_.spread_s * random_.uniform();
    const bool is_shifted = random_.uniform() < settings_.shift_share;
    const auto free = std::find_if(grains_.begin(), grains_.end(), [](const Grain& grain) { return grain.length == 0; });
    if (free == grains_.end()) return;
    const double length = std::max(2.0, std::round(settings_.length_s * sample_rate_));
    const double step = is_shifted ? std::exp2(settings_.shift_semitones / 12.0) : 1.0;
    // A fast grain catches up with the write position, a slow one falls back towards the buffer's end.
    const double nearest = std::max(0.0, (step - 1.0) * length) + MARGIN_SAMPLES;
    const double farthest = static_cast<double>(buffer_.size()) - std::max(0.0, (1.0 - step) * length) - MARGIN_SAMPLES;
    const double delay = std::clamp(std::round(delay_s * sample_rate_), nearest, std::max(nearest, farthest));
    *free = {static_cast<double>(written_) - delay, step, 0, static_cast<int>(length)};
}

double GranularDelay::_read(double position) const {
    if (position < 0.0) return 0.0;
    const auto index = static_cast<std::int64_t>(position);
    const double fraction = position - static_cast<double>(index);
    const auto size = static_cast<std::int64_t>(buffer_.size());
    const double first = buffer_[static_cast<std::size_t>(index % size)];
    const double second = buffer_[static_cast<std::size_t>((index + 1) % size)];
    return first + (second - first) * fraction;
}

double GranularDelay::_next_grains() {
    double sum = 0.0;
    for (Grain& grain : grains_) {
        if (grain.length == 0) continue;
        const double phase = (grain.age + 0.5) / grain.length;
        sum += 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * phase)) * _read(grain.position);
        grain.position += grain.step;
        if (++grain.age == grain.length) grain.length = 0;
    }
    // The windows of overlapping grains add up to overlap / 2 on average; dividing by it keeps the
    // loop gain below 1 even when all grains read the same spot.
    const double overlap = settings_.density_per_s * settings_.length_s;
    return sum * std::min(1.0, 2.0 / std::max(overlap, 1e-6));
}

void GranularDelay::process(float* signal, int samples) {
    const double target = std::clamp(settings_.mix, 0.0, 1.0);
    if (target == 0.0 && mix_ == 0.0) {
        if (written_ > 0) {
            grains_.fill({});
            written_ = 0;
        }
        return;
    }
    for (int sample = 0; sample < samples; ++sample) {
        mix_ += std::clamp(target - mix_, -mix_step_, mix_step_);
        if (until_next_grain_ <= 0.0) _start_grain();
        until_next_grain_ -= 1.0;
        const double grains = _next_grains();
        // tanh bounds the loop whatever comes in; small signals pass unchanged.
        const double fed_back = std::clamp(settings_.feedback, 0.0, 0.95) * std::tanh(grains);
        buffer_[static_cast<std::size_t>(written_ % static_cast<std::int64_t>(buffer_.size()))] = static_cast<float>(signal[sample] + fed_back);
        ++written_;
        const double angle = 0.5 * std::numbers::pi * mix_;
        signal[sample] = static_cast<float>(signal[sample] * std::cos(angle) + grains * std::sin(angle));
    }
}

}  // namespace whale_engine
