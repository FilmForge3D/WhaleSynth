// OscillatorBank implementation.
#include <whale_engine/oscillator_bank.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace whale_engine {

namespace {

constexpr int SUBHARMONIC_HALF = MAX_PARTIALS;
constexpr int SUBHARMONIC_THIRD = MAX_PARTIALS + 1;
constexpr int SLOT_COUNT = MAX_PARTIALS + 2;
// Plan E4: partials above 0.45·fs are silent; the fade starts 0.05·fs lower to stay soft.
constexpr double NYQUIST_FADE_END = 0.45;
constexpr double NYQUIST_FADE_WIDTH = 0.05;
// Drift glides 2 % of the way per tick: ~50 ticks ≈ 33 ms time constant at 48 kHz.
constexpr double DRIFT_GLIDE = 0.02;
// A new drift target on average every 256 ticks (≈ 0.17 s at 48 kHz): slow shimmer.
constexpr double DRIFT_RETARGET_CHANCE = 1.0 / 256.0;
// Micro FM/AM rates per partial: 1.5-5 Hz, slow irregular wobble below a sung vibrato
// (~5-7 Hz), so it reads as life rather than as a deliberate vibrato. Chosen by design,
// to be confirmed by ear at H1.
constexpr double WOBBLE_RATE_MIN_HZ = 1.5;
constexpr double WOBBLE_RATE_MAX_HZ = 5.0;
// Each partial gets 50-100 % of the set depth, so partials do not wobble in lockstep.
constexpr double WOBBLE_SCALE_MIN = 0.5;
// Separate random stream for the wobble, so units without it render as before.
constexpr std::uint64_t WOBBLE_STREAM = 1;

double _nyquist_gain(double frequency_hz, double sample_rate) {
    const double fade_end = NYQUIST_FADE_END * sample_rate;
    return std::clamp((fade_end - frequency_hz) / (NYQUIST_FADE_WIDTH * sample_rate), 0.0, 1.0);
}

}  // namespace

void SpectrumSettings::set_harmonic_levels(std::initializer_list<double> levels_db) {
    harmonic_level_count = 0;
    for (const double level : levels_db) {
        if (harmonic_level_count == MAX_PARTIALS) break;
        harmonic_levels_db[static_cast<std::size_t>(harmonic_level_count++)] = level;
    }
}

double lowpass_gain(double ratio, double lowpass_harmonic) {
    if (lowpass_harmonic <= 0.0) return 1.0;
    const double relative = ratio / lowpass_harmonic;
    return 1.0 / std::sqrt(1.0 + relative * relative * relative * relative);  // 2nd-order Butterworth
}

void OscillatorBank::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    random_ = Random(seed);
    Random wobble_random = Random::for_stream(seed, WOBBLE_STREAM);
    for (int index = 0; index < SLOT_COUNT; ++index) {
        Partial& partial = partials_[static_cast<std::size_t>(index)];
        partial = Partial{};
        partial.phase = random_.uniform();  // random start phases avoid a summed spike
        partial.ratio = index + 1.0;
        partial.wobble_phase = wobble_random.uniform();
        partial.wobble_rate_hz = wobble_random.uniform(WOBBLE_RATE_MIN_HZ, WOBBLE_RATE_MAX_HZ);
        partial.wobble_scale = wobble_random.uniform(WOBBLE_SCALE_MIN, 1.0);
        previous_levels_[static_cast<std::size_t>(index)] = 0.0;
    }
    partials_[SUBHARMONIC_HALF].ratio = 0.5;
    partials_[SUBHARMONIC_THIRD].ratio = 1.0 / 3.0;
    active_count_ = 0;
    start_hz_ = 0.0;
    end_hz_ = 0.0;
    block_samples_ = 1;
    block_position_ = 0;
}

void OscillatorBank::reset_frequency(double fundamental_hz) {
    start_hz_ = fundamental_hz;
    end_hz_ = fundamental_hz;
}

double OscillatorBank::_base_level(const SpectrumSettings& spectrum, int index) const {
    if (index < active_count_) {
        const double level_db = spectrum.harmonic_level_count > 0
                                    ? spectrum.harmonic_levels_db[static_cast<std::size_t>(index)]
                                    : spectrum.tilt_db_per_octave * std::log2(index + 1.0);
        return std::pow(10.0, level_db / 20.0);
    }
    if (index == SUBHARMONIC_HALF) return spectrum.subharmonic_half;
    if (index == SUBHARMONIC_THIRD) return spectrum.subharmonic_third;
    return 0.0;
}

