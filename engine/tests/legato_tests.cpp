// N9b joins between calls: without a gap the voice glides from the old pitch to the new one and
// dips once; with a gap the old call bends towards the new start and the new one comes in from
// there; larger intervals take longer; block-size independent; the grammar joins only calls inside
// a phrase, at the profile's share, and leaves every other draw alone.
#include "test_signals.hpp"

#include <whale_engine/song_grammar.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

using namespace whale_engine;

namespace {

// One steady sine partial without noise, pulsing, formants or drift.
Unit _plain(double base_hz) {
    Unit unit;
    unit.contour.base_hz = base_hz;
    unit.contour.duration_s = 1.0;
    unit.contour.points[0] = {0.0, 0.0, CurveShape::linear};
    unit.contour.points[1] = {1.0, 0.0, CurveShape::linear};
    unit.contour.point_count = 2;
    unit.contour.jitter_fraction = 0.0;
    unit.spectrum.partial_count = 1;
    unit.spectrum.detune_cents = 0.0;
    unit.spectrum.drift_depth = 0.0;
    unit.pulse.depth = 0.0;
    unit.formants.amount = 0.0;
    unit.envelope.attack_s = 0.02;
    unit.envelope.release_s = 0.1;
    unit.envelope.pitch_coupling_db_per_octave = 0.0;
    return unit;
}

constexpr double DIP_DB = -12.0;

void _render(VoiceRenderer& voice, std::vector<float>& output, std::size_t from, std::size_t to, int block) {
    for (std::size_t done = from; done < to; done += static_cast<std::size_t>(block)) {
        const auto count = std::min(static_cast<std::size_t>(block), to - done);
        voice.render(output.data() + done, static_cast<int>(count));
    }
}

// 300 Hz for 1 s joined without a gap to `next_hz` for 1 s, rendered in blocks of `block`.
std::vector<float> _joined(int block, double next_hz = 450.0) {
    VoiceRenderer voice;
    voice.prepare(test::SAMPLE_RATE, 3);
    voice.start(_plain(300.0), 0.0);
    voice.connect(_plain(next_hz), 0.0, 1.0, DIP_DB, 0.0);
    std::vector<float> output(static_cast<std::size_t>(2.3 * test::SAMPLE_RATE));
    _render(voice, output, 0, output.size(), block);
    return output;
}

std::span<const float> _window(const std::vector<float>& output, double start_s, double length_s) {
    return {output.data() + static_cast<std::size_t>(start_s * test::SAMPLE_RATE),
            static_cast<std::size_t>(length_s * test::SAMPLE_RATE)};
}

Profile _profile(double share) {
    Profile profile;
    profile.id = "legato";
    profile.species.pitch_range_hz = {20.0, 5000.0};
    for (const char* id : {"a", "b", "c"}) {
        ProfileUnit unit;
        unit.id = id;
        unit.unit.contour.base_hz = 200.0;
        unit.variation = {10.0, 1.5, 8.0, 1.0};
        profile.units.push_back(unit);
    }
    profile.phrases = {{"p0", {0, 1, 2}, {0.2, 0.4}}, {"p1", {2, 1}, {0.3, 0.6}}};
    profile.themes = {{"A", 0, 1, 3}, {"B", 1, 1, 2}};
    profile.song.order = {0, 1};
    profile.song.legato.share = share;
    return profile;
}

std::vector<UnitEvent> _events(const Profile& profile, int count) {
    SongGrammar grammar;
    grammar.start(profile, 21);
    std::vector<UnitEvent> events;
    for (int index = 0; index < count; ++index) events.push_back(grammar.next());
    return events;
}

}  // namespace

TEST_CASE("N9b: a join glides from the old pitch to the new one without a gap", "[legato]") {
    const auto output = _joined(512);
    CHECK(test::strongest_frequency(_window(output, 0.4, 0.2), 200.0, 600.0, 0.5) == Catch::Approx(300.0).epsilon(0.005));
    CHECK(test::strongest_frequency(_window(output, 1.4, 0.2), 200.0, 600.0, 0.5) == Catch::Approx(450.0).epsilon(0.005));
    const double middle = test::strongest_frequency(_window(output, 0.99, 0.02), 200.0, 600.0, 1.0);
    CHECK(middle > 320.0);
    CHECK(middle < 430.0);
    // Never silent across the join: every 5 ms stays above the dip (-12 dB) less a margin.
    const double steady = test::rms(_window(output, 0.5, 0.2));
    double lowest = steady;
    for (double start = 0.85; start < 1.2; start += 0.005) lowest = std::min(lowest, test::rms(_window(output, start, 0.005)));
    CHECK(20.0 * std::log10(lowest / steady) > DIP_DB - 2.0);
    CHECK(20.0 * std::log10(lowest / steady) < DIP_DB + 3.0);
    // Back at full level after the join, and the second unit ends with its own release.
    CHECK(test::rms(_window(output, 1.5, 0.2)) == Catch::Approx(steady).epsilon(0.05));
    CHECK(test::rms(_window(output, 2.2, 0.05)) < 1e-4);   // 2.3 s * 48 kHz rounds down: stay off the last sample
}

