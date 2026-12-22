// Damped rotating phasors of the modal body.
#include <whale_engine/modal_body.hpp>

#include <whale_engine/control_clock.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double SILENCE_POWER = 1e-12;             // -120 dB
constexpr double HIGHEST_MODE_FRACTION = 0.45;      // of the sample rate; modes above stay silent
const double DECAY_60_DB = std::log(1000.0);

}  // namespace

void ModalBody::prepare(double sample_rate) {
    sample_rate_ = sample_rate;
    settings_ = {};
    settings_.mode_count = 0;
    modes_.fill({});
    since_check_ = 0;
    has_recent_input_ = is_ringing_ = false;
}

void ModalBody::start(const BodySettings& settings, double click_centre_hz, double click_length_s) {
    settings_ = settings;
    settings_.mode_count = std::min(settings_.mode_count, MAX_BODY_MODES);
    for (std::size_t index = settings_.mode_count; index < MAX_BODY_MODES; ++index) modes_[index] = {};
    // A Hann-windowed sine of peak 1 and length L has the spectral magnitude L/4 at its centre, and a
    // struck mode starts at magnitude x gain: this gain makes it start at the click's peak.
    const double click_samples = click_length_s * sample_rate_;
    strike_share_ = click_centre_hz > 0.0 && click_samples > 0.0 ? 4.0 / click_samples : 0.0;
    set_base_hz(settings.base_hz);
}

void ModalBody::set_base_hz(double base_hz) {
    const double body_gain = std::pow(10.0, settings_.level_db / 20.0);
    for (std::size_t index = 0; index < settings_.mode_count; ++index) {
        Mode& mode = modes_[index];
        const BodyMode& wanted = settings_.modes[index];
        const double frequency = base_hz * wanted.ratio;
        const double radius = std::exp(-DECAY_60_DB / (std::max(wanted.decay_s, 1e-3) * sample_rate_));
        const double angle = 2.0 * std::numbers::pi * frequency / sample_rate_;
        mode.turn_real = radius * std::cos(angle);
        mode.turn_imaginary = radius * std::sin(angle);
        const bool is_audible = frequency < HIGHEST_MODE_FRACTION * sample_rate_;
        const double gain = is_audible ? body_gain * std::pow(10.0, wanted.level_db / 20.0) : 0.0;
        mode.tone_gain = 2.0 * (1.0 - radius) * gain;   // a steady sine on the mode comes out at its own level
        mode.strike_gain = strike_share_ * gain;
    }
}

double ModalBody::_next(double tone, double strike) {
    double sum = 0.0;
    for (std::size_t index = 0; index < settings_.mode_count; ++index) {
        Mode& mode = modes_[index];
        const double real = mode.real * mode.turn_real - mode.imaginary * mode.turn_imaginary;
        mode.imaginary = mode.real * mode.turn_imaginary + mode.imaginary * mode.turn_real;
        mode.real = real + tone * mode.tone_gain + strike * mode.strike_gain;
        sum += mode.real;
    }
    return sum;
}

void ModalBody::_check_silence(bool has_input) {
    has_recent_input_ = has_recent_input_ || has_input;
    if (++since_check_ < CONTROL_BLOCK_SIZE) return;
    since_check_ = 0;
    double power = 0.0;
    for (const Mode& mode : modes_) power += mode.real * mode.real + mode.imaginary * mode.imaginary;
    is_ringing_ = has_recent_input_ || power > SILENCE_POWER;
    has_recent_input_ = false;
    if (is_ringing_) return;
    for (Mode& mode : modes_) mode.real = mode.imaginary = 0.0;
}

void ModalBody::render(const float* tone, const float* strikes, float* output, int samples) {
    for (int sample = 0; sample < samples; ++sample) {
        const double driven = tone != nullptr ? tone[sample] : 0.0;
        const double struck = strikes != nullptr ? strikes[sample] : 0.0;
        const bool has_input = driven != 0.0 || struck != 0.0;
        if (has_input) is_ringing_ = true;
        if (!is_ringing_) continue;
        output[sample] += static_cast<float>(_next(driven, struck));
        _check_silence(has_input);
    }
}

}  // namespace whale_engine
