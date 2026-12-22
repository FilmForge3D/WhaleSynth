// PulseSource implementation.
#include <whale_engine/pulse_source.hpp>

#include <whale_engine/narrowband_noise.hpp>
#include <whale_engine/resonator_source.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Bounds of the fit, log of power and of ratio (excitation.SOURCE_BOUNDS).
constexpr double MIN_POWER = 1.0;
constexpr double MAX_POWER = 16.0;
constexpr double MIN_RATIO = 0.5;
constexpr double MAX_RATIO = 40.0;
constexpr int COARSE_HALF_POINTS = 32;     // 65 x 65 grid over the bounds
constexpr int MAX_GRID_POINTS = 2 * COARSE_HALF_POINTS + 1;
constexpr int REFINE_HALF_POINTS = 2;      // 5 x 5 around the best point
constexpr int REFINE_ROUNDS = 3;
constexpr double MIN_HARMONIC_RATIO = 1e-12;   // floor of a harmonic re harmonic 1 (-240 dB)
constexpr double MISSING_HARMONIC_DB = -90.0;
constexpr double MIN_CYCLE_FACTOR = 0.2;
// Two sections of a 4th-order Butterworth low-pass (excitation.BUTTERWORTH_FOURTH_QUALITIES).
constexpr std::array<double, 2> LOWPASS_QUALITIES{0.5411961, 1.3065630};
constexpr double TRAIN_RMS = std::numbers::sqrt2 / 2.0;   // rms of a unit sine

// 1 / |Gamma(x)| for any real x, finite also at the poles x = 0, -1, ... (where it is 0).
double _inverse_gamma_magnitude(double x) {
    if (x > 0.0) return std::exp(-std::lgamma(x));
    return std::abs(std::sin(std::numbers::pi * x)) / std::numbers::pi * std::exp(std::lgamma(1.0 - x));
}

using HarmonicLevels = std::array<double, 3>;   // harmonics 2, 3, 4 in dB re harmonic 1

// Levels of cycle harmonics 2-4 re harmonic 1 for a pulse of `power`.
HarmonicLevels _cycle_levels_db(double power) {
    const double first = pulse_harmonic_magnitude(power, 1);
    HarmonicLevels levels{};
    for (int harmonic = 2; harmonic <= 4; ++harmonic) {
        const double cycle = pulse_harmonic_magnitude(power, harmonic) / first;
        levels[static_cast<std::size_t>(harmonic - 2)] = 20.0 * std::log10(std::max(cycle, MIN_HARMONIC_RATIO));
    }
    return levels;
}

// Gain of the 4th-order low-pass at `ratio` x f0 for harmonics 2-4, dB re its gain at harmonic 1.
HarmonicLevels _lowpass_levels_db(double ratio) {
    HarmonicLevels levels{};
    for (int harmonic = 2; harmonic <= 4; ++harmonic) {
        levels[static_cast<std::size_t>(harmonic - 2)] = -10.0 * std::log10(1.0 + std::pow(harmonic / ratio, 8.0)) +
                                                         10.0 * std::log10(1.0 + std::pow(1.0 / ratio, 8.0));
    }
    return levels;
}

struct LogPoint {
    double power = 0.0;    // ln of the power
    double ratio = 0.0;    // ln of the low-pass ratio
};

// Best point of a (2 half + 1)^2 grid around `centre` with spacing `step`, clamped to the bounds.
// The cycle levels depend on the row only and the low-pass levels on the column only, so each is
// computed once per row / column.
LogPoint _search_grid(LogPoint centre, LogPoint step, int half_points, const std::array<double, 3>& target_db) {
    const int points = 2 * half_points + 1;
    std::array<double, MAX_GRID_POINTS> powers{};
    std::array<double, MAX_GRID_POINTS> ratios{};
    std::array<HarmonicLevels, MAX_GRID_POINTS> cycles{};
    std::array<HarmonicLevels, MAX_GRID_POINTS> lowpasses{};
    for (int index = 0; index < points; ++index) {
        const auto slot = static_cast<std::size_t>(index);
        powers[slot] = std::clamp(centre.power + (index - half_points) * step.power, std::log(MIN_POWER), std::log(MAX_POWER));
        ratios[slot] = std::clamp(centre.ratio + (index - half_points) * step.ratio, std::log(MIN_RATIO), std::log(MAX_RATIO));
        cycles[slot] = _cycle_levels_db(std::exp(powers[slot]));
        lowpasses[slot] = _lowpass_levels_db(std::exp(ratios[slot]));
    }
    LogPoint best = centre;
    double best_error = 1e300;
    for (std::size_t row = 0; row < static_cast<std::size_t>(points); ++row) {
        for (std::size_t column = 0; column < static_cast<std::size_t>(points); ++column) {
            double error = 0.0;
            for (std::size_t harmonic = 0; harmonic < 3; ++harmonic) {
                const double difference = cycles[row][harmonic] + lowpasses[column][harmonic] - target_db[harmonic];
                error += difference * difference;
            }
            if (error < best_error) {
                best_error = error;
                best = {powers[row], ratios[column]};
            }
        }
    }
    return best;
}

}  // namespace

