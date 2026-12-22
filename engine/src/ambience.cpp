// Ambience wobble: 1/f noise (parallel one-pole bank) -> 9.2 Hz high-pass -> one-pole low-pass whose
// corner follows the level -> swell/gust gain -> fixed 4th-order low-pass at 800 Hz; bubbles and bursts
// added on top; background layer: white noise -> elliptic band (94-448 Hz) -> gain, added last.
#include <whale_engine/ambience.hpp>

#include <whale_engine/control_clock.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <span>
#include <vector>

namespace whale_engine {

namespace {

constexpr std::uint64_t NOISE_LEFT_STREAM = 1;
constexpr std::uint64_t NOISE_RIGHT_STREAM = 2;
constexpr std::uint64_t CONTROL_STREAM = 3;
constexpr std::uint64_t BUBBLE_STREAM = 4;
constexpr std::uint64_t BURST_STREAM = 5;
constexpr std::uint64_t BACKGROUND_LEFT_STREAM = 6;
constexpr std::uint64_t BACKGROUND_RIGHT_STREAM = 7;

// Background layer (T9d, ocean.py `BACKGROUND_SHAPE_DB`, the PMEL band of docs/ozean-atmo.md section 9).
// The prototype shapes the noise by FFT; here two elliptic filters of 8th order in series do it: a
// high-pass for the steep lower skirt (-18 dB at 80 Hz, -48 dB at 68 Hz) and a low-pass for the cliff
// at 500 Hz. Edge, passband ripple and stopband depth of both come from a least-squares fit
// (Nelder-Mead, scipy 1.18) of the cascade's dB response to the table between 30 and 620 Hz, weights 6
// within 100-400 Hz and 0.3 where the table is under -60 dB, overall gain free. The result stays within
// -0.4/+0.8 dB of the table in 100-400 Hz and within 3 dB on the skirts down to -60 dB; stopbands
// are under -91 dB (high-pass) and -68 dB (low-pass) re the passband.
constexpr double BACKGROUND_HIGH_PASS_HZ = 94.10;
constexpr double BACKGROUND_LOW_PASS_HZ = 448.22;
constexpr double BACKGROUND_MIN_RATE = 2000.0;   // under it the 448 Hz edge has no room below Nyquist
constexpr double BACKGROUND_NORMALISATION_RUN_S = 1.0;   // 16 time constants of the 94 Hz section (Q 8.6)
constexpr double BACKGROUND_WARMUP_S = 1.0;

// One section of an analog elliptic low-pass prototype with passband edge 1 rad/s, unity DC gain:
// (w0/zero)^2 (s^2 + zero^2) / (s^2 + (w0/quality) s + w0^2). Values are the pole/zero pairs of
// scipy.signal.ellipap(8, ripple, stopband), each pole paired with the zero nearest to its magnitude.
struct EllipticSection {
    double zero;
    double pole;
    double quality;
};

// ellipap(8, 0.0289 dB, 91.23 dB)
constexpr std::array<EllipticSection, 4> HIGH_PASS_PROTOTYPE = {{
    {1.7050552472, 1.0506650651, 8.5503682714},
    {1.9561278424, 0.9498639187, 2.4425311405},
    {2.8106633253, 0.7471915761, 1.0996178960},
    {7.7682677966, 0.5124878288, 0.5703056276},
}};
// ellipap(8, 0.5438 dB, 68.30 dB)
constexpr std::array<EllipticSection, 4> LOW_PASS_PROTOTYPE = {{
    {1.1979225803, 1.0030616302, 23.1620572452},
    {1.3182648448, 0.9239478938, 5.7720226672},
    {1.7694396869, 0.7224321602, 2.0528511858},
    {4.6232690900, 0.3904264111, 0.7031707272},
}};

// Event values are the T9c parameters of ocean.py (`OceanParameters`), sources as commented there.
constexpr double BUBBLE_RATE_PER_MINUTE = 45.0;
constexpr double SWELL_CLUSTERING = 0.8;               // rate ~ exp(k * swell); the mean is kept by exp(-k^2/2)
constexpr double SMALL_RADIUS_M = 0.0019;              // median centroid of MARS impulses, 1.7 kHz
constexpr double SMALL_RADIUS_SIGMA = 0.4;
constexpr double LARGE_BUBBLE_SHARE = 0.25;
constexpr double LARGE_RADIUS_M = 0.005;
constexpr double LARGE_RADIUS_SIGMA = 0.4;
constexpr double BUBBLE_LEVEL_DB = 12.0;
constexpr double BUBBLE_LEVEL_TAIL_DB = 3.0;
constexpr double BUBBLE_ENERGY_EXPONENT = 2.0;         // power ~ r^2, design choice of the prototype
// Prototype value -6; -3 since the user's listening decision of 2026-12-04 (events 3 dB louder).
constexpr double EVENTS_VS_WOBBLE_DB = -3.0;
// The prototype takes the event reference from the wobble before its 800 Hz split; that is 0.23 dB
// more power than the filtered wobble the module level refers to (ocean.generate, seeds 1-10,
// 120 s: 0.22-0.23 dB).
constexpr double RAW_WOBBLE_OVER_FILTERED_DB = 0.23;
constexpr double BURST_RATE_PER_MINUTE = 2.0;
constexpr double BURST_DURATION_S = 3.0;
constexpr double BURST_DURATION_SIGMA = 0.4;
constexpr double BURST_COUNT = 80.0;
constexpr double BURST_COUNT_SIGMA = 0.4;
constexpr double BURST_RADIUS_M = 0.0054;              // 600 Hz
constexpr double BURST_RADIUS_SIGMA = 0.3;
constexpr double BURST_LEVEL_DB = -2.0;
constexpr double BURST_LEVEL_TAIL_DB = 2.0;
constexpr double BURST_PAN_SPREAD = 0.1;               // radians around the burst's own position
constexpr double BURST_PAN_MARGIN = 0.2;
constexpr double BURST_SPAN_RISE_TIMES = 6.0;          // density u exp(1 - u) is 4 % of its peak at 6

// Values below are the T9c parameters of ocean.py (`OceanParameters`, docs/ozean-atmo.md section 8).
constexpr double FLOW_CORNER_HZ = 500.0;
constexpr double HIGH_PASS_HZ = 9.2;              // sensor roll-off of the round-1 fit
constexpr double SWELL_LOW_PERIOD_S = 20.0;
constexpr double SWELL_HIGH_PERIOD_S = 2.5;
constexpr double SWELL_DB = 3.0;
constexpr double GUST_DB = 1.5;
constexpr double GUST_CUTOFF_HZ = 0.2;
constexpr double CORNER_OCTAVES_PER_DB = 0.03;
constexpr double SPLIT_HZ = 800.0;                // eq_split_hz: the equalizer never opened, so a fixed filter
constexpr double BUTTERWORTH_QUALITY = 0.7071067811865476;   // second order
constexpr std::array<double, 2> SPLIT_QUALITIES = {0.5411961001461969, 1.3065629648763766};   // 4th order

// Warm-up before the first sample: modulators as in ocean.py (30 s), audio chain one second so the
// 1 Hz bank pole has settled (time constant 0.16 s).
constexpr double MODULATOR_WARMUP_S = 30.0;
constexpr double CHAIN_WARMUP_S = 1.0;
// Normalisation run: 60 s is over 13 time constants of the slowest section (0.05 Hz high-pass).
constexpr double VARIANCE_RUN_S = 60.0;

// Pole k of the 1/f bank sits at 2^(k/2) Hz with amplitude weight f^-1/2; summed coherently that
// gives a density within about 1 dB of 1/f from 20 Hz up (checked against the exact spectrum).
constexpr double POLE_LIMIT_OF_RATE = 0.4;
constexpr double LOWEST_POLE_HZ = 1.0;

// Calibration integral: log grid from 0.05 Hz (far under the high-pass) to Nyquist, and a Gaussian
// grid of ±4 standard deviations over the level distribution.
constexpr int FREQUENCY_POINTS = 3000;
constexpr double LOWEST_GRID_HZ = 0.05;
constexpr int LEVEL_POINTS = 41;
constexpr double LEVEL_SPAN_SIGMAS = 4.0;

constexpr double CORNER_LIMIT_OF_RATE = 0.45;

double _pole_hz(std::size_t index) { return LOWEST_POLE_HZ * std::exp2(static_cast<double>(index) / 2.0); }

double _clamped_corner_hz(double level_db, double rate) {
    return std::min(FLOW_CORNER_HZ * std::exp2(CORNER_OCTAVES_PER_DB * level_db), CORNER_LIMIT_OF_RATE * rate);
}

double _one_pole_coefficient(double hz, double rate) { return 1.0 - std::exp(-2.0 * std::numbers::pi * hz / rate); }

// Squared gain at angular frequency `omega` of the one-pole low-pass with feedback `decay`.
double _one_pole_power(double decay, double omega) {
    return (1.0 - decay) * (1.0 - decay) / (1.0 - 2.0 * decay * std::cos(omega) + decay * decay);
}

// Second-order low-pass; sin^2 forms keep the coefficients exact at corners far under the rate.
AmbienceBiquad _low_pass(double hz, double quality, double rate) {
    const double omega = 2.0 * std::numbers::pi * hz / rate;
    const double half = std::sin(omega / 2.0);
    const double alpha = std::sin(omega) / (2.0 * quality);
    const double a0 = 1.0 + alpha;
    AmbienceBiquad filter;
    filter.b0 = half * half / a0;
    filter.b1 = 2.0 * half * half / a0;
    filter.b2 = filter.b0;
    filter.a1 = (-2.0 + 4.0 * half * half) / a0;
    filter.a2 = (1.0 - alpha) / a0;
    return filter;
}

AmbienceBiquad _high_pass(double hz, double quality, double rate) {
    const double omega = 2.0 * std::numbers::pi * hz / rate;
    const double half_cos = std::cos(omega / 2.0);
    const double half = std::sin(omega / 2.0);
    const double alpha = std::sin(omega) / (2.0 * quality);
    const double a0 = 1.0 + alpha;
    AmbienceBiquad filter;
    filter.b0 = half_cos * half_cos / a0;
    filter.b1 = -2.0 * half_cos * half_cos / a0;
    filter.b2 = filter.b0;
    filter.a1 = (-2.0 + 4.0 * half * half) / a0;
    filter.a2 = (1.0 - alpha) / a0;
    return filter;
}

// First-order Butterworth high-pass (bilinear), as scipy's butter(1, hz, "highpass").
AmbienceBiquad _first_order_high_pass(double hz, double rate) {
    const double gain = std::tan(std::numbers::pi * hz / rate);
    AmbienceBiquad filter;
    filter.b0 = 1.0 / (1.0 + gain);
    filter.b1 = -filter.b0;
    filter.a1 = -(1.0 - gain) / (1.0 + gain);
    return filter;
}

// Bilinear transform (s = k (1 - 1/z) / (1 + 1/z)) of gain (s^2 + zero_squared) / (s^2 + pole_b s + pole_c).
AmbienceBiquad _bilinear_section(double gain, double zero_squared, double pole_b, double pole_c, double k) {
    const double numerator_edge = gain * (k * k + zero_squared);
    const double denominator = k * k + pole_b * k + pole_c;
    AmbienceBiquad filter;
    filter.b0 = numerator_edge / denominator;
    filter.b1 = 2.0 * gain * (zero_squared - k * k) / denominator;
    filter.b2 = filter.b0;
    filter.a1 = 2.0 * (pole_c - k * k) / denominator;
    filter.a2 = (k * k - pole_b * k + pole_c) / denominator;
    return filter;
}

// Prototype section scaled to `edge_hz` (pre-warped so the prototype's edge lands exactly there),
// as low-pass, or as high-pass by s -> edge / s (zero edge/zero, pole edge/w0, quality unchanged, gain 1 at Nyquist).
AmbienceBiquad _elliptic_section(const EllipticSection& section, double edge_hz, bool is_high_pass, double rate) {
    const double k = 2.0 * rate;
    const double edge = k * std::tan(std::numbers::pi * edge_hz / rate);
    if (is_high_pass) {
        const double zero = edge / section.zero;
        const double pole = edge / section.pole;
        return _bilinear_section(1.0, zero * zero, pole / section.quality, pole * pole, k);
    }
    const double zero = edge * section.zero;
    const double pole = edge * section.pole;
    const double ratio = section.pole / section.zero;
    return _bilinear_section(ratio * ratio, zero * zero, pole / section.quality, pole * pole, k);
}

std::complex<double> _response(const AmbienceBiquad& filter, std::complex<double> inverse) {
    const std::complex<double> square = inverse * inverse;
    return (filter.b0 + filter.b1 * inverse + filter.b2 * square) / (1.0 + filter.a1 * inverse + filter.a2 * square);
}

// Swell: band-pass 1/20 .. 1/2.5 Hz as a second-order high-pass and low-pass in series (the
// prototype's Butterworth band-pass of order 2, i.e. the same 12 dB per octave on both sides).
AmbienceModulator _swell_modulator(double tick_rate) {
    AmbienceModulator modulator;
    modulator.sections[0] = _high_pass(1.0 / SWELL_LOW_PERIOD_S, BUTTERWORTH_QUALITY, tick_rate);
    modulator.sections[1] = _low_pass(1.0 / SWELL_HIGH_PERIOD_S, BUTTERWORTH_QUALITY, tick_rate);
    return modulator;
}

AmbienceModulator _gust_modulator(double tick_rate) {
    AmbienceModulator modulator;
    modulator.sections[0] = _low_pass(GUST_CUTOFF_HZ, BUTTERWORTH_QUALITY, tick_rate);
    return modulator;
}

// Scales the modulator to unit variance for unit-variance white input (sum of the squared impulse response).
void _normalise(AmbienceModulator& modulator, double tick_rate) {
    AmbienceModulator probe = modulator;
    double energy = 0.0;
    const int steps = static_cast<int>(VARIANCE_RUN_S * tick_rate);
    for (int step = 0; step < steps; ++step) {
        const double value = probe.step(step == 0 ? 1.0 : 0.0);
        energy += value * value;
    }
    modulator.scale = 1.0 / std::sqrt(energy);
}

// Mean power of the unscaled chain for unit-variance white input, averaged over the distribution
// of the swell/gust level (they set both the gain and, through the corner, the colour).
struct ChainDesign {
    std::span<const double> decays;
    std::span<const double> weights;
    double rate;
};

double _mean_chain_power(const ChainDesign& design) {
    const AmbienceBiquad high_pass = _first_order_high_pass(HIGH_PASS_HZ, design.rate);
    const AmbienceBiquad split_one = _low_pass(SPLIT_HZ, SPLIT_QUALITIES[0], design.rate);
    const AmbienceBiquad split_two = _low_pass(SPLIT_HZ, SPLIT_QUALITIES[1], design.rate);
    std::vector<double> omegas(FREQUENCY_POINTS);
    std::vector<double> fixed_power(FREQUENCY_POINTS);
    const double span_octaves = std::log2(design.rate / 2.0 / LOWEST_GRID_HZ);
    for (int point = 0; point < FREQUENCY_POINTS; ++point) {
        const double hz = LOWEST_GRID_HZ * std::exp2(span_octaves * point / (FREQUENCY_POINTS - 1));
        omegas[static_cast<std::size_t>(point)] = 2.0 * std::numbers::pi * hz / design.rate;
        const std::complex<double> inverse = std::polar(1.0, -omegas[static_cast<std::size_t>(point)]);
        std::complex<double> bank = 0.0;
        for (std::size_t pole = 0; pole < design.decays.size(); ++pole) {
            bank += design.weights[pole] * (1.0 - design.decays[pole]) / (1.0 - design.decays[pole] * inverse);
        }
        fixed_power[static_cast<std::size_t>(point)] =
            std::norm(bank * _response(high_pass, inverse) * _response(split_one, inverse) * _response(split_two, inverse));
    }
    const double sigma_db = std::hypot(SWELL_DB, GUST_DB);
    double power_sum = 0.0;
    double weight_sum = 0.0;
    for (int level_point = 0; level_point < LEVEL_POINTS; ++level_point) {
        const double sigmas = LEVEL_SPAN_SIGMAS * (2.0 * level_point / (LEVEL_POINTS - 1) - 1.0);
        const double level_db = sigmas * sigma_db;
        const double decay = 1.0 - _one_pole_coefficient(_clamped_corner_hz(level_db, design.rate), design.rate);
        double integral = 0.0;
        for (int point = 0; point + 1 < FREQUENCY_POINTS; ++point) {
            const auto first = static_cast<std::size_t>(point);
            integral += 0.5 *
                        (fixed_power[first] * _one_pole_power(decay, omegas[first]) +
                         fixed_power[first + 1] * _one_pole_power(decay, omegas[first + 1])) *
                        (omegas[first + 1] - omegas[first]);
        }
        const double probability = std::exp(-0.5 * sigmas * sigmas);
        power_sum += probability * std::pow(10.0, level_db / 10.0) * integral / std::numbers::pi;
        weight_sum += probability;
    }
    return power_sum / weight_sum;
}

double _exponential(Random& random, double mean) { return -mean * std::log(1.0 - random.uniform()); }

// Calls `on_arrival(fraction)` for every arrival of a Poisson process inside a tick of expected
// count `intensity` (time rescaling: `wait` is the Exp(1) intensity left until the next arrival,
// fraction in (0, 1] is the position inside the tick). Piecewise constant rates stay exact.
template <typename Callback>
void _for_each_arrival(double& wait, Random& random, double intensity, Callback&& on_arrival) {
    if (intensity <= 0.0) return;
    double consumed = 0.0;
    while (wait <= intensity - consumed) {
        consumed += wait;
        on_arrival(consumed / intensity);
        wait = _exponential(random, 1.0);
    }
    wait -= intensity - consumed;
}

int _sample_offset(double fraction) {
    return std::clamp(static_cast<int>(fraction * CONTROL_BLOCK_SIZE), 0, CONTROL_BLOCK_SIZE - 1);
}

}  // namespace

void Ambience::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    seed_ = seed;
    pole_count_ = 0;
    for (std::size_t index = 0; index < AMBIENCE_MAX_POLES && _pole_hz(index) <= POLE_LIMIT_OF_RATE * sample_rate; ++index) {
        pole_decays_[index] = std::exp(-2.0 * std::numbers::pi * _pole_hz(index) / sample_rate);
        pole_weights_[index] = 1.0 / std::sqrt(_pole_hz(index));
        ++pole_count_;
    }
    normalisation_ = 1.0 / std::sqrt(_mean_chain_power({{pole_decays_.data(), pole_count_}, {pole_weights_.data(), pole_count_}, sample_rate}));
    _design_background();
    set(settings_);
    _initialise();
}

