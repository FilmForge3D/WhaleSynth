// ClickTrain implementation.
#include <whale_engine/click_train.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr std::uint64_t SPREAD_STREAM = 2;
constexpr std::uint64_t BANG_STREAM = 1;   // own stream: clicks without a bang keep their numbers

constexpr double HIGHEST_CENTRE_FRACTION = 0.45;   // of the sample rate, for spread centres

}  // namespace

void ClickTrain::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    random_ = Random(seed);
    bang_.prepare(sample_rate, Random::for_stream(seed, BANG_STREAM).next_bits());
    spread_random_ = Random::for_stream(seed, SPREAD_STREAM);
    sounding_ = 0;
    is_scheduling_ = false;
    started_ = 0;
    dropped_ = 0;
}

void ClickTrain::_build_body_table() {
    body_length_ = 0;
    if (settings_.body_hz <= 0.0) return;
    const double decay = std::max(settings_.body_decay_s, 1e-4) * sample_rate_;
    body_length_ = static_cast<int>(std::min(std::ceil(5.0 * decay), static_cast<double>(CLICK_BODY_TABLE_SAMPLES)));
    // 1 ms raised-cosine onset: the sine starts without a step, the click supplies the attack.
    const double onset = 0.001 * sample_rate_;
    for (int index = 0; index < body_length_; ++index) {
        const double rise = index < onset ? 0.5 * (1.0 - std::cos(std::numbers::pi * index / onset)) : 1.0;
        const double phase = 2.0 * std::numbers::pi * settings_.body_hz * index / sample_rate_;
        body_table_[static_cast<std::size_t>(index)] = static_cast<float>(rise * std::exp(-index / decay) * std::sin(phase));
    }
}

void ClickTrain::_build_table(std::size_t variant, double centre_hz) {
    const double length = std::round(settings_.length_s * sample_rate_);
    // Odd length: the window centre falls on a sample, so the carrier peak is sampled exactly.
    table_length_ = static_cast<int>(std::clamp(length, 3.0, static_cast<double>(CLICK_TABLE_SAMPLES - 1))) | 1;
    const double count = table_length_;
    for (int index = 0; index < table_length_; ++index) {
        // Cosine carrier peaking at the window centre, so the click's peak equals its amplitude.
        const double centred = index + 0.5 - 0.5 * count;
        const double window = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * (index + 0.5) / count));
        tables_[variant][static_cast<std::size_t>(index)] =
            static_cast<float>(window * std::cos(2.0 * std::numbers::pi * centre_hz * centred / sample_rate_));
    }
}

void ClickTrain::start(const ClickSettings& settings, double duration_s) {
    settings_ = settings;
    settings_.pulse_count = std::clamp<std::size_t>(settings_.pulse_count, 1, MAX_CLICK_PULSES);
    settings_.coda_count = std::min(settings_.coda_count, MAX_CODA_INTERVALS);
    if (settings_.centre_spread <= 0.0) _build_table(0, settings_.centre_hz);
    for (std::size_t variant = 0; settings_.centre_spread > 0.0 && variant < CLICK_VARIANTS; ++variant) {
        const double place = 2.0 * static_cast<double>(variant) / static_cast<double>(CLICK_VARIANTS - 1) - 1.0;
        const double centre = settings_.centre_hz * std::exp2(settings_.centre_spread * place);
        _build_table(variant, std::min(centre, HIGHEST_CENTRE_FRACTION * sample_rate_));
    }
    _build_body_table();
    bang_.start(settings_.bang);
    elapsed_ = 0.0;
    duration_samples_ = std::round(duration_s * sample_rate_);
    next_click_ = 0.0;
    coda_index_ = 0;
    is_scheduling_ = true;
    sounding_ = 0;
}

bool ClickTrain::is_running() const { return is_scheduling_ || sounding_ > 0 || bang_.is_running(); }

