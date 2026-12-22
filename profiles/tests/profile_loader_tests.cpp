// Profile loader: valid example loads with defaults merged and references resolved;
// broken examples are rejected with source, field path and expected range in the message.
#include <whale_profiles/profile_loader.hpp>

#include <whale_engine/bubble_burst.hpp>
#include <whale_engine/song_grammar.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::ContainsSubstring;

std::string _read(const std::string& name) {
    std::ifstream file(std::filesystem::path(WHALE_PROFILE_TEST_DATA) / name);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

std::string _error_of(const std::string& name) {
    const auto result = whale_profiles::load_profile(_read(name), name);
    CHECK_FALSE(result.profile.has_value());
    return result.error;
}

// Peak of a unit rendered to its end at 48 kHz; NaN if any sample is not finite.
double _render_peak(const whale_engine::Unit& unit, double transpose_octaves) {
    whale_engine::VoiceRenderer voice;
    voice.prepare(48000.0, 7);
    voice.start(unit, transpose_octaves);
    std::vector<float> block(512);
    double peak = 0.0;
    for (int guard = 0; voice.is_active() && guard < 48000 * 90 / 512; ++guard) {
        voice.render(block.data(), 512);
        for (const float sample : block) {
            if (!std::isfinite(sample)) return std::nan("");
            peak = std::max(peak, static_cast<double>(std::abs(sample)));
        }
    }
    return voice.is_active() ? std::nan("") : peak;
}

// Peak of a bubble unit (G7) rendered to the end of its last ring at 48 kHz.
double _bubble_peak(const whale_engine::Unit& unit) {
    whale_engine::BubbleBurst burst;
    burst.prepare(48000.0, 7);
    burst.start(unit.bubbles, unit.contour.duration_s, true);
    std::vector<float> block(512);
    double peak = 0.0;
    const int blocks = static_cast<int>((unit.contour.duration_s + 0.5) * 48000.0 / 512.0);
    for (int index = 0; index < blocks; ++index) {
        std::fill(block.begin(), block.end(), 0.0F);
        burst.render(block.data(), 512);
        for (const float sample : block) peak = std::max(peak, static_cast<double>(std::abs(sample)));
    }
    return peak;
}

}  // namespace

TEST_CASE("valid profile loads with defaults merged and ids resolved", "[profiles]") {
    const auto result = whale_profiles::load_profile(_read("valid.json"), "valid.json");
    INFO(result.error);
    REQUIRE(result.profile.has_value());
    const auto& profile = *result.profile;
    CHECK(profile.id == "test");
    CHECK(profile.species.audible_octaves == 1.0);
    REQUIRE(profile.units.size() == 2);
    CHECK(profile.units[0].unit.spectrum.micro_fm_cents == 6.0);   // species default
    CHECK(profile.units[0].unit.envelope.attack_s == 0.05);        // species default
    CHECK(profile.units[1].unit.envelope.attack_s == 0.2);         // unit overrides default
    CHECK(profile.units[0].variation.pitch_semitones == 2.0);
    CHECK(profile.units[1].variation.duration_percent == 10.0);    // struct default
    REQUIRE(profile.phrases.size() == 1);
    CHECK(profile.phrases[0].units == std::vector<std::size_t>{0, 1, 0});
    CHECK(profile.themes[0].repeat_high == 4);
    CHECK(profile.song.order == std::vector<std::size_t>{0});
    CHECK(profile.environment.noise_color == whale_engine::NoiseColor::pink);
    CHECK(std::string(profile.unit(1).name) == "fall");
    CHECK(profile.find_unit("rise") == 0);
    CHECK(profile.find_unit("none") == 2);
}

TEST_CASE("out-of-range value names path, field and range", "[profiles]") {
    const auto error = _error_of("bad_range.json");
    CHECK_THAT(error, ContainsSubstring("bad_range.json: units[1] (fall).contour.baseHz: expected 5 to 20000, got 2"));
}

TEST_CASE("texture variation fields are read, default to 0 and are range checked", "[profiles][texture]") {
    const auto loaded = whale_profiles::load_profile(_read("valid.json"), "valid.json");
    REQUIRE(loaded.profile.has_value());
    const auto& set = loaded.profile->units[0].variation;
    CHECK(set.harmonic_tilt_db == 3.0);
    CHECK(set.noise_percent == 40.0);
    CHECK(set.vibrato_percent == 50.0);
    CHECK(set.glide_percent == 25.0);
    CHECK(set.turning_point == 0.1);
    CHECK(set.pulse_rate_percent == 20.0);
    CHECK(set.pulse_depth == 0.2);
    CHECK(set.attack_percent == 60.0);
    CHECK(set.release_percent == 70.0);
    CHECK(set.pitch_jitter_percent == 80.0);
    const auto& unset = loaded.profile->units[1].variation;   // no variation group at all
    CHECK(unset.harmonic_tilt_db == 0.0);
    CHECK(unset.turning_point == 0.0);
    CHECK(unset.release_percent == 0.0);
    CHECK(unset.pitch_jitter_percent == 0.0);

    struct Broken {
        const char* name;
        const char* good;
        const char* bad;
        const char* expected;
    };
    const Broken cases[] = {
        {"harmonicTiltDb", "\"harmonicTiltDb\": 3", "\"harmonicTiltDb\": 13", "expected 0 to 12, got 13"},
        {"noisePercent", "\"noisePercent\": 40", "\"noisePercent\": 101", "expected 0 to 100, got 101"},
        {"vibratoPercent", "\"vibratoPercent\": 50", "\"vibratoPercent\": -1", "expected 0 to 100, got -1"},
        {"glidePercent", "\"glidePercent\": 25", "\"glidePercent\": 150", "expected 0 to 100, got 150"},
        {"turningPoint", "\"turningPoint\": 0.1", "\"turningPoint\": 0.5", "expected 0 to 0.3, got 0.5"},
        {"pulseRatePercent", "\"pulseRatePercent\": 20", "\"pulseRatePercent\": 301", "expected 0 to 300, got 301"},
        {"pulseDepth", "\"pulseDepth\": 0.2", "\"pulseDepth\": 1.5", "expected 0 to 1, got 1.5"},
        {"attackPercent", "\"attackPercent\": 60", "\"attackPercent\": 160", "expected 0 to 100, got 160"},
        {"releasePercent", "\"releasePercent\": 70", "\"releasePercent\": 170", "expected 0 to 100, got 170"},
        {"pitchJitterPercent", "\"pitchJitterPercent\": 80", "\"pitchJitterPercent\": 680", "expected 0 to 600, got 680"},
    };
    for (const Broken& broken : cases) {
        auto text = _read("valid.json");
        const auto at = text.find(broken.good);
        REQUIRE(at != std::string::npos);
        text.replace(at, std::string(broken.good).size(), broken.bad);
        const auto error = whale_profiles::load_profile(text, "x").error;
        INFO(broken.name);
        CHECK_THAT(error, ContainsSubstring(std::string("units[0] (rise).variation.") + broken.name));
        CHECK_THAT(error, ContainsSubstring(broken.expected));
    }
}

TEST_CASE("unknown reference names the id", "[profiles]") {
    CHECK_THAT(_error_of("unknown_unit.json"), ContainsSubstring("phrases[0].units: unknown id \"squeak\""));
}