void Ambience::_design_background() {
    has_background_ = sample_rate_ >= BACKGROUND_MIN_RATE;
    if (!has_background_) return;
    for (std::size_t index = 0; index < HIGH_PASS_PROTOTYPE.size(); ++index) {
        background_design_[index] = _elliptic_section(HIGH_PASS_PROTOTYPE[index], BACKGROUND_HIGH_PASS_HZ, true, sample_rate_);
        background_design_[HIGH_PASS_PROTOTYPE.size() + index] =
            _elliptic_section(LOW_PASS_PROTOTYPE[index], BACKGROUND_LOW_PASS_HZ, false, sample_rate_);
    }
    // Unit-variance white input gives an output variance equal to the energy of the impulse response.
    std::array<AmbienceBiquad, AMBIENCE_BACKGROUND_SECTIONS> probe = background_design_;
    double energy = 0.0;
    const int steps = static_cast<int>(BACKGROUND_NORMALISATION_RUN_S * sample_rate_);
    for (int step = 0; step < steps; ++step) {
        double value = step == 0 ? 1.0 : 0.0;
        for (AmbienceBiquad& section : probe) value = section.process(value);
        energy += value * value;
    }
    background_normalisation_ = 1.0 / std::sqrt(energy);
}

double Ambience::_background_sample(Channel& channel) {
    double value = channel.background_noise.normal(0.0, 1.0);
    for (AmbienceBiquad& section : channel.background) value = section.process(value);
    return value;
}