void OscillatorBank::_update_levels(const SpectrumSettings& spectrum, double fundamental_hz) {
    const double block_seconds = block_samples_ / sample_rate_;
    double level_sum = 0.0;
    for (int index = 0; index < SLOT_COUNT; ++index) {
        Partial& partial = partials_[static_cast<std::size_t>(index)];
        previous_levels_[static_cast<std::size_t>(index)] = partial.level;
        if (random_.uniform() < DRIFT_RETARGET_CHANCE) {
            partial.drift_target = random_.uniform(-1.0, 1.0);
        }
        partial.drift += (partial.drift_target - partial.drift) * DRIFT_GLIDE;
        partial.wobble_phase += partial.wobble_rate_hz * block_seconds;
        partial.wobble_phase -= std::floor(partial.wobble_phase);
        const double wobble = std::sin(2.0 * std::numbers::pi * partial.wobble_phase);
        const double wobble_late = std::cos(2.0 * std::numbers::pi * partial.wobble_phase);
        partial.fm_from = partial.fm_to;
        partial.fm_to = std::exp2(spectrum.micro_fm_cents * partial.wobble_scale * wobble / 1200.0);
        const double tremolo = 1.0 + spectrum.micro_am_depth * partial.wobble_scale * wobble_late;
        const double drifted = _base_level(spectrum, index) * (1.0 + spectrum.drift_depth * partial.drift) *
                               lowpass_gain(partial.ratio, spectrum.lowpass_harmonic);
        level_sum += drifted;
        partial.level = drifted * tremolo * _nyquist_gain(fundamental_hz * partial.ratio, sample_rate_);
    }
    // Normalise by the undamped sum so the peak stays ≤ 1 whatever profile and count
    // (tremolo can lift it by at most its depth; units keep micro_am_depth small).
    const double scale = level_sum > 0.0 ? 1.0 / level_sum : 0.0;
    for (Partial& partial : partials_) {
        partial.level *= scale;
    }
}

void OscillatorBank::set_block(const SpectrumSettings& spectrum, double fundamental_hz, int samples,
                               const HarmonicGains* gains) {
    const int wanted = std::clamp(
        spectrum.harmonic_level_count > 0 ? spectrum.harmonic_level_count : spectrum.partial_count, 1, MAX_PARTIALS);
    if (wanted != active_count_) {
        // Fixed detune per harmonic, drawn on each count change; the fundamental stays exact.
        for (int index = 1; index < wanted; ++index) {
            const double cents = random_.uniform(-1.0, 1.0) * spectrum.detune_cents;
            partials_[static_cast<std::size_t>(index)].ratio = (index + 1.0) * std::exp2(cents / 1200.0);
        }
        active_count_ = wanted;
    }
    start_hz_ = end_hz_;
    end_hz_ = fundamental_hz;
    block_samples_ = std::max(samples, 1);
    block_position_ = 0;
    _update_levels(spectrum, fundamental_hz);
    if (gains == nullptr) return;
    for (std::size_t index = 1; index < gains->size(); ++index) partials_[index].level *= (*gains)[index];
}

void OscillatorBank::render(float* output, int samples) {
    std::fill(output, output + samples, 0.0f);
    const double hz_step = (end_hz_ - start_hz_) / block_samples_;
    for (std::size_t slot = 0; slot < partials_.size(); ++slot) {
        Partial& partial = partials_[slot];
        const double level_from = previous_levels_[slot];
        if (partial.level == 0.0 && level_from == 0.0) {
            continue;
        }
        const double level_step = (partial.level - level_from) / block_samples_;
        const double fm_step = (partial.fm_to - partial.fm_from) / block_samples_;
        for (int sample = 0; sample < samples; ++sample) {
            const int position = block_position_ + sample + 1;
            const double fm = partial.fm_from + fm_step * position;
            partial.phase += (start_hz_ + hz_step * position) * partial.ratio * fm / sample_rate_;
            // The phase never falls below 0, so cutting off the fraction is floor() without its call.
            partial.phase -= static_cast<double>(static_cast<std::int64_t>(partial.phase));
            const double level = level_from + level_step * position;
            output[sample] += static_cast<float>(level * std::sin(2.0 * std::numbers::pi * partial.phase));
        }
    }
    block_position_ += samples;
}

}  // namespace whale_engine
