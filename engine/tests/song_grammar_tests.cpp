// SongGrammar: determinism, repeat counts in range, theme order statistically kept,
// variation within the unit's ranges, mutation 0 never drifts, activity sets the gaps.
#include <whale_engine/song_grammar.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace {

using namespace whale_engine;

// Three themes over four units, two phrases each of different length.
Profile _profile() {
    Profile profile;
    profile.id = "test";
    profile.species.pitch_range_hz = {20.0, 5000.0};
    for (const char* id : {"a", "b", "c", "d"}) {
        ProfileUnit unit;
        unit.id = id;
        unit.unit.contour.base_hz = 200.0;
        unit.unit.contour.duration_s = 1.0;
        unit.unit.pulse.rate_hz = 40.0;
        unit.variation = {10.0, 1.5, 8.0, 1.0};
        profile.units.push_back(unit);
    }
    profile.phrases = {{"p0", {0, 1}, {0.2, 0.4}}, {"p1", {2, 3, 2}, {0.3, 0.6}}, {"p2", {3}, {0.1, 0.2}}};
    profile.themes = {{"A", 0, 2, 4}, {"B", 1, 1, 3}, {"C", 2, 3, 6}};
    profile.song.order = {0, 1, 2};
    profile.song.stay_probability = 0.8;
    profile.song.pause_s = {1.0, 2.0};
    return profile;
}

std::vector<UnitEvent> _events(const Profile& profile, std::uint64_t seed, int count, GrammarControls controls = {}) {
    SongGrammar grammar;
    grammar.start(profile, seed);
    grammar.set_controls(controls);
    std::vector<UnitEvent> events;
    for (int index = 0; index < count; ++index) events.push_back(grammar.next());
    return events;
}

bool _is_theme_start(const UnitEvent& event) { return event.repetition == 0 && event.position == 0; }

}  // namespace

TEST_CASE("same seed gives the same song, another seed another", "[grammar]") {
    const Profile profile = _profile();
    const auto first = _events(profile, 42, 500);
    const auto second = _events(profile, 42, 500);
    const auto other = _events(profile, 43, 500);
    bool is_other_different = false;
    for (std::size_t index = 0; index < first.size(); ++index) {
        CHECK(first[index].unit_index == second[index].unit_index);
        CHECK(first[index].gap_before_s == second[index].gap_before_s);
        CHECK(first[index].unit.contour.base_hz == second[index].unit.contour.base_hz);
        is_other_different |= first[index].gap_before_s != other[index].gap_before_s;
    }
    CHECK(is_other_different);
    CHECK(std::string(first[0].unit.name) == "a");
    CHECK(first[0].gap_before_s == 0.0);
}

TEST_CASE("each theme repeats its phrase within the profile's range", "[grammar]") {
    const Profile profile = _profile();
    const auto events = _events(profile, 7, 5000);
    int themes_seen = 0;
    for (std::size_t index = 1; index < events.size(); ++index) {
        if (!_is_theme_start(events[index])) continue;
        const UnitEvent& last = events[index - 1];   // last unit of the theme that just ended
        const Theme& theme = profile.themes[last.theme];
        CHECK(last.repetition + 1 >= theme.repeat_low);
        CHECK(last.repetition + 1 <= theme.repeat_high);
        CHECK(last.position + 1 == profile.phrases[theme.phrase].units.size());
        ++themes_seen;
    }
    CHECK(themes_seen > 500);
}

TEST_CASE("theme order is kept with the stay probability", "[grammar]") {
    const Profile profile = _profile();
    const auto events = _events(profile, 11, 40000);
    int changes = 0;
    int in_order = 0;
    std::size_t previous = events[0].theme;
    for (std::size_t index = 1; index < events.size(); ++index) {
        if (!_is_theme_start(events[index])) continue;
        ++changes;
        in_order += events[index].theme == (previous + 1) % 3;
        previous = events[index].theme;
    }
    // P(next in order) = stay + (1 - stay) / themes = 0.8 + 0.2 / 3.
    const double expected = 0.8 + 0.2 / 3.0;
    CHECK(changes > 3000);
    CHECK(std::abs(static_cast<double>(in_order) / changes - expected) < 0.03);
}

TEST_CASE("repetitions vary within the unit's ranges", "[grammar]") {
    const Profile profile = _profile();
    const auto events = _events(profile, 3, 2000);
    double lowest = 1e9;
    double highest = 0.0;
    for (const UnitEvent& event : events) {
        const double semitones = 12.0 * std::log2(event.unit.contour.base_hz / 200.0);
        CHECK(std::abs(semitones) <= 1.5 + 1e-9);
        CHECK(std::abs(event.unit.contour.duration_s - 1.0) <= 0.1 + 1e-9);
        CHECK(std::abs(event.unit.formants.shift - 1.0) <= 0.08 + 1e-9);
        lowest = std::min(lowest, semitones);
        highest = std::max(highest, semitones);
    }
    CHECK(highest - lowest > 2.5);   // the range is actually used
}