TEST_CASE("wrong schema version is rejected", "[profiles]") {
    CHECK_THAT(_error_of("wrong_version.json"), ContainsSubstring("schemaVersion: expected 1"));
}

TEST_CASE("contour points must span 0 to 1", "[profiles]") {
    CHECK_THAT(_error_of("bad_points.json"), ContainsSubstring("units[0] (rise).contour.points"));
}

TEST_CASE("broken JSON and wrongly typed fields are rejected", "[profiles]") {
    CHECK_THAT(whale_profiles::load_profile("{oops", "x").error, ContainsSubstring("not a JSON object"));
    auto text = _read("valid.json");
    text.replace(text.find("\"baseHz\": 200"), 13, "\"baseHz\": \"a\"");
    CHECK_THAT(whale_profiles::load_profile(text, "x").error,
               ContainsSubstring("units[0] (rise): contour.baseHz: expected a number"));
}

TEST_CASE("every embedded profile loads", "[profiles]") {
    for (const auto id : whale_profiles::embedded_profile_ids()) {
        const auto result = whale_profiles::load_embedded_profile(id);
        INFO(result.error);
        CHECK(result.profile.has_value());
    }
    CHECK_THAT(whale_profiles::load_embedded_profile("nope").error, ContainsSubstring("no embedded profile"));
}

TEST_CASE("shipped profiles: humpback has 10-30 units, every unit renders on its own", "[profiles]") {
    const auto id = GENERATE(as<std::string>{}, "humpback", "blue", "sfx_vast", "dolphin", "sperm", "orca", "beluga", "pilot", "narwhal", "beaked",
                             "bowhead", "minke", "fin", "right", "gray", "brydes", "seal_water", "seal_air",
                             "helium", "crystal", "metal", "star",
                             "sfx_abyss", "sfx_drift", "sfx_nightmare");
    const auto result = whale_profiles::load_embedded_profile(id);
    INFO(result.error);
    REQUIRE(result.profile.has_value());
    const auto& profile = *result.profile;
    if (id == "fin" || id == "brydes") {
        CHECK(profile.units.size() >= 5);
        CHECK(profile.species.audible_octaves >= 2.0);   // N12, N12b: calls below 100 Hz, raised like the blue whale
    } else if (id == "bowhead" || id == "minke" || id == "right" || id == "gray") {
        CHECK(profile.units.size() >= 9);
        CHECK(profile.species.audible_octaves == 0.0);   // N10, N11, N12b: calls are audible as they are
    } else if (id == "seal_water" || id == "seal_air") {
        CHECK(profile.units.size() >= 15);
        CHECK(profile.species.audible_octaves == 0.0);   // N13b, N13c: calls are audible as they are
    } else if (id == "beaked") {
        CHECK(profile.units.size() >= 4);
        CHECK(profile.species.audible_octaves == 0.0);   // N8b: clicks are already audible
    } else if (id == "orca" || id == "beluga" || id == "pilot" || id == "narwhal") {
        CHECK(profile.units.size() >= 6);
        CHECK(profile.species.audible_octaves == 0.0);   // N8: calls and clicks are already audible
    } else if (id == "sperm") {
        CHECK(profile.units.size() >= 6);
        CHECK(profile.species.audible_octaves == 0.0);   // N7: clicks are already audible
    } else if (id == "dolphin") {
        CHECK(profile.units.size() >= 10);
        CHECK(profile.species.audible_octaves == 0.0);   // N6: whistles and clicks are already audible
    } else if (id == "humpback") {
        CHECK(profile.units.size() >= 10);
        CHECK(profile.units.size() <= 30);
        CHECK(profile.themes.size() >= 3);
    } else if (id != "blue" && id != "sfx_vast") {
        CHECK(profile.units.size() >= 5);   // N21-N24b: fantasy and SFX whales
    } else {
        CHECK(profile.find_unit("call_a") < profile.units.size());
        CHECK(profile.find_unit("call_b") < profile.units.size());
        // Realistic blue whales pause long; sfx_vast is shortened on purpose for SFX use.
        CHECK(profile.song.pause_s.low >= (id == "blue" ? 10.0 : 5.0));
    }
    for (std::size_t index = 0; index < profile.units.size(); ++index) {
        INFO(profile.units[index].id);
        const auto unit = profile.unit(index);
        const double peak = unit.bubbles.is_active ? _bubble_peak(unit) : _render_peak(unit, profile.species.audible_octaves);
        CHECK(peak > 0.01);
        // A dense burst (G7) sums overlapping rings; distance attenuates it before the output, as the calls.
        CHECK(peak < (unit.bubbles.is_active ? 4.0 : 1.0));
    }
}

TEST_CASE("excitation group: defaults, values, normalisation and range errors", "[profiles][excitation]") {
    const auto plain = whale_profiles::load_profile(_read("valid.json"), "valid.json");
    REQUIRE(plain.profile.has_value());
    CHECK(plain.profile->units[0].unit.excitation.amount == 0.0);
    CHECK(plain.profile->units[0].unit.excitation.mixing == whale_engine::MixingMode::sum);
    CHECK(plain.profile->units[0].excitation_variation.weight_spread == 0.0);

    const auto with_group = [](const std::string& group) {
        auto text = _read("valid.json");
        const std::string anchor = "{ \"id\": \"rise\",";
        const auto at = text.find(anchor);
        REQUIRE(at != std::string::npos);
        text.insert(at + anchor.size(), " \"excitation\": " + group + ",");
        return text;
    };
    const auto loaded = whale_profiles::load_profile(
        with_group(R"({"amount": 0.8, "weightsFit": [0.8, 0.4, 0.4], "weightsEqual": [1, 1, 1], "blend": [0.2, 0.6],
                       "weightSpread": 0.1, "mixing": "commonPhase"})"), "x");
    REQUIRE(loaded.profile.has_value());
    const auto& unit = loaded.profile->units[0];
    CHECK(unit.unit.excitation.amount == 0.8);
    CHECK(unit.unit.excitation.mixing == whale_engine::MixingMode::common_phase);
    CHECK(unit.excitation_variation.weights_fit[0] == 0.5);   // normalised to sum 1
    CHECK(unit.excitation_variation.weights_equal[2] == 1.0 / 3.0);
    CHECK(unit.excitation_variation.blend.low == 0.2);
    CHECK(unit.excitation_variation.weight_spread == 0.1);

    struct Broken {
        const char* group;
        const char* expected;
    };
    const Broken cases[] = {
        {R"({"amount": 1.5})", "units[0] (rise).excitation.amount: expected 0 to 1, got 1.5"},
        {R"({"weightsFit": [0, 0, 0]})", "units[0] (rise).excitation.weightsFit: expected a sum above 0"},
        {R"({"weightsEqual": [0.2, 2, 0.1]})", "units[0] (rise).excitation.weightsEqual[1]: expected 0 to 1, got 2"},
        {R"({"blend": [0.8, 0.2]})", "units[0] (rise).excitation.blend: expected [low, high] with low <= high"},
        {R"({"blend": [0, 1.5]})", "units[0] (rise).excitation.blend: expected 0 to 1, got 1.5"},
        {R"({"weightSpread": 0.7})", "units[0] (rise).excitation.weightSpread: expected 0 to 0.5, got 0.7"},
        {R"({"mixing": "both"})", "excitation.mixing: unknown name"},
    };
    for (const Broken& broken : cases) {
        INFO(broken.group);
        CHECK_THAT(whale_profiles::load_profile(with_group(broken.group), "x").error, ContainsSubstring(broken.expected));
    }
}

