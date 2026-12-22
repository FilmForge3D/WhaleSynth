// Waves: swell, breakers and noise parts. The constants mirror waves.py, their meaning is noted there.
#include <whale_engine/waves.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double SWELL_HZ = 0.14, SWELL_SD = 0.32;
constexpr double OWN_HZ = 0.35, OWN_SD = 0.14;
constexpr double RUSH_HZ = 320.0, RUSH_OCTAVES = 1.2, RUSH_Q = 0.6, RUSH_FOLLOW = 0.6;
constexpr double LOW_CUT_HZ = 55.0, LOW_CUT_Q = 0.7;
constexpr double WAIT_CALM_S = 9.0, WAIT_STORM_S = 3.2, WAIT_SPREAD = 0.45;
constexpr double RISE_LOW_S = 0.6, RISE_HIGH_S = 1.3;
constexpr double FALL_LOW_S = 0.9, FALL_HIGH_S = 1.9, FALLS = 6.0;
constexpr double STRENGTH_SD = 0.3;
constexpr double SURF_LOW = 0.1, SURF_HIGH = 0.55, SURF_DB = 7.0;
constexpr double SURF_HZ = 260.0, SURF_CREST_HZ = 2400.0, SURF_Q = 0.55, SURF_BRIGHTEST = 1.2;
constexpr double PAN_WIDTH = 0.8, AMBIENT_SHARE = 0.35;
constexpr double SPRAY_LOW = 0.45, SPRAY_HIGH = 0.9, SPRAY_DB = 0.0;
constexpr double SPRAY_HZ = 4200.0, SPRAY_Q = 0.6, SPRAY_PEAK_S = 0.45, FIZZ_SD = 0.5;
constexpr double RUMBLE_DB = 2.0, RUMBLE_HZ = 95.0, RUMBLE_Q = 0.6;
constexpr double BREAKER_RUMBLE_DB = 6.0, RUMBLE_LAG_S = 0.25;

constexpr double RAMP_S = 0.5;   // level and strength changes
constexpr std::uint64_t MOTION_STREAM = 1;
constexpr std::uint64_t NOISE_STREAM = 2;

double _power(double level_db) { return std::pow(10.0, level_db / 10.0); }

double _smooth_step(double value, double low, double high) {
    const double share = std::clamp((value - low) / (high - low), 0.0, 1.0);
    return share * share * (3.0 - 2.0 * share);
}

// Envelope of a breaking wave, 1 at `rise_s`.
double _crest(double time_s, double rise_s, double fall_s) {
    if (time_s <= 0.0) return 0.0;
    const double rising = std::sin(std::min(time_s / rise_s, 1.0) * std::numbers::pi / 2.0);
    return rising * rising * std::exp(-std::max(time_s - rise_s, 0.0) / fall_s);
}

// Envelope of its spray, 1 at SPRAY_PEAK_S after the crest.
double _spray(double time_s, double rise_s) {
    const double share = std::max(time_s - rise_s, 0.0) / SPRAY_PEAK_S;
    return share * std::exp(1.0 - share);
}

}  // namespace

double spray_share(double storm) { return _smooth_step(storm, SPRAY_LOW, SPRAY_HIGH); }

void Waves::Part::aim(double power, double bandwidth) { step = (std::sqrt(power / bandwidth) - gain) / CONTROL_BLOCK_SIZE; }

double Waves::Part::next_gain() {
    const double current = gain;
    gain += step;
    return current;
}

void Waves::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    motion_random_ = Random::for_stream(seed, MOTION_STREAM);
    noise_random_ = Random::for_stream(seed, NOISE_STREAM);
    const double tick_rate = 1.0 / control_block_seconds(sample_rate);
    const int ramp_ticks = std::max(1, static_cast<int>(std::lround(RAMP_S * tick_rate)));
    level_.set_ramp_ticks(ramp_ticks);
    storm_.set_ramp_ticks(ramp_ticks);
    level_.reset(0.0);
    storm_.reset(std::clamp(settings_.storm, 0.0, 1.0));
    swell_.configure(SWELL_HZ, tick_rate, SWELL_SD);
    swell_.start(motion_random_);
    for (Ear& ear : ears_) {
        ear = {};
        ear.own.configure(OWN_HZ, tick_rate, OWN_SD);
        ear.own.start(motion_random_);
        ear.low_cut.prepare(sample_rate);
        ear.low_cut.set(LOW_CUT_HZ, LOW_CUT_Q);
        ear.rush.filter.prepare(sample_rate);
        ear.rumble.filter.prepare(sample_rate);
    }
    breakers_.fill({});
    wait_s_ = WAIT_STORM_S * motion_random_.uniform();
    read_ = CONTROL_BLOCK_SIZE;
    set(settings_);
}