TEST_CASE("mutation 0 never drifts and mutation never changes the structure", "[grammar]") {
    const Profile profile = _profile();
    SongGrammar still;
    SongGrammar drifting;
    still.start(profile, 5);
    drifting.start(profile, 5);
    drifting.set_controls({0.5, 0.5, 1.0});
    double largest_drift = 0.0;
    for (int index = 0; index < 5000; ++index) {
        const UnitEvent a = still.next();
        const UnitEvent b = drifting.next();
        REQUIRE(a.unit_index == b.unit_index);
        REQUIRE(a.gap_before_s == b.gap_before_s);
        largest_drift = std::max(largest_drift, std::abs(drifting.mutation(b.unit_index).pitch_semitones));
        CHECK(drifting.mutation(b.unit_index).duration_factor >= 0.8 - 1e-9);
    }
    for (std::size_t unit = 0; unit < profile.units.size(); ++unit) {
        CHECK(still.mutation(unit).pitch_semitones == 0.0);
        CHECK(still.mutation(unit).duration_factor == 1.0);
    }
    CHECK(largest_drift > 0.5);
    CHECK(largest_drift <= 3.0);
}

TEST_CASE("activity shortens gaps, arousal raises pitch and pulse rate", "[grammar]") {
    const Profile profile = _profile();
    auto mean_gap = [&](double activity) {
        double sum = 0.0;
        for (const UnitEvent& event : _events(profile, 9, 2000, {activity, 0.5, 0.0})) sum += event.gap_before_s;
        return sum;
    };
    CHECK(mean_gap(1.0) < 0.5 * mean_gap(0.0));
    const auto calm = _events(profile, 9, 200, {0.5, 0.0, 0.0});
    const auto excited = _events(profile, 9, 200, {0.5, 1.0, 0.0});
    CHECK(excited[0].unit.contour.base_hz > calm[0].unit.contour.base_hz);
    CHECK(excited[0].unit.pulse.rate_hz > calm[0].unit.pulse.rate_hz);
    CHECK(excited[0].unit.contour.duration_s < calm[0].unit.contour.duration_s);
}

TEST_CASE("jump to theme starts that theme at once and continues from it", "[grammar]") {
    const Profile profile = _profile();
    SongGrammar grammar;
    grammar.start(profile, 1);
    grammar.next();
    grammar.jump_to_theme(2);
    const UnitEvent jumped = grammar.next();
    CHECK(jumped.theme == 2);
    CHECK(jumped.position == 0);
    CHECK(jumped.repetition == 0);
    CHECK(jumped.gap_before_s == 0.0);
    grammar.jump_to_theme(99);   // ignored
    CHECK(grammar.next().theme == 2);
}

namespace {

// Two units with explicit harmonic levels / plain tilt, a four-point contour with an inner bend,
// vibrato, noise, pulsing and an envelope; every texture range set.
Profile _texture_profile(double scale = 1.0) {
    Profile profile = _profile();
    profile.units.resize(2);
    for (std::size_t index = 0; index < profile.units.size(); ++index) {
        Unit& unit = profile.units[index].unit;
        unit.contour.point_count = 4;
        unit.contour.points = {{{0.0, 0.0, CurveShape::linear},
                                {0.4, 6.0, CurveShape::linear},
                                {0.7, 4.0, CurveShape::linear},
                                {1.0, -2.0, CurveShape::linear}}};
        unit.contour.vibrato_depth_semitones = 0.4;
        unit.noise.level = 0.1;
        unit.pulse.rate_hz = 40.0;
        unit.pulse.depth = 0.8;
        unit.pulse_rate_end_hz = index == 0 ? 60.0 : -1.0;
        unit.envelope.attack_s = 0.1;
        unit.envelope.release_s = 0.5;
        if (index == 0) {
            unit.spectrum.set_harmonic_levels({0.0, -20.0, -30.0, -40.0});
        } else {
            unit.spectrum.harmonic_level_count = 0;
            unit.spectrum.tilt_db_per_octave = -9.0;
        }
        UnitVariation& variation = profile.units[index].variation;
        variation.harmonic_tilt_db = 3.0 * scale;
        variation.noise_percent = 40.0 * scale;
        variation.vibrato_percent = 50.0 * scale;
        variation.glide_percent = 25.0 * scale;
        variation.turning_point = 0.1 * scale;
        variation.pulse_rate_percent = 20.0 * scale;
        variation.pulse_depth = 0.2 * scale;
        variation.attack_percent = 50.0 * scale;
        variation.release_percent = 50.0 * scale;
        variation.pitch_jitter_percent = 60.0 * scale;
    }
    profile.phrases = {{"p0", {0, 1}, {0.2, 0.4}}};
    profile.themes = {{"A", 0, 2, 4}};
    profile.song.order = {0};
    return profile;
}

bool _same_points(const ContourSettings& a, const ContourSettings& b) {
    if (a.point_count != b.point_count) return false;
    for (std::size_t index = 0; index < a.point_count; ++index) {
        if (a.points[index].time != b.points[index].time || a.points[index].semitones != b.points[index].semitones ||
            a.points[index].shape_to_next != b.points[index].shape_to_next) {
            return false;
        }
    }
    return true;
}

struct Spread {
    double lowest = 1e300;
    double highest = -1e300;
    void add(double value) {
        lowest = std::min(lowest, value);
        highest = std::max(highest, value);
    }
    [[nodiscard]] double width() const { return highest - lowest; }
};

}  // namespace