void Ambience::_render_background(float* left, float* right, int samples) {
    if (background_target_ == 0.0 && background_gain_ == 0.0) return;
    for (int index = 0; index < samples; ++index) {
        if (background_ramp_left_ > 0) {
            background_gain_ += background_step_;
            if (--background_ramp_left_ == 0) background_gain_ = background_target_;
        }
        left[index] += static_cast<float>(background_gain_ * _background_sample(channels_[0]));
        right[index] += static_cast<float>(background_gain_ * _background_sample(channels_[1]));
    }
}

void Ambience::reset() { _initialise(); }

void Ambience::set(const AmbienceSettings& settings) {
    settings_ = settings;
    settings_.events_rate_scale = settings.events_rate_scale > 0.0F ? std::min(settings.events_rate_scale, AMBIENCE_BUBBLES_MAX) : 0.0F;
    scale_ = settings.level_db <= AMBIENCE_SILENT_DB
                 ? 0.0
                 : std::pow(10.0, static_cast<double>(settings.level_db) / 20.0) * normalisation_;
    const bool is_background_on = has_background_ && settings.level_db > AMBIENCE_SILENT_DB && settings.background_level_db > AMBIENCE_SILENT_DB;
    background_target_ = is_background_on
                             ? std::pow(10.0, (static_cast<double>(settings.level_db) + settings.background_level_db) / 20.0) * background_normalisation_
                             : 0.0;
    if (!has_rendered_) {
        _snap_gains();
        return;
    }
    background_step_ = (background_target_ - background_gain_) / CONTROL_BLOCK_SIZE;
    background_ramp_left_ = CONTROL_BLOCK_SIZE;
}