TEST_CASE("asymmetric variation fields are read, optional and range checked", "[profiles][texture]") {
    const auto with_variation = [](const std::string& extra) {
        auto text = _read("valid.json");
        const std::string anchor = "\"variation\": { \"durationPercent\": 12,";
        const auto at = text.find(anchor);
        REQUIRE(at != std::string::npos);
        text.insert(at + anchor.size(), " " + extra + ",");
        return whale_profiles::load_profile(text, "x");
    };
    const auto loaded = with_variation("\"pitchSemitonesUp\": 1.5, \"harmonicTiltDbUp\": 2");
    REQUIRE(loaded.profile.has_value());
    CHECK(loaded.profile->units[0].variation.pitch_semitones_up == 1.5);
    CHECK(loaded.profile->units[0].variation.harmonic_tilt_up_db == 2.0);
    CHECK(loaded.profile->units[1].variation.pitch_semitones_up < 0.0);   // absent: symmetric
    CHECK_THAT(with_variation("\"pitchSemitonesUp\": 13").error,
               ContainsSubstring("units[0] (rise).variation.pitchSemitonesUp: expected 0 to 12, got 13"));
    CHECK_THAT(with_variation("\"harmonicTiltDbUp\": -1").error, ContainsSubstring("variation.harmonicTiltDbUp: expected 0 to 12, got -1"));
}

TEST_CASE("shipped profiles use the source mixture as decided for T3", "[profiles][excitation]") {
    for (const char* id : {"humpback", "blue", "sfx_vast"}) {
        const auto loaded = whale_profiles::load_embedded_profile(id);
        REQUIRE(loaded.profile.has_value());
        for (const auto& unit : loaded.profile->units) {
            INFO(id << " " << unit.id);
            if (unit.unit.bubbles.is_active) continue;   // G7: a bubble burst has no call source
            // G6b: sfx_vast's rumbles are humpback units (pulsed, with noise) and keep its mixture.
            const bool is_blue = std::string(id) != "humpback" && !unit.id.starts_with("rumble");   // blue and its SFX form
            CHECK(unit.unit.excitation.amount == 1.0);
            CHECK(unit.unit.excitation.mixing == (is_blue ? whale_engine::MixingMode::common_phase : whale_engine::MixingMode::sum));
            const bool is_tonal = is_blue || unit.id.starts_with("moan") || unit.id.starts_with("whoop");
            if (is_tonal) CHECK(unit.unit.noise.level == 0.0);
        }
    }
}

