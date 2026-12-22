// Unit JSON: every test unit survives write -> read unchanged; broken fields are named.
#include <whale_engine/test_units.hpp>
#include <whale_profiles/unit_json.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace whale_profiles;

TEST_CASE("Every test unit round-trips through JSON exactly") {
    for (const whale_engine::Unit& unit : whale_engine::test_units()) {
        CAPTURE(std::string(unit.name));
        const std::string written = unit_to_json(unit, 1.5);
        UnitJsonResult result = unit_from_json(written);
        REQUIRE(result.parsed);
        CHECK(result.parsed->name == std::string(unit.name));  // Catch2 here cannot print string_view
        CHECK(result.parsed->audible_octaves == 1.5);
        result.parsed->unit.name = result.parsed->name;
        // Writing the parsed unit again gives the same text: no field lost, no rounding.
        CHECK(unit_to_json(result.parsed->unit, 1.5) == written);
        CHECK(result.parsed->unit.spectrum.harmonic_level_count == unit.spectrum.harmonic_level_count);
        CHECK(result.parsed->unit.contour.base_hz == unit.contour.base_hz);
    }
}

TEST_CASE("Missing fields keep the engine defaults") {
    const UnitJsonResult result = unit_from_json(R"({"id": "tiny", "contour": {"baseHz": 123.5}})");
    REQUIRE(result.parsed);
    CHECK(result.parsed->unit.contour.base_hz == 123.5);
    CHECK(result.parsed->unit.contour.duration_s == whale_engine::ContourSettings{}.duration_s);
    CHECK(result.parsed->unit.spectrum.harmonic_level_count == 0);
}

TEST_CASE("Broken unit JSON is rejected with the field path") {
    struct Case {
        const char* text;
        const char* error;
    };
    const Case cases[] = {
        {"[1, 2]", "not a JSON object"},
        {R"({"spectrum": {"drift": "much"}})", "spectrum.drift: expected a number"},
        {R"({"noise": {"color": "purple"}})", "noise.color: unknown name"},
        {R"({"contour": {"points": [[0, 0, "linear"]]}})", "contour.points: expected 2 to MAX_BREAKPOINTS points"},
        {R"({"contour": {"points": [[0, 0, "linear"], [1, 2, "wiggly"]]}})", "contour.shape: unknown name"},
        {R"({"formants": {"startHz": [100, 200], "endHz": [100]}})", "formants.endHz: needs as many entries as startHz"},
        {R"({"spectrum": "bright"})", "spectrum: expected an object"},
    };
    for (const Case& entry : cases) {
        CAPTURE(std::string(entry.text));
        const UnitJsonResult result = unit_from_json(entry.text);
        CHECK_FALSE(result.parsed);
        CHECK(result.error == entry.error);
    }
}

TEST_CASE("Excitation group round-trips and defaults are not written") {
    whale_engine::Unit unit = *whale_engine::find_test_unit("grunt");
    CHECK(unit_to_json(unit, 0.0).find("excitation") == std::string::npos);
    unit.excitation.amount = 0.65;
    unit.excitation.weights = {0.4, 0.5, 0.1};
    unit.excitation.mixing = whale_engine::MixingMode::common_phase;
    const std::string written = unit_to_json(unit, 0.0);
    UnitJsonResult result = unit_from_json(written);
    REQUIRE(result.parsed);
    CHECK(result.parsed->unit.excitation.amount == 0.65);
    CHECK(result.parsed->unit.excitation.weights == unit.excitation.weights);
    CHECK(result.parsed->unit.excitation.mixing == whale_engine::MixingMode::common_phase);
    result.parsed->unit.name = unit.name;
    CHECK(unit_to_json(result.parsed->unit, 0.0) == written);
}

TEST_CASE("Broken excitation fields are rejected with the field path") {
    const char* cases[][2] = {
        {R"({"excitation": {"mixing": "both"}})", "excitation.mixing: unknown name"},
        {R"({"excitation": {"weightsFit": [1, 2]}})", "excitation.weightsFit: expected 3 numbers"},
        {R"({"excitation": {"blend": [0.1]}})", "excitation.blend: expected [low, high]"},
        {R"({"excitation": {"amount": "much"}})", "excitation.amount: expected a number"},
    };
    for (const auto& entry : cases) {
        CAPTURE(std::string(entry[0]));
        const UnitJsonResult result = unit_from_json(entry[0]);
        CHECK_FALSE(result.parsed);
        CHECK(result.error == entry[1]);
    }
}

