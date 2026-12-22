// Excitation sources: the noise building blocks have the stated statistics, every source
// follows the pitch contour in both mixing modes, (a) keeps its level when Q changes, the common
// phase does not cancel where the waveform sum does, and the output is deterministic, identical
// for every host block size and finite.
#include "test_signals.hpp"

#include <whale_engine/excitation.hpp>
#include <whale_engine/narrowband_noise.hpp>
#include <whale_engine/pulse_source.hpp>
#include <whale_engine/resonator_source.hpp>
#include <whale_engine/slow_noise.hpp>
#include <whale_engine/test_units.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <functional>
#include <numbers>
#include <string>
#include <vector>

using namespace whale_engine;
using whale_engine::test::SAMPLE_RATE;

namespace {

constexpr int BLOCK = EXCITATION_BLOCK_SAMPLES;

SpectrumSettings _fundamental_only() {
    SpectrumSettings spectrum;
    spectrum.set_harmonic_levels({0.0});
    spectrum.detune_cents = 0.0;
    return spectrum;
}

ExcitationSettings _only(std::size_t source, MixingMode mixing) {
    ExcitationSettings settings;
    settings.amount = 1.0;
    settings.weights = {0.0, 0.0, 0.0};
    settings.weights[source] = 1.0;
    settings.mixing = mixing;
    return settings;
}

ExcitationSettings _thirds(MixingMode mixing) {
    ExcitationSettings settings;
    settings.amount = 1.0;
    settings.mixing = mixing;
    return settings;
}

// Renders `blocks` control blocks; `hz_of_block(block)` is the fundamental at the block's end and
// `chunk` the host render size (the blocks are consumed in pieces of at most that many samples).
std::vector<float> _render(const SpectrumSettings& spectrum, const ExcitationSettings& settings,
                           const std::function<double(int)>& hz_of_block, int blocks, int chunk = BLOCK,
                           std::uint64_t seed = 5) {
    Excitation excitation;
    excitation.prepare(SAMPLE_RATE, seed);
    excitation.reset_frequency(hz_of_block(0));
    std::vector<float> output(static_cast<std::size_t>(blocks) * BLOCK);
    for (int block = 0; block < blocks; ++block) {
        excitation.set_block(spectrum, settings, hz_of_block(block), BLOCK);
        for (int done = 0; done < BLOCK; done += chunk) {
            const int size = std::min(chunk, BLOCK - done);
            excitation.render(output.data() + static_cast<std::size_t>(block) * BLOCK + static_cast<std::size_t>(done), size);
        }
    }
    return output;
}

std::vector<float> _render_constant(const SpectrumSettings& spectrum, const ExcitationSettings& settings, double hz,
                                    double seconds, std::uint64_t seed = 5) {
    return _render(spectrum, settings, [hz](int) { return hz; }, static_cast<int>(seconds * SAMPLE_RATE / BLOCK), BLOCK, seed);
}

// Level in dB of the fundamental's envelope relative to its median: heterodyne with the nominal
// frequency, low-pass at 0.2 f0 (four one-pole sections), 1/100 decimation (mixing_phase.dropout_statistics).
double _deepest_dip_db(const std::vector<float>& signal, double hz) {
    const double cutoff = 0.2 * hz;
    const double pole = 1.0 - std::exp(-2.0 * std::numbers::pi * cutoff / SAMPLE_RATE);
    std::array<std::complex<double>, 4> stages{};
    std::vector<double> levels;
    for (std::size_t index = 0; index < signal.size(); ++index) {
        const double phase = 2.0 * std::numbers::pi * hz * static_cast<double>(index) / SAMPLE_RATE;
        std::complex<double> value = static_cast<double>(signal[index]) * std::polar(1.0, -phase);
        for (auto& stage : stages) {
            stage += pole * (value - stage);
            value = stage;
        }
        if (index % 100 == 0 && index > signal.size() / 20) levels.push_back(20.0 * std::log10(std::abs(value) + 1e-12));
    }
    std::vector<double> sorted = levels;
    std::sort(sorted.begin(), sorted.end());
    return sorted.front() - sorted[sorted.size() / 2];
}

}  // namespace

