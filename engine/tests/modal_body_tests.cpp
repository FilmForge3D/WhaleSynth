// Modal body (species plan N16): mode frequencies, decay times and levels, stability under
// modulation, block-size independence, ring beyond the unit, no effect when off, no allocation.
#include "test_signals.hpp"

#include <whale_engine/modal_body.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

constexpr double CLICK_HZ = 1000.0;
constexpr double CLICK_S = 0.001;

BodySettings _body() {
    BodySettings body;
    body.is_active = true;
    body.base_hz = 400.0;
    body.mode_count = 3;
    body.modes[0] = {1.0, 1.2, 0.0};
    body.modes[1] = {2.76, 0.6, -6.0};
    body.modes[2] = {5.4, 0.3, -3.0};
    return body;
}

// A body struck by one Hann click at t = 0.
std::vector<float> _struck(const BodySettings& settings, double seconds) {
    ModalBody body;
    body.prepare(test::SAMPLE_RATE);
    body.start(settings, CLICK_HZ, CLICK_S);
    const auto count = static_cast<std::size_t>(seconds * test::SAMPLE_RATE);
    std::vector<float> strikes(count, 0.0f);
    const auto length = static_cast<std::size_t>(CLICK_S * test::SAMPLE_RATE);
    for (std::size_t index = 0; index <= length; ++index) {
        const double phase = static_cast<double>(index) / static_cast<double>(length);
        strikes[index] = static_cast<float>(0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * phase)) *
                                            std::cos(2.0 * std::numbers::pi * CLICK_HZ * (phase - 0.5) * CLICK_S));
    }
    std::vector<float> output(count, 0.0f);
    body.render(nullptr, strikes.data(), output.data(), static_cast<int>(count));
    return output;
}

Unit _unit(bool has_clicks) {
    Unit unit;
    unit.contour.base_hz = 400.0;
    unit.contour.duration_s = 0.5;
    unit.contour.points = {Breakpoint{0.0, 0.0}, Breakpoint{1.0, 5.0}};
    unit.envelope.release_s = 0.05;
    unit.clicks.is_active = has_clicks;
    unit.clicks.rate_hz = 12.0;
    return unit;
}

std::vector<float> _voice(const Unit& unit, double seconds, int block) {
    VoiceRenderer renderer;
    renderer.prepare(test::SAMPLE_RATE, 5);
    renderer.start(unit, 0.0);
    const int samples = static_cast<int>(seconds * test::SAMPLE_RATE);
    std::vector<float> output(static_cast<std::size_t>(samples));
    for (int done = 0; done < samples; done += block) renderer.render(output.data() + done, std::min(block, samples - done));
    return output;
}

double _rms(const std::vector<float>& signal, double from_s, double to_s) {
    const auto from = static_cast<std::size_t>(from_s * test::SAMPLE_RATE);
    const auto to = static_cast<std::size_t>(to_s * test::SAMPLE_RATE);
    return test::rms(std::span(signal).subspan(from, to - from));
}

}  // namespace

TEST_CASE("Body modes ring at their frequencies and decay times", "[modal_body]") {
    for (std::size_t index = 0; index < 3; ++index) {
        BodySettings settings = _body();
        settings.modes[0] = settings.modes[index];
        settings.mode_count = 1;
        const auto output = _struck(settings, 1.0);
        const double expected = settings.base_hz * settings.modes[0].ratio;
        const auto window = std::span(output).subspan(480, 9600);
        CHECK(test::strongest_frequency(window, 0.9 * expected, 1.1 * expected, 0.5) == Catch::Approx(expected).epsilon(0.01));
        // Level fall between two windows a quarter decay apart gives the time to -60 dB.
        const double step = 0.25 * settings.modes[0].decay_s;
        const double fall_db = 20.0 * std::log10(_rms(output, 0.02, 0.04) / _rms(output, 0.02 + step, 0.04 + step));
        CHECK(60.0 / fall_db * step == Catch::Approx(settings.modes[0].decay_s).epsilon(0.1));
    }
}