TEST_CASE("Click group round-trips and an inactive one is not written", "[clicks]") {
    whale_engine::Unit unit = *whale_engine::find_test_unit("grunt");
    CHECK(unit_to_json(unit, 0.0).find("clicks") == std::string::npos);
    unit.clicks.is_active = true;
    unit.clicks.rate_hz = 3.0;
    unit.clicks.rate_end_hz = 300.0;
    unit.clicks.jitter = 0.1;
    unit.clicks.coda_count = 2;
    unit.clicks.coda_intervals_s[0] = 0.2;
    unit.clicks.coda_intervals_s[1] = 0.4;
    unit.clicks.is_coda_repeated = false;
    unit.clicks.centre_hz = 12000.0;
    unit.clicks.length_s = 0.0002;
    unit.clicks.pulse_count = 3;
    unit.clicks.pulse_interval_s = 0.005;
    unit.clicks.pulse_decay = 0.4;
    unit.clicks.level_db = -9.0;
    unit.clicks.tone_level = 0.25;
    unit.clicks.is_rate_from_pitch = true;
    CHECK(unit_to_json(unit, 0.0).find("pread") == std::string::npos);   // N12g: no spread, not written
    CHECK(unit_to_json(unit, 0.0).find("bandOrder") == std::string::npos);
    unit.clicks.centre_spread = 0.5;
    unit.clicks.level_spread_db = 12.0;
    unit.noise.band_order = 2;
    for (const char* key : {"pulseDepth", "pulseShape", "pulseSpreadDb", "bandOctaves"}) {   // N12c: steady noise, not written
        CHECK(unit_to_json(unit, 0.0).find(key) == std::string::npos);
    }
    unit.noise.pulse_depth = 0.95;
    unit.noise.pulse_shape = 5.0;
    unit.noise.pulse_spread_db = 10.0;
    unit.noise.level_course.points[0] = {0.0, -40.0};
    unit.noise.level_course.count = 1;
    unit.noise.band_octaves.points[0] = {0.25, -0.5};
    unit.noise.band_octaves.count = 1;
    CHECK(unit_to_json(unit, 0.0).find("bodyHz") == std::string::npos);   // N7c: no body, not written
    unit.clicks.body_hz = 190.0;
    unit.clicks.body_decay_s = 0.014;
    unit.clicks.body_level_db = 8.0;
    CHECK(unit_to_json(unit, 0.0).find("bang") == std::string::npos);   // N12a: no bang, not written
    unit.clicks.bang = {0.011, -3.0, 650.0, -14.0, 0.17, 0.25};
    const std::string written = unit_to_json(unit, 0.0);
    UnitJsonResult result = unit_from_json(written);
    REQUIRE(result.parsed);
    const auto& clicks = result.parsed->unit.clicks;
    CHECK(clicks.centre_spread == 0.5);
    CHECK(clicks.level_spread_db == 12.0);
    CHECK(result.parsed->unit.noise.band_order == 2);
    const auto& noise = result.parsed->unit.noise;
    CHECK(noise.pulse_depth == 0.95);
    CHECK(noise.pulse_shape == 5.0);
    CHECK(noise.pulse_spread_db == 10.0);
    REQUIRE(noise.level_course.count == 1);
    CHECK(noise.level_course.points[0].db == -40.0);
    REQUIRE(noise.band_octaves.count == 1);
    CHECK(noise.band_octaves.points[0].time == 0.25);
    CHECK(noise.band_octaves.points[0].db == -0.5);
    CHECK(clicks.body_hz == 190.0);
    CHECK(clicks.body_decay_s == 0.014);
    CHECK(clicks.body_level_db == 8.0);
    CHECK(clicks.bang.decay_s == 0.011);
    CHECK(clicks.bang.tail_decay_s == 0.25);
    CHECK(clicks.is_active);
    CHECK(clicks.coda_count == 2);
    CHECK(clicks.coda_intervals_s[1] == 0.4);
    CHECK_FALSE(clicks.is_coda_repeated);
    CHECK(clicks.pulse_count == 3);
    CHECK(clicks.tone_level == 0.25);
    CHECK(clicks.is_rate_from_pitch);
    result.parsed->unit.name = unit.name;
    CHECK(unit_to_json(result.parsed->unit, 0.0) == written);
}

TEST_CASE("Broken click fields are rejected with the field path", "[clicks]") {
    const char* cases[][2] = {
        {R"({"clicks": {"rateHz": "fast"}})", "clicks.rateHz: expected a number"},
        {R"({"clicks": {"codaS": [0.1, "x"]}})", "clicks.codaS: expected a list of numbers"},
        {R"({"clicks": {"codaRepeat": 1}})", "clicks.codaRepeat: expected true or false"},
        {R"({"clicks": 3})", "clicks: expected an object"},
    };
    for (const auto& entry : cases) {
        CAPTURE(std::string(entry[0]));
        const UnitJsonResult result = unit_from_json(entry[0]);
        CHECK_FALSE(result.parsed);
        CHECK(result.error == entry[1]);
    }
}

