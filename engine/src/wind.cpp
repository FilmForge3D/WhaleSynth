// Wind: speed modulation and noise parts. The constants mirror wind.py, their origin is noted there.
#include <whale_engine/wind.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double SWELL_HZ = 0.06, SWELL_SD = 0.20;
constexpr double GUST_HZ = 0.2, GUST_SD = 0.14;
constexpr double OWN_HZ = 0.5, OWN_SD = 0.08;
constexpr double SPEED_LOW = 0.15, SPEED_HIGH = 2.6;
constexpr double BODY_HZ = 180.0, BODY_Q = 0.6, BODY_LOSS_DB = 1.4;
constexpr double LOW_CUT_HZ = 35.0, LOW_CUT_Q = 0.7;
constexpr double HISS_HZ = 1400.0, HISS_Q = 1.0, HISS_DB = -16.0;
// N18d: the whistles carry the wind, rush and hiss stay below (listening 2026-12-18).
constexpr double WHISTLE_DB = 8.0, WHISTLE_Q = 45.0;   // whistle power follows speed^2
// N18d: 0.6 instead of 0.9 - with the whistles carrying the level, the wider spread let the
// long-term level settle only after minutes (1.5-2 dB low over 2 min).
constexpr double WANDER_HZ = 0.25, WANDER_SD = 0.6;

struct Edge {
    double hz;
    double level_db;
    double pan;
};
constexpr std::array<Edge, WIND_WHISTLES> EDGES = {{{430.0, 0.0, -0.5}, {655.0, -3.0, 0.6}, {910.0, -7.0, 0.1}}};

constexpr double RAMP_S = 0.2;   // level and gust changes
constexpr std::uint64_t SPEED_STREAM = 1;
constexpr std::uint64_t NOISE_STREAM = 2;

double _power(double level_db) { return std::pow(10.0, level_db / 10.0); }

// Mean of speed^2, ^3 and ^5 for a Gaussian speed of mean 1 and variance `square`.
double _mean_cube(double square) { return 1.0 + 3.0 * square; }
double _mean_fifth(double square) { return 1.0 + 10.0 * square + 15.0 * square * square; }
double _mean_square(double square) { return 1.0 + square; }

}  // namespace

void Wind::Part::aim(double target) { step = (target - gain) / CONTROL_BLOCK_SIZE; }

double Wind::Part::next_gain() {
    const double current = gain;
    gain += step;
    return current;
}

void Wind::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    speed_random_ = Random::for_stream(seed, SPEED_STREAM);
    noise_random_ = Random::for_stream(seed, NOISE_STREAM);
    const int ramp_ticks = std::max(1, static_cast<int>(std::lround(RAMP_S / control_block_seconds(sample_rate))));
    level_.set_ramp_ticks(ramp_ticks);
    gust_.set_ramp_ticks(ramp_ticks);
    level_.reset(0.0);
    gust_.reset(settings_.gust);
    _configure_gust();
    swell_.start(speed_random_);
    gusts_.start(speed_random_);
    for (Ear& ear : ears_) {
        ear.own.start(speed_random_);
        ear.low_cut.prepare(sample_rate);
        ear.low_cut.set(LOW_CUT_HZ, LOW_CUT_Q);
        ear.body = {};
        ear.hiss = {};
        ear.body.filter.prepare(sample_rate);
        ear.hiss.filter.prepare(sample_rate);
    }
    for (Whistle& whistle : whistles_) {
        whistle.wander.configure(WANDER_HZ, 1.0 / control_block_seconds(sample_rate), WANDER_SD);
        whistle.wander.start(speed_random_);
        whistle.part = {};
        whistle.part.filter.prepare(sample_rate);
    }
    read_ = CONTROL_BLOCK_SIZE;
    set(settings_);
}

void Wind::set(const WindSettings& settings) {
    settings_ = settings;
    const double gain = settings.level_db > WIND_SILENT_DB ? std::pow(10.0, settings.level_db / 20.0) : 0.0;
    if (gain != level_.target()) level_.set_target(gain);
    const double gust = std::clamp(settings.gust, 0.0, 1.0);
    if (gust != gust_.target()) gust_.set_target(gust);
}

void Wind::_configure_gust() {
    const double tick_rate = 1.0 / control_block_seconds(sample_rate_);
    const double gust = gust_.current();
    swell_.configure(SWELL_HZ, tick_rate, SWELL_SD * gust);
    gusts_.configure(GUST_HZ, tick_rate, GUST_SD * gust);
    for (Ear& ear : ears_) ear.own.configure(OWN_HZ, tick_rate, OWN_SD * gust);
}