TEST_CASE("Slow noise has the stated standard deviation, from the first value on", "[excitation]") {
    SlowNoise noise;
    noise.configure(8.0, 1500.0, 2.0);
    Random random(11);
    noise.start(random);
    double sum_squares = 0.0;
    const int count = 400000;
    for (int index = 0; index < count; ++index) {
        const double value = noise.next(random);
        sum_squares += value * value;
    }
    CHECK(std::sqrt(sum_squares / count) == Catch::Approx(2.0).epsilon(0.05));

    // The stationary start: the first values of many independent noises already have the full spread.
    double first_squares = 0.0;
    const int trials = 4000;
    for (int trial = 0; trial < trials; ++trial) {
        SlowNoise fresh;
        fresh.configure(0.5, 1500.0, 2.0);
        Random generator(1000 + static_cast<std::uint64_t>(trial));
        fresh.start(generator);
        const double value = fresh.next(generator);
        first_squares += value * value;
    }
    CHECK(std::sqrt(first_squares / trials) == Catch::Approx(2.0).epsilon(0.06));
}

TEST_CASE("Narrow-band noise has unit power for one and two sections, also from its start state", "[excitation]") {
    for (const int order : {1, 2}) {
        CAPTURE(order);
        NarrowbandNoise noise;
        noise.set_band(100.0, 20.0, order, 32.0 / SAMPLE_RATE);
        Random random(21);
        noise.start(random);
        double power = 0.0;
        const int count = 600000;
        for (int index = 0; index < count; ++index) {
            const ComplexValue value = noise.next(random);
            power += value.real * value.real + value.imaginary * value.imaginary;
        }
        CHECK(power / count == Catch::Approx(1.0).epsilon(0.08));

        double first_power = 0.0;
        const int trials = 4000;
        for (int trial = 0; trial < trials; ++trial) {
            NarrowbandNoise fresh;
            fresh.set_band(100.0, 20.0, order, 32.0 / SAMPLE_RATE);
            Random generator(500 + static_cast<std::uint64_t>(trial));
            fresh.start(generator);
            const ComplexValue value = fresh.next(generator);
            first_power += value.real * value.real + value.imaginary * value.imaginary;
        }
        CHECK(first_power / trials == Catch::Approx(1.0).epsilon(0.06));
    }
}

TEST_CASE("Pulse harmonics follow the closed form and the fit recovers a known source", "[excitation]") {
    CHECK(pulse_harmonic_magnitude(1.0, 0) == Catch::Approx(0.5));
    CHECK(pulse_harmonic_magnitude(1.0, 1) == Catch::Approx(0.25));
    CHECK(pulse_harmonic_magnitude(1.0, 2) < 1e-12);
    // Brute-force Fourier coefficient of (0.5 - 0.5 cos t)^2.5 against the formula.
    const double power = 2.5;
    const int points = 4096;
    for (const int harmonic : {1, 2, 3}) {
        double real = 0.0;
        double imaginary = 0.0;
        for (int index = 0; index < points; ++index) {
            const double angle = 2.0 * std::numbers::pi * index / points;
            const double value = std::pow(0.5 - 0.5 * std::cos(angle), power);
            real += value * std::cos(harmonic * angle);
            imaginary += value * std::sin(harmonic * angle);
        }
        CHECK(std::hypot(real, imaginary) / points == Catch::Approx(pulse_harmonic_magnitude(power, harmonic)).epsilon(1e-6));
    }
    // Target levels made from a known (power, ratio): the fit lands on levels within 0.5 dB.
    const double known_power = 2.7;   // not a whole number: those have no harmonics above their power
    const double known_ratio = 5.0;
    std::array<double, 3> target{};
    const double first = pulse_harmonic_magnitude(known_power, 1);
    for (int harmonic = 2; harmonic <= 4; ++harmonic) {
        target[static_cast<std::size_t>(harmonic - 2)] =
            20.0 * std::log10(pulse_harmonic_magnitude(known_power, harmonic) / first) -
            10.0 * std::log10(1.0 + std::pow(harmonic / known_ratio, 8.0)) + 10.0 * std::log10(1.0 + std::pow(1.0 / known_ratio, 8.0));
    }
    const SourceFit fit = fit_source_filter(target);
    const double fitted_first = pulse_harmonic_magnitude(fit.power, 1);
    for (int harmonic = 2; harmonic <= 4; ++harmonic) {
        const double level = 20.0 * std::log10(pulse_harmonic_magnitude(fit.power, harmonic) / fitted_first) -
                             10.0 * std::log10(1.0 + std::pow(harmonic / fit.lowpass_ratio, 8.0)) +
                             10.0 * std::log10(1.0 + std::pow(1.0 / fit.lowpass_ratio, 8.0));
        CHECK(level == Catch::Approx(target[static_cast<std::size_t>(harmonic - 2)]).margin(0.5));
    }
}

