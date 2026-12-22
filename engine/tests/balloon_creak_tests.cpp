// Balloon creak (species plan N17): slip rate, band, stretch, level, silence after the duration,
// block-size independence, no effect when off, no allocation.
#include "test_signals.hpp"

#include <whale_engine/balloon_creak.hpp>
#include <whale_engine/vocal_tract.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

CreakSettings _creak(double irregularity = 0.35) {
    CreakSettings settings;
    settings.is_active = true;
    settings.rate_hz = 20.0;
    settings.rate_end_hz = 20.0;
    settings.irregularity = irregularity;
    settings.stretch_semitones = 0.0;
    return settings;
}

std::vector<float> _voice(const Unit& unit, double seconds, int block, std::uint64_t seed = 3) {
    VoiceRenderer renderer;
    renderer.prepare(test::SAMPLE_RATE, seed);
    renderer.start(unit, 0.0);
    const int samples = static_cast<int>(seconds * test::SAMPLE_RATE);
    std::vector<float> output(static_cast<std::size_t>(samples));
    for (int done = 0; done < samples; done += block) renderer.render(output.data() + done, std::min(block, samples - done));
    return output;
}

}  // namespace

TEST_CASE("A creak slips at its rate and stops after its duration", "[balloon_creak]") {
    for (const double irregularity : {0.0, 0.5}) {
        BalloonCreak creak;
        creak.prepare(test::SAMPLE_RATE, 7);
        std::vector<float> output(48000 * 60, 0.0f);
        creak.start(_creak(irregularity), 50.0);
        creak.render(output.data(), static_cast<int>(output.size()));
        CHECK(static_cast<double>(creak.slips_started()) == Catch::Approx(1000.0).epsilon(irregularity == 0.0 ? 0.01 : 0.15));
        CHECK_FALSE(creak.is_running());
        CHECK(test::rms(std::span(output).subspan(48000 * 52)) == 0.0);
    }
}

TEST_CASE("A creak's rate glides geometrically", "[balloon_creak]") {
    CreakSettings settings = _creak(0.0);
    settings.rate_end_hz = 80.0;
    BalloonCreak creak;
    creak.prepare(test::SAMPLE_RATE, 7);
    std::vector<float> output(48000 * 10, 0.0f);
    creak.start(settings, 10.0);
    creak.render(output.data(), static_cast<int>(output.size()));
    // Mean of 20 * 4^t over 0..1 = 60 / ln 4 = 43.3 per second.
    CHECK(static_cast<double>(creak.slips_started()) == Catch::Approx(433.0).epsilon(0.02));
}

TEST_CASE("A creak sounds at the skin's modes, also while it stretches", "[balloon_creak]") {
    CreakSettings settings = _creak();
    settings.decay_s = 0.5;
    settings.stretch_semitones = 12.0;
    BalloonCreak creak;
    creak.prepare(test::SAMPLE_RATE, 7);
    std::vector<float> output(48000 * 10, 0.0f);
    creak.start(settings, 10.0);
    creak.render(output.data(), static_cast<int>(output.size()));
    const auto peak_at = [&](std::size_t from) {
        return test::strongest_frequency(std::span(output).subspan(from, 9600), 200.0, 1500.0, 5.0);
    };
    // One octave over 10 s: 320 Hz x 2^0.3 around 3 s, x 2^0.7 around 7 s.
    CHECK(peak_at(48000 * 3 - 4800) == Catch::Approx(320.0 * 1.231).epsilon(0.06));
    CHECK(peak_at(48000 * 7 - 4800) == Catch::Approx(320.0 * 1.625).epsilon(0.06));
}

TEST_CASE("A creak unit is block-size independent, deterministic and ends", "[balloon_creak]") {
    Unit unit;
    unit.contour.duration_s = 1.5;
    unit.creak = _creak();
    for (const double tone_level : {0.0, 0.5}) {
        unit.creak.tone_level = tone_level;
        const auto reference = _voice(unit, 3.0, 1);
        for (const int block : {32, 512, 1013}) CHECK(_voice(unit, 3.0, block) == reference);
        CHECK(_voice(unit, 3.0, 512, 4) != reference);
        CHECK(test::rms(std::span(reference).subspan(24000, 24000)) > 1e-3);
        CHECK(test::rms(std::span(reference).subspan(48000 * 5 / 2)) == 0.0);
    }
}

TEST_CASE("A creak allocates nothing after prepare", "[balloon_creak]") {
    Unit unit;
    unit.creak = _creak();
    VoiceRenderer renderer;
    renderer.prepare(test::SAMPLE_RATE, 1);
    std::vector<float> output(4800);
    const auto before = test::allocation_count.load();
    renderer.start(unit, 0.0);
    renderer.render(output.data(), 4800);
    CHECK(test::allocation_count.load() == before);
}

TEST_CASE("N17b: high-pass and drive colour the creak, off leaves it alone", "[balloon_creak]") {
    const auto render = [](double high_pass_hz, double drive) {
        CreakSettings settings = _creak();
        settings.high_pass_hz = high_pass_hz;
        settings.drive = drive;
        BalloonCreak creak;
        creak.prepare(test::SAMPLE_RATE, 7);
        std::vector<float> output(48000 * 2, 0.0f);
        creak.start(settings, 2.0);
        creak.render(output.data(), static_cast<int>(output.size()));
        return output;
    };
    const auto plain = render(0.0, 0.0);
    const auto band_db = [](const std::vector<float>& signal, double hz) {
        return 10.0 * std::log10(test::goertzel_power(std::span(signal).subspan(24000, 48000), hz, test::SAMPLE_RATE));
    };
    // 320 Hz skin under a 1.5 kHz Butterworth high-pass: -27 dB by the slope, at least -20.
    const auto high = render(1500.0, 0.0);
    CHECK(band_db(high, 320.0) < band_db(plain, 320.0) - 20.0);
    // Saturation flattens the peaks against the RMS.
    const auto crest = [](const std::vector<float>& signal) {
        float peak = 0.0f;
        for (const float value : signal) peak = std::max(peak, std::abs(value));
        return peak / test::rms(signal);
    };
    CHECK(crest(render(0.0, 1.0)) < 0.8 * crest(plain));
    CHECK(render(0.0, 0.0) == plain);
}

TEST_CASE("N17b: helium moves the creaking skin up", "[balloon_creak][vocal_tract]") {
    Unit unit;
    unit.creak = _creak();
    shift_formants(unit, 2.0);
    CHECK(unit.creak.skin_hz == 640.0);
}