TEST_CASE("texture variation stays within each range and uses it", "[grammar][texture]") {
    const Profile profile = _texture_profile();
    const auto events = _events(profile, 21, 4000);
    Spread tilt;
    Spread tilt_plain;
    Spread noise;
    Spread vibrato;
    Spread glide;
    Spread shift;
    Spread pulse_rate;
    Spread pulse_depth;
    Spread attack;
    Spread release;
    Spread jitter;
    const double base_jitter = ContourSettings{}.jitter_fraction;
    for (const UnitEvent& event : events) {
        const Unit& unit = event.unit;
        const bool is_explicit = event.unit_index == 0;
        if (is_explicit) {
            CHECK(unit.spectrum.harmonic_levels_db[0] == 0.0);   // the fundamental stays the reference
            const double deviation = unit.spectrum.harmonic_levels_db[3] + 40.0;
            CHECK(std::abs(deviation) <= 3.0 * std::log2(4.0) + 1e-9);
            tilt.add(deviation);
            CHECK(unit.spectrum.harmonic_levels_db[1] + 20.0 == Catch::Approx(deviation / 2.0).margin(1e-9));   // d·log2(2) vs d·log2(4)
            CHECK(unit.pulse_rate_end_hz / unit.pulse.rate_hz == Catch::Approx(1.5));
        } else {
            CHECK(std::abs(unit.spectrum.tilt_db_per_octave + 9.0) <= 3.0 + 1e-9);
            tilt_plain.add(unit.spectrum.tilt_db_per_octave + 9.0);
            CHECK(unit.pulse_rate_end_hz < 0.0);   // no end rate stays none
        }
        noise.add(unit.noise.level / 0.1 - 1.0);
        vibrato.add(unit.contour.vibrato_depth_semitones / 0.4 - 1.0);
        glide.add(unit.contour.points[1].semitones / 6.0 - 1.0);
        CHECK(unit.contour.points[2].semitones / 4.0 == Catch::Approx(unit.contour.points[1].semitones / 6.0));
        shift.add(unit.contour.points[1].time - 0.4);
        pulse_rate.add(unit.pulse.rate_hz / 40.0 - 1.0);
        pulse_depth.add(unit.pulse.depth - 0.8);
        attack.add(unit.envelope.attack_s / 0.1 - 1.0);
        release.add(unit.envelope.release_s / 0.5 - 1.0);
        jitter.add(unit.contour.jitter_fraction / base_jitter - 1.0);
    }
    const auto within = [](const Spread& spread, double limit) {
        CHECK(spread.highest <= limit + 1e-9);
        CHECK(spread.lowest >= -limit - 1e-9);
        CHECK(spread.width() > 1.6 * limit);   // both sides and most of the range are drawn
    };
    within(tilt, 3.0 * std::log2(4.0));
    within(tilt_plain, 3.0);
    within(noise, 0.4);
    within(vibrato, 0.5);
    within(glide, 0.25);
    within(shift, 0.1);
    within(pulse_rate, 0.2);
    within(pulse_depth, 0.2);
    within(attack, 0.5);
    within(release, 0.5);
    within(jitter, 0.6);
}

TEST_CASE("pulse rate range above 100 percent only grows the upper side", "[grammar][texture]") {
    Profile profile = _texture_profile();
    for (ProfileUnit& unit : profile.units) unit.variation.pulse_rate_percent = 250.0;
    Spread factor;
    for (const UnitEvent& event : _events(profile, 21, 4000)) factor.add(event.unit.pulse.rate_hz / 40.0);
    CHECK(factor.lowest >= 0.1 - 1e-9);   // draws in [-90, +250] %, so factors in [0.1, 3.5]
    CHECK(factor.lowest < 0.2);
    CHECK(factor.highest <= 3.5 + 1e-9);
    CHECK(factor.highest > 3.2);
}

TEST_CASE("pitch jitter range above 100 percent only grows the upper side", "[grammar][texture]") {
    Profile profile = _texture_profile();
    for (ProfileUnit& unit : profile.units) unit.variation.pitch_jitter_percent = 600.0;
    const double base = profile.units[0].unit.contour.jitter_fraction;
    Spread factor;
    for (const UnitEvent& event : _events(profile, 23, 4000)) factor.add(event.unit.contour.jitter_fraction / base);
    CHECK(factor.lowest >= 0.1 - 1e-9);   // draws in [-90, +600] %, so factors in [0.1, 7]
    CHECK(factor.lowest < 0.2);
    CHECK(factor.highest <= 7.0 + 1e-9);
    CHECK(factor.highest > 6.5);
}

