// BubbleBurst (G7): Poisson rate, Minnaert pitch, level per radius, nothing after the duration,
// inaudible = silence with the same draws, block-size independence, determinism.
#include "test_signals.hpp"

#include <whale_engine/bubble_burst.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

using namespace whale_engine;

std::vector<float> _render(BubbleBurst& burst, int samples, int block) {
    std::vector<float> output(static_cast<std::size_t>(samples));
    for (int done = 0; done < samples; done += block) burst.render(output.data() + done, std::min(block, samples - done));
    return output;
}

BubbleSettings _settings(double rate, double low_mm, double high_mm) {
    BubbleSettings settings;
    settings.is_active = true;
    settings.rate_per_s = rate;
    settings.radius_low_mm = low_mm;
    settings.radius_high_mm = high_mm;
    return settings;
}

}  // namespace

TEST_CASE("bubbles swell to the peak rate in the middle and start only within the duration", "[bubbles]") {
    BubbleBurst burst;
    burst.prepare(test::SAMPLE_RATE, 3);
    burst.start(_settings(20.0, 2.0, 6.0), 100.0, true);
    const auto output = _render(burst, static_cast<int>(101.0 * test::SAMPLE_RATE), 512);
    // Bell of sd 0.133 x 100 s at peak 20/s: 20 x 13.3 x sqrt(2 pi) = 667 expected, sd 26: 5 sd.
    CHECK(std::abs(static_cast<double>(burst.bubbles_started()) - 667.0) < 130.0);
    CHECK(burst.bubbles_dropped() == 0);
    CHECK_FALSE(burst.is_running());
    CHECK(test::is_finite(output));
    // The last ring ends at most 0.4 s after the duration.
    const auto tail = std::span<const float>(output).subspan(static_cast<std::size_t>(100.5 * test::SAMPLE_RATE));
    CHECK(test::rms(tail) == 0.0);
}

TEST_CASE("a bubble rings at its Minnaert pitch with the given level", "[bubbles]") {
    BubbleBurst burst;
    burst.prepare(test::SAMPLE_RATE, 5);
    auto settings = _settings(5.0, 3.0, 3.0);
    settings.level_db = -20.0;
    burst.start(settings, 10.0, true);
    const auto output = _render(burst, static_cast<int>(10.5 * test::SAMPLE_RATE), 512);
    // Rings of Q 12-30 are 40-90 Hz wide and overlap at random, so the peak lands within 3 %.
    CHECK(test::strongest_frequency(output, 300.0, 3000.0, 5.0) == Catch::Approx(3.26 / 0.003).epsilon(0.03));
    const double peak = *std::max_element(output.begin(), output.end());
    // First-period power -20 dB of a decaying sine: peak near sqrt(2) * 0.1, more where rings overlap.
    CHECK(peak > 0.1);
    CHECK(peak < 0.5);
}

TEST_CASE("inaudible bubbles are silence with the same draws", "[bubbles]") {
    BubbleBurst audible;
    BubbleBurst silent;
    audible.prepare(test::SAMPLE_RATE, 9);
    silent.prepare(test::SAMPLE_RATE, 9);
    audible.start(_settings(30.0, 1.0, 8.0), 3.0, true);
    silent.start(_settings(30.0, 1.0, 8.0), 3.0, false);
    const int samples = static_cast<int>(4.0 * test::SAMPLE_RATE);
    CHECK(test::rms(_render(audible, samples, 256)) > 0.001);
    CHECK(test::rms(_render(silent, samples, 256)) == 0.0);
    CHECK(audible.bubbles_started() == silent.bubbles_started());
    // The next unit draws the same bubbles in both.
    audible.start(_settings(30.0, 1.0, 8.0), 2.0, true);
    silent.start(_settings(30.0, 1.0, 8.0), 2.0, true);
    CHECK(_render(audible, samples, 256) == _render(silent, samples, 256));
}

TEST_CASE("bubble output does not depend on the block size", "[bubbles]") {
    std::vector<std::vector<float>> outputs;
    for (const int block : {1, 32, 512, 1013}) {
        BubbleBurst burst;
        burst.prepare(test::SAMPLE_RATE, 11);
        burst.start(_settings(40.0, 1.0, 10.0), 2.0, true);
        outputs.push_back(_render(burst, static_cast<int>(2.5 * test::SAMPLE_RATE), block));
    }
    for (std::size_t index = 1; index < outputs.size(); ++index) CHECK(outputs[index] == outputs[0]);
}

TEST_CASE("a burst is dense in the middle and sparse at the edges", "[bubbles]") {
    BubbleBurst burst;
    burst.prepare(test::SAMPLE_RATE, 13);
    burst.start(_settings(80.0, 2.0, 6.0), 10.0, true);
    const auto output = _render(burst, static_cast<int>(10.5 * test::SAMPLE_RATE), 512);
    const auto second = [&](double start) { return test::rms(std::span<const float>(output).subspan(static_cast<std::size_t>(start * test::SAMPLE_RATE), 48000)); };
    CHECK(second(4.5) > 4.0 * second(0.5));
    CHECK(second(4.5) > 4.0 * second(9.0));
}

TEST_CASE("a peak radius makes the dense middle low, the edges stay small", "[bubbles]") {
    // 2-6 mm at the edges (Minnaert 540 Hz-1.6 kHz), up to 50 mm (65 Hz) in the middle.
    const auto low_share = [](const std::vector<float>& output, double start) {
        const auto second = std::span<const float>(output).subspan(static_cast<std::size_t>(start * test::SAMPLE_RATE), 48000);
        double low = 0.0;
        double all = 0.0;
        for (double hz = 60.0; hz <= 2000.0; hz += 10.0) {
            const double power = test::goertzel_power(second, hz);
            all += power;
            if (hz <= 250.0) low += power;
        }
        return low / all;
    };
    BubbleSettings settings = _settings(80.0, 2.0, 6.0);
    settings.radius_peak_mm = 50.0;
    BubbleBurst burst;
    burst.prepare(test::SAMPLE_RATE, 13);
    burst.start(settings, 10.0, true);
    const auto coupled = _render(burst, static_cast<int>(10.5 * test::SAMPLE_RATE), 512);
    burst.prepare(test::SAMPLE_RATE, 13);
    burst.start(_settings(80.0, 2.0, 6.0), 10.0, true);
    const auto plain = _render(burst, static_cast<int>(10.5 * test::SAMPLE_RATE), 512);
    CHECK(low_share(coupled, 4.5) > 0.3);
    CHECK(low_share(plain, 4.5) < 0.05);
    CHECK(low_share(coupled, 1.5) < 0.1);   // edge: bell share up to 0.3, upper radius about 13 mm
}
