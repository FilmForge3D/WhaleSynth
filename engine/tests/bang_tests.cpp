// Bang (species plan N12a): broadband spectrum, level and decay follow the settings, the tail
// comes after its delay, block-size independence, silence when off, no allocation.
#include "test_signals.hpp"

#include <whale_engine/click_train.hpp>
#include <whale_engine/state_variable_filter.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

ClickSettings _bang_click(double decay_s) {
    ClickSettings settings;
    settings.is_active = true;
    settings.coda_count = 1;             // one click, then silence
    settings.coda_intervals_s[0] = 5.0;
    settings.is_coda_repeated = false;
    settings.level_db = -20.0;
    settings.bang.decay_s = decay_s;
    return settings;
}

std::vector<float> _render(const ClickSettings& settings, int samples, int block, std::uint64_t seed = 1) {
    ClickTrain train;
    train.prepare(test::SAMPLE_RATE, seed);
    train.start(settings, 0.5);
    std::vector<float> output(static_cast<std::size_t>(samples));
    for (int done = 0; done < samples; done += block) train.render(output.data() + done, std::min(block, samples - done));
    return output;
}

// RMS over [from, to) seconds, averaged in power over 40 seeds (noise bursts are short).
double _mean_rms(const ClickSettings& settings, double from_s, double to_s) {
    const auto from = static_cast<std::size_t>(from_s * test::SAMPLE_RATE);
    const auto count = static_cast<std::size_t>((to_s - from_s) * test::SAMPLE_RATE);
    double power = 0.0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        const auto output = _render(settings, static_cast<int>(from + count), 512, seed);
        const double value = test::rms(std::span<const float>(output.data() + from, count));
        power += value * value / 40.0;
    }
    return std::sqrt(power);
}

double _decibels(double ratio) { return 20.0 * std::log10(ratio); }

// Energy of the output in an octave-wide band around `centre_hz`.
double _band_energy(const std::vector<float>& output, double centre_hz) {
    StateVariableFilter filter;
    filter.prepare(test::SAMPLE_RATE);
    filter.set(centre_hz, 1.4);
    double energy = 0.0;
    for (const float sample : output) {
        const double band = filter.process(sample).band;
        energy += band * band;
    }
    return energy;
}

}  // namespace

TEST_CASE("N12a: the hit has its level and falls by 1/e per decay time", "[clicks][bang]") {
    ClickSettings settings = _bang_click(0.05);
    settings.level_db = -20.0;
    settings.bang.level_db = 6.0;
    // Mean power over a window of one tenth of the decay, starting after the 0.5 ms click.
    const double early = _mean_rms(settings, 0.005, 0.015);
    const double expected = std::pow(10.0, -14.0 / 20.0) * std::exp(-0.01 / 0.05);
    CHECK(std::abs(_decibels(early / expected)) < 1.0);
    const double late = _mean_rms(settings, 0.105, 0.115);
    CHECK(std::abs(_decibels(late / early) - _decibels(std::exp(-2.0))) < 1.0);
}

TEST_CASE("N12a: the tail starts after its delay, at its level, with its own decay", "[clicks][bang]") {
    ClickSettings settings = _bang_click(0.005);
    settings.bang.tail_level_db = -10.0;
    settings.bang.tail_delay_s = 0.2;
    settings.bang.tail_decay_s = 0.3;
    CHECK(_mean_rms(settings, 0.15, 0.19) < 1e-5);
    const double start = _mean_rms(settings, 0.205, 0.225);
    CHECK(std::abs(_decibels(start) - (-30.0 - _decibels(std::exp(0.015 / 0.3)))) < 1.0);
    CHECK(std::abs(_decibels(_mean_rms(settings, 0.505, 0.525) / start) - _decibels(std::exp(-1.0))) < 1.0);
}

TEST_CASE("N12a: the hit is broadband from 20 Hz to 15 kHz and peaks at its centre", "[clicks][bang]") {
    ClickSettings settings = _bang_click(0.05);
    settings.level_db = -60.0;   // the click itself out of the way
    settings.bang.level_db = 20.0;
    const std::vector<double> centres{30.0, 700.0, 12000.0};
    std::vector<double> energies(centres.size());
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        const auto output = _render(settings, 24000, 512, seed);
        for (std::size_t band = 0; band < centres.size(); ++band) energies[band] += _band_energy(output, centres[band]);
    }
    const auto below_peak = [&energies](std::size_t band) { return 10.0 * std::log10(energies[band] / energies[1]); };
    CHECK(below_peak(0) < -6.0);    // about -3 dB per octave on both sides
    CHECK(below_peak(0) > -20.0);
    CHECK(below_peak(2) < -6.0);
    CHECK(below_peak(2) > -20.0);
}

TEST_CASE("N12a: block sizes agree; without a bang the click train is unchanged", "[clicks][bang]") {
    ClickSettings settings = _bang_click(0.01);
    settings.coda_count = 0;
    settings.rate_hz = 12.0;
    settings.jitter = 0.3;
    settings.bang.tail_level_db = -12.0;
    const auto reference = _render(settings, 72000, 512);
    for (const int block : {1, 32, 1013}) {
        CAPTURE(block);
        CHECK(_render(settings, 72000, block) == reference);
    }
    ClickSettings plain = settings;
    plain.bang = {};
    ClickSettings other = plain;
    other.bang.tail_level_db = 0.0;   // ignored while the hit is off
    CHECK(_render(plain, 72000, 512) == _render(other, 72000, 512));
    CHECK(_render(plain, 72000, 512) != reference);
}

TEST_CASE("N12a: a bang allocates nothing and runs out", "[clicks][bang]") {
    ClickSettings settings = _bang_click(0.01);
    settings.bang.tail_level_db = -6.0;
    ClickTrain train;
    train.prepare(test::SAMPLE_RATE, 1);
    std::vector<float> output(512);
    const auto before = test::allocation_count.load();
    train.start(settings, 0.5);
    for (int block = 0; block < 94 * 4; ++block) train.render(output.data(), 512);
    CHECK(test::allocation_count.load() == before);
    CHECK_FALSE(train.is_running());
}