TEST_CASE("pause fields (G2): optional, read and range checked", "[profiles][pause]") {
    const std::string valid = _read("valid.json");
    const auto plain = whale_profiles::load_profile(valid, "valid.json");
    REQUIRE(plain.profile.has_value());
    CHECK_FALSE(plain.profile->phrases[0].gap_log.is_given());
    CHECK(plain.profile->phrases[0].repeat_gap_factor == 1.0);
    CHECK_FALSE(plain.profile->song.pause_log.is_given());

    std::string text = valid;
    const std::string gaps = "\"gapsS\": [0.3, 0.6]";
    const std::string pause = "\"pauseS\": [1, 3]";
    text.replace(text.find(gaps), gaps.size(), gaps + ", \"gapLog\": {\"medianS\": 4, \"sigma\": 0.85}, \"repeatGapFactor\": 1.5");
    text.replace(text.find(pause), pause.size(), pause + ", \"pauseLog\": {\"medianS\": 25, \"sigma\": 1.1}");
    const auto read = whale_profiles::load_profile(text, "pause.json");
    INFO(read.error);
    REQUIRE(read.profile.has_value());
    CHECK(read.profile->phrases[0].gap_log.median_s == 4.0);
    CHECK(read.profile->phrases[0].gap_log.sigma == 0.85);
    CHECK(read.profile->phrases[0].repeat_gap_factor == 1.5);
    CHECK(read.profile->song.pause_log.median_s == 25.0);
    CHECK(read.profile->song.pause_log.sigma == 1.1);

    struct Broken {
        const char* bad;
        const char* message;
    };
    const Broken broken = GENERATE(Broken{"\"gapLog\": {\"medianS\": 0, \"sigma\": 1}", "phrases[0].gapLog: expected medianS above 0"},
                                   Broken{"\"gapLog\": {\"medianS\": 4, \"sigma\": 5}", "phrases[0].gapLog.sigma: expected 0 to 3"},
                                   Broken{"\"gapLog\": {\"medianS\": 4}", "phrases[0].gapLog: expected numbers medianS and sigma"},
                                   Broken{"\"repeatGapFactor\": -1", "phrases[0].repeatGapFactor: expected 0 to 200"});
    std::string bad = valid;
    bad.replace(bad.find(gaps), gaps.size(), gaps + ", " + broken.bad);
    const auto result = whale_profiles::load_profile(bad, "bad.json");
    CHECK_FALSE(result.profile.has_value());
    CHECK_THAT(result.error, ContainsSubstring(broken.message));
}
TEST_CASE("unit choices (G3): read, first alternative in units, errors named", "[profiles][choice]") {
    const std::string valid = _read("valid.json");
    const std::string units = "\"units\": [\"rise\", \"fall\", \"rise\"]";
    std::string text = valid;
    text.replace(text.find(units), units.size(),
                 "\"units\": [\"rise\", {\"choose\": [{\"unit\": \"fall\", \"weight\": 2}, {\"unit\": \"rise\"}]}, \"rise\"]");
    const auto read = whale_profiles::load_profile(text, "choice.json");
    INFO(read.error);
    REQUIRE(read.profile.has_value());
    const auto& phrase = read.profile->phrases[0];
    CHECK(phrase.units == std::vector<std::size_t>{0, 1, 0});
    REQUIRE(phrase.choices.size() == 3);
    CHECK(phrase.choices[0].empty());
    REQUIRE(phrase.choices[1].size() == 2);
    CHECK(phrase.choices[1][0].weight == 2.0);
    CHECK(phrase.choices[1][1].unit == 0);
    CHECK(phrase.choices[1][1].weight == 1.0);
    CHECK(whale_profiles::load_profile(valid, "valid.json").profile->phrases[0].choices.empty());

    struct Broken {
        const char* entry;
        const char* message;
    };
    const Broken broken = GENERATE(Broken{"{\"choose\": []}", "phrases[0].units[1]: expected a unit id or"},
                                   Broken{"{\"choose\": [{\"unit\": \"none\"}]}", "unknown id \"none\""},
                                   Broken{"{\"choose\": [{\"unit\": \"fall\", \"weight\": 0}]}", "expected weight above 0"},
                                   Broken{"{\"choose\": [\"fall\"]}", "expected choose entries"});
    std::string bad = valid;
    bad.replace(bad.find(units), units.size(), std::string("\"units\": [\"rise\", ") + broken.entry + "]");
    const auto result = whale_profiles::load_profile(bad, "bad.json");
    CHECK_FALSE(result.profile.has_value());
    CHECK_THAT(result.error, ContainsSubstring(broken.message));
}
TEST_CASE("transition probability (G4): optional, read and range checked", "[profiles][transition]") {
    const std::string valid = _read("valid.json");
    CHECK(whale_profiles::load_profile(valid, "valid.json").profile->song.transition_probability == 0.0);
    const std::string pause = "\"pauseS\": [1, 3]";
    std::string text = valid;
    text.replace(text.find(pause), pause.size(), pause + ", \"transitionProbability\": 0.25");
    CHECK(whale_profiles::load_profile(text, "t.json").profile->song.transition_probability == 0.25);
    text = valid;
    text.replace(text.find(pause), pause.size(), pause + ", \"transitionProbability\": 1.5");
    CHECK_THAT(whale_profiles::load_profile(text, "t.json").error, ContainsSubstring("song.transitionProbability: expected 0 to 1"));
}
TEST_CASE("legato (N9b): optional, read and range checked", "[profiles][legato]") {
    const std::string valid = _read("valid.json");
    const auto plain = whale_profiles::load_profile(valid, "valid.json").profile->song.legato;
    CHECK(plain.share == 0.0);
    const std::string pause = "\"pauseS\": [1, 3]";
    std::string text = valid;
    text.replace(text.find(pause), pause.size(), pause + ", \"legato\": { \"share\": 0.4, \"dipDb\": -6 }");
    const auto legato = whale_profiles::load_profile(text, "t.json").profile->song.legato;
    CHECK(legato.share == 0.4);
    CHECK(legato.dip_db == -6.0);
    text = valid;
    text.replace(text.find(pause), pause.size(), pause + ", \"legato\": { \"share\": 0.4, \"dipDb\": 3 }");
    CHECK_THAT(whale_profiles::load_profile(text, "t.json").error, ContainsSubstring("song.legato.dipDb: expected -60 to 0"));
    text = valid;
    text.replace(text.find(pause), pause.size(), pause + ", \"legato\": { \"share\": 2 }");
    CHECK_THAT(whale_profiles::load_profile(text, "t.json").error, ContainsSubstring("song.legato.share: expected 0 to 1"));
}
TEST_CASE("legato of one phrase (N13c): optional, read and range checked", "[profiles][legato]") {
    const std::string valid = _read("valid.json");
    CHECK_FALSE(whale_profiles::load_profile(valid, "valid.json").profile->phrases[0].legato.has_value());
    const std::string gaps = "\"gapsS\":";
    std::string text = valid;
    text.replace(text.find(gaps), gaps.size(), "\"legato\": { \"share\": 1, \"dipDb\": -2 }, " + gaps);
    const auto loaded = whale_profiles::load_profile(text, "t.json");
    REQUIRE(loaded.profile.has_value());
    REQUIRE(loaded.profile->phrases[0].legato.has_value());
    CHECK(loaded.profile->phrases[0].legato->share == 1.0);
    CHECK(loaded.profile->phrases[0].legato->dip_db == -2.0);
    text = valid;
    text.replace(text.find(gaps), gaps.size(), "\"legato\": { \"share\": 2 }, " + gaps);
    CHECK_THAT(whale_profiles::load_profile(text, "t.json").error, ContainsSubstring("legato.share: expected 0 to 1"));
}
TEST_CASE("shipped songs use the low units and blue patterns as decided (G6)", "[profiles][grammar]") {
    const std::vector<std::string> low = {"grunt", "grunt_low", "rumble", "rumble_low"};
    struct Expected {
        const char* id;
        std::vector<std::string> sung;      // low units that must appear
        std::vector<std::string> silent;    // low units that must not
    };
    for (const Expected& expected : {Expected{"humpback", low, {}}, Expected{"blue", {}, low},
                                     Expected{"sfx_vast", {"rumble", "rumble_low"}, {"grunt", "grunt_low"}}}) {
        INFO(expected.id);
        const auto loaded = whale_profiles::load_embedded_profile(expected.id);
        REQUIRE(loaded.profile.has_value());
        whale_engine::SongGrammar grammar;
        grammar.start(*loaded.profile, 3);
        std::vector<std::string> names;
        std::vector<std::size_t> phrase_lengths;
        std::size_t length = 0;
        for (int index = 0; index < 20000; ++index) {
            const auto event = grammar.next();
            names.emplace_back(loaded.profile->units[event.unit_index].id);
            // A bubble burst (G7) is a one-unit phrase too; it does not count as B alone.
            if (event.position == 0 && index > 0 && names[names.size() - 2] != "bubbles") phrase_lengths.push_back(length);
            length = event.position + 1;
        }
        const auto has = [&](const std::string& name) { return std::find(names.begin(), names.end(), name) != names.end(); };
        for (const auto& name : expected.sung) CHECK(has(name));
        for (const auto& name : expected.silent) CHECK_FALSE(has(name));
        CHECK(has("bubbles"));   // G7: every whale blows bubbles
        if (std::string(expected.id) != "humpback") {   // blue and its SFX form
            // G6c: besides A B the series also comes as B alone and as A B B.
            CHECK(std::find(phrase_lengths.begin(), phrase_lengths.end(), 1) != phrase_lengths.end());
            CHECK(std::find(phrase_lengths.begin(), phrase_lengths.end(), 3) != phrase_lengths.end());
        }
    }
}
TEST_CASE("shipped songs sing the N5d catalogue calls", "[profiles][grammar]") {
    struct Expected {
        const char* id;
        std::vector<std::string> units;
    };
    for (const Expected& expected : {Expected{"blue", {"d_call", "d_call_steep", "d_call_hook", "call_a_pulsed", "step_low", "step_high",
                                                       "atlantic_hold", "atlantic_fall", "pacific_step", "pygmy_1", "pygmy_2",
                                                       "pygmy_3", "pygmy_4", "pygmy_5"}},
                                     // N12c: every humpback call
                                     Expected{"humpback", {"whoop_up", "whoop_arch", "whoop_high", "whoop_short", "whoop_down",
                                                           "moan_down", "moan_long", "moan_up", "moan_chord", "moan_high",
                                                           "growl", "cry", "groan", "creak", "creak_slow", "squeak",
                                                           "squeak_rise", "squeal", "high_call", "eeee", "feed_cry",
                                                           "feed_grunt", "bark", "whup"}},
                                     // N6: every dolphin unit, bottlenose and common dolphin alike
                                     Expected{"dolphin", {"signature", "whistle_fall", "whistle_fall_short", "whistle_u",
                                                          "whistle_arch", "echolocation", "buzz", "click_accel",
                                                          "squeal", "bray", "bray_sweep"}},
                                     // N7: codas of every dialect, foraging clicks and clangs
                                     Expected{"sperm", {"coda_4r", "coda_5r", "coda_1p1p3", "coda_2p3", "usual_clicks",
                                                        "approach", "creak", "clang", "coda_wave"}},
                                     // N8: every unit of the orca, beluga and pilot-whale group
                                     Expected{"orca", {"call_dip", "call_end_rise", "call_arch", "call_jump", "call_two_voice",
                                                       "whistle", "echolocation", "zap", "comb_call"}},
                                     Expected{"beluga", {"held_tone", "whistle_down", "whistle_arc", "chirp", "squawk", "clicks"}},
                                     Expected{"pilot", {"pilot_arch", "pilot_down", "false_killer_wave", "false_killer_rise",
                                                        "low_pulses", "risso_creak", "snuffle", "knocks", "click_train"}},
                                     // N8b: narwhal and the beaked-whale group
                                     Expected{"narwhal", {"pulsed_signal", "quack", "pulsed_signal_low", "whistle_down", "whistle_hook",
                                                          "whistle_long", "whistle_slide", "rise_call", "low_pulses", "click_train"}},
                                     Expected{"beaked", {"search_clicks", "search_clicks_slow", "buzz", "short_buzz"}},
                                     // N10-N12b: every call of the baleen-whale profiles
                                     Expected{"bowhead", {"high_wave", "high_wave_short", "hook_fall", "hook_rise", "rough_wave",
                                                          "crackle_fall", "rough_arch", "harsh_duo", "double_buzz", "bright_fall",
                                                          "held_low", "dip_chord", "step_chord", "slide_chord", "trill",
                                                          "trill_arch", "fall_bulge", "low_steps", "sweep_up", "choir",
                                                          "moan"}},
                                     Expected{"minke", {"boing_knock", "boing", "boing_east", "laser_burst", "laser_tail",
                                                        "thumps_fast", "thumps_slow", "pulse_arch", "downsweep"}},
                                     Expected{"fin", {"pulse_20", "pulse_backbeat", "pulse_high", "chorus_pulse", "call_40",
                                                      "sei_down", "sei_down_fast", "sei_down_low", "sei_up", "sei_growl"}},
                                     Expected{"right", {"up_call", "up_call_rough", "tonal_low", "scream", "high_arch",
                                                        "down_call", "after_rumble", "pulsed_call", "long_comb", "gunshot_lead",
                                                        "gunshot"}},
                                     Expected{"gray", {"pong_pong", "purr", "purr_end", "knock_high", "knock_mid",
                                                       "knock_low", "growl_moan", "pulse_fall_high", "pulse_fall_low", "rising_bops",
                                                       "low_burst"}},
                                     Expected{"brydes", {"short_call", "hook_call", "rise_call", "pulsed_moan", "twang_moan"}},
                                     // N13b, N13c: six seal species merged into one under water and one in air
                                     Expected{"seal_water", {"weddell_whistle_high", "weddell_cascade_high", "weddell_cascade_mid",
                                                             "weddell_cascade_low", "weddell_slide_long", "weddell_trill_long",
                                                             "weddell_trill_tail", "leopard_high_first", "leopard_high_second",
                                                             "leopard_mid_trill", "leopard_rising_trill", "leopard_low_first",
                                                             "leopard_low_second", "ross_siren_high", "ross_siren_turn",
                                                             "ross_siren_mid", "bearded_trill_start", "bearded_trill_wave",
                                                             "bearded_trill_slow", "bearded_trill_tail", "bearded_ascent",
                                                             "bearded_moan", "walrus_knocks", "walrus_knocks_uneven", "walrus_bell"}},
                                     Expected{"seal_air", {"walrus_grunts", "walrus_ou_high", "walrus_ou_low", "walrus_ou_rise",
                                                           "arctic_whoop", "arctic_whoop_hook", "arctic_arch", "arctic_pulse_call",
                                                           "arctic_rough_call", "arctic_rough_fall", "arctic_rattle_bark",
                                                           "arctic_yelp_arch", "arctic_long_moan", "arctic_rise_yip",
                                                           "arctic_pup_call"}}}) {
        INFO(expected.id);
        const auto loaded = whale_profiles::load_embedded_profile(expected.id);
        REQUIRE(loaded.profile.has_value());
        whale_engine::SongGrammar grammar;
        grammar.start(*loaded.profile, 3);
        std::vector<std::string> names;
        for (int index = 0; index < 20000; ++index) names.emplace_back(loaded.profile->units[grammar.next().unit_index].id);
        for (const auto& name : expected.units) {
            INFO(name);
            CHECK(std::find(names.begin(), names.end(), name) != names.end());
        }
    }
}
TEST_CASE("bubble units (G7): read, range checked, used in phrases", "[profiles][bubbles]") {
    const std::string valid = _read("valid.json");
    const std::string last = "\"envelope\": { \"attackS\": 0.2 } }";
    const std::string units = "\"units\": [\"rise\", \"fall\", \"rise\"]";
    const auto with_bubbles = [&](const std::string& group) {
        std::string text = valid;
        text.replace(text.find(last), last.size(), last + ", { \"id\": \"bubbles\", \"bubbles\": " + group +
                                                        ", \"variation\": { \"durationPercent\": 30 } }");
        text.replace(text.find(units), units.size(), "\"units\": [\"rise\", \"bubbles\", \"rise\"]");
        return whale_profiles::load_profile(text, "bubbles.json");
    };
    const auto read = with_bubbles("{\"durationS\": 4, \"ratePerS\": 15, \"radiusMm\": [1.5, 5], \"peakRadiusMm\": 40, \"levelDb\": -18}");
    INFO(read.error);
    REQUIRE(read.profile.has_value());
    const auto& unit = read.profile->units[2];
    CHECK(unit.unit.bubbles.is_active);
    CHECK(unit.unit.contour.duration_s == 4.0);
    CHECK(unit.unit.bubbles.rate_per_s == 15.0);
    CHECK(unit.unit.bubbles.radius_low_mm == 1.5);
    CHECK(unit.unit.bubbles.radius_high_mm == 5.0);
    CHECK(unit.unit.bubbles.radius_peak_mm == 40.0);
    CHECK(unit.unit.bubbles.level_db == -18.0);
    CHECK(unit.variation.duration_percent == 30.0);
    CHECK(read.profile->phrases[0].units[1] == 2);
    CHECK_FALSE(read.profile->units[0].unit.bubbles.is_active);

    struct Broken {
        const char* group;
        const char* message;
    };
    const Broken broken = GENERATE(Broken{"{\"ratePerS\": 0}", "units[2] (bubbles).bubbles.ratePerS: expected 0.1 to 100"},
                                   Broken{"{\"radiusMm\": [6, 2]}", "bubbles.radiusMm: expected [low, high] with low <= high"},
                                   Broken{"{\"radiusMm\": [0.1, 2]}", "bubbles.radiusMm: expected 0.5 to 100"},
                                   Broken{"{\"radiusMm\": [2, 8], \"peakRadiusMm\": 5}", "bubbles.peakRadiusMm: expected 8 to 100"},
                                   Broken{"{\"durationS\": 100}", "bubbles.durationS: expected 0.05 to 60"},
                                   Broken{"[1]", "bubbles: expected an object"});
    const auto result = with_bubbles(broken.group);
    CHECK_FALSE(result.profile.has_value());
    CHECK_THAT(result.error, ContainsSubstring(broken.message));
}