TEST_CASE("N9b: with a gap the old call bends towards the new start and the new one comes in from there", "[legato]") {
    VoiceRenderer voice;
    voice.prepare(test::SAMPLE_RATE, 3);
    voice.start(_plain(300.0), 0.0);
    voice.connect(_plain(450.0), 0.0, 1.0, DIP_DB, 0.3);
    CHECK_FALSE(voice.is_connect_pending());
    std::vector<float> output(static_cast<std::size_t>(2.6 * test::SAMPLE_RATE));
    const auto restart = static_cast<std::size_t>(1.3 * test::SAMPLE_RATE);
    _render(voice, output, 0, restart, 512);
    CHECK_FALSE(voice.is_active());   // released and silent in the gap
    voice.start_joined(_plain(450.0), 0.0);
    _render(voice, output, restart, output.size(), 512);
    CHECK(test::strongest_frequency(_window(output, 0.5, 0.2), 200.0, 600.0, 0.5) == Catch::Approx(300.0).epsilon(0.005));
    const double bent = test::strongest_frequency(_window(output, 0.99, 0.02), 200.0, 600.0, 1.0);
    CHECK(bent > 330.0);
    CHECK(bent < 400.0);
    CHECK(test::rms(_window(output, 1.25, 0.05)) < 1e-4);
    const double entry = test::strongest_frequency(_window(output, 1.3, 0.02), 200.0, 600.0, 1.0);
    CHECK(entry > 330.0);
    CHECK(entry < 420.0);
    CHECK(test::strongest_frequency(_window(output, 1.8, 0.2), 200.0, 600.0, 0.5) == Catch::Approx(450.0).epsilon(0.005));
}

TEST_CASE("N9b: a larger interval takes longer", "[legato]") {
    // 7 st: 0.145 s, half of it before the end; 19 st: capped at 0.3 s, 0.15 s before the end.
    const auto small = _joined(512, 450.0);
    const auto large = _joined(512, 900.0);
    const auto early = [](const std::vector<float>& output) {
        return test::strongest_frequency(_window(output, 0.885, 0.02), 200.0, 1000.0, 1.0);
    };
    CHECK(early(small) == Catch::Approx(300.0).epsilon(0.01));
    CHECK(early(large) > 310.0);
}

TEST_CASE("N9b: a join is identical at any block size", "[legato]") {
    // Compared by value: after the release a voice that stops mid-tick writes +0 where a longer
    // chunk writes x * 0 = -0 (signed zero, older than N9b, inaudible).
    const auto reference = _joined(512);
    for (const int block : {1, 32, 1013}) CHECK(_joined(block) == reference);
}

TEST_CASE("N9b: connect on a silent voice acts as start", "[legato]") {
    VoiceRenderer joined;
    VoiceRenderer started;
    joined.prepare(test::SAMPLE_RATE, 3);
    started.prepare(test::SAMPLE_RATE, 3);
    joined.connect(_plain(300.0), 0.0, 1.0, DIP_DB, 0.0);
    started.start(_plain(300.0), 0.0);
    std::vector<float> left(48000);
    std::vector<float> right(48000);
    joined.render(left.data(), 48000);
    started.render(right.data(), 48000);
    CHECK(left == right);
}

TEST_CASE("N9b: the grammar joins calls inside a phrase at the share, other draws unchanged", "[legato][grammar]") {
    const auto never = _events(_profile(0.0), 400);
    const auto always = _events(_profile(1.0), 400);
    const auto half = _events(_profile(0.5), 400);
    int joins = 0;
    int candidates = 0;
    for (std::size_t index = 0; index < never.size(); ++index) {
        CHECK(never[index].join_scale == 0.0);
        CHECK(always[index].unit_index == never[index].unit_index);
        CHECK(always[index].gap_before_s == never[index].gap_before_s);
        const bool is_inside = index > 0 && never[index].position > 0;
        CHECK((always[index].join_scale > 0.0) == is_inside);
        if (is_inside) {
            CHECK(always[index].join_scale >= 0.7);
            CHECK(always[index].join_scale <= 1.4);
            CHECK(always[index].dip_db == -12.0);
            ++candidates;
            if (half[index].join_scale > 0.0) ++joins;
        }
    }
    CHECK(static_cast<double>(joins) / candidates == Catch::Approx(0.5).margin(0.08));
}

TEST_CASE("N13c: a phrase's own legato replaces the song's", "[legato][grammar]") {
    auto joined = _profile(0.0);
    for (auto& phrase : joined.phrases) phrase.legato = whale_engine::LegatoSettings{1.0, -2.0};
    auto separate = _profile(1.0);
    for (auto& phrase : separate.phrases) phrase.legato = whale_engine::LegatoSettings{};
    for (const auto& event : _events(joined, 200)) {
        CHECK((event.join_scale > 0.0) == (event.position > 0));
        if (event.position > 0) CHECK(event.dip_db == -2.0);
    }
    for (const auto& event : _events(separate, 200)) CHECK(event.join_scale == 0.0);
}