void Ambience::_initialise() {
    const double tick_rate = sample_rate_ / CONTROL_BLOCK_SIZE;
    control_ = Random::for_stream(seed_, CONTROL_STREAM);
    channels_[0] = Channel{};
    channels_[1] = Channel{};
    channels_[0].noise = Random::for_stream(seed_, NOISE_LEFT_STREAM);
    channels_[1].noise = Random::for_stream(seed_, NOISE_RIGHT_STREAM);
    channels_[0].background_noise = Random::for_stream(seed_, BACKGROUND_LEFT_STREAM);
    channels_[1].background_noise = Random::for_stream(seed_, BACKGROUND_RIGHT_STREAM);
    if (has_background_) {
        // Start inside the stationary noise, so the high-pass's 60 ms start-up never sounds.
        const int warmup = static_cast<int>(BACKGROUND_WARMUP_S * sample_rate_);
        for (Channel& channel : channels_) {
            channel.background = background_design_;
            for (int step = 0; step < warmup; ++step) _background_sample(channel);
        }
    }
    swell_ = _swell_modulator(tick_rate);
    _normalise(swell_, tick_rate);
    for (Channel& channel : channels_) {
        channel.gust = _gust_modulator(tick_rate);
        _normalise(channel.gust, tick_rate);
        channel.high_pass = _first_order_high_pass(HIGH_PASS_HZ, sample_rate_);
        channel.split = {_low_pass(SPLIT_HZ, SPLIT_QUALITIES[0], sample_rate_), _low_pass(SPLIT_HZ, SPLIT_QUALITIES[1], sample_rate_)};
    }
    const int modulator_ticks = static_cast<int>(MODULATOR_WARMUP_S * tick_rate);
    for (int tick = 0; tick < modulator_ticks; ++tick) {
        swell_.step(control_.normal(0.0, 1.0));
        for (Channel& channel : channels_) channel.gust.step(control_.normal(0.0, 1.0));
    }
    has_rendered_ = false;
    phase_ = 0;
    // Whole ticks, so the warm-up ends on a tick boundary and nothing of it is audible.
    const int chain_ticks = static_cast<int>(CHAIN_WARMUP_S * tick_rate);
    std::array<float, CONTROL_BLOCK_SIZE> discard{};
    for (int tick = 0; tick < chain_ticks; ++tick) _run(discard.data(), discard.data(), CONTROL_BLOCK_SIZE);
    _initialise_events();
    _snap_gains();
}