TEST_CASE("chain phrases (G9): read, start alternatives in units, errors named", "[profiles][chain]") {
    const std::string valid = _read("valid.json");
    const std::string units = "\"units\": [\"rise\", \"fall\", \"rise\"]";
    const auto with_chain = [&](const std::string& chain) {
        std::string text = valid;
        text.replace(text.find(units), units.size(), "\"chain\": " + chain);
        return whale_profiles::load_profile(text, "chain.json");
    };
    const auto read = with_chain(R"({"start": [{"unit": "rise", "weight": 3}, {"unit": "fall"}],
        "next": {"rise": [{"unit": "fall", "weight": 2}]}, "end": {"first": 0.1, "rise": 0.3}})");
    INFO(read.error);
    REQUIRE(read.profile.has_value());
    const auto& phrase = read.profile->phrases[0];
    REQUIRE(phrase.chain.is_given());
    CHECK(phrase.units == std::vector<std::size_t>{0, 1});
    CHECK(phrase.chain.start[0].weight == 3.0);
    CHECK(phrase.chain.start[1].weight == 1.0);
    REQUIRE(phrase.chain.next.size() == 2);
    REQUIRE(phrase.chain.next[0].size() == 1);
    CHECK(phrase.chain.next[0][0].unit == 1);
    CHECK(phrase.chain.next[1].empty());
    CHECK(phrase.chain.end.first == 0.1);
    CHECK(phrase.chain.end.rise == 0.3);
    const auto plain = with_chain(R"({"start": [{"unit": "rise"}]})");
    REQUIRE(plain.profile.has_value());
    CHECK(plain.profile->phrases[0].chain.end.first == 0.05);
    CHECK(plain.profile->phrases[0].chain.end.rise == 0.1);
    CHECK_FALSE(whale_profiles::load_profile(valid, "valid.json").profile->phrases[0].chain.is_given());
    const auto humpback = whale_profiles::load_embedded_profile("humpback");
    REQUIRE(humpback.profile.has_value());
    CHECK(std::any_of(humpback.profile->phrases.begin(), humpback.profile->phrases.end(),
                      [](const whale_engine::Phrase& entry) { return entry.chain.is_given(); }));

    struct Broken {
        const char* chain;
        const char* message;
    };
    const Broken broken = GENERATE(Broken{R"({"start": []})", "phrases[0].chain.start: expected a non-empty list"},
                                   Broken{R"({"start": [{"unit": "none"}]})", "unknown id \"none\""},
                                   Broken{R"({"start": [{"unit": "rise"}], "next": {"none": [{"unit": "rise"}]}})", "chain.next.none: unknown id"},
                                   Broken{R"({"start": [{"unit": "rise"}], "next": {"rise": []}})", "chain.next.rise: expected a non-empty list"},
                                   Broken{R"({"start": [{"unit": "rise", "weight": -1}]})", "expected weight above 0"},
                                   Broken{R"({"start": [{"unit": "rise"}], "end": {"first": 2}})", "chain.end.first: expected 0 to 1"});
    const auto result = with_chain(broken.chain);
    CHECK_FALSE(result.profile.has_value());
    CHECK_THAT(result.error, ContainsSubstring(broken.message));
}