TEST_CASE("Resonator source keeps its level when Q changes", "[excitation]") {
    const SpectrumSettings spectrum = _fundamental_only();
    PartialTable table;
    Random random(1);
    table.update(spectrum, 300.0, SAMPLE_RATE, random);
    std::vector<double> levels_db;
    for (const double quality : {10.0, 20.0, 40.0, 80.0}) {
        ResonatorSource source;
        source.prepare(SAMPLE_RATE, 3);
        ResonatorTuning tuning;
        tuning.quality = quality;
        tuning.tone_db = -60.0;   // all noise: the level must come from the gain rule alone
        Random white_random(9);
        double sum_squares = 0.0;
        const int blocks = static_cast<int>(8.0 * SAMPLE_RATE / BLOCK);
        std::array<float, BLOCK> white{};
        std::array<float, BLOCK> output{};
        for (int block = 0; block < blocks; ++block) {
            source.set_block(table, tuning, 300.0, BLOCK);
            for (float& value : white) value = static_cast<float>((white_random.uniform() * 2.0 - 1.0) * std::sqrt(3.0));
            source.render(white.data(), output.data(), BLOCK);
            if (block > blocks / 10) for (const float value : output) sum_squares += static_cast<double>(value) * value;
        }
        levels_db.push_back(10.0 * std::log10(sum_squares / (0.9 * blocks * BLOCK) / table.reference_power()));
    }
    for (const double level : levels_db) CHECK(std::abs(level) < 1.5);
}

TEST_CASE("Every source follows a constant pitch and a glide in both mixing modes", "[excitation]") {
    const SpectrumSettings spectrum = _fundamental_only();
    for (const MixingMode mixing : {MixingMode::sum, MixingMode::common_phase}) {
        for (std::size_t source = 0; source < 3; ++source) {
            CAPTURE(static_cast<int>(mixing), source);
            const auto steady = _render_constant(spectrum, _only(source, mixing), 200.0, 3.0);
            CHECK(test::strongest_frequency(steady, 190.0, 210.0, 0.5) == Catch::Approx(200.0).margin(4.0));

            // 150 -> 300 Hz in 1.5 s; the strongest line in 0.1 s windows stays near the contour.
            const int blocks = static_cast<int>(1.5 * SAMPLE_RATE / BLOCK);
            const auto glide = _render(spectrum, _only(source, mixing),
                                       [blocks](int block) { return 150.0 + 150.0 * (block + 1.0) / blocks; }, blocks);
            for (const double fraction : {0.25, 0.5, 0.75}) {
                const auto centre = static_cast<std::size_t>(fraction * static_cast<double>(glide.size()));
                const std::vector<float> window(glide.begin() + static_cast<long>(centre) - 2400, glide.begin() + static_cast<long>(centre) + 2400);
                const double expected = 150.0 + 150.0 * fraction;
                CHECK(test::strongest_frequency(window, 0.8 * expected, 1.2 * expected, 1.0) ==
                      Catch::Approx(expected).epsilon(0.08));
            }
        }
    }
}

TEST_CASE("Common phase does not cancel where the waveform sum does", "[excitation]") {
    const SpectrumSettings spectrum = _fundamental_only();
    const double hz = 458.0;   // blue at +5 octaves
    const auto summed = _render_constant(spectrum, _thirds(MixingMode::sum), hz, 10.0);
    const auto common = _render_constant(spectrum, _thirds(MixingMode::common_phase), hz, 10.0);
    const double sum_dip = _deepest_dip_db(summed, hz);
    const double common_dip = _deepest_dip_db(common, hz);
    INFO("sum " << sum_dip << " dB, common phase " << common_dip << " dB");
    CHECK(common_dip > -10.0);
    CHECK(sum_dip < common_dip - 6.0);
}

TEST_CASE("Excitation output is identical for every render chunk size", "[excitation]") {
    SpectrumSettings spectrum;
    spectrum.set_harmonic_levels({0.0, -7.0, -20.0, -26.0, -30.0});
    const auto hz = [](int block) { return 180.0 + 0.05 * block; };
    for (const MixingMode mixing : {MixingMode::sum, MixingMode::common_phase}) {
        const auto reference = _render(spectrum, _thirds(mixing), hz, 400);
        REQUIRE(test::is_finite(reference));
        for (const int chunk : {1, 5, 13, 32}) {
            CAPTURE(static_cast<int>(mixing), chunk);
            CHECK(_render(spectrum, _thirds(mixing), hz, 400, chunk) == reference);
        }
    }
}

TEST_CASE("Excitation is deterministic per seed and differs between seeds", "[excitation]") {
    const SpectrumSettings spectrum = _fundamental_only();
    for (const MixingMode mixing : {MixingMode::sum, MixingMode::common_phase}) {
        const auto first = _render_constant(spectrum, _thirds(mixing), 200.0, 0.5, 1);
        CHECK(_render_constant(spectrum, _thirds(mixing), 200.0, 0.5, 1) == first);
        CHECK(_render_constant(spectrum, _thirds(mixing), 200.0, 0.5, 2) != first);
    }
}