void Ambience::_initialise_events() {
    bubble_random_ = Random::for_stream(seed_, BUBBLE_STREAM);
    burst_random_ = Random::for_stream(seed_, BURST_STREAM);
    bubbles_.fill(Bubble{});
    bursts_.fill(Burst{});
    tick_index_ = 0;
    bubbles_started_ = bursts_started_ = events_dropped_ = 0;
    bubble_wait_ = _exponential(bubble_random_, 1.0);
    burst_wait_ = _exponential(burst_random_, 1.0);
    // Cumulative burst density on a grid, as ocean.py's burst_bubble_times.
    double sum = 0.0;
    for (std::size_t point = 0; point < BURST_GRID_POINTS; ++point) {
        const double position = BURST_SPAN_RISE_TIMES * static_cast<double>(point) / (BURST_GRID_POINTS - 1);
        sum += position * std::exp(1.0 - position);
        burst_cdf_[point] = sum;
    }
    const double total = burst_cdf_.back();
    for (double& value : burst_cdf_) value /= total;
}

void Ambience::_snap_gains() {
    for (Channel& channel : channels_) {
        channel.gain = channel.target_gain = scale_ * channel.level_gain;
        channel.gain_step = 0.0;
    }
    background_gain_ = background_target_;
    background_step_ = 0.0;
    background_ramp_left_ = 0;
}

