// ResonatorSource implementation.
#include <whale_engine/resonator_source.hpp>

#include <whale_engine/narrowband_noise.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double MIN_CENTRE_HZ = 1e-3;
// Integral over a cascade's power response, for one and two sections (the orders set_block and
// the pulse source use). Constants, because the gamma function is too slow for every partial and
// control tick.
double _response_integral(int order) {
    return std::sqrt(std::numbers::pi) * std::tgamma(order - 0.5) / std::tgamma(static_cast<double>(order));
}
const double FIRST_ORDER_INTEGRAL = _response_integral(1);
const double SECOND_ORDER_INTEGRAL = _response_integral(2);

// The prototype's partial sine has amplitude sqrt(tone share) while its noise has rms
// sqrt(1 - share), i.e. the sine is 3 dB weaker than its tone_db suggests; the whole partial is
// then scaled to the power of a plain sine (level^2 / 2). Reproduced as in the listened version.
double _power_scale(double share) { return std::sqrt(0.5 / (1.0 - 0.5 * share)); }

}  // namespace

double resonator_noise_gain(double centre_hz, double quality, int order, double sample_rate) {
    const double integral = order == 1 ? FIRST_ORDER_INTEGRAL : SECOND_ORDER_INTEGRAL;
    const double section = section_quality(quality, order);
    return std::sqrt(0.5 * sample_rate * section / (std::max(centre_hz, MIN_CENTRE_HZ) * integral));
}

double tone_share(double tone_db) { return 1.0 / (1.0 + std::pow(10.0, -tone_db / 10.0)); }

void ResonatorSource::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    Random random(seed);
    for (Slot& slot : slots_) {
        slot = Slot{};
        for (StateVariableFilter& filter : slot.filters) filter.prepare(sample_rate);
        slot.tone.set_phase(random.uniform());
    }
    count_ = 0;
    block_samples_ = 1;
    block_position_ = 0;
}

void ResonatorSource::set_block(const PartialTable& table, const ResonatorTuning& tuning, double mean_hz, int block_samples) {
    order_ = std::clamp(tuning.order, 1, 2);
    count_ = table.count;
    block_samples_ = std::max(block_samples, 1);
    block_position_ = 0;
    const double share = tone_share(tuning.tone_db);
    const double scale = _power_scale(share);
    const double section = section_quality(tuning.quality, order_);
    for (int index = 0; index < count_; ++index) {
        const auto position = static_cast<std::size_t>(index);
        Slot& slot = slots_[position];
        const double centre = mean_hz * table.ratio[position];
        for (StateVariableFilter& filter : slot.filters) filter.set(centre, section);
        // sqrt(2) restores the prototype's output factor (its noise has the rms of a unit sine).
        slot.noise_gain = std::numbers::sqrt2 * table.faded[position] * std::sqrt(1.0 - share) * scale *
                          resonator_noise_gain(centre, tuning.quality, order_, sample_rate_);
        slot.tone_from = slot.tone_to;
        slot.tone_to = table.faded[position] * std::sqrt(share) * scale;
        slot.tone.set_step(centre / sample_rate_);
        slot.tone.normalise();
    }
}

void ResonatorSource::render(const float* white, float* output, int samples) {
    std::fill(output, output + samples, 0.0f);
    for (int index = 0; index < count_; ++index) {
        Slot& slot = slots_[static_cast<std::size_t>(index)];
        const double tone_step = (slot.tone_to - slot.tone_from) / block_samples_;
        const auto gain = static_cast<float>(slot.noise_gain);
        for (int sample = 0; sample < samples; ++sample) {
            float value = slot.filters[0].process(white[sample] * gain).band;
            if (order_ == 2) value = slot.filters[1].process(value).band;
            slot.tone.advance();
            const double tone = (slot.tone_from + tone_step * (block_position_ + sample + 1)) * slot.tone.sine;
            output[sample] += value + static_cast<float>(tone);
        }
    }
    block_position_ += samples;
}

}  // namespace whale_engine
