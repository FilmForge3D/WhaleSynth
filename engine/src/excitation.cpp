// Excitation implementation: weights, per-tick source updates, sum and common-phase rendering.
#include <whale_engine/excitation.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Streams of one Excitation (Random::for_stream).
constexpr std::uint64_t STREAM_DRAWS = 1;
constexpr std::uint64_t STREAM_WHITE = 2;
constexpr std::uint64_t STREAM_RESONATORS = 3;
constexpr std::uint64_t STREAM_PULSES = 4;

// A source below this share of the total weight is off: -60 dB, inaudible next to the others.
constexpr double MIN_ACTIVE_WEIGHT = 1e-3;
// Unit-variance white noise from a uniform draw (variance 1/3); the narrow bands behind it make it Gaussian.
const double WHITE_SCALE = std::sqrt(3.0);
const double LN10 = std::log(10.0);

double _db_to_amplitude(double db) { return std::exp(db * LN10 / 20.0); }

// E[10^(x/20)] and E[10^(x/10)] for x ~ N(0, sd_db^2): the mean and the mean power of a
// log-normal gain with `sd_db` of spread (used to keep envelope power at 1 without measuring).
double _mean_gain(double sd_db) { return std::exp(0.5 * std::pow(sd_db * LN10 / 20.0, 2)); }
double _mean_power_gain(double sd_db) { return std::exp(0.5 * std::pow(sd_db * LN10 / 10.0, 2)); }

// AR(1) step with stationary deviation `deviation` and one-step memory `memory`.
double _ar_step(double value, double deviation, double memory, Random& random) {
    return memory * value + std::sqrt(1.0 - memory * memory) * deviation * random.normal(0.0, 1.0);
}

}  // namespace

void Excitation::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    tick_seconds_ = EXCITATION_BLOCK_SAMPLES / sample_rate;
    random_ = Random::for_stream(seed, STREAM_DRAWS);
    white_random_ = Random::for_stream(seed, STREAM_WHITE);
    resonators_.prepare(sample_rate, Random::for_stream(seed, STREAM_RESONATORS).next_bits());
    pulses_.prepare(sample_rate, Random::for_stream(seed, STREAM_PULSES).next_bits());
    table_ = PartialTable{};
    for (Slot& slot : slots_) {
        slot = Slot{};
        slot.carrier.set_phase(random_.uniform());
    }
    weights_ = {};
    start_hz_ = 0.0;
    end_hz_ = 0.0;
    block_samples_ = 1;
    block_position_ = 0;
    am_db_.fill(0.0);
    is_fluctuation_started_ = false;
    is_pulse_train_started_ = false;
    is_noise_a_started_ = false;
    is_noise_b_started_ = false;
    jitter_ = 0.0;
    shimmer_db_ = 0.0;
}

void Excitation::reset_frequency(double fundamental_hz) {
    start_hz_ = fundamental_hz;
    end_hz_ = fundamental_hz;
}

void Excitation::_set_weights(const ExcitationSettings& excitation) {
    std::array<double, 3> shares{};
    double total = 0.0;
    for (std::size_t source = 0; source < 3; ++source) {
        shares[source] = std::max(excitation.weights[source], 0.0);
        total += shares[source];
    }
    if (total <= 0.0) {
        shares = {1.0, 1.0, 1.0};
        total = 3.0;
    }
    double kept = 0.0;
    for (double& share : shares) {
        share /= total;
        if (share < MIN_ACTIVE_WEIGHT) share = 0.0;
        kept += share;
    }
    double squares = 0.0;
    for (std::size_t source = 0; source < 3; ++source) {
        weights_[source] = shares[source] / kept;
        squares += weights_[source] * weights_[source];
    }
    weight_norm_ = 1.0 / std::sqrt(squares);
}