void Ambience::_advance_tick() {
    const double swell = swell_.step(control_.normal(0.0, 1.0));
    for (Channel& channel : channels_) {
        const double gust = channel.gust.step(control_.normal(0.0, 1.0));
        const double level_db = SWELL_DB * swell + GUST_DB * gust;
        channel.level_gain = std::pow(10.0, level_db / 20.0);
        channel.low_pass_coefficient = _one_pole_coefficient(_clamped_corner_hz(level_db, sample_rate_), sample_rate_);
        channel.gain = channel.target_gain;
        channel.target_gain = scale_ * channel.level_gain;
        channel.gain_step = (channel.target_gain - channel.gain) / CONTROL_BLOCK_SIZE;
    }
    swell_value_ = swell;
    _schedule_events();
}

void Ambience::_schedule_events() {
    const double tick_start = static_cast<double>(tick_index_) * CONTROL_BLOCK_SIZE;
    const double tick_seconds = CONTROL_BLOCK_SIZE / sample_rate_;
    const double scale = std::max(0.0, static_cast<double>(settings_.events_rate_scale));
    const double bubble_rate =
        scale * BUBBLE_RATE_PER_MINUTE / 60.0 * std::exp(SWELL_CLUSTERING * swell_value_ - 0.5 * SWELL_CLUSTERING * SWELL_CLUSTERING);
    _for_each_arrival(bubble_wait_, bubble_random_, bubble_rate * tick_seconds, [&](double fraction) {
        ++bubbles_started_;
        const bool is_large = bubble_random_.uniform() < LARGE_BUBBLE_SHARE;
        const double median = is_large ? LARGE_RADIUS_M : SMALL_RADIUS_M;
        const double sigma = is_large ? LARGE_RADIUS_SIGMA : SMALL_RADIUS_SIGMA;
        const double radius = median * std::exp(sigma * bubble_random_.normal(0.0, 1.0));
        BubbleSpec spec = _make_spec(radius, BUBBLE_LEVEL_DB, BUBBLE_LEVEL_TAIL_DB, bubble_random_);
        spec.angle = bubble_random_.uniform(0.0, std::numbers::pi / 2.0);
        _spawn_bubble(spec, _sample_offset(fraction));
    });
    _for_each_arrival(burst_wait_, burst_random_, scale * BURST_RATE_PER_MINUTE / 60.0 * tick_seconds, [&](double fraction) {
        ++bursts_started_;
        _start_burst(tick_start + fraction * CONTROL_BLOCK_SIZE);
    });
    for (Burst& burst : bursts_) {
        if (burst.remaining > 0) _spawn_burst_bubbles(burst, tick_start);
    }
    ++tick_index_;
}