// Seconds to the next click, or a negative value once a single coda has played out.
double ClickTrain::_next_interval_s() {
    double interval = 0.0;
    if (settings_.coda_count > 0) {
        if (coda_index_ >= settings_.coda_count) return -1.0;
        interval = settings_.coda_intervals_s[coda_index_++];
        if (settings_.is_coda_repeated && coda_index_ == settings_.coda_count) coda_index_ = 0;
    } else {
        double rate = settings_.is_rate_from_pitch ? pitch_rate_hz_ : settings_.rate_hz;
        if (!settings_.is_rate_from_pitch && settings_.rate_end_hz > 0.0 && duration_samples_ > 0.0) {
            rate *= std::pow(settings_.rate_end_hz / settings_.rate_hz, std::min(elapsed_ / duration_samples_, 1.0));
        }
        interval = 1.0 / std::max(rate, 1e-3);
    }
    if (settings_.jitter > 0.0) interval *= 1.0 + settings_.jitter * random_.uniform(-1.0, 1.0);
    return interval;
}

// Amplitude factor of one click or bang within the level spread.
double ClickTrain::_level_draw() {
    if (settings_.level_spread_db <= 0.0) return 1.0;
    return std::pow(10.0, -settings_.level_spread_db * spread_random_.uniform() / 20.0);
}

void ClickTrain::_add_pulse(int delay, float amplitude, bool is_body, std::size_t variant) {
    if (sounding_ == CLICK_TRAIN_MAX_PULSES) {
        ++dropped_;
        return;
    }
    pulses_[sounding_++] = {delay, 0, amplitude, is_body, variant};
}

void ClickTrain::_spawn_click() {
    ++started_;
    auto amplitude = static_cast<float>(std::pow(10.0, settings_.level_db / 20.0) * _level_draw());
    const std::size_t variant = settings_.centre_spread > 0.0 ? static_cast<std::size_t>(spread_random_.integer(0, CLICK_VARIANTS - 1)) : 0;
    const double spacing = settings_.pulse_interval_s * sample_rate_;
    for (std::size_t pulse = 0; pulse < settings_.pulse_count; ++pulse) {
        _add_pulse(static_cast<int>(std::lround(static_cast<double>(pulse) * spacing)), amplitude, false, variant);
        amplitude *= static_cast<float>(settings_.pulse_decay);
    }
    if (body_length_ > 0) {
        const double click_peak = std::pow(10.0, settings_.level_db / 20.0);
        _add_pulse(0, static_cast<float>(click_peak * std::pow(10.0, settings_.body_level_db / 20.0)), true, 0);
    }
    bang_.trigger(std::pow(10.0, (settings_.level_db + settings_.bang.level_db) / 20.0) * _level_draw());
    const double interval = _next_interval_s();
    if (interval < 0.0) {
        is_scheduling_ = false;
        return;
    }
    next_click_ += interval * sample_rate_;
}

// Sum of the sounding pulses at the current sample; finished pulses leave the pool (swap-remove).
float ClickTrain::_next_sample() {
    float sum = 0.0f;
    std::size_t index = 0;
    while (index < sounding_) {
        Pulse& pulse = pulses_[index];
        if (pulse.delay > 0) {
            --pulse.delay;
            ++index;
            continue;
        }
        const float* table = pulse.is_body ? body_table_.data() : tables_[pulse.variant].data();
        sum += pulse.amplitude * table[pulse.position++];
        if (pulse.position >= (pulse.is_body ? body_length_ : table_length_)) {
            pulse = pulses_[--sounding_];
            continue;
        }
        ++index;
    }
    return sum;
}

void ClickTrain::render(float* output, int samples) {
    for (int sample = 0; sample < samples; ++sample) {
        if (is_scheduling_ && elapsed_ >= duration_samples_) is_scheduling_ = false;
        while (is_scheduling_ && elapsed_ >= next_click_) _spawn_click();
        if (sounding_ > 0) output[sample] += _next_sample();
        bang_.add_to(output[sample]);
        elapsed_ += 1.0;
    }
}

}  // namespace whale_engine
