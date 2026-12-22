// Singing floor: tallies per singer, one draw per phrase, then waiting in line.
#include <whale_engine/singing_floor.hpp>

#include <whale_engine/control_clock.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

// The tally forgets over ten minutes of the voice's own singing: long enough for a steady share,
// short enough to follow a changed scene.
constexpr double TALLY_MEMORY_S = 600.0;
// A new singer starts as if it had sung this long exactly on target, so its first phrases do not swing.
constexpr double TALLY_PRIOR_S = 30.0;
// How hard the chance leans against a share off target: 6 points too much and nobody sings over
// others at target 0.20 with 3 (0.9 * 0.20 - 3 * 0.06 = 0).
constexpr double STEERING = 3.0;
constexpr double CHANCE_AT_TARGET = 0.9;   // x target; set with the shares of singing_floor_tests.cpp
// Pause between the end of one singer and the next in line: roughly a breath.
constexpr double BREATH_LOW_S = 0.2;
constexpr double BREATH_HIGH_S = 1.2;

SingerRelation _relation(std::size_t species, std::size_t other) {
    return species == other ? SingerRelation::same_species : SingerRelation::other_species;
}

}  // namespace

void SingingFloor::prepare(double sample_rate, std::uint64_t seed) {
    tick_s_ = control_block_seconds(sample_rate);
    fade_ = std::exp(-tick_s_ / TALLY_MEMORY_S);
    tick_ = 0;
    random_ = Random(seed);
    singers_.fill({});
}

double SingingFloor::_target(SingerRelation relation) const {
    return relation == SingerRelation::same_species ? settings_.same_species_share : settings_.other_species_share;
}

void SingingFloor::_reset_tally(Singer& singer) const {
    singer.singing_time = TALLY_PRIOR_S;
    singer.overlapped_time = {TALLY_PRIOR_S * settings_.same_species_share, TALLY_PRIOR_S * settings_.other_species_share};
}

void SingingFloor::set_singer(std::size_t slot, std::size_t species, double distance) {
    Singer& singer = singers_[slot];
    if (!singer.is_present || singer.species != species) {
        singer = {};
        singer.is_present = true;
        singer.species = species;
        _reset_tally(singer);
    }
    singer.distance = distance;
}

void SingingFloor::clear_singer(std::size_t slot) { singers_[slot] = {}; }

void SingingFloor::give_free_pass(std::size_t slot) { singers_[slot].has_free_pass = true; }

double SingingFloor::regard(double distance_difference) const {
    const double range = std::max(settings_.far_difference - settings_.near_difference, 1e-6);
    return std::clamp((settings_.far_difference - std::abs(distance_difference)) / range, 0.0, 1.0);
}

double SingingFloor::overlap_share(std::size_t slot, SingerRelation relation) const {
    const Singer& singer = singers_[slot];
    return singer.singing_time > 0.0 ? singer.overlapped_time[static_cast<std::size_t>(relation)] / singer.singing_time : 0.0;
}

void SingingFloor::advance_tick() {
    ++tick_;
    for (std::size_t slot = 0; slot < singers_.size(); ++slot) {
        Singer& singer = singers_[slot];
        if (!singer.is_present || !singer.is_singing) continue;
        std::array<double, 2> strongest{};
        for (std::size_t other = 0; other < singers_.size(); ++other) {
            if (other == slot || !singers_[other].is_singing) continue;
            double& entry = strongest[static_cast<std::size_t>(_relation(singer.species, singers_[other].species))];
            entry = std::max(entry, regard(singer.distance - singers_[other].distance));
        }
        singer.singing_time = singer.singing_time * fade_ + tick_s_;
        for (std::size_t kind = 0; kind < strongest.size(); ++kind) {
            singer.overlapped_time[kind] = singer.overlapped_time[kind] * fade_ + strongest[kind] * tick_s_;
        }
    }
}

bool SingingFloor::_regards(const Singer& singer, const Singer& other) const {
    return regard(singer.distance - other.distance) > singer.regard_draw;
}

bool SingingFloor::_is_ahead(const Singer& singer, const Singer& other) const {
    if (!other.is_present || &singer == &other) return false;
    if (other.is_singing) return true;
    // Slots ask in a fixed order, so equal ticks are told apart by the slot (address order).
    const bool is_longer = other.waiting_since < singer.waiting_since || (other.waiting_since == singer.waiting_since && &other < &singer);
    return other.is_waiting && (!singer.is_waiting || is_longer);
}

bool SingingFloor::_is_occupied(std::size_t slot) const {
    const Singer& singer = singers_[slot];
    return std::ranges::any_of(singers_, [&](const Singer& other) { return _is_ahead(singer, other) && _regards(singer, other); });
}

double SingingFloor::_chance_to_begin(std::size_t slot) const {
    const Singer& singer = singers_[slot];
    double chance = 1.0;
    for (const Singer& other : singers_) {
        if (!_is_ahead(singer, other) || !_regards(singer, other)) continue;
        const SingerRelation relation = _relation(singer.species, other.species);
        const double target = _target(relation);
        const double steered = CHANCE_AT_TARGET * target + STEERING * (target - overlap_share(slot, relation));
        chance = std::min(chance, std::clamp(steered, 0.0, 1.0));
    }
    return chance;
}

bool SingingFloor::may_begin(std::size_t slot) {
    Singer& singer = singers_[slot];
    if (!singer.is_present) return true;
    if (singer.has_free_pass) {
        singer.has_free_pass = false;
        return true;
    }
    if (!singer.is_waiting) {
        singer.regard_draw = random_.uniform();
        if (random_.uniform() < _chance_to_begin(slot)) return true;
        singer.is_waiting = true;
        singer.waiting_since = tick_;
        singer.breath_ticks = -1;
        return false;
    }
    if (_is_occupied(slot)) {
        singer.breath_ticks = -1;
        return false;
    }
    if (singer.breath_ticks < 0) singer.breath_ticks = static_cast<int>(random_.uniform(BREATH_LOW_S, BREATH_HIGH_S) / tick_s_);
    if (singer.breath_ticks-- > 0) return false;
    singer.is_waiting = false;
    return true;
}

void SingingFloor::report(std::size_t slot, bool is_singing) {
    if (singers_[slot].is_present) singers_[slot].is_singing = is_singing;
}

}  // namespace whale_engine