Ambience::BubbleSpec Ambience::_make_spec(double radius_m, double base_level_db, double tail_db, Random& random) {
    BubbleSpec spec;
    spec.frequency_hz = MINNAERT_CONSTANT_HZ_M / radius_m;
    spec.quality = random.uniform(BUBBLE_QUALITY_LOW, BUBBLE_QUALITY_HIGH);
    const double size_db = 10.0 * BUBBLE_ENERGY_EXPONENT * std::log10(radius_m / SMALL_RADIUS_M);
    spec.level_db = base_level_db + _exponential(random, tail_db) + size_db;
    return spec;
}

void Ambience::_start_burst(double start_sample) {
    Burst* slot = nullptr;
    for (Burst& burst : bursts_) {
        if (burst.remaining == 0) {
            slot = &burst;
            break;
        }
    }
    if (slot == nullptr) {
        ++events_dropped_;
        return;
    }
    slot->duration_s = BURST_DURATION_S * std::exp(BURST_DURATION_SIGMA * burst_random_.normal(0.0, 1.0));
    slot->remaining = std::max(1, static_cast<int>(BURST_COUNT * std::exp(BURST_COUNT_SIGMA * burst_random_.normal(0.0, 1.0))));
    slot->centre_angle = burst_random_.uniform(BURST_PAN_MARGIN, std::numbers::pi / 2.0 - BURST_PAN_MARGIN);
    slot->previous_cdf = 0.0;
    slot->start_sample = start_sample;
    _draw_next_burst_bubble(*slot);
}

// Next bubble time of the burst: the order statistics of `remaining` uniform draws are produced
// in ascending order one by one (u_i = 1 - (1 - u_(i-1)) V^(1/r)), then mapped through the inverse
// cumulative density, as ocean.py's burst_bubble_times does with a sorted draw.
void Ambience::_draw_next_burst_bubble(Burst& burst) {
    const double root = std::pow(burst_random_.uniform(), 1.0 / burst.remaining);
    burst.previous_cdf = 1.0 - (1.0 - burst.previous_cdf) * root;
    const double target = burst.previous_cdf;
    double rise_times = 0.0;
    if (target >= burst_cdf_.back()) {
        rise_times = BURST_SPAN_RISE_TIMES;
    } else if (target > burst_cdf_.front()) {
        const auto upper = std::lower_bound(burst_cdf_.begin(), burst_cdf_.end(), target);
        const auto index = static_cast<std::size_t>(upper - burst_cdf_.begin());
        const double fraction = (target - burst_cdf_[index - 1]) / (burst_cdf_[index] - burst_cdf_[index - 1]);
        rise_times = (static_cast<double>(index - 1) + fraction) * BURST_SPAN_RISE_TIMES / (BURST_GRID_POINTS - 1);
    }
    burst.next_sample = burst.start_sample + rise_times * burst.duration_s / BURST_SPAN_RISE_TIMES * sample_rate_;
}