TEST_CASE("click group: read, inactive by default and range checked", "[profiles][clicks]") {
    const auto plain = whale_profiles::load_profile(_read("valid.json"), "valid.json");
    REQUIRE(plain.profile.has_value());
    CHECK_FALSE(plain.profile->units[0].unit.clicks.is_active);
    const auto with_group = [](const std::string& group) {
        auto text = _read("valid.json");
        const std::string anchor = "{ \"id\": \"rise\",";
        const auto at = text.find(anchor);
        REQUIRE(at != std::string::npos);
        text.insert(at + anchor.size(), " \"clicks\": " + group + ",");
        return whale_profiles::load_profile(text, "x");
    };
    const auto loaded = with_group(R"({"rateHz": 2, "codaS": [0.2, 0.2, 0.4], "pulses": 4, "pulseIntervalS": 0.004})");
    INFO(loaded.error);
    REQUIRE(loaded.profile.has_value());
    const auto& clicks = loaded.profile->units[0].unit.clicks;
    CHECK(clicks.is_active);
    CHECK(clicks.coda_count == 3);
    CHECK(clicks.pulse_count == 4);
    struct Broken {
        const char* group;
        const char* expected;
    };
    const Broken cases[] = {
        {R"({"rateHz": 2000})", "units[0] (rise).clicks.rateHz: expected 0.1 to 1000, got 2000"},
        {R"({"rateEndHz": 0})", "units[0] (rise).clicks.rateEndHz: expected 0.1 to 1000, got 0"},
        {R"({"codaS": [0.1, 0]})", "units[0] (rise).clicks.codaS[1]: expected 0.001 to 10, got 0"},
        {R"({"lengthS": 0.01})", "units[0] (rise).clicks.lengthS: expected 1e-04 to 0.005, got 0.01"},
        {R"({"pulses": 7})", "units[0] (rise).clicks.pulses: expected 1 to 6, got 7"},
        {R"({"toneLevel": 2})", "units[0] (rise).clicks.toneLevel: expected 0 to 1, got 2"},
        // N7c body
        {R"({"bodyHz": 5})", "units[0] (rise).clicks.bodyHz: expected 20 to 2000, got 5"},
        {R"({"bodyHz": 200, "bodyDecayS": 0.1})", "units[0] (rise).clicks.bodyDecayS: expected 0.001 to 0.03, got 0.1"},
        {R"({"bodyHz": 200, "bodyLevelDb": 30})", "units[0] (rise).clicks.bodyLevelDb: expected -40 to 20, got 30"},
        {R"({"centreSpread": 3})", "units[0] (rise).clicks.centreSpread: expected 0 to 2, got 3"},
        {R"({"levelSpreadDb": 50})", "units[0] (rise).clicks.levelSpreadDb: expected 0 to 40, got 50"},
        // N12a bang
        {R"({"bang": {"decayS": 1}})", "units[0] (rise).clicks.bang.decayS: expected 0.001 to 0.2, got 1"},
        {R"({"bang": {"decayS": 0.01, "centreHz": 10}})", "units[0] (rise).clicks.bang.centreHz: expected 50 to 8000, got 10"},
        {R"({"bang": {"decayS": 0.01, "tailDelayS": 2}})", "units[0] (rise).clicks.bang.tailDelayS: expected 0 to 1, got 2"},
    };
    for (const Broken& broken : cases) {
        INFO(broken.group);
        CHECK_THAT(with_group(broken.group).error, ContainsSubstring(broken.expected));
    }
}

TEST_CASE("N12c: pulsed noise fields are range checked", "[profiles][noise]") {
    const std::string valid = _read("valid.json");
    const std::string envelope = "\"envelope\": { \"attackS\": 0.2 }";   // of the unit "fall"
    struct Case {
        const char* field;
        const char* expected;
    };
    for (const Case& wrong : {Case{"\"pulseDepth\": 1.5", "noise.pulseDepth: expected 0 to 1"},
                              Case{"\"pulseShape\": 9", "noise.pulseShape: expected 0 to 8"},
                              Case{"\"pulseSpreadDb\": 30", "noise.pulseSpreadDb: expected 0 to 24"},
                              Case{"\"levelDb\": [[0, 20]]", "noise.levelDb[0]: expected -90 to 12"},
                              Case{"\"bandOctaves\": [[0, 6]]", "noise.bandOctaves[0]: expected -5 to 5"}}) {
        INFO(wrong.field);
        std::string text = valid;
        text.replace(text.find(envelope), envelope.size(), envelope + ", \"noise\": { " + wrong.field + " }");
        CHECK_THAT(whale_profiles::load_profile(text, "t.json").error, ContainsSubstring(wrong.expected));
    }
}