double pulse_harmonic_magnitude(double power, int harmonic) {
    // (0.5 - 0.5 cos t)^p = sin^(2p)(t / 2); its Fourier coefficients are
    // Gamma(2p + 1) / (4^p Gamma(p + k + 1) Gamma(p - k + 1)).
    const double log_value = std::lgamma(2.0 * power + 1.0) - power * std::log(4.0) - std::lgamma(power + harmonic + 1.0);
    return std::exp(log_value) * _inverse_gamma_magnitude(power - harmonic + 1.0);
}

SourceFit fit_source_filter(const std::array<double, 3>& target_db) {
    const double high_power = std::log(MAX_POWER);
    const double low_ratio = std::log(MIN_RATIO);
    const double high_ratio = std::log(MAX_RATIO);
    LogPoint step{high_power / (2.0 * COARSE_HALF_POINTS), (high_ratio - low_ratio) / (2.0 * COARSE_HALF_POINTS)};
    LogPoint best = _search_grid({high_power / 2.0, (low_ratio + high_ratio) / 2.0}, step, COARSE_HALF_POINTS, target_db);
    for (int round = 0; round < REFINE_ROUNDS; ++round) {
        step = {step.power / 2.0, step.ratio / 2.0};
        best = _search_grid(best, step, REFINE_HALF_POINTS, target_db);
    }
    return {std::exp(best.power), std::exp(best.ratio)};
}

void PulseSource::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    random_ = Random(seed);
    for (StateVariableFilter& filter : lowpass_) filter.prepare(sample_rate);
    for (Band& band : bands_) {
        band = Band{};
        for (StateVariableFilter& filter : band.filters) filter.prepare(sample_rate);
    }
    is_fitted_ = false;
    is_started_ = false;
    overtone_gain_ = 1.0;
    overtone_target_ = 1.0;
    overtone_step_ = 0.0;
    phase_ = 0.0;
    factor_ = 1.0;
    band_count_ = 0;
}

void PulseSource::_refit(const PartialTable& table) {
    std::array<double, 3> target{};
    for (int harmonic = 1; harmonic <= 3; ++harmonic) {
        const auto slot = static_cast<std::size_t>(harmonic);
        target[slot - 1] = harmonic < table.harmonic_count
                               ? 20.0 * std::log10(std::max(table.level[slot], 1e-6) / std::max(table.level[0], 1e-6))
                               : MISSING_HARMONIC_DB;
    }
    if (is_fitted_ && target == fitted_target_) return;
    fitted_target_ = target;
    is_fitted_ = true;
    fit_ = fit_source_filter(target);
    const double mean = pulse_harmonic_magnitude(fit_.power, 0);
    first_harmonic_ = 2.0 * pulse_harmonic_magnitude(fit_.power, 1);
    for (int index = 0; index <= SHAPE_POINTS; ++index) {
        const double raised = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * index / SHAPE_POINTS);
        shape_[static_cast<std::size_t>(index)] = std::pow(raised, fit_.power) - mean;
    }
    double cycle_power = 0.0;
    double filtered_power = 0.0;
    for (int harmonic = 1; harmonic <= HARMONIC_SUM_COUNT; ++harmonic) {
        const double magnitude = pulse_harmonic_magnitude(fit_.power, harmonic);
        const double response = 1.0 / (1.0 + std::pow(harmonic / fit_.lowpass_ratio, 8.0));
        cycle_power += magnitude * magnitude;
        filtered_power += magnitude * magnitude * response;
    }
    train_scale_ = TRAIN_RMS / std::sqrt(2.0 * cycle_power);
    train_lowpass_share_ = filtered_power / cycle_power;
}

void PulseSource::_next_cycle(double hz) {
    const double memory = std::exp(-1.0 / (std::max(hz, 1e-3) * correlation_s_));
    const double spread = std::sqrt(1.0 - memory * memory);
    jitter_ = memory * jitter_ + spread * jitter_sd_ * random_.normal(0.0, 1.0);
    shimmer_db_ = memory * shimmer_db_ + spread * shimmer_sd_db_ * random_.normal(0.0, 1.0);
    factor_ = std::max(1.0 + jitter_, MIN_CYCLE_FACTOR);
    gain_previous_ = gain_current_;
    gain_current_ = gain_next_;
    gain_next_ = std::pow(10.0, shimmer_db_ / 20.0);
}

