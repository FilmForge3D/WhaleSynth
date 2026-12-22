// ClickTrain (species plan N2): rate ±1 %, geometric rate glide, exact coda intervals (once and
// repeated), spectral centroid ±5 %, multipulse spacing and decay, block-size independence,
// determinism with jitter, no allocation after prepare(), and the voice: clicks under the
// envelope with or without the tone; N3 burst pulses: spectral peak at the pitch, smooth glide;
// N7c body: low peak at its frequency, decay time, level against the click, block sizes.
#include "test_signals.hpp"

#include <whale_engine/click_train.hpp>
#include <whale_engine/test_units.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

std::vector<float> _render(ClickTrain& train, int samples, int block) {
    std::vector<float> output(static_cast<std::size_t>(samples));
    for (int done = 0; done < samples; done += block) train.render(output.data() + done, std::min(block, samples - done));
    return output;
}

ClickSettings _settings(double rate) {
    ClickSettings settings;
    settings.is_active = true;
    settings.rate_hz = rate;
    settings.level_db = 0.0;
    return settings;
}

// Sample indices where a click starts: first non-zero sample after at least `gap` zero samples.
std::vector<int> _onsets(const std::vector<float>& output, int gap) {
    std::vector<int> onsets;
    int silent = gap;
    for (int index = 0; index < static_cast<int>(output.size()); ++index) {
        if (output[static_cast<std::size_t>(index)] == 0.0f) {
            ++silent;
            continue;
        }
        if (silent >= gap) onsets.push_back(index);
        silent = 0;
    }
    return onsets;
}

}  // namespace

TEST_CASE("click rate within 1 % and nothing after the duration", "[clicks]") {
    for (const double rate : {1.0, 37.0, 400.0, 1000.0}) {
        ClickTrain train;
        train.prepare(test::SAMPLE_RATE, 1);
        train.start(_settings(rate), 10.0);
        const auto output = _render(train, static_cast<int>(10.5 * test::SAMPLE_RATE), 512);
        INFO("rate " << rate);
        CHECK(static_cast<double>(train.clicks_started()) == Catch::Approx(rate * 10.0).epsilon(0.01).margin(1.0));
        CHECK(train.pulses_dropped() == 0);
        CHECK_FALSE(train.is_running());
        const auto last = static_cast<std::size_t>(10.01 * test::SAMPLE_RATE);
        CHECK(std::all_of(output.begin() + static_cast<std::ptrdiff_t>(last), output.end(), [](float x) { return x == 0.0f; }));
    }
}

TEST_CASE("click rate glides geometrically from start to end rate", "[clicks]") {
    ClickSettings settings = _settings(10.0);
    settings.rate_end_hz = 1000.0;
    ClickTrain train;
    train.prepare(test::SAMPLE_RATE, 1);
    train.start(settings, 4.0);
    const auto output = _render(train, static_cast<int>(4.0 * test::SAMPLE_RATE), 512);
    const auto onsets = _onsets(output, 4);
    // Interval at the middle of a geometric glide 10 -> 1000/s is 1/100 s.
    const auto middle = std::lower_bound(onsets.begin(), onsets.end(), static_cast<int>(2.0 * test::SAMPLE_RATE));
    REQUIRE(middle + 1 < onsets.end());
    CHECK((*(middle + 1) - *middle) / test::SAMPLE_RATE == Catch::Approx(0.01).epsilon(0.03));
    // Integral of 10 * 100^(t/4) over 4 s = 3960 / ln 100 = 860 clicks.
    CHECK(static_cast<double>(train.clicks_started()) == Catch::Approx(860.0).epsilon(0.01));
}