void Ambience::_spawn_burst_bubbles(Burst& burst, double tick_start) {
    const double tick_end = tick_start + CONTROL_BLOCK_SIZE;
    while (burst.remaining > 0 && burst.next_sample < tick_end) {
        const double radius = BURST_RADIUS_M * std::exp(BURST_RADIUS_SIGMA * burst_random_.normal(0.0, 1.0));
        BubbleSpec spec = _make_spec(radius, BURST_LEVEL_DB, BURST_LEVEL_TAIL_DB, burst_random_);
        spec.angle = std::clamp(burst.centre_angle + BURST_PAN_SPREAD * burst_random_.normal(0.0, 1.0), 0.0, std::numbers::pi / 2.0);
        _spawn_bubble(spec, _sample_offset((burst.next_sample - tick_start) / CONTROL_BLOCK_SIZE));
        --burst.remaining;
        if (burst.remaining > 0) _draw_next_burst_bubble(burst);
    }
}

void Ambience::_spawn_bubble(const BubbleSpec& spec, int delay) {
    Bubble* slot = nullptr;
    for (Bubble& bubble : bubbles_) {
        if (bubble.remaining == 0) {
            slot = &bubble;
            break;
        }
    }
    if (slot == nullptr) {
        ++events_dropped_;
        return;
    }
    const double level_db = static_cast<double>(settings_.level_db) + RAW_WOBBLE_OVER_FILTERED_DB + EVENTS_VS_WOBBLE_DB + spec.level_db;
    const ShapedBubble shaped = shape_bubble(spec.frequency_hz, spec.quality, level_db, sample_rate_);
    Bubble bubble;
    bubble.ring = shaped.ring;
    bubble.left_amplitude = shaped.amplitude * std::cos(spec.angle);
    bubble.right_amplitude = shaped.amplitude * std::sin(spec.angle);
    bubble.delay = delay;
    bubble.remaining = shaped.length;
    *slot = bubble;
}

void Ambience::_render_events(float* left, float* right, int samples) {
    for (Bubble& bubble : bubbles_) {
        if (bubble.remaining == 0) continue;
        const int skipped = std::min(bubble.delay, samples);
        bubble.delay -= skipped;
        if (bubble.delay > 0) continue;
        const int count = std::min(samples - skipped, bubble.remaining);
        for (int index = 0; index < count; ++index) {
            const double value = bubble.ring.next();
            left[skipped + index] += static_cast<float>(bubble.left_amplitude * value);
            right[skipped + index] += static_cast<float>(bubble.right_amplitude * value);
        }
        bubble.remaining -= count;
    }
}

void Ambience::process(float* left, float* right, int samples) {
    if (scale_ == 0.0) return;
    has_rendered_ = true;
    _run(left, right, samples);
    _render_background(left, right, samples);
}

void Ambience::_run(float* left, float* right, int samples) {
    while (samples > 0) {
        if (phase_ == 0) {
            _advance_tick();
            phase_ = CONTROL_BLOCK_SIZE;
        }
        const int count = std::min(samples, phase_);
        _render(channels_[0], left, count);
        _render(channels_[1], right, count);
        _render_events(left, right, count);
        left += count;
        right += count;
        samples -= count;
        phase_ -= count;
    }
}

void Ambience::_render(Channel& channel, float* output, int samples) {
    for (int index = 0; index < samples; ++index) {
        const double white = channel.noise.normal(0.0, 1.0);
        double pink = 0.0;
        for (std::size_t pole = 0; pole < pole_count_; ++pole) {
            channel.pole_states[pole] += (1.0 - pole_decays_[pole]) * (white - channel.pole_states[pole]);
            pink += pole_weights_[pole] * channel.pole_states[pole];
        }
        const double flow = channel.high_pass.process(pink);
        channel.low_pass_state += channel.low_pass_coefficient * (flow - channel.low_pass_state);
        channel.gain += channel.gain_step;
        const double split = channel.split[1].process(channel.split[0].process(channel.low_pass_state * channel.gain));
        output[index] += static_cast<float>(split);
    }
}

}  // namespace whale_engine