void Waves::set(const WaveSettings& settings) {
    settings_ = settings;
    const double gain = settings.level_db > WAVES_SILENT_DB ? std::pow(10.0, settings.level_db / 20.0) : 0.0;
    if (gain != level_.target()) level_.set_target(gain);
    const double storm = std::clamp(settings.storm, 0.0, 1.0);
    if (storm != storm_.target()) storm_.set_target(storm);
}

void Waves::_start_breaker() {
    const auto free = std::ranges::find(breakers_, false, &Breaker::is_active);
    if (free == breakers_.end()) return;
    *free = {};
    free->is_active = true;
    free->rise_s = motion_random_.uniform(RISE_LOW_S, RISE_HIGH_S);
    free->fall_s = motion_random_.uniform(FALL_LOW_S, FALL_HIGH_S);
    free->strength = std::exp(motion_random_.normal(0.0, STRENGTH_SD));
    const double angle = (motion_random_.uniform(-PAN_WIDTH, PAN_WIDTH) + 1.0) * std::numbers::pi / 4.0;
    // Equal-power pan; the 2 keeps the mean power of both ears.
    const double shared = std::sqrt(2.0 * (1.0 - AMBIENT_SHARE));
    free->sides[0].pan = shared * std::cos(angle);
    free->sides[1].pan = shared * std::sin(angle);
    for (Breaker::Side& side : free->sides) {
        for (StateVariableFilter* filter : {&side.low_cut, &side.surf.filter, &side.spray.filter, &side.rumble.filter}) filter->prepare(sample_rate_);
        side.low_cut.set(LOW_CUT_HZ, LOW_CUT_Q);
        side.spray.filter.set(SPRAY_HZ, SPRAY_Q);
        side.rumble.filter.set(RUMBLE_HZ, RUMBLE_Q);
    }
}

void Waves::_aim_breaker(Breaker& breaker, double level_power, double storm) {
    breaker.time_s += control_block_seconds(sample_rate_);
    const double envelope = breaker.strength * _crest(breaker.time_s, breaker.rise_s, breaker.fall_s);
    const double fizz = std::exp(motion_random_.normal(0.0, FIZZ_SD) - FIZZ_SD * FIZZ_SD);
    const double spray = breaker.strength * _spray(breaker.time_s, breaker.rise_s) * fizz;
    const double lagged =
        breaker.strength * _crest(breaker.time_s - RUMBLE_LAG_S, breaker.rise_s + RUMBLE_LAG_S, breaker.fall_s + RUMBLE_LAG_S);
    const double surf_share = _smooth_step(storm, SURF_LOW, SURF_HIGH);
    const double spray_amplitude = spray_share(storm) * spray;
    const double bandwidth = std::numbers::pi / sample_rate_;
    const double corner = SURF_HZ * std::pow(SURF_CREST_HZ / SURF_HZ, std::min(envelope, SURF_BRIGHTEST));
    for (Breaker::Side& side : breaker.sides) {
        side.surf.filter.set(corner, SURF_Q);
        side.surf.aim(level_power * _power(SURF_DB) * std::pow(surf_share * envelope, 2), bandwidth * corner * SURF_Q);
        side.spray.aim(level_power * _power(SPRAY_DB) * spray_amplitude * spray_amplitude, bandwidth * SPRAY_HZ / SPRAY_Q);
        side.rumble.aim(level_power * _power(RUMBLE_DB + BREAKER_RUMBLE_DB) * std::pow(surf_share * lagged, 2), bandwidth * RUMBLE_HZ * RUMBLE_Q);
    }
    const double end_s = breaker.rise_s + 2.0 * RUMBLE_LAG_S + FALLS * (breaker.fall_s + RUMBLE_LAG_S);
    if (breaker.time_s >= end_s) breaker.is_active = false;
}