void Excitation::_start_fluctuation(const FluctuationTuning& tuning) {
    const double tick_rate = 1.0 / tick_seconds_;
    shared_fm_.configure(tuning.fm_corner_hz, tick_rate, tuning.fm_cents);
    shared_am_.configure(tuning.am_corner_hz, tick_rate, tuning.am_db);
    shared_fm_.start(random_);
    shared_am_.start(random_);
    for (Slot& slot : slots_) {
        slot.slow_fm.configure(tuning.fm_corner_hz, tick_rate, tuning.fm_cents);
        slot.slow_am.configure(tuning.am_corner_hz, tick_rate, tuning.am_db);
        slot.slow_fm.start(random_);
        slot.slow_am.start(random_);
    }
    is_fluctuation_started_ = true;
}

void Excitation::_advance_fluctuation(const FluctuationTuning& tuning) {
    const bool is_first = !is_fluctuation_started_;
    if (is_first) _start_fluctuation(tuning);
    shared_fm_cents_ = shared_fm_.next(random_);
    shared_am_db_ = shared_am_.next(random_);
    const double shared = std::sqrt(tuning.shared_fraction);
    const double own = std::sqrt(1.0 - tuning.shared_fraction);
    for (int index = 0; index < table_.count; ++index) {
        Slot& slot = slots_[static_cast<std::size_t>(index)];
        slot.fm_from = slot.fm_to;
        slot.fm_to = shared * shared_fm_cents_ + own * slot.slow_fm.next(random_);
        if (is_first) slot.fm_from = slot.fm_to;
        am_db_[static_cast<std::size_t>(index)] = shared * shared_am_db_ + own * slot.slow_am.next(random_);
    }
}

void Excitation::_advance_pulse_train(const PulseTuning& tuning) {
    const double memory = std::exp(-tick_seconds_ / tuning.correlation_s);
    if (!is_pulse_train_started_) {
        is_pulse_train_started_ = true;
        jitter_ = tuning.jitter * random_.normal(0.0, 1.0);
        shimmer_db_ = tuning.shimmer_db * random_.normal(0.0, 1.0);
    }
    jitter_ = _ar_step(jitter_, tuning.jitter, memory, random_);
    shimmer_db_ = _ar_step(shimmer_db_, tuning.shimmer_db, memory, random_);
}

ComplexValue Excitation::_mixed_envelope(std::size_t index, double centre_hz, const ExcitationTuning& tuning) {
    Slot& slot = slots_[index];
    const auto& resonators = tuning.resonators;
    const auto& pulse = tuning.pulse;
    const auto& fluctuation = tuning.fluctuation;
    ComplexValue mixed{};
    std::array<double, 3> means{};   // mean of each unit-power envelope, for the cross terms of the power
    if (weights_[0] > 0.0) {
        const double share = tone_share(resonators.tone_db);
        slot.noise_a.set_band(centre_hz, resonators.quality, resonators.order, tick_seconds_);
        if (!is_noise_a_started_) slot.noise_a.start(random_);
        const ComplexValue noise = slot.noise_a.next(random_);
        const double spread = std::sqrt(1.0 - share);
        mixed.real += weights_[0] * (std::sqrt(share) + spread * noise.real);
        mixed.imaginary += weights_[0] * spread * noise.imaginary;
        means[0] = std::sqrt(share);
    }
    if (weights_[1] > 0.0) {
        const bool has_band = static_cast<int>(index) < std::min(pulse.noise_harmonics, table_.harmonic_count);
        const double band_power = has_band ? std::pow(10.0, pulse.noise_db / 10.0) : 0.0;
        const double norm = 1.0 / std::sqrt(_mean_power_gain(pulse.shimmer_db) + band_power);
        const double angle = 2.0 * std::numbers::pi * table_.ratio[index] * jitter_;
        const double gain = _db_to_amplitude(shimmer_db_);
        ComplexValue envelope{gain * std::cos(angle), gain * std::sin(angle)};
        if (has_band) {
            slot.noise_b.set_band(centre_hz, pulse.noise_quality, 2, tick_seconds_);
            if (!is_noise_b_started_) slot.noise_b.start(random_);
            const ComplexValue band = slot.noise_b.next(random_);
            const double band_gain = _db_to_amplitude(pulse.noise_db);
            envelope.real += band_gain * band.real;
            envelope.imaginary += band_gain * band.imaginary;
        }
        mixed.real += weights_[1] * norm * envelope.real;
        mixed.imaginary += weights_[1] * norm * envelope.imaginary;
        const double phase_spread = 2.0 * std::numbers::pi * table_.ratio[index] * pulse.jitter;
        means[1] = _mean_gain(pulse.shimmer_db) * std::exp(-0.5 * phase_spread * phase_spread) * norm;
    }
    if (weights_[2] > 0.0) {
        const double norm = 1.0 / std::sqrt(_mean_power_gain(fluctuation.am_db));
        mixed.real += weights_[2] * norm * _db_to_amplitude(am_db_[index]);
        means[2] = _mean_gain(fluctuation.am_db) * norm;
    }
    double power = 0.0;
    for (std::size_t first = 0; first < 3; ++first) {
        power += weights_[first] * weights_[first];
        for (std::size_t second = first + 1; second < 3; ++second) {
            power += 2.0 * weights_[first] * weights_[second] * means[first] * means[second];
        }
    }
    const double scale = 1.0 / std::sqrt(power);
    return {mixed.real * scale, mixed.imaginary * scale};
}

