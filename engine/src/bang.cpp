// Bang implementation.
#include <whale_engine/bang.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// The tail's colour against the hit's: the clip's tail is flat to about 8 kHz where the hit
// peaks at 700 Hz.
constexpr double TAIL_BRIGHTNESS = 8.0;
constexpr double HIGHEST_POLE_FRACTION = 0.4;   // of the sample rate
// Below this RMS a part is over (-70 dBFS, under the ambience).
constexpr double SILENT = 3e-4;

double _pole(double cutoff_hz, double sample_rate) {
    const double cutoff = std::min(cutoff_hz, HIGHEST_POLE_FRACTION * sample_rate);
    return 1.0 - std::exp(-2.0 * std::numbers::pi * cutoff / sample_rate);
}

// Uniform noise in [-1, 1] has power 1/3; a one-pole low-pass keeps pole / (2 - pole) of it.
double _unit_gain(double pole) { return std::sqrt(3.0 * (2.0 - pole) / pole); }

double _fall(double decay_s, double sample_rate) { return std::exp(-1.0 / (std::max(decay_s, 1e-4) * sample_rate)); }

}  // namespace

void Bang::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    random_ = Random(seed);
    start({});
}

void Bang::start(const BangSettings& settings) {
    settings_ = settings;
    hit_ = 0.0;
    tail_ = 0.0;
    hit_state_ = 0.0;
    tail_state_ = 0.0;
    waiting_ = 0;
    hit_fall_ = _fall(settings.decay_s, sample_rate_);
    tail_fall_ = _fall(settings.tail_decay_s, sample_rate_);
    hit_pole_ = _pole(settings.centre_hz, sample_rate_);
    const double tail_centre = settings.tail_centre_hz > 0.0 ? settings.tail_centre_hz : settings.centre_hz * TAIL_BRIGHTNESS;
    tail_pole_ = _pole(tail_centre, sample_rate_);
    hit_gain_ = _unit_gain(hit_pole_);
    tail_gain_ = _unit_gain(tail_pole_);
}

void Bang::trigger(double amplitude) {
    if (settings_.decay_s <= 0.0) return;
    hit_ = amplitude;
    const double tail_amplitude = amplitude * std::pow(10.0, settings_.tail_level_db / 20.0);
    if (tail_amplitude < SILENT || waiting_ == MAX_WAITING_TAILS) return;
    waiting_samples_[waiting_] = settings_.tail_delay_s * sample_rate_;
    waiting_amplitude_[waiting_++] = tail_amplitude;
}

void Bang::_start_due_tails() {
    std::size_t index = 0;
    while (index < waiting_) {
        waiting_samples_[index] -= 1.0;
        if (waiting_samples_[index] > 0.0) {
            ++index;
            continue;
        }
        // Tails of earlier hits are unrelated noise: powers add.
        tail_ = std::hypot(tail_, waiting_amplitude_[index]);
        --waiting_;
        waiting_samples_[index] = waiting_samples_[waiting_];
        waiting_amplitude_[index] = waiting_amplitude_[waiting_];
    }
}

void Bang::add_to(float& output) {
    if (!is_running()) return;
    _start_due_tails();
    const double white = random_.uniform(-1.0, 1.0);
    hit_state_ += hit_pole_ * (white - hit_state_);
    tail_state_ += tail_pole_ * (white - tail_state_);
    output += static_cast<float>(hit_ * hit_gain_ * hit_state_ + tail_ * tail_gain_ * tail_state_);
    hit_ = hit_ < SILENT ? 0.0 : hit_ * hit_fall_;
    tail_ = tail_ < SILENT ? 0.0 : tail_ * tail_fall_;
}

bool Bang::is_running() const { return hit_ > 0.0 || tail_ > 0.0 || waiting_ > 0; }

}  // namespace whale_engine