TEST_CASE("N4: contour repeat is optional and range checked", "[profiles][whistle]") {
    const auto with_repeat = [](const std::string& value) {
        auto text = _read("valid.json");
        const std::string anchor = "\"durationS\": 1.0,";
        const auto at = text.find(anchor);
        REQUIRE(at != std::string::npos);
        text.insert(at + anchor.size(), " \"repeat\": " + value + ",");
        return whale_profiles::load_profile(text, "x");
    };
    const auto loaded = with_repeat("3");
    INFO(loaded.error);
    REQUIRE(loaded.profile.has_value());
    CHECK(loaded.profile->units[0].unit.contour.repeat_count == 3);
    CHECK_THAT(with_repeat("65").error, ContainsSubstring("units[0] (rise).contour.repeat: expected 1 to 64, got 65"));
    // N13a drift fields
    const auto drift = with_repeat(R"(20, "repeatStepSemitones": -1.5, "repeatTempo": 1.04, "repeatGap": 0.4)");
    INFO(drift.error);
    REQUIRE(drift.profile.has_value());
    CHECK(drift.profile->units[0].unit.contour.repeat_step_semitones == -1.5);
    CHECK(drift.profile->units[0].unit.contour.repeat_tempo == 1.04);
    CHECK(drift.profile->units[0].unit.contour.repeat_gap == 0.4);
    CHECK_THAT(with_repeat(R"(3, "repeatTempo": 2)").error, ContainsSubstring("contour.repeatTempo: expected 0.75 to 1.33, got 2"));
    CHECK_THAT(with_repeat(R"(3, "repeatGap": 1)").error, ContainsSubstring("contour.repeatGap: expected 0 to 0.9, got 1"));
    CHECK_THAT(with_repeat(R"(3, "repeatStepSemitones": 13)").error, ContainsSubstring("contour.repeatStepSemitones: expected -12 to 12, got 13"));
}

TEST_CASE("N5: second-pitch group read, inactive by default and range checked", "[profiles][second]") {
    const auto plain = whale_profiles::load_profile(_read("valid.json"), "valid.json");
    REQUIRE(plain.profile.has_value());
    CHECK_FALSE(plain.profile->units[0].unit.second.is_active);
    const auto with_group = [](const std::string& group) {
        auto text = _read("valid.json");
        const std::string anchor = "{ \"id\": \"rise\",";
        const auto at = text.find(anchor);
        REQUIRE(at != std::string::npos);
        text.insert(at + anchor.size(), " \"second\": " + group + ",");
        return whale_profiles::load_profile(text, "x");
    };
    const auto loaded = with_group(R"({"contour": {"baseHz": 290, "points": [[0, 0, "linear"], [1, -3, "linear"]]}, "levelDb": -4})");
    INFO(loaded.error);
    REQUIRE(loaded.profile.has_value());
    const auto& second = loaded.profile->units[0].unit.second;
    CHECK(second.is_active);
    CHECK(second.contour.base_hz == 290.0);
    CHECK(second.level_db == -4.0);
    CHECK_THAT(with_group(R"({"contour": {"baseHz": 0.001}})").error,
               ContainsSubstring("units[0] (rise).second.contour.baseHz: expected"));
    CHECK_THAT(with_group(R"({"spectrum": {"partials": 99}})").error,
               ContainsSubstring("units[0] (rise).second.spectrum.partials: expected 1 to 32, got 99"));
    // N7b: own pulse and clicks, range checked under the second group's path.
    const auto pulsed = with_group(R"({"pulse": {"rateHz": 11, "depth": 0.7}, "clicks": {"rateFromPitch": true, "centreHz": 2000}})");
    INFO(pulsed.error);
    REQUIRE(pulsed.profile.has_value());
    CHECK(pulsed.profile->units[0].unit.second.pulse.rate_hz == 11.0);
    CHECK(pulsed.profile->units[0].unit.second.clicks.is_rate_from_pitch);
    CHECK_THAT(with_group(R"({"pulse": {"depth": 2}})").error,
               ContainsSubstring("units[0] (rise).second.pulse.depth: expected 0 to 1, got 2"));
    CHECK_THAT(with_group(R"({"clicks": {"centreHz": 50}})").error,
               ContainsSubstring("units[0] (rise).second.clicks.centreHz: expected"));
    // N12d: course and excitation of the second voice.
    CHECK_THAT(with_group(R"({"excitationAmount": 2})").error, ContainsSubstring("second.excitationAmount: expected 0 to 1, got 2"));
    CHECK_THAT(with_group(R"({"spectrum": {"course": {"levelDb": [[0.5, 0], [0.2, 0]]}}})").error,
               ContainsSubstring("second.spectrum.course.levelDb[1]: times must rise"));
    CHECK_THAT(with_group(R"({"spectrum": {"course": {"overtonesDb": [[0, 40]]}}})").error,
               ContainsSubstring("second.spectrum.course.overtonesDb[0]: expected -90 to 12, got 40"));
    CHECK_THAT(with_group(R"({"spectrum": {"course": {"flickerDb": 40}}})").error,
               ContainsSubstring("second.spectrum.course.flickerDb: expected 0 to 15, got 40"));
}

TEST_CASE("the medium is optional, water by default, and checked", "[profiles]") {
    const auto with_medium = [](const std::string& field) {
        auto text = _read("valid.json");
        const std::string anchor = "\"environment\": {";
        const auto at = text.find(anchor);
        REQUIRE(at != std::string::npos);
        text.insert(at + anchor.size(), field);
        return whale_profiles::load_profile(text, "x");
    };
    REQUIRE(with_medium("").profile.has_value());
    CHECK(with_medium("").profile->environment.medium == whale_engine::Medium::water);
    CHECK(with_medium("\"medium\": \"air\",").profile->environment.medium == whale_engine::Medium::air);
    CHECK(with_medium("\"medium\": \"water\",").profile->environment.medium == whale_engine::Medium::water);
    CHECK_THAT(with_medium("\"medium\": \"helium\",").error, ContainsSubstring("environment.medium: expected water or air"));
    CHECK(with_medium("").profile->environment.air_echo == 0.0);
    CHECK(whale_profiles::load_embedded_profile("seal_air").profile->environment.medium == whale_engine::Medium::air);
    CHECK(whale_profiles::load_embedded_profile("seal_water").profile->environment.medium == whale_engine::Medium::water);
    CHECK(with_medium("").profile->environment.air_reverb == 1.0);
    const auto wide = with_medium("\"medium\": \"air\", \"airEcho\": 0.5, \"airReverb\": 2,");
    REQUIRE(wide.profile.has_value());
    CHECK(wide.profile->environment.air_echo == 0.5);
    CHECK(wide.profile->environment.air_reverb == 2.0);
    CHECK_THAT(with_medium("\"airEcho\": 2,").error, ContainsSubstring("environment.airEcho: expected 0 to 1, got 2"));
    CHECK_THAT(with_medium("\"airReverb\": 5,").error, ContainsSubstring("environment.airReverb: expected 0 to 4, got 5"));
    CHECK_THAT(with_medium("\"medium\": 1,").error, ContainsSubstring("environment.medium: expected water or air"));
}