TEST_CASE("texture fields at 0 leave the unit unchanged", "[grammar][texture]") {
    Profile profile = _texture_profile(0.0);
    for (ProfileUnit& unit : profile.units) unit.variation = {0.0, 0.0, 0.0, 1.0};   // all other variation off too
    for (const UnitEvent& event : _events(profile, 4, 300)) {
        const Unit expected = profile.unit(event.unit_index);
        const Unit& actual = event.unit;
        CHECK(_same_points(actual.contour, expected.contour));
        CHECK(actual.contour.base_hz == expected.contour.base_hz);
        CHECK(actual.contour.duration_s == expected.contour.duration_s);
        CHECK(actual.contour.vibrato_depth_semitones == expected.contour.vibrato_depth_semitones);
        CHECK(actual.spectrum.harmonic_levels_db == expected.spectrum.harmonic_levels_db);
        CHECK(actual.spectrum.tilt_db_per_octave == expected.spectrum.tilt_db_per_octave);
        CHECK(actual.noise.level == expected.noise.level);
        CHECK(actual.pulse.rate_hz == expected.pulse.rate_hz);
        CHECK(actual.pulse.depth == expected.pulse.depth);
        CHECK(actual.pulse_rate_end_hz == expected.pulse_rate_end_hz);
        CHECK(actual.envelope.attack_s == expected.envelope.attack_s);
        CHECK(actual.envelope.release_s == expected.envelope.release_s);
        CHECK(actual.formants.shift == expected.formants.shift);
        CHECK(actual.contour.jitter_fraction == expected.contour.jitter_fraction);
    }
}

TEST_CASE("texture draws are deterministic per seed", "[grammar][texture]") {
    const Profile profile = _texture_profile();
    const auto first = _events(profile, 8, 200);
    const auto second = _events(profile, 8, 200);
    const auto other = _events(profile, 9, 200);
    bool is_other_different = false;
    for (std::size_t index = 0; index < first.size(); ++index) {
        CHECK(first[index].unit.noise.level == second[index].unit.noise.level);
        CHECK(_same_points(first[index].unit.contour, second[index].unit.contour));
        CHECK(first[index].unit.envelope.release_s == second[index].unit.envelope.release_s);
        is_other_different |= first[index].unit.noise.level != other[index].unit.noise.level;
    }
    CHECK(is_other_different);
}

TEST_CASE("turning point keeps the order and a gap to the ends", "[grammar][texture]") {
    Profile profile = _texture_profile();
    for (ProfileUnit& unit : profile.units) {
        unit.variation.turning_point = 0.3;
        unit.unit.contour.points[1].time = 0.05;   // near the start, so the clamp matters
        unit.unit.contour.points[2].time = 0.9;    // and the last inner point near the end
    }
    Spread first_inner;
    Spread last_inner;
    for (const UnitEvent& event : _events(profile, 6, 3000)) {
        const auto& points = event.unit.contour.points;
        CHECK(points[0].time == 0.0);
        CHECK(points[3].time == 1.0);
        CHECK(points[1].time >= 0.01 - 1e-12);
        CHECK(points[2].time <= 0.99 + 1e-12);
        CHECK(points[2].time - points[1].time == Catch::Approx(0.85));   // inner points move together
        first_inner.add(points[1].time);
        last_inner.add(points[2].time);
    }
    CHECK(first_inner.lowest == Catch::Approx(0.01).margin(1e-9));   // the clamp is reached
    CHECK(last_inner.highest == Catch::Approx(0.99).margin(1e-9));
}

TEST_CASE("texture fields do not move the duration, pitch and formant draws", "[grammar][texture]") {
    const Profile old_style = _texture_profile(0.0);   // old ranges only, like a profile written before T4
    const Profile textured = _texture_profile();
    const auto old_events = _events(old_style, 33, 400);
    const auto new_events = _events(textured, 33, 400);
    for (std::size_t index = 0; index < old_events.size(); ++index) {
        CHECK(new_events[index].unit.contour.duration_s == old_events[index].unit.contour.duration_s);
        CHECK(new_events[index].unit.contour.base_hz == old_events[index].unit.contour.base_hz);
        CHECK(new_events[index].unit.formants.shift == old_events[index].unit.formants.shift);
        CHECK(new_events[index].gap_before_s == old_events[index].gap_before_s);
    }
    // One field changes only itself: the other eight draws equal those with all fields set.
    Profile noise_off = _texture_profile();
    for (ProfileUnit& unit : noise_off.units) unit.variation.noise_percent = 0.0;
    const auto without_noise = _events(noise_off, 33, 400);
    for (std::size_t index = 0; index < new_events.size(); ++index) {
        CHECK(without_noise[index].unit.noise.level == 0.1);
        CHECK(without_noise[index].unit.contour.vibrato_depth_semitones ==
              new_events[index].unit.contour.vibrato_depth_semitones);
        CHECK(without_noise[index].unit.envelope.release_s == new_events[index].unit.envelope.release_s);
        CHECK(_same_points(without_noise[index].unit.contour, new_events[index].unit.contour));
    }
    // Pitch jitter draws from its own stream: switching it off moves none of the others.
    Profile jitter_off = _texture_profile();
    for (ProfileUnit& unit : jitter_off.units) unit.variation.pitch_jitter_percent = 0.0;
    const auto without_jitter = _events(jitter_off, 33, 400);
    for (std::size_t index = 0; index < new_events.size(); ++index) {
        CHECK(without_jitter[index].unit.contour.jitter_fraction == ContourSettings{}.jitter_fraction);
        CHECK(without_jitter[index].unit.noise.level == new_events[index].unit.noise.level);
        CHECK(without_jitter[index].unit.envelope.release_s == new_events[index].unit.envelope.release_s);
        CHECK(without_jitter[index].unit.pulse.rate_hz == new_events[index].unit.pulse.rate_hz);
        CHECK(_same_points(without_jitter[index].unit.contour, new_events[index].unit.contour));
        CHECK(without_jitter[index].gap_before_s == new_events[index].gap_before_s);
    }
}