TEST_CASE("A mode at the click's centre starts at the click's peak, a driven one at the tone's level", "[modal_body]") {
    BodySettings settings = _body();
    settings.base_hz = CLICK_HZ;
    settings.mode_count = 1;
    const auto struck = _struck(settings, 0.1);
    CHECK(*std::max_element(struck.begin() + 48, struck.begin() + 480) == Catch::Approx(1.0f).epsilon(0.1));

    ModalBody body;
    body.prepare(test::SAMPLE_RATE);
    body.start(settings, 0.0, 0.0);
    std::vector<float> tone(96000);
    for (std::size_t index = 0; index < tone.size(); ++index) {
        tone[index] = static_cast<float>(0.3 * std::sin(2.0 * std::numbers::pi * CLICK_HZ * static_cast<double>(index) / test::SAMPLE_RATE));
    }
    std::vector<float> output(tone.size(), 0.0f);
    body.render(tone.data(), nullptr, output.data(), static_cast<int>(tone.size()));
    CHECK(_rms(output, 1.8, 2.0) == Catch::Approx(_rms(tone, 1.8, 2.0)).epsilon(0.05));
}

TEST_CASE("A body stays stable while its base is thrown about", "[modal_body]") {
    ModalBody body;
    body.prepare(test::SAMPLE_RATE);
    BodySettings settings = _body();
    for (std::size_t index = 0; index < 3; ++index) settings.modes[index].decay_s = 30.0;
    body.start(settings, CLICK_HZ, CLICK_S);
    std::vector<float> strike(32, 0.0f);
    strike[0] = 1.0f;
    double loudest = 0.0;
    for (int block = 0; block < 3000; ++block) {
        body.set_base_hz(400.0 * std::exp2(2.0 * std::sin(0.7 * block)));
        std::vector<float> output(32, 0.0f);
        body.render(nullptr, block == 0 ? strike.data() : nullptr, output.data(), 32);
        CHECK(test::is_finite(output));
        for (const float sample : output) loudest = std::max(loudest, static_cast<double>(std::abs(sample)));
    }
    CHECK(loudest < 3.0 * 4.0 / (CLICK_S * test::SAMPLE_RATE));   // never above the strike itself
}

TEST_CASE("A unit's body is independent of the block size and rings beyond the unit", "[modal_body]") {
    for (const bool has_clicks : {false, true}) {
        Unit unit = _unit(has_clicks);
        unit.body = _body();
        const auto reference = _voice(unit, 2.0, 1);
        for (const int block : {32, 512, 1013}) CHECK(_voice(unit, 2.0, block) == reference);
        CHECK(_rms(reference, 0.7, 0.8) > 1e-5);
        unit.body.is_active = false;
        CHECK(_rms(_voice(unit, 2.0, 512), 0.7, 0.8) == 0.0);
    }
}

TEST_CASE("A body follows the unit's pitch when asked", "[modal_body]") {
    Unit unit = _unit(true);
    unit.clicks.tone_level = 0.0;
    unit.clicks.centre_hz = 800.0;
    unit.contour.points = {Breakpoint{0.0, 0.0}, Breakpoint{1.0, 0.0}};
    unit.contour.base_hz = 700.0;
    unit.body = _body();
    unit.body.mode_count = 1;
    unit.body.is_following_pitch = true;
    const auto output = _voice(unit, 1.0, 512);
    CHECK(test::strongest_frequency(std::span(output).subspan(4800, 19200), 300.0, 1000.0, 1.0) == Catch::Approx(700.0).epsilon(0.01));
}

TEST_CASE("A body allocates nothing after prepare", "[modal_body]") {
    Unit unit = _unit(true);
    unit.body = _body();
    VoiceRenderer renderer;
    renderer.prepare(test::SAMPLE_RATE, 1);
    std::vector<float> output(4800);
    const auto before = test::allocation_count.load();
    renderer.start(unit, 0.0);
    renderer.render(output.data(), 4800);
    CHECK(test::allocation_count.load() == before);
}

TEST_CASE("Ice cracks (N20): strikes into a glass body follow the click rate", "[modal_body][ice]") {
    for (const double rate_hz : {2.0, 6.0}) {
        Unit unit;
        unit.contour.duration_s = 20.0;
        unit.clicks.is_active = true;
        unit.clicks.rate_hz = rate_hz;
        unit.clicks.jitter = 0.5;
        unit.body = _body();
        unit.body.base_hz = 1500.0;
        unit.body.mode_count = 1;   // one mode: no beats that look like cracks
        unit.body.modes[0].decay_s = 0.08;   // each crack dies before the next
        const auto output = _voice(unit, 21.0, 512);
        // A crack = a 2 ms frame 12 dB above the one before it.
        int cracks = 0;
        double before = 0.0;
        for (std::size_t start = 0; start + 96 <= output.size(); start += 96) {
            const double level = test::rms(std::span(output).subspan(start, 96));
            cracks += level > 1e-3 && level > 4.0 * before;
            before = level;
        }
        CHECK(static_cast<double>(cracks) / 20.0 == Catch::Approx(rate_hz).epsilon(0.15));
    }
}