TEST_CASE("helium fields are optional and range checked", "[profiles]") {
    const auto with = [](const std::string& anchor, const std::string& field) {
        auto text = _read("valid.json");
        const auto at = text.find(anchor);
        REQUIRE(at != std::string::npos);
        text.insert(at + anchor.size(), field);
        return whale_profiles::load_profile(text, "x");
    };
    const std::string environment = "\"environment\": {";
    const std::string species = "\"species\": {";
    const auto plain = with(environment, "");
    REQUIRE(plain.profile.has_value());
    CHECK(plain.profile->environment.fill == 0.0);
    CHECK(plain.profile->environment.altitude_m == 0.0);
    CHECK(plain.profile->environment.wind_db == -120.0);   // N18
    CHECK(plain.profile->environment.grains.mix == 0.0);   // N19
    CHECK(plain.profile->environment.sway_width == 0.0);   // N21
    CHECK(with(environment, "\"swayWidth\": 0.4,").profile->environment.sway_width == 0.4);
    CHECK_THAT(with(environment, "\"swayPeriodS\": 0,").error, ContainsSubstring("environment.swayPeriodS: expected 2 to 300"));
    CHECK(plain.profile->species.is_formant_following);
    const auto filled = with(environment, "\"fill\": 0.6, \"altitudeM\": 4000, \"windDb\": -40, \"windGust\": 0.8,");
    INFO(filled.error);
    REQUIRE(filled.profile.has_value());
    CHECK(filled.profile->environment.fill == 0.6);
    CHECK(filled.profile->environment.altitude_m == 4000.0);
    CHECK(filled.profile->environment.wind_db == -40.0);
    CHECK(filled.profile->environment.wind_gust == 0.8);
    CHECK_FALSE(with(species, "\"formantFollowsTranspose\": false,").profile->species.is_formant_following);
    CHECK_THAT(with(species, "\"formantFollowsTranspose\": 1,").error, ContainsSubstring("species.formantFollowsTranspose: expected true or false"));
    CHECK_THAT(with(environment, "\"fill\": 3,").error, ContainsSubstring("environment.fill: expected 0 to 2, got 3"));
    CHECK_THAT(with(environment, "\"altitudeM\": 20000,").error, ContainsSubstring("environment.altitudeM: expected 0 to 11000"));
    CHECK_THAT(with(environment, "\"windDb\": 6,").error, ContainsSubstring("environment.windDb: expected -120 to 0"));
    const auto grains = with(environment, "\"grains\": {\"mix\": 0.5, \"lengthS\": 1.2, \"delayS\": 2, \"shiftShare\": 0.25},");
    INFO(grains.error);
    REQUIRE(grains.profile.has_value());
    CHECK(grains.profile->environment.grains.mix == 0.5);
    CHECK(grains.profile->environment.grains.length_s == 1.2);
    CHECK(grains.profile->environment.grains.delay_s == 2.0);
    CHECK(grains.profile->environment.grains.shift_share == 0.25);
    CHECK_THAT(with(environment, "\"grains\": {\"feedback\": 1},").error, ContainsSubstring("environment.grains.feedback: expected 0 to 0.95"));
    CHECK_THAT(with(environment, "\"grains\": 1,").error, ContainsSubstring("environment.grains: expected an object"));
    CHECK_THAT(with(environment, "\"windGust\": 3,").error, ContainsSubstring("environment.windGust: expected 0 to 1"));
}

TEST_CASE("N16: the body group is optional and range checked", "[profiles][modal_body]") {
    const std::string valid = _read("valid.json");
    CHECK_FALSE(whale_profiles::load_profile(valid, "t.json").profile->units[0].unit.body.is_active);
    const std::string envelope = "\"envelope\": { \"attackS\": 0.2 }";   // of the unit "fall"
    struct Case {
        const char* group;
        const char* expected;
    };
    for (const Case& wrong : {Case{R"({"baseHz": 5})", "body.baseHz: expected 20 to 8000"},
                              Case{R"({"dryLevel": 2})", "body.dryLevel: expected 0 to 1"},
                              Case{R"({"bendSemitones": 30})", "body.bendSemitones: expected -24 to 24"},
                              Case{R"({"modes": [[1, 1, 0], [2, 40, 0]]})", "body.modes[1] decayS: expected 0.01 to 30"}}) {
        INFO(wrong.group);
        std::string text = valid;
        text.replace(text.find(envelope), envelope.size(), envelope + ", \"body\": " + wrong.group);
        CHECK_THAT(whale_profiles::load_profile(text, "t.json").error, ContainsSubstring(wrong.expected));
    }
}

TEST_CASE("N17: the creak group is optional and range checked", "[profiles][balloon_creak]") {
    const std::string valid = _read("valid.json");
    CHECK_FALSE(whale_profiles::load_profile(valid, "t.json").profile->units[0].unit.creak.is_active);
    const std::string envelope = "\"envelope\": { \"attackS\": 0.2 }";   // of the unit "fall"
    struct Case {
        const char* group;
        const char* expected;
    };
    for (const Case& wrong : {Case{R"({"rateHz": 0})", "creak.rateHz: expected 0.5 to 200"},
                              Case{R"({"irregularity": 2})", "creak.irregularity: expected 0 to 1"},
                              Case{R"({"skinHz": 5})", "creak.skinHz: expected 30 to 4000"},
                              Case{R"({"drive": 2})", "creak.drive: expected 0 to 1"},
                              Case{R"({"highPassHz": -1})", "creak.highPassHz: expected 0 to 8000"}}) {
        INFO(wrong.group);
        std::string text = valid;
        text.replace(text.find(envelope), envelope.size(), envelope + ", \"creak\": " + wrong.group);
        CHECK_THAT(whale_profiles::load_profile(text, "t.json").error, ContainsSubstring(wrong.expected));
    }
}

TEST_CASE("N21-N24b: fantasy and SFX whales use their building blocks and sing every unit", "[profiles][fantasy]") {
    const auto id = GENERATE(as<std::string>{}, "helium", "crystal", "metal", "star", "sfx_abyss", "sfx_drift", "sfx_nightmare");
    const auto result = whale_profiles::load_embedded_profile(id);
    INFO(result.error);
    REQUIRE(result.profile.has_value());
    const auto& profile = *result.profile;
    std::set<std::size_t> sung;
    whale_engine::SongGrammar grammar;
    grammar.start(profile, 1);
    for (int event = 0; event < 3000; ++event) sung.insert(grammar.next().unit_index);
    CHECK(sung.size() == profile.units.size());
    const auto count = [&](auto has) { return std::ranges::count_if(profile.units, [&](const auto& unit) { return has(unit.unit); }); };
    const auto& environment = profile.environment;
    if (id == "helium") {
        CHECK(environment.medium == whale_engine::Medium::air);
        CHECK(environment.fill > 0.0);
        CHECK(environment.wind_db > -120.0);
        CHECK(environment.sway_width > 0.0);
        CHECK(count([](const whale_engine::Unit& unit) { return unit.creak.is_active; }) == std::ssize(profile.units));   // N21f: the balloon creaks along with every call
        // N27: every call has a copy in which the hull lets off pressure
        CHECK(2 * count([](const whale_engine::Unit& unit) { return unit.noise.level > 0.0; }) == std::ssize(profile.units));
    }
    if (id == "star") {
        CHECK(environment.medium == whale_engine::Medium::air);   // round 3: the star whale lives in the air
        CHECK(environment.wind_db > -120.0);
    }
    if (id == "crystal" || id == "metal") CHECK(count([](const whale_engine::Unit& unit) { return unit.body.is_active; }) == std::ssize(profile.units));
    if (id == "star") CHECK(environment.grains.mix > 0.0);
    if (id == "metal") {   // N23d: creaks and knocks only inside the hull calls
        CHECK(count([](const whale_engine::Unit& unit) { return unit.excitation.amount > 0.0; }) == std::ssize(profile.units));
        CHECK(count([](const whale_engine::Unit& unit) { return unit.creak.is_active; }) > 0);
        CHECK(count([](const whale_engine::Unit& unit) { return unit.clicks.is_active; }) > 0);
    }
}