namespace {

Profile _excitation_profile(double spread, Range blend) {
    Profile profile = _profile();
    for (ProfileUnit& unit : profile.units) {
        unit.unit.excitation.amount = 1.0;
        unit.excitation_variation.weights_fit = {0.6, 0.3, 0.1};
        unit.excitation_variation.weights_equal = {1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0};
        unit.excitation_variation.blend = blend;
        unit.excitation_variation.weight_spread = spread;
    }
    return profile;
}

}  // namespace

TEST_CASE("excitation weights lie between fit and equal weights within the blend range", "[grammar][excitation]") {
    const Profile profile = _excitation_profile(0.0, {0.25, 0.75});
    double lowest = 1.0;
    double highest = 0.0;
    for (const UnitEvent& event : _events(profile, 4, 300)) {
        const auto& weights = event.unit.excitation.weights;
        CHECK(weights[0] + weights[1] + weights[2] == Catch::Approx(1.0));
        // First weight runs 0.6 -> 1/3 along the blend; blend in [0.25, 0.75].
        CHECK(weights[0] <= 0.6 - 0.25 * (0.6 - 1.0 / 3.0) + 1e-12);
        CHECK(weights[0] >= 0.6 - 0.75 * (0.6 - 1.0 / 3.0) - 1e-12);
        lowest = std::min(lowest, weights[0]);
        highest = std::max(highest, weights[0]);
    }
    CHECK(highest - lowest > 0.8 * 0.5 * (0.6 - 1.0 / 3.0));   // the range is used
}

TEST_CASE("weight spread gives the stated spread, valid weights and determinism", "[grammar][excitation]") {
    const Profile profile = _excitation_profile(0.1, {0.5, 0.5});
    const auto events = _events(profile, 6, 600);
    double sum = 0.0;
    double sum_squares = 0.0;
    const double mean_weight = 0.6 * 0.5 + 0.5 / 3.0;
    for (const UnitEvent& event : events) {
        const auto& weights = event.unit.excitation.weights;
        CHECK(weights[0] >= 0.0);
        CHECK(weights[0] + weights[1] + weights[2] == Catch::Approx(1.0));
        sum += weights[0];
        sum_squares += (weights[0] - mean_weight) * (weights[0] - mean_weight);
    }
    CHECK(sum / events.size() == Catch::Approx(mean_weight).margin(0.03));
    CHECK(std::sqrt(sum_squares / events.size()) == Catch::Approx(0.1).epsilon(0.35));   // mean is not 1/3: skewed
    const auto again = _events(profile, 6, 600);
    for (std::size_t index = 0; index < events.size(); ++index) {
        CHECK(again[index].unit.excitation.weights == events[index].unit.excitation.weights);
    }
}

TEST_CASE("excitation fields do not move any other draw and amount 0 keeps the unit", "[grammar][excitation]") {
    const Profile plain = _profile();
    Profile with = _excitation_profile(0.3, {0.0, 1.0});
    const auto plain_events = _events(plain, 8, 300);
    const auto with_events = _events(with, 8, 300);
    for (std::size_t index = 0; index < plain_events.size(); ++index) {
        CHECK(with_events[index].unit.contour.duration_s == plain_events[index].unit.contour.duration_s);
        CHECK(with_events[index].unit.contour.base_hz == plain_events[index].unit.contour.base_hz);
        CHECK(with_events[index].unit.envelope.release_s == plain_events[index].unit.envelope.release_s);
        CHECK(with_events[index].gap_before_s == plain_events[index].gap_before_s);
        CHECK(plain_events[index].unit.excitation.amount == 0.0);
        CHECK(plain_events[index].unit.excitation.weights == ExcitationSettings{}.weights);
    }
    for (ProfileUnit& unit : with.units) unit.unit.excitation.amount = 0.0;
    for (const UnitEvent& event : _events(with, 8, 50)) CHECK(event.unit.excitation.weights == ExcitationSettings{}.weights);
}

TEST_CASE("asymmetric ranges draw within [-down, +up] and a missing up keeps the symmetric draw", "[grammar][texture]") {
    Profile profile = _texture_profile(0.0);
    for (ProfileUnit& unit : profile.units) {
        unit.variation.pitch_semitones = 3.0;
        unit.variation.harmonic_tilt_db = 10.0;
        unit.unit.spectrum.tilt_db_per_octave = -14.0;
    }
    const Profile symmetric = profile;
    for (ProfileUnit& unit : profile.units) {
        unit.variation.pitch_semitones_up = 1.0;
        unit.variation.harmonic_tilt_up_db = 4.0;
    }
    double lowest_pitch = 99.0;
    double highest_pitch = -99.0;
    double lowest_tilt = 99.0;
    double highest_tilt = -99.0;
    for (const UnitEvent& event : _events(profile, 12, 600)) {
        const double semitones = 12.0 * std::log2(event.unit.contour.base_hz / 200.0);
        lowest_pitch = std::min(lowest_pitch, semitones);
        highest_pitch = std::max(highest_pitch, semitones);
        if (event.unit_index != 1) continue;   // unit 1 has no explicit levels: the draw moves its tilt
        const double tilt = event.unit.spectrum.tilt_db_per_octave + 14.0;
        lowest_tilt = std::min(lowest_tilt, tilt);
        highest_tilt = std::max(highest_tilt, tilt);
    }
    CHECK(lowest_pitch >= -3.0 - 1e-9);
    CHECK(highest_pitch <= 1.0 + 1e-9);
    CHECK(lowest_pitch < -2.5);
    CHECK(highest_pitch > 0.7);
    CHECK(lowest_tilt >= -10.0 - 1e-9);
    CHECK(highest_tilt <= 4.0 + 1e-9);
    CHECK(highest_tilt > 3.0);
    // Same draws as the symmetric profile, only mapped to the other interval: the numbers are not moved.
    const auto base = _events(symmetric, 12, 50);
    const auto asymmetric = _events(profile, 12, 50);
    for (std::size_t index = 0; index < base.size(); ++index) {
        CHECK(asymmetric[index].unit.contour.duration_s == base[index].unit.contour.duration_s);
        CHECK(asymmetric[index].gap_before_s == base[index].gap_before_s);
    }
}