TEST_CASE("N4: 16 points, overshoot and repeat round-trip; one loop is not written", "[whistle]") {
    whale_engine::Unit unit = *whale_engine::find_test_unit("grunt");
    CHECK(unit_to_json(unit, 0.0).find("\"repeat\"") == std::string::npos);
    unit.contour.point_count = whale_engine::MAX_BREAKPOINTS;
    for (std::size_t index = 0; index < whale_engine::MAX_BREAKPOINTS; ++index) {
        unit.contour.points[index] = {static_cast<double>(index) / 15.0, static_cast<double>(index % 5),
                                      whale_engine::CurveShape::overshoot};
    }
    unit.contour.repeat_count = 4;
    CHECK(unit_to_json(unit, 0.0).find("repeatStep") == std::string::npos);   // N13a: no drift, not written
    unit.contour.repeat_step_semitones = -1.25;
    unit.contour.repeat_tempo = 1.05;
    unit.contour.repeat_gap = 0.3;
    const std::string written = unit_to_json(unit, 0.0);
    UnitJsonResult result = unit_from_json(written);
    REQUIRE(result.parsed);
    CHECK(result.parsed->unit.contour.point_count == 16);
    CHECK(result.parsed->unit.contour.repeat_count == 4);
    CHECK(result.parsed->unit.contour.repeat_step_semitones == -1.25);
    CHECK(result.parsed->unit.contour.repeat_tempo == 1.05);
    CHECK(result.parsed->unit.contour.repeat_gap == 0.3);
    CHECK(result.parsed->unit.contour.points[3].shape_to_next == whale_engine::CurveShape::overshoot);
    result.parsed->unit.name = result.parsed->name;
    CHECK(unit_to_json(result.parsed->unit, 0.0) == written);
}

TEST_CASE("N5: second-pitch group round-trips and an inactive one is not written", "[second]") {
    whale_engine::Unit unit = *whale_engine::find_test_unit("grunt");
    CHECK(unit_to_json(unit, 0.0).find("\"second\"") == std::string::npos);
    unit.second.is_active = true;
    unit.second.contour.base_hz = 151.0;
    unit.second.contour.points[1] = {1.0, -5.0, whale_engine::CurveShape::bezier};
    unit.second.spectrum.partial_count = 4;
    unit.second.level_db = -9.0;
    const std::string written = unit_to_json(unit, 0.0);
    CHECK(written.find("\"second\"") != std::string::npos);
    UnitJsonResult result = unit_from_json(written);
    REQUIRE(result.parsed);
    const auto& second = result.parsed->unit.second;
    CHECK(second.is_active);
    CHECK(second.contour.base_hz == 151.0);
    CHECK(second.contour.points[1].semitones == -5.0);
    CHECK(second.spectrum.partial_count == 4);
    CHECK(second.level_db == -9.0);
    result.parsed->unit.name = result.parsed->name;
    CHECK(unit_to_json(result.parsed->unit, 0.0) == written);
    const UnitJsonResult broken = unit_from_json(R"({"second": {"spectrum": {"partials": "many"}}})");
    CHECK_FALSE(broken.parsed);
    CHECK(broken.error == "second.spectrum.partials: expected a number");
}

TEST_CASE("N7b: second pulse and clicks round-trip, silent ones are not written", "[second]") {
    whale_engine::Unit unit = *whale_engine::find_test_unit("grunt");
    unit.second.is_active = true;
    CHECK(unit_to_json(unit, 0.0).find("\"clicks\"") == std::string::npos);   // grunt has no clicks
    unit.second.pulse = {.rate_hz = 12.0, .shape = 0.4, .depth = 0.8};
    unit.second.clicks.is_active = true;
    unit.second.clicks.is_rate_from_pitch = true;
    unit.second.clicks.centre_hz = 2500.0;
    const std::string written = unit_to_json(unit, 0.0);
    UnitJsonResult result = unit_from_json(written);
    REQUIRE(result.parsed);
    const auto& second = result.parsed->unit.second;
    CHECK(second.pulse.rate_hz == 12.0);
    CHECK(second.pulse.depth == 0.8);
    CHECK(second.clicks.is_active);
    CHECK(second.clicks.is_rate_from_pitch);
    CHECK(second.clicks.centre_hz == 2500.0);
    CHECK_FALSE(result.parsed->unit.clicks.is_active);
    result.parsed->unit.name = result.parsed->name;
    CHECK(unit_to_json(result.parsed->unit, 0.0) == written);
    const UnitJsonResult broken = unit_from_json(R"({"second": {"clicks": {"centreHz": "high"}}})");
    CHECK(broken.error == "second.clicks.centreHz: expected a number");
}