TEST_CASE("coda intervals are exact, once and repeated", "[clicks]") {
    ClickSettings settings = _settings(1.0);
    settings.coda_count = 3;
    settings.coda_intervals_s[0] = 0.1;
    settings.coda_intervals_s[1] = 0.2;
    settings.coda_intervals_s[2] = 0.05;
    settings.is_coda_repeated = false;
    ClickTrain once;
    once.prepare(test::SAMPLE_RATE, 1);
    once.start(settings, 5.0);
    CHECK(_onsets(_render(once, static_cast<int>(test::SAMPLE_RATE), 512), 4) == std::vector<int>{0, 4800, 14400, 16800});

    settings.is_coda_repeated = true;
    ClickTrain repeated;
    repeated.prepare(test::SAMPLE_RATE, 1);
    repeated.start(settings, 0.7);
    CHECK(_onsets(_render(repeated, static_cast<int>(test::SAMPLE_RATE), 512), 4) ==
          std::vector<int>{0, 4800, 14400, 16800, 21600, 31200});
}

TEST_CASE("spectral centroid of a click within 5 % of its centre frequency", "[clicks]") {
    for (const double centre : {3000.0, 8000.0, 15000.0}) {
        ClickSettings settings = _settings(1.0);
        settings.centre_hz = centre;
        settings.length_s = 0.001;
        ClickTrain train;
        train.prepare(test::SAMPLE_RATE, 1);
        train.start(settings, 0.5);
        const auto output = _render(train, 4800, 512);
        double weighted = 0.0;
        double total = 0.0;
        for (double hz = 100.0; hz < 0.5 * test::SAMPLE_RATE; hz += 100.0) {
            const double power = test::goertzel_power(output, hz);
            weighted += hz * power;
            total += power;
        }
        INFO("centre " << centre);
        CHECK(weighted / total == Catch::Approx(centre).epsilon(0.05));
    }
}

TEST_CASE("multipulse: pulses at the set spacing, each decayed", "[clicks]") {
    ClickSettings settings = _settings(1.0);
    settings.pulse_count = 3;
    settings.pulse_interval_s = 0.004;
    settings.pulse_decay = 0.5;
    settings.length_s = 0.0005;
    ClickTrain train;
    train.prepare(test::SAMPLE_RATE, 1);
    train.start(settings, 0.5);
    const auto output = _render(train, 4800, 512);
    CHECK(_onsets(output, 4) == std::vector<int>{0, 192, 384});
    const auto peak = [&](int start) {
        float best = 0.0f;
        for (int index = start; index < start + 25; ++index) best = std::max(best, std::abs(output[static_cast<std::size_t>(index)]));
        return best;
    };
    CHECK(peak(192) / peak(0) == Catch::Approx(0.5).epsilon(0.01));
    CHECK(peak(384) / peak(0) == Catch::Approx(0.25).epsilon(0.01));
    CHECK(peak(0) == Catch::Approx(1.0).epsilon(0.01));
}

TEST_CASE("clicks are identical for block sizes 1, 32, 512 and 1013 and repeat per seed", "[clicks]") {
    ClickSettings settings = _settings(200.0);
    settings.rate_end_hz = 20.0;
    settings.jitter = 0.3;
    settings.pulse_count = 2;
    const auto render = [&](int block, std::uint64_t seed) {
        ClickTrain train;
        train.prepare(test::SAMPLE_RATE, seed);
        train.start(settings, 2.0);
        return _render(train, static_cast<int>(2.1 * test::SAMPLE_RATE), block);
    };
    const auto reference = render(512, 4);
    for (const int block : {1, 32, 1013}) CHECK(render(block, 4) == reference);
    CHECK(render(512, 5) != reference);
}

TEST_CASE("click train allocates nothing after prepare", "[clicks]") {
    ClickSettings settings = _settings(1000.0);
    settings.pulse_count = 6;
    ClickTrain train;
    train.prepare(test::SAMPLE_RATE, 1);
    std::vector<float> block(512);
    const auto before = test::allocation_count.load();
    train.start(settings, 1.0);
    for (int index = 0; index < 100; ++index) train.render(block.data(), 512);
    CHECK(test::allocation_count.load() == before);
}