// G2: three pause levels. Level 1 (calls) blends gapsS and gapLog by pause stretch, level 2 (phrases)
// is level 1 x repeatGapFactor x phrase gap scale, level 3 (themes) is pauseLog or pauseS, switchable.
namespace {

// Activity 0.5 (default) scales every gap by 2 - 1.5 x 0.5.
constexpr double DEFAULT_ACTIVITY_SCALE = 1.25;

struct LogStatistics {
    double median = 0.0;
    double sigma = 0.0;
    double largest = 0.0;
};

LogStatistics _log_statistics(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    double sum = 0.0;
    double squares = 0.0;
    for (const double value : values) {
        sum += std::log(value);
        squares += std::log(value) * std::log(value);
    }
    const double count = static_cast<double>(values.size());
    const double mean = sum / count;
    return {values[values.size() / 2], std::sqrt(squares / count - mean * mean), values.back()};
}

std::vector<double> _call_gaps(const std::vector<UnitEvent>& events) {
    std::vector<double> gaps;
    for (std::size_t index = 1; index < events.size(); ++index) {
        if (events[index].position > 0) gaps.push_back(events[index].gap_before_s / DEFAULT_ACTIVITY_SCALE);
    }
    return gaps;
}

Profile _natural_profile() {
    Profile profile = _profile();
    for (Phrase& phrase : profile.phrases) phrase.gap_log = {4.0, 0.85};
    profile.song.pause_log = {25.0, 1.0};
    return profile;
}

}  // namespace

TEST_CASE("pause stretch 0 renders as before even with natural pauses given", "[grammar][pause]") {
    Profile natural = _profile();
    for (Phrase& phrase : natural.phrases) phrase.gap_log = {4.0, 0.85};
    const auto before = _events(_profile(), 5, 3000);
    const auto after = _events(natural, 5, 3000);
    for (std::size_t index = 0; index < before.size(); ++index) {
        CHECK(before[index].gap_before_s == after[index].gap_before_s);
        CHECK(before[index].unit.contour.base_hz == after[index].unit.contour.base_hz);
    }
}

TEST_CASE("pause stretch 1 gives the natural median and sigma between calls", "[grammar][pause]") {
    GrammarControls controls;
    controls.pause_stretch = 1.0;
    const LogStatistics found = _log_statistics(_call_gaps(_events(_natural_profile(), 9, 40000, controls)));
    CHECK(found.median == Catch::Approx(4.0).epsilon(0.05));
    CHECK(found.sigma == Catch::Approx(0.85).epsilon(0.05));
    CHECK(found.largest <= 4.0 * std::exp(3.0 * 0.85) + 1e-9);
}

TEST_CASE("pause stretch blends geometrically and extrapolates above 1", "[grammar][pause]") {
    Profile profile = _natural_profile();
    for (Phrase& phrase : profile.phrases) {
        phrase.gap_s = {0.25, 0.25};
        phrase.gap_log = {4.0, 0.0};
    }
    for (const double stretch : {0.5, 2.0}) {
        GrammarControls controls;
        controls.pause_stretch = stretch;
        const double expected = std::exp((1.0 - stretch) * std::log(0.25) + stretch * std::log(4.0));
        for (const double gap : _call_gaps(_events(profile, 3, 200, controls))) CHECK(gap == Catch::Approx(expected));
    }
}

TEST_CASE("gap between phrases is the call gap times factor and scale", "[grammar][pause]") {
    Profile profile = _profile();
    for (Phrase& phrase : profile.phrases) {
        phrase.gap_s = {0.5, 0.5};
        phrase.repeat_gap_factor = 1.5;
    }
    GrammarControls controls;
    controls.phrase_gap_scale = 2.0;
    int checked = 0;
    for (const UnitEvent& event : _events(profile, 4, 2000, controls)) {
        if (event.position != 0 || event.repetition == 0) continue;
        CHECK(event.gap_before_s == Catch::Approx(0.5 * 1.5 * 2.0 * DEFAULT_ACTIVITY_SCALE));
        ++checked;
    }
    CHECK(checked > 100);
}