TEST_CASE("N12d: spectrum course, second excitation and tail colour round-trip; off is not written", "[course]") {
    whale_engine::Unit unit = *whale_engine::find_test_unit("grunt");
    CHECK(unit_to_json(unit, 0.0).find("\"course\"") == std::string::npos);
    unit.spectrum.course.overtones = {{{{0.0, -30.0}, {0.4, 0.0}, {1.0, -12.0}}}, 3};
    unit.spectrum.course.overtone_spread = 0.5;
    unit.spectrum.course.flicker_db = 4.0;
    unit.second.is_active = true;
    unit.second.excitation_amount = 0.75;
    unit.second.spectrum.course.level = {{{{0.3, -60.0}, {0.4, 0.0}}}, 2};
    unit.clicks.is_active = true;
    unit.clicks.bang = {0.011, -3.0, 650.0, -14.0, 0.17, 0.25, 300.0};
    const std::string written = unit_to_json(unit, 0.0);
    UnitJsonResult result = unit_from_json(written);
    INFO(result.error);
    REQUIRE(result.parsed);
    const auto& read = result.parsed->unit;
    CHECK(read.spectrum.course.overtones.count == 3);
    CHECK(read.spectrum.course.overtones.points[2].db == -12.0);
    CHECK(read.second.excitation_amount == 0.75);
    CHECK(read.second.spectrum.course.level.points[0].db == -60.0);
    CHECK(read.clicks.bang.tail_centre_hz == 300.0);
    result.parsed->unit.name = result.parsed->name;
    CHECK(unit_to_json(result.parsed->unit, 0.0) == written);
    CHECK(unit_from_json(R"({"spectrum": {"course": {"levelDb": [[0]]}}})").error == "spectrum.course.levelDb: each point is [time, dB]");
}

TEST_CASE("N16: the body group round-trips and names errors", "[unit_json][modal_body]") {
    whale_engine::Unit unit;
    CHECK(unit_to_json(unit, 0.0).find("\"body\"") == std::string::npos);   // no body, not written
    unit.body.is_active = true;
    unit.body.base_hz = 310.0;
    unit.body.is_following_pitch = true;
    unit.body.bend_semitones = -2.0;
    unit.body.level_db = 3.0;
    unit.body.dry_level = 0.25;
    unit.body.modes[0] = {0.5, 4.0, -2.0};
    unit.body.modes[1] = {2.4, 1.5, -8.0};
    unit.body.mode_count = 2;
    const UnitJsonResult result = unit_from_json(unit_to_json(unit, 0.0));
    REQUIRE(result.parsed);
    const auto& body = result.parsed->unit.body;
    CHECK(body.is_active);
    CHECK(body.base_hz == 310.0);
    CHECK(body.is_following_pitch);
    CHECK(body.bend_semitones == -2.0);
    CHECK(body.level_db == 3.0);
    CHECK(body.dry_level == 0.25);
    REQUIRE(body.mode_count == 2);
    CHECK(body.modes[1].ratio == 2.4);
    CHECK(body.modes[1].decay_s == 1.5);
    CHECK(body.modes[1].level_db == -8.0);
    CHECK(unit_from_json(R"({"body": {"modes": []}})").error.find("body.modes") != std::string::npos);
    CHECK(unit_from_json(R"({"body": {"modes": [[1, 2]]}})").error.find("body.modes: each mode") != std::string::npos);
    CHECK(unit_from_json(R"({"body": {"baseHz": "low"}})").error.find("body.baseHz") != std::string::npos);
}

TEST_CASE("N17: the creak group round-trips and names errors", "[unit_json][balloon_creak]") {
    whale_engine::Unit unit;
    CHECK(unit_to_json(unit, 0.0).find("\"creak\"") == std::string::npos);   // no creak, not written
    unit.creak = {true, 9.0, 41.0, 0.6, 210.0, -3.0, 0.3, -9.0, 0.5, 600.0, 0.4};
    const UnitJsonResult result = unit_from_json(unit_to_json(unit, 0.0));
    REQUIRE(result.parsed);
    const auto& creak = result.parsed->unit.creak;
    CHECK(creak.is_active);
    CHECK(creak.rate_hz == 9.0);
    CHECK(creak.rate_end_hz == 41.0);
    CHECK(creak.irregularity == 0.6);
    CHECK(creak.skin_hz == 210.0);
    CHECK(creak.stretch_semitones == -3.0);
    CHECK(creak.decay_s == 0.3);
    CHECK(creak.level_db == -9.0);
    CHECK(creak.high_pass_hz == 600.0);
    CHECK(creak.drive == 0.4);
    CHECK(creak.tone_level == 0.5);
    CHECK(unit_from_json(R"({"creak": {"rateHz": "slow"}})").error.find("creak.rateHz") != std::string::npos);
}