void Wind::_control_tick() {
    const double level = level_.advance_tick();
    const double gust_before = gust_.current();
    const double gust = gust_.advance_tick();
    if (gust != gust_before) _configure_gust();
    const double variance = gust * gust * (SWELL_SD * SWELL_SD + GUST_SD * GUST_SD + OWN_SD * OWN_SD);
    const double total = 1.0 + _power(HISS_DB) + _power(WHISTLE_DB);
    const double body_power = _power(BODY_LOSS_DB) / (total * _mean_cube(variance));
    const double hiss_power = _power(HISS_DB) / (total * _mean_fifth(variance));
    // Power of unit white noise behind a filter is its analogue noise bandwidth over half the rate.
    const double bandwidth = std::numbers::pi / sample_rate_;
    const double shared = 1.0 + swell_.next(speed_random_) + gusts_.next(speed_random_);
    double mean_speed = 0.0;
    for (Ear& ear : ears_) {
        const double speed = std::clamp(shared + ear.own.next(speed_random_), SPEED_LOW, SPEED_HIGH);
        mean_speed += 0.5 * speed;
        const double corner = BODY_HZ * speed;
        ear.body.filter.set(corner, BODY_Q);
        ear.body.aim(level * std::sqrt(body_power * std::pow(speed, 3) / (bandwidth * corner * BODY_Q)));
        const double centre = HISS_HZ * std::sqrt(speed);
        ear.hiss.filter.set(centre, HISS_Q);
        ear.hiss.aim(level * std::sqrt(hiss_power * std::pow(speed, 5) * HISS_Q / (bandwidth * centre)));
    }
    double group = 0.0;
    for (const Edge& edge : EDGES) group += _power(edge.level_db);
    const double whistle_power = _power(WHISTLE_DB) / (total * _mean_square(variance) * group) * mean_speed * mean_speed;
    for (std::size_t index = 0; index < WIND_WHISTLES; ++index) {
        Whistle& whistle = whistles_[index];
        const double centre = EDGES[index].hz * std::pow(mean_speed, 0.6);
        // exp(2 sd^2) is the mean power of the log-normal coming and going.
        const double drift = std::exp(2.0 * whistle.wander.next(speed_random_) - 2.0 * WANDER_SD * WANDER_SD);
        whistle.part.filter.set(centre, WHISTLE_Q);
        whistle.part.aim(level * std::sqrt(whistle_power * _power(EDGES[index].level_db) * drift * WHISTLE_Q / (bandwidth * centre)));
    }
}

void Wind::_render_block() {
    _control_tick();
    for (std::size_t side = 0; side < ears_.size(); ++side) {
        Ear& ear = ears_[side];
        for (float& sample : buffer_[side]) {
            const auto white = static_cast<float>(noise_random_.normal(0.0, 1.0));
            const double body = ear.body.filter.process(ear.low_cut.process(white).high).low * ear.body.next_gain();
            sample = static_cast<float>(body + ear.hiss.filter.process(white).band * ear.hiss.next_gain());
        }
    }
    std::array<float, CONTROL_BLOCK_SIZE> white{};
    for (float& sample : white) sample = static_cast<float>(noise_random_.normal(0.0, 1.0));
    for (std::size_t index = 0; index < WIND_WHISTLES; ++index) {
        // Equal-power pan; sqrt(2) keeps the mean power of both ears.
        const double angle = (EDGES[index].pan + 1.0) * std::numbers::pi / 4.0;
        const double left = std::numbers::sqrt2 * std::cos(angle);
        const double right = std::numbers::sqrt2 * std::sin(angle);
        Part& part = whistles_[index].part;
        for (std::size_t sample = 0; sample < white.size(); ++sample) {
            const double tone = part.filter.process(white[sample]).band * part.next_gain();
            buffer_[0][sample] += static_cast<float>(tone * left);
            buffer_[1][sample] += static_cast<float>(tone * right);
        }
    }
}

void Wind::process(float* left, float* right, int samples) {
    for (int sample = 0; sample < samples; ++sample) {
        if (read_ == CONTROL_BLOCK_SIZE) {
            if (level_.current() == 0.0 && level_.target() == 0.0) return;   // off: nothing drawn or added
            _render_block();
            read_ = 0;
        }
        const auto index = static_cast<std::size_t>(read_++);
        left[sample] += buffer_[0][index];
        right[sample] += buffer_[1][index];
    }
}

}  // namespace whale_engine