double PulseSource::_gain_at(double phase) const {
    // The prototype interpolates between the gains at the cycle centres, so a gain step at the
    // cycle edge cannot click; the next cycle's gain is drawn one cycle ahead for that.
    if (phase < 0.5) return gain_previous_ + (gain_current_ - gain_previous_) * (0.5 + phase);
    return gain_current_ + (gain_next_ - gain_current_) * (phase - 0.5);
}

void PulseSource::set_block(const PartialTable& table, const PulseTuning& tuning, double mean_hz, int block_samples) {
    if (!is_started_) overtone_gain_ = overtone_target_;
    overtone_step_ = (overtone_target_ - overtone_gain_) / std::max(block_samples, 1);
    mean_hz_ = mean_hz;
    phase_step_ = mean_hz / sample_rate_;
    jitter_sd_ = tuning.jitter;
    shimmer_sd_db_ = tuning.shimmer_db;
    correlation_s_ = tuning.correlation_s;
    if (!is_started_) {
        is_started_ = true;
        jitter_ = jitter_sd_ * random_.normal(0.0, 1.0);
        shimmer_db_ = shimmer_sd_db_ * random_.normal(0.0, 1.0);
        gain_next_ = std::pow(10.0, shimmer_db_ / 20.0);
        for (int cycle = 0; cycle < 3; ++cycle) _next_cycle(mean_hz);
    }
    _refit(table);
    for (std::size_t section = 0; section < lowpass_.size(); ++section) {
        lowpass_[section].set(mean_hz * fit_.lowpass_ratio, LOWPASS_QUALITIES[section]);
    }
    // Noise bands on the first harmonics, at tuning.noise_db below the train (before the low-pass),
    // weighted by the harmonic levels; their power after the low-pass enters the output scale.
    band_count_ = std::clamp(std::min(tuning.noise_harmonics, table.harmonic_count), 0, MAX_NOISE_BANDS);
    double level_squares = 0.0;
    for (int index = 0; index < band_count_; ++index) {
        level_squares += table.level[static_cast<std::size_t>(index)] * table.level[static_cast<std::size_t>(index)];
    }
    const double noise_ratio = std::pow(10.0, tuning.noise_db / 10.0);
    const double noise_scale = level_squares > 0.0 ? std::sqrt(noise_ratio / level_squares) : 0.0;
    const double section = section_quality(tuning.noise_quality, 2);
    double noise_power = 0.0;
    for (int index = 0; index < band_count_; ++index) {
        const auto slot = static_cast<std::size_t>(index);
        Band& band = bands_[slot];
        const double centre = mean_hz * table.ratio[slot];
        for (StateVariableFilter& filter : band.filters) filter.set(centre, section);
        band.gain = noise_scale * table.faded[slot] * resonator_noise_gain(centre, tuning.noise_quality, 2, sample_rate_);
        const double response = 1.0 / (1.0 + std::pow(table.ratio[slot] / fit_.lowpass_ratio, 8.0));
        noise_power += noise_scale * noise_scale * 0.5 * table.level[slot] * table.level[slot] * response;
    }
    const double filtered_power = 0.5 * train_lowpass_share_ + noise_power;
    output_scale_ = filtered_power > 0.0 ? std::sqrt(table.reference_power() / filtered_power) : 0.0;
}

void PulseSource::set_overtone_gain(double gain) { overtone_target_ = gain; }

void PulseSource::render(const float* white, float* output, int samples) {
    for (int sample = 0; sample < samples; ++sample) {
        phase_ += phase_step_ * factor_;
        if (phase_ >= 1.0) {
            phase_ -= std::floor(phase_);
            _next_cycle(mean_hz_);
        }
        const double position = phase_ * SHAPE_POINTS;
        const auto index = static_cast<std::size_t>(position);
        const double fraction = position - static_cast<double>(index);
        double shape = shape_[index] + (shape_[index + 1] - shape_[index]) * fraction;
        overtone_gain_ += overtone_step_;
        if (overtone_gain_ != 1.0) {
            // The cycle peaks at phase 0.5, so its first harmonic is a negative cosine.
            const double first = -first_harmonic_ * std::cos(2.0 * std::numbers::pi * phase_);
            shape = first + (shape - first) * overtone_gain_;
        }
        auto mixed = static_cast<float>(shape * _gain_at(phase_) * train_scale_);
        for (int band = 0; band < band_count_; ++band) {
            Band& noise = bands_[static_cast<std::size_t>(band)];
            const float first = noise.filters[0].process(white[sample] * static_cast<float>(noise.gain)).band;
            mixed += noise.filters[1].process(first).band;
        }
        float value = lowpass_[0].process(mixed).low;
        value = lowpass_[1].process(value).low;
        output[sample] = value * static_cast<float>(output_scale_);
    }
}

}  // namespace whale_engine