TEST_CASE("theme pause follows pauseLog and its scale, off gives the phrase gap", "[grammar][pause]") {
    Profile profile = _natural_profile();
    for (Phrase& phrase : profile.phrases) phrase.gap_s = {0.5, 0.5};
    GrammarControls controls;
    controls.theme_pause_scale = 0.5;
    std::vector<double> pauses;
    for (const UnitEvent& event : _events(profile, 6, 40000, controls)) {
        if (_is_theme_start(event) && event.gap_before_s > 0.0) pauses.push_back(event.gap_before_s / DEFAULT_ACTIVITY_SCALE);
    }
    const LogStatistics found = _log_statistics(pauses);
    CHECK(found.median == Catch::Approx(12.5).epsilon(0.08));
    CHECK(found.sigma == Catch::Approx(1.0).epsilon(0.08));

    controls.is_theme_pause_on = false;
    for (const UnitEvent& event : _events(profile, 6, 2000, controls)) {
        if (_is_theme_start(event) && event.gap_before_s > 0.0) CHECK(event.gap_before_s == Catch::Approx(0.5 * DEFAULT_ACTIVITY_SCALE));
    }
}

TEST_CASE("pause controls take values beyond the dial but no negative times", "[grammar][pause]") {
    GrammarControls controls;
    controls.phrase_gap_scale = -3.0;
    controls.theme_pause_scale = 40.0;
    controls.pause_stretch = -1.0;
    for (const UnitEvent& event : _events(_natural_profile(), 2, 2000, controls)) CHECK(event.gap_before_s >= 0.0);
}
// G3: unit choices at a phrase position, weighted, from their own stream.
TEST_CASE("unit choices follow their weights and move no other draw", "[grammar][choice]") {
    const Profile plain = _profile();
    Profile chosen = plain;
    chosen.phrases[0].choices = {{{0, 3.0}, {2, 1.0}}, {}};
    const auto before = _events(plain, 8, 20000);
    const auto after = _events(chosen, 8, 20000);
    int at_position = 0;
    int first = 0;
    for (std::size_t index = 0; index < before.size(); ++index) {
        CHECK(before[index].gap_before_s == after[index].gap_before_s);
        CHECK(before[index].position == after[index].position);
        if (after[index].phrase != 0 || after[index].position != 0) {
            CHECK(before[index].unit_index == after[index].unit_index);
            continue;
        }
        ++at_position;
        first += after[index].unit_index == 0 ? 1 : 0;
        CHECK((after[index].unit_index == 0 || after[index].unit_index == 2));
    }
    REQUIRE(at_position > 1000);
    CHECK(static_cast<double>(first) / at_position == Catch::Approx(0.75).margin(0.03));
}
// G4: transition phrases at theme changes.
TEST_CASE("transition phrase mixes the halves of the old and new phrase", "[grammar][transition]") {
    Profile profile = _profile();
    profile.song.transition_probability = 1.0;
    const auto events = _events(profile, 12, 5000);
    int transitions = 0;
    for (std::size_t index = 1; index < events.size(); ++index) {
        const UnitEvent& event = events[index];
        if (event.repetition != TRANSITION_REPETITION || event.position != 0) continue;
        const Phrase& from = profile.phrases[events[index - 1].phrase];
        const Phrase& to = profile.phrases[event.phrase];
        std::vector<std::size_t> expected(from.units.begin(), from.units.begin() + static_cast<std::ptrdiff_t>(from.units.size() / 2));
        expected.insert(expected.end(), to.units.begin() + static_cast<std::ptrdiff_t>(to.units.size() / 2), to.units.end());
        std::size_t offset = 0;
        for (; offset < expected.size(); ++offset) {
            REQUIRE(index + offset < events.size());
            CHECK(events[index + offset].repetition == TRANSITION_REPETITION);
            CHECK(events[index + offset].unit_index == expected[offset]);
        }
        if (index + offset < events.size()) {
            CHECK(events[index + offset].repetition == 0);
            CHECK(events[index + offset].position == 0);
        }
        ++transitions;
    }
    CHECK(transitions > 100);
}

TEST_CASE("transition probability sets how often a theme change has one", "[grammar][transition]") {
    Profile profile = _profile();
    profile.song.transition_probability = 0.3;
    int changes = 0;
    int transitions = 0;
    const auto events = _events(profile, 13, 40000);
    for (std::size_t index = 1; index < events.size(); ++index) {
        const UnitEvent& event = events[index];
        if (event.position != 0 || event.repetition > 0) continue;
        if (event.repetition == TRANSITION_REPETITION) {
            ++changes;
            ++transitions;
        } else if (events[index - 1].repetition != TRANSITION_REPETITION) {
            ++changes;
        }
    }
    CHECK(static_cast<double>(transitions) / changes == Catch::Approx(0.3).margin(0.03));
}
// G5: frequency of the long pause.
TEST_CASE("theme pause chance sets the share of long pauses", "[grammar][pause]") {
    Profile profile = _natural_profile();
    for (Phrase& phrase : profile.phrases) phrase.gap_s = {0.5, 0.5};
    GrammarControls controls;
    controls.theme_pause_chance = 0.25;
    int changes = 0;
    int short_gaps = 0;
    for (const UnitEvent& event : _events(profile, 14, 40000, controls)) {
        if (!_is_theme_start(event) || event.gap_before_s == 0.0) continue;
        ++changes;
        short_gaps += event.gap_before_s == Catch::Approx(0.5 * DEFAULT_ACTIVITY_SCALE) ? 1 : 0;
    }
    CHECK(static_cast<double>(short_gaps) / changes == Catch::Approx(0.75).margin(0.03));
    const auto always = _events(profile, 14, 3000);
    GrammarControls one;
    one.theme_pause_chance = 1.0;
    const auto explicit_one = _events(profile, 14, 3000, one);
    for (std::size_t index = 0; index < always.size(); ++index) CHECK(always[index].gap_before_s == explicit_one[index].gap_before_s);
}