void Excitation::set_block(const SpectrumSettings& spectrum, const ExcitationSettings& excitation,
                           double fundamental_hz, int samples, const HarmonicGains* gains) {
    mixing_ = excitation.mixing;
    if (end_hz_ <= 0.0) end_hz_ = fundamental_hz;
    start_hz_ = end_hz_;
    end_hz_ = fundamental_hz;
    block_samples_ = std::max(samples, 1);
    block_position_ = 0;
    table_.update(spectrum, fundamental_hz, sample_rate_, random_, gains);
    // The pulse train is one waveform, so its overtones share the second harmonic's gain.
    pulses_.set_overtone_gain(gains == nullptr ? 1.0 : (*gains)[1]);
    _set_weights(excitation);
    const double mean_hz = 0.5 * (start_hz_ + end_hz_);
    const ExcitationTuning& tuning = tuning_for(mixing_);
    if (mixing_ == MixingMode::sum) {
        _set_block_sum(tuning, mean_hz);
    } else {
        _set_block_common_phase(tuning, mean_hz);
    }
}

void Excitation::_set_block_sum(const ExcitationTuning& tuning, double mean_hz) {
    if (weights_[0] > 0.0) resonators_.set_block(table_, tuning.resonators, mean_hz, block_samples_);
    if (weights_[1] > 0.0) pulses_.set_block(table_, tuning.pulse, mean_hz, block_samples_);
    if (weights_[2] <= 0.0) return;
    _advance_fluctuation(tuning.fluctuation);
    // The slow AM raises the mean power; scaling it out keeps (c) at the power of the plain tone.
    const double power_scale = 1.0 / std::sqrt(_mean_power_gain(tuning.fluctuation.am_db));
    for (int index = 0; index < table_.count; ++index) {
        const auto position = static_cast<std::size_t>(index);
        Slot& slot = slots_[position];
        const double wander_cents = 0.5 * (slot.fm_from + slot.fm_to);
        slot.carrier.set_step(mean_hz * table_.ratio[position] * std::exp2(wander_cents / 1200.0) / sample_rate_);
        slot.carrier.normalise();
        slot.level_from = slot.level_to;
        slot.level_to = table_.faded[position] * _db_to_amplitude(am_db_[position]) * power_scale;
    }
}

void Excitation::_set_block_common_phase(const ExcitationTuning& tuning, double mean_hz) {
    if (weights_[2] > 0.0) _advance_fluctuation(tuning.fluctuation);
    if (weights_[1] > 0.0) _advance_pulse_train(tuning.pulse);
    for (int index = 0; index < table_.count; ++index) {
        const auto position = static_cast<std::size_t>(index);
        Slot& slot = slots_[position];
        slot.envelope_from = slot.envelope_to;
        slot.envelope_to = _mixed_envelope(position, mean_hz * table_.ratio[position], tuning);
        slot.level_from = slot.level_to;
        slot.level_to = table_.faded[position];
        // The slow FM moves the shared carrier, scaled by the share of (c) (mixing_phase.combine_parts).
        const double wander_cents = weights_[2] * 0.5 * (slot.fm_from + slot.fm_to);
        slot.carrier.set_step(mean_hz * table_.ratio[position] * std::exp2(wander_cents / 1200.0) / sample_rate_);
        slot.carrier.normalise();
    }
    if (weights_[0] > 0.0) is_noise_a_started_ = true;
    if (weights_[1] > 0.0) is_noise_b_started_ = true;
}