TEST_CASE("voice: active clicks sound under the envelope, with or without the tone", "[clicks]") {
    Unit unit = *find_test_unit("grunt");
    unit.clicks = _settings(50.0);
    unit.clicks.level_db = -6.0;
    const auto render = [&](double tone_level) {
        unit.clicks.tone_level = tone_level;
        VoiceRenderer voice;
        voice.prepare(test::SAMPLE_RATE, 9);
        voice.start(unit, 0.0);
        std::vector<float> output(static_cast<std::size_t>(4.0 * test::SAMPLE_RATE));
        voice.render(output.data(), static_cast<int>(output.size()));
        return output;
    };
    const auto clicks_only = render(0.0);
    const auto with_tone = render(1.0);
    CHECK(test::rms(clicks_only) > 1e-3);
    CHECK(test::is_finite(with_tone));
    CHECK(with_tone != clicks_only);
    // Clicks only: silence between the clicks (20 ms apart, each 0.5 ms).
    CHECK(clicks_only[static_cast<std::size_t>(0.1 * test::SAMPLE_RATE + 480)] == 0.0f);
}

namespace {

// Voice render of a burst-pulse unit: contour from `base_hz` gliding by `semitones`, clicks of
// `length_s` only.
std::vector<float> _burst_pulse(double base_hz, double semitones, double seconds, double length_s) {
    Unit unit = *find_test_unit("grunt");
    unit.contour.base_hz = base_hz;
    unit.contour.duration_s = seconds;
    unit.contour.point_count = 2;
    unit.contour.points[0] = {0.0, 0.0, CurveShape::linear};
    unit.contour.points[1] = {1.0, semitones, CurveShape::linear};
    unit.contour.vibrato_depth_semitones = 0.0;
    unit.contour.jitter_fraction = 0.0;
    unit.contour.jump_rate_per_s = 0.0;
    unit.envelope.attack_s = 0.0;
    unit.clicks = _settings(1.0);
    unit.clicks.is_rate_from_pitch = true;
    unit.clicks.centre_hz = 1000.0;
    unit.clicks.length_s = length_s;
    VoiceRenderer voice;
    voice.prepare(test::SAMPLE_RATE, 2);
    voice.start(unit, 0.0);
    std::vector<float> output(static_cast<std::size_t>(seconds * test::SAMPLE_RATE));
    voice.render(output.data(), static_cast<int>(output.size()));
    return output;
}

}  // namespace

TEST_CASE("burst pulses: the spectral peak sits at the pitch within 0.5 %", "[clicks][burst]") {
    for (const double pitch : {300.0, 517.0, 800.0}) {
        const auto output = _burst_pulse(pitch, 0.0, 1.0, 0.001);
        const std::span<const float> middle(output.data() + 4800, 38400);
        INFO("pitch " << pitch);
        CHECK(test::strongest_frequency(middle, 0.8 * pitch, 1.2 * pitch, 0.5) == Catch::Approx(pitch).epsilon(0.005));
    }
}

TEST_CASE("burst pulses glide two octaves without a jump in the click spacing", "[clicks][burst]") {
    const auto output = _burst_pulse(200.0, 24.0, 2.0, 0.0002);   // 11-sample clicks, shorter than the 60-sample spacing
    // Onsets: first sample above a small threshold after the previous click has decayed.
    std::vector<int> onsets;
    for (int index = 1; index < static_cast<int>(output.size()); ++index) {
        const bool rising = std::abs(output[static_cast<std::size_t>(index)]) > 1e-4f;
        if (rising && (onsets.empty() || index - onsets.back() > 30)) onsets.push_back(index);
    }
    REQUIRE(onsets.size() > 100);
    double largest_step = 0.0;
    for (std::size_t index = 2; index < onsets.size(); ++index) {
        const double previous = onsets[index - 1] - onsets[index - 2];
        const double current = onsets[index] - onsets[index - 1];
        largest_step = std::max(largest_step, std::abs(current / previous - 1.0));
    }
    // Spacing 240 -> 60 samples over ~800 clicks; whole-sample onsets allow 1 sample in 60.
    CHECK(largest_step < 0.04);
    const double first = onsets[2] - onsets[1];
    const double last = onsets[onsets.size() - 1] - onsets[onsets.size() - 2];
    CHECK(first / last == Catch::Approx(4.0).epsilon(0.05));
}