void Waves::_control_tick() {
    const double level = level_.advance_tick();
    const double level_power = level * level;
    const double storm = storm_.advance_tick();
    // Power of unit white noise behind a filter is its analogue noise bandwidth over half the rate.
    const double bandwidth = std::numbers::pi / sample_rate_;
    const double swell = swell_.next(motion_random_);
    for (Ear& ear : ears_) {
        const double motion = std::exp(swell + ear.own.next(motion_random_));
        // exp(2 sd^2) is the mean power of a log-normal amplitude.
        const double power = level_power * motion * motion * std::exp(-2.0 * (SWELL_SD * SWELL_SD + OWN_SD * OWN_SD));
        const double follow = std::pow(motion, RUSH_FOLLOW);
        const double corner = RUSH_HZ * std::pow(2.0, RUSH_OCTAVES * storm) * follow;
        ear.rush.filter.set(corner, RUSH_Q);
        ear.rush.aim(power, bandwidth * corner * RUSH_Q);
        ear.rumble.filter.set(RUMBLE_HZ * follow, RUMBLE_Q);
        ear.rumble.aim(power * _power(RUMBLE_DB), bandwidth * RUMBLE_HZ * follow * RUMBLE_Q);
    }
    wait_s_ -= control_block_seconds(sample_rate_);
    if (wait_s_ <= 0.0) {
        wait_s_ += WAIT_CALM_S * std::pow(WAIT_STORM_S / WAIT_CALM_S, storm) * motion_random_.uniform(1.0 - WAIT_SPREAD, 1.0 + WAIT_SPREAD);
        if (storm > SURF_LOW) _start_breaker();
    }
    for (Breaker& breaker : breakers_) {
        if (breaker.is_active) _aim_breaker(breaker, level_power, storm);
    }
}

void Waves::_render_block() {
    _control_tick();
    for (std::size_t side = 0; side < ears_.size(); ++side) {
        Ear& ear = ears_[side];
        for (std::size_t index = 0; index < rush_[side].size(); ++index) {
            const auto above = static_cast<float>(noise_random_.normal(0.0, 1.0));
            const auto below = static_cast<float>(noise_random_.normal(0.0, 1.0));
            rush_[side][index] = static_cast<float>(ear.rush.filter.process(ear.low_cut.process(above).high).low * ear.rush.next_gain());
            rumble_[side][index] = static_cast<float>(ear.rumble.filter.process(below).low * ear.rumble.next_gain());
            surf_[side][index] = 0.0F;
        }
    }
    const double own_share = std::sqrt(AMBIENT_SHARE);
    for (Breaker& breaker : breakers_) {
        if (!breaker.is_active) continue;
        for (std::size_t index = 0; index < static_cast<std::size_t>(CONTROL_BLOCK_SIZE); ++index) {
            const double shared = noise_random_.normal(0.0, 1.0);
            for (std::size_t side = 0; side < breaker.sides.size(); ++side) {
                Breaker::Side& part = breaker.sides[side];
                const auto white = static_cast<float>(part.pan * shared + own_share * noise_random_.normal(0.0, 1.0));
                const double surf = part.surf.filter.process(part.low_cut.process(white).high).low * part.surf.next_gain();
                surf_[side][index] += static_cast<float>(surf + part.spray.filter.process(white).band * part.spray.next_gain());
                rumble_[side][index] += static_cast<float>(part.rumble.filter.process(white).low * part.rumble.next_gain());
            }
        }
    }
}

void Waves::process(const WaveOutput& rush, const WaveOutput& surf, const WaveOutput& rumble, int samples) {
    for (int sample = 0; sample < samples; ++sample) {
        if (read_ == CONTROL_BLOCK_SIZE) {
            if (level_.current() == 0.0 && level_.target() == 0.0) return;   // off: nothing drawn or added
            _render_block();
            read_ = 0;
        }
        const auto index = static_cast<std::size_t>(read_++);
        rush.left[sample] += rush_[0][index];
        rush.right[sample] += rush_[1][index];
        surf.left[sample] += surf_[0][index];
        surf.right[sample] += surf_[1][index];
        rumble.left[sample] += rumble_[0][index];
        rumble.right[sample] += rumble_[1][index];
    }
}

}  // namespace whale_engine