namespace {

// One theme whose phrase is a chain (G9): start a 3 : b 1, after a: b 1 : c 3, end 0.2 + 0.2 (k - 1).
Profile _chain_profile() {
    Profile profile = _profile();
    Phrase chain{"chain", {0, 1}, {0.2, 0.4}};
    chain.chain.start = {{0, 3.0}, {1, 1.0}};
    chain.chain.next.resize(profile.units.size());
    chain.chain.next[0] = {{1, 1.0}, {2, 3.0}};
    chain.chain.end = {0.2, 0.2};
    profile.phrases.push_back(chain);
    profile.themes = {{"K", 3, 2, 5}};
    profile.song.order = {0};
    return profile;
}

struct ChainCounts {
    double start_a = 0.0;         // share of chains starting with a
    double a_to_c = 0.0;          // share of c after a
    double length_one = 0.0;      // share of chains of one call
    double length_two = 0.0;
    std::size_t chains = 0;
};

ChainCounts _chain_counts(const std::vector<UnitEvent>& events) {
    ChainCounts counts;
    std::size_t after_a = 0;
    std::size_t length = 0;
    const auto close = [&] {
        if (length == 1) counts.length_one += 1.0;
        if (length == 2) counts.length_two += 1.0;
    };
    for (std::size_t index = 0; index < events.size(); ++index) {
        const UnitEvent& event = events[index];
        if (event.position == 0) {
            if (index > 0) close();
            ++counts.chains;
            if (event.unit_index == 0) counts.start_a += 1.0;
        } else if (events[index - 1].unit_index == 0) {
            ++after_a;
            if (event.unit_index == 2) counts.a_to_c += 1.0;
        }
        length = event.position + 1;
    }
    const auto chains = static_cast<double>(counts.chains);
    counts.start_a /= chains;
    counts.length_one /= chains;
    counts.length_two /= chains;
    counts.a_to_c /= std::max(1.0, static_cast<double>(after_a));
    return counts;
}

}  // namespace

TEST_CASE("chain phrases follow the start and next weights and end with a rising chance", "[grammar][chain]") {
    const Profile profile = _chain_profile();
    const ChainCounts counts = _chain_counts(_events(profile, 21, 40000));
    CHECK(counts.chains > 5000);
    CHECK(counts.start_a == Catch::Approx(0.75).margin(0.02));
    CHECK(counts.a_to_c == Catch::Approx(0.75).margin(0.02));
    CHECK(counts.length_one == Catch::Approx(0.2).margin(0.02));
    CHECK(counts.length_two == Catch::Approx(0.8 * 0.4).margin(0.02));
}

TEST_CASE("chain structure goes from always the strongest to equal weights", "[grammar][chain]") {
    const Profile profile = _chain_profile();
    GrammarControls strongest;
    strongest.chain_structure = 0.0;
    const ChainCounts fixed = _chain_counts(_events(profile, 22, 20000, strongest));
    CHECK(fixed.start_a == 1.0);
    CHECK(fixed.a_to_c == 1.0);
    GrammarControls equal;
    equal.chain_structure = 1.0;
    const ChainCounts flat = _chain_counts(_events(profile, 22, 20000, equal));
    CHECK(flat.start_a == Catch::Approx(0.5).margin(0.03));
    CHECK(flat.a_to_c == Catch::Approx(0.5).margin(0.03));
    GrammarControls sharper;
    sharper.chain_structure = 0.25;   // weights cubed: 27 : 1
    CHECK(_chain_counts(_events(profile, 22, 20000, sharper)).start_a == Catch::Approx(27.0 / 28.0).margin(0.02));
}

TEST_CASE("every repetition builds a new chain; transitions with chains stay in range", "[grammar][chain]") {
    Profile profile = _chain_profile();
    const auto events = _events(profile, 23, 3000);
    std::vector<std::size_t> lengths;
    for (std::size_t index = 1; index < events.size(); ++index) {
        if (events[index].position == 0) lengths.push_back(events[index - 1].position + 1);
    }
    CHECK(std::adjacent_find(lengths.begin(), lengths.end(), std::not_equal_to<>()) != lengths.end());
    // Chain and fixed phrases alternate with a transition at every change.
    profile.themes = {{"K", 3, 1, 3}, {"A", 0, 1, 2}, {"B", 1, 1, 2}};
    profile.song.order = {0, 1, 0, 2};
    profile.song.transition_probability = 1.0;
    std::size_t transitions = 0;
    for (const UnitEvent& event : _events(profile, 24, 5000)) {
        CHECK(event.unit_index < profile.units.size());
        if (event.repetition == TRANSITION_REPETITION) ++transitions;
    }
    CHECK(transitions > 100);
}
