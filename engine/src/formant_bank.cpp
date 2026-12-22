// FormantBank implementation.
#include <whale_engine/formant_bank.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

void FormantBank::prepare(double sample_rate) {
    for (StateVariableFilter& filter : filters_) {
        filter.prepare(sample_rate);
    }
    count_ = 0;
    amount_ = 0.0f;
}

void FormantBank::set_progress(const FormantSettings& settings, double progress) {
    count_ = std::min(settings.count, MAX_FORMANTS);
    amount_ = static_cast<float>(std::clamp(settings.amount, 0.0, 1.0));
    const double clamped = std::clamp(progress, 0.0, 1.0);
    for (std::size_t index = 0; index < count_; ++index) {
        // Geometric glide: constant musical speed, like the pitch contour.
        const double start = std::max(settings.start_hz[index], 1.0);
        const double end = std::max(settings.end_hz[index], 1.0);
        const double centre = start * std::pow(end / start, clamped) * settings.shift;
        filters_[index].set(centre, settings.quality);
        gains_[index] = static_cast<float>(settings.gain[index]);
    }
}

void FormantBank::process(float* signal, int samples) {
    if (count_ == 0) {
        return;
    }
    for (int sample = 0; sample < samples; ++sample) {
        float bands = 0.0f;
        for (std::size_t index = 0; index < count_; ++index) {
            bands += gains_[index] * filters_[index].process(signal[sample]).band;
        }
        signal[sample] = (1.0f - amount_) * signal[sample] + amount_ * bands;
    }
}

}  // namespace whale_engine