void Excitation::render(float* output, int samples) {
    int done = 0;
    while (done < samples) {
        const int chunk = std::min(samples - done, EXCITATION_BLOCK_SAMPLES);
        if (mixing_ == MixingMode::sum) {
            _render_sum(output + done, chunk);
        } else {
            _render_common_phase(output + done, chunk);
        }
        block_position_ += chunk;
        done += chunk;
    }
}

void Excitation::_render_fluctuation(float* output, int samples) {
    std::fill(output, output + samples, 0.0f);
    for (int index = 0; index < table_.count; ++index) {
        Slot& slot = slots_[static_cast<std::size_t>(index)];
        const double level_step = (slot.level_to - slot.level_from) / block_samples_;
        for (int sample = 0; sample < samples; ++sample) {
            slot.carrier.advance();
            const double level = slot.level_from + level_step * (block_position_ + sample + 1);
            output[sample] += static_cast<float>(level * slot.carrier.sine);
        }
    }
}

void Excitation::_render_sum(float* output, int samples) {
    std::fill(output, output + samples, 0.0f);
    const bool is_a_on = weights_[0] > 0.0;
    const bool is_b_on = weights_[1] > 0.0;
    for (int sample = 0; sample < samples; ++sample) {
        const auto position = static_cast<std::size_t>(sample);
        if (is_a_on) white_a_[position] = static_cast<float>((white_random_.uniform() * 2.0 - 1.0) * WHITE_SCALE);
        if (is_b_on) white_b_[position] = static_cast<float>((white_random_.uniform() * 2.0 - 1.0) * WHITE_SCALE);
    }
    const auto scale = [this](std::size_t source) { return static_cast<float>(weights_[source] * weight_norm_); };
    if (is_a_on) {
        resonators_.render(white_a_.data(), source_a_.data(), samples);
        for (int sample = 0; sample < samples; ++sample) output[sample] += scale(0) * source_a_[static_cast<std::size_t>(sample)];
    }
    if (is_b_on) {
        pulses_.render(white_b_.data(), source_b_.data(), samples);
        for (int sample = 0; sample < samples; ++sample) output[sample] += scale(1) * source_b_[static_cast<std::size_t>(sample)];
    }
    if (weights_[2] > 0.0) {
        _render_fluctuation(source_c_.data(), samples);
        for (int sample = 0; sample < samples; ++sample) output[sample] += scale(2) * source_c_[static_cast<std::size_t>(sample)];
    }
}

void Excitation::_render_common_phase(float* output, int samples) {
    std::fill(output, output + samples, 0.0f);
    for (int index = 0; index < table_.count; ++index) {
        Slot& slot = slots_[static_cast<std::size_t>(index)];
        const double level_step = (slot.level_to - slot.level_from) / block_samples_;
        const double real_step = (slot.envelope_to.real - slot.envelope_from.real) / block_samples_;
        const double imaginary_step = (slot.envelope_to.imaginary - slot.envelope_from.imaginary) / block_samples_;
        for (int sample = 0; sample < samples; ++sample) {
            slot.carrier.advance();
            const int position = block_position_ + sample + 1;
            const double real = slot.envelope_from.real + real_step * position;
            const double imaginary = slot.envelope_from.imaginary + imaginary_step * position;
            const double level = slot.level_from + level_step * position;
            output[sample] += static_cast<float>(level * (real * slot.carrier.cosine - imaginary * slot.carrier.sine));
        }
    }
}

}  // namespace whale_engine