TEST_CASE("Weights are relative; sources below 0.1 % and all-zero weights behave as documented", "[excitation]") {
    const SpectrumSettings spectrum = _fundamental_only();
    for (const MixingMode mixing : {MixingMode::sum, MixingMode::common_phase}) {
        ExcitationSettings scaled = _thirds(mixing);
        scaled.weights = {2.0, 1.0, 1.0};
        ExcitationSettings relative = _thirds(mixing);
        relative.weights = {0.5, 0.25, 0.25};
        CHECK(_render_constant(spectrum, scaled, 200.0, 0.3) == _render_constant(spectrum, relative, 200.0, 0.3));

        ExcitationSettings tiny = _thirds(mixing);
        tiny.weights = {0.0005, 0.5, 0.5};
        ExcitationSettings off = _thirds(mixing);
        off.weights = {0.0, 0.5, 0.5};
        CHECK(_render_constant(spectrum, tiny, 200.0, 0.3) == _render_constant(spectrum, off, 200.0, 0.3));

        ExcitationSettings zero = _thirds(mixing);
        zero.weights = {0.0, 0.0, 0.0};
        CHECK(_render_constant(spectrum, zero, 200.0, 0.3) == _render_constant(spectrum, _thirds(mixing), 200.0, 0.3));
    }
}

TEST_CASE("Every test unit renders finite, quiet-enough audio through the source mixture", "[excitation]") {
    for (const MixingMode mixing : {MixingMode::sum, MixingMode::common_phase}) {
        for (const Unit& original : test_units()) {
            Unit unit = original;
            unit.excitation = _thirds(mixing);
            const std::string name(unit.name);
            CAPTURE(name, static_cast<int>(mixing));
            VoiceRenderer voice;
            voice.prepare(SAMPLE_RATE, 42);
            voice.start(unit, 0.0);
            std::vector<float> output;
            std::vector<float> block(512);
            while (voice.is_active() && output.size() < static_cast<std::size_t>(30 * SAMPLE_RATE)) {
                voice.render(block.data(), 512);
                output.insert(output.end(), block.begin(), block.end());
            }
            REQUIRE(test::is_finite(output));
            double peak = 0.0;
            for (const float sample : output) peak = std::max(peak, static_cast<double>(std::abs(sample)));
            CHECK(peak < 1.0);
            CHECK(peak > 0.005);
        }
    }
}

TEST_CASE("Voice with an excitation amount is identical for host block sizes and crossfades", "[excitation]") {
    for (const MixingMode mixing : {MixingMode::sum, MixingMode::common_phase}) {
        for (const double amount : {0.4, 1.0}) {
            Unit unit = *find_test_unit("moan_down");
            unit.contour.duration_s = 1.0;
            unit.excitation = _thirds(mixing);
            unit.excitation.amount = amount;
            const auto render = [&unit](int block_size) {
                VoiceRenderer voice;
                voice.prepare(SAMPLE_RATE, 42);
                voice.start(unit, 0.0);
                std::vector<float> output;
                std::vector<float> block(static_cast<std::size_t>(block_size));
                while (voice.is_active()) {
                    voice.render(block.data(), block_size);
                    output.insert(output.end(), block.begin(), block.end());
                }
                return output;
            };
            auto reference = render(64);
            for (const int block_size : {1, 512, 1013}) {
                CAPTURE(static_cast<int>(mixing), amount, block_size);
                auto output = render(block_size);
                output.resize(reference.size(), 0.0f);
                CHECK(output == reference);
            }
        }
    }
}

TEST_CASE("The source mixture alone renders at least 20x real time", "[excitation][benchmark]") {
    SpectrumSettings spectrum;
    spectrum.set_harmonic_levels({0.0, -7.0, -20.0, -26.0, -30.0, -34.0, -37.0, -40.0});
    for (const MixingMode mixing : {MixingMode::sum, MixingMode::common_phase}) {
        const double seconds = 20.0;
        const int blocks = static_cast<int>(seconds * SAMPLE_RATE / BLOCK);
        const auto started = std::chrono::steady_clock::now();
        const auto output = _render(spectrum, _thirds(mixing), [](int block) { return 200.0 + 0.01 * block; }, blocks);
        const double wall_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        const double factor = seconds / wall_s;
        WARN((mixing == MixingMode::sum ? "sum" : "common phase") << ": real-time factor " << factor);
        CHECK(test::is_finite(output));
#ifdef NDEBUG
        CHECK(factor >= 20.0);
#endif
    }
}