TEST_CASE("N7c: a click body rings at its frequency and decays at its rate", "[clicks][body]") {
    ClickSettings settings = _settings(1.0);
    settings.centre_hz = 4000.0;
    settings.length_s = 0.001;
    settings.level_db = -6.0;
    settings.body_hz = 190.0;
    settings.body_decay_s = 0.02;
    settings.body_level_db = 6.0;
    ClickTrain train;
    train.prepare(test::SAMPLE_RATE, 1);
    train.start(settings, 0.5);
    const auto output = _render(train, 9600, 512);
    // The body is the strongest component below 1 kHz, at its frequency.
    const std::span<const float> tail(output.data() + 480, 4800);   // 10-110 ms: the click is over
    CHECK(test::strongest_frequency(tail, 100.0, 1000.0, 1.0) == Catch::Approx(190.0).epsilon(0.02));
    // Peak level: click peak -6 dB plus 6 dB = 0 dBFS (within the onset ramp's loss).
    const float body_peak = *std::max_element(tail.begin(), tail.end(), [](float a, float b) { return std::abs(a) < std::abs(b); });
    // The first peak after 10 ms lies within one period (5.3 ms) of it: between e^-0.76 and e^-0.5.
    CHECK(std::abs(body_peak) <= std::exp(-0.5) * 1.02);
    CHECK(std::abs(body_peak) >= std::exp(-0.76) * 0.98);
    // RMS over two windows one decay time apart falls by 1/e.
    const std::span<const float> early(output.data() + 960, 960);    // 20-40 ms
    const std::span<const float> late(output.data() + 1920, 960);    // 40-60 ms
    CHECK(test::rms(late) / test::rms(early) == Catch::Approx(std::exp(-1.0)).epsilon(0.05));
}

TEST_CASE("N7c: clicks with a body are block-size independent; without one nothing changes", "[clicks][body]") {
    ClickSettings settings = _settings(30.0);
    settings.jitter = 0.3;
    settings.body_hz = 400.0;
    settings.body_decay_s = 0.006;
    const auto render = [&settings](int block) {
        ClickTrain train;
        train.prepare(test::SAMPLE_RATE, 9);
        train.start(settings, 1.0);
        return _render(train, 52800, block);
    };
    const auto reference = render(512);
    for (const int block : {1, 32, 1013}) {
        CAPTURE(block);
        CHECK(render(block) == reference);
    }
    settings.body_hz = 0.0;
    const auto plain = render(512);
    settings.body_decay_s = 0.02;
    settings.body_level_db = 12.0;   // body fields are ignored while the body is off
    CHECK(render(512) == plain);
    CHECK(plain != reference);
}

TEST_CASE("N12g: clicks with a spread differ in colour and level, block-size independent", "[clicks][spread]") {
    ClickSettings settings = _settings(20.0);
    settings.jitter = 0.0;
    const auto render = [&settings](int block) {
        ClickTrain train;
        train.prepare(test::SAMPLE_RATE, 9);
        train.start(settings, 1.0);
        return _render(train, 52800, block);
    };
    const auto peaks = [](const std::vector<float>& output) {
        std::vector<float> result;
        for (int click = 0; click < 20; ++click) {
            const auto first = output.begin() + click * 2400;
            result.push_back(std::abs(*std::max_element(first, first + 1200, [](float a, float b) { return std::abs(a) < std::abs(b); })));
        }
        return result;
    };
    const auto plain = render(512);
    settings.level_spread_db = 20.0;
    settings.centre_spread = 1.0;
    const auto spread = render(512);
    const auto levels = peaks(spread);
    const float loudest = *std::max_element(levels.begin(), levels.end());
    const float quietest = *std::min_element(levels.begin(), levels.end());
    CHECK(loudest <= peaks(plain)[0] * 1.001f);
    CHECK(loudest / quietest > 3.0f);
    CHECK(loudest / quietest < 11.0f);   // 20 dB is a factor of 10
    for (const int block : {1, 32, 1013}) {
        CAPTURE(block);
        CHECK(render(block) == spread);
    }
    settings.level_spread_db = 0.0;
    settings.centre_spread = 0.0;
    CHECK(render(512) == plain);
}
