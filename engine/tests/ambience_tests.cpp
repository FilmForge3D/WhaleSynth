// Ambience (T9e parts 1-3): wobble level calibration, spectrum against the numbers of the Python
// prototype, low-pass slope, block-size independence,
// accumulation, silence at -120 dB, determinism, no allocation after prepare(); bubbles and
// bursts: rates against the prototype, energy above the low-pass only while they sound, pool;
// background layer: spectrum against the PMEL table, skirts, level, off = part-2 output, independence.
#include "test_signals.hpp"

#include <whale_engine/ambience.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

constexpr double WELCH_SIZE = 8192;   // same segment length as the prototype's measurement

struct Rendering {
    std::vector<float> left;
    std::vector<float> right;
};

// The wobble measurements below need the wobble alone, so the events are off unless asked for.
Rendering _render(std::uint64_t seed, int samples, int block, float events_rate_scale = 0.0F, float level_db = -54.0F,
                  float background_level_db = AMBIENCE_SILENT_DB) {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, seed);
    ambience.set({level_db, events_rate_scale, background_level_db});
    Rendering result{std::vector<float>(static_cast<std::size_t>(samples)), std::vector<float>(static_cast<std::size_t>(samples))};
    for (int done = 0; done < samples; done += block) {
        const int count = std::min(block, samples - done);
        ambience.process(result.left.data() + done, result.right.data() + done, count);
    }
    return result;
}

void _fft(std::vector<std::complex<double>>& data) {
    const std::size_t size = data.size();
    for (std::size_t index = 1, other = 0; index < size; ++index) {
        std::size_t bit = size >> 1;
        for (; other & bit; bit >>= 1) other ^= bit;
        other ^= bit;
        if (index < other) std::swap(data[index], data[other]);
    }
    for (std::size_t length = 2; length <= size; length <<= 1) {
        const std::complex<double> step = std::polar(1.0, -2.0 * std::numbers::pi / static_cast<double>(length));
        for (std::size_t start = 0; start < size; start += length) {
            std::complex<double> factor = 1.0;
            for (std::size_t offset = 0; offset < length / 2; ++offset, factor *= step) {
                const std::complex<double> even = data[start + offset];
                const std::complex<double> odd = data[start + offset + length / 2] * factor;
                data[start + offset] = even + odd;
                data[start + offset + length / 2] = even - odd;
            }
        }
    }
}

// Welch power spectral density (Hann, 50 % overlap), summed per bin into `power_per_bin`
// (power in the bin = density x bin width, scaled like scipy.signal.welch).
std::vector<double> _welch_bin_power(const std::vector<float>& signal) {
    const auto size = static_cast<std::size_t>(WELCH_SIZE);
    std::vector<double> window(size);
    double window_energy = 0.0;
    for (std::size_t index = 0; index < size; ++index) {
        window[index] = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(index) / static_cast<double>(size));
        window_energy += window[index] * window[index];
    }
    std::vector<double> power(size / 2 + 1, 0.0);
    int segments = 0;
    std::vector<std::complex<double>> buffer(size);
    for (std::size_t start = 0; start + size <= signal.size(); start += size / 2, ++segments) {
        for (std::size_t index = 0; index < size; ++index) buffer[index] = signal[start + index] * window[index];
        _fft(buffer);
        for (std::size_t bin = 0; bin < power.size(); ++bin) {
            const double scale = (bin == 0 || bin == size / 2) ? 1.0 : 2.0;
            power[bin] += scale * std::norm(buffer[bin]) / (test::SAMPLE_RATE * window_energy);
        }
    }
    const double bin_width = test::SAMPLE_RATE / WELCH_SIZE;
    for (double& value : power) value *= bin_width / segments;
    return power;
}

double _band_db(const std::vector<double>& bin_power, double low_hz, double high_hz) {
    const double bin_width = test::SAMPLE_RATE / WELCH_SIZE;
    double sum = 0.0;
    for (std::size_t bin = 0; bin < bin_power.size(); ++bin) {
        const double hz = static_cast<double>(bin) * bin_width;
        if (hz >= low_hz && hz < high_hz) sum += bin_power[bin];
    }
    return 10.0 * std::log10(sum + 1e-30);
}

// Two seeds of two minutes: the swell has periods up to 20 s, so one short run scatters by a dB.
struct Measurement {
    double stereo_power = 0.0;       // mean over seeds and both channels
    std::vector<double> left_bins;   // mean Welch bin power of the left channel
};

const Measurement& _measurement() {
    static const Measurement measurement = [] {
        Measurement result;
        const std::vector<std::uint64_t> seeds = {1, 2};
        for (const std::uint64_t seed : seeds) {
            const Rendering rendering = _render(seed, 48000 * 120, 512);
            const double left = test::rms(rendering.left);
            const double right = test::rms(rendering.right);
            result.stereo_power += 0.5 * (left * left + right * right) / static_cast<double>(seeds.size());
            const std::vector<double> bins = _welch_bin_power(rendering.left);
            if (result.left_bins.empty()) result.left_bins.assign(bins.size(), 0.0);
            for (std::size_t bin = 0; bin < bins.size(); ++bin) result.left_bins[bin] += bins[bin] / static_cast<double>(seeds.size());
        }
        return result;
    }();
    return measurement;
}

}  // namespace

TEST_CASE("the wobble has the requested stereo RMS", "[ambience]") {
    const double level_db = 10.0 * std::log10(_measurement().stereo_power);
    INFO("measured " << level_db << " dBFS");
    CHECK(std::abs(level_db - (-54.0)) < 1.0);
}

TEST_CASE("the wobble spectrum matches the prototype's band levels", "[ambience]") {
    // docs/ozean-atmo.md section 8: wobble alone, seed 1, 180 s, Welch 8192, channel 0.
    const std::vector<double>& bins = _measurement().left_bins;
    const double low = _band_db(bins, 30.0, 300.0);
    const double middle = _band_db(bins, 300.0, 800.0);
    const double high = _band_db(bins, 800.0, 6000.0);
    INFO("30-300 " << low << ", 300-800 " << middle << ", 800-6000 " << high);
    CHECK(std::abs(low - (-56.9)) < 2.0);
    CHECK(std::abs(middle - (-63.3)) < 2.0);
    CHECK(std::abs(high - (-77.0)) < 3.0);
}

TEST_CASE("nothing above 1.5 kHz beyond the low-pass slope", "[ambience]") {
    const std::vector<double>& bins = _measurement().left_bins;
    const double middle = _band_db(bins, 300.0, 800.0);
    const double above = _band_db(bins, 1500.0, 6000.0);
    INFO("300-800 " << middle << ", 1500-6000 " << above);
    // 4th order at 800 Hz is 22 dB down at 1.5 kHz and falls 24 dB per octave on top of the
    // 6 dB per octave of the 500 Hz one-pole and the 1/f slope.
    CHECK(above < middle - 30.0);
}

TEST_CASE("output is identical for every host block size", "[ambience]") {
    const Rendering reference = _render(42, 48000 * 10, 512, 4.0F);
    for (const int block : {1, 64, 1013}) {
        const Rendering other = _render(42, 48000 * 10, block, 4.0F);
        INFO("block " << block);
        CHECK(other.left == reference.left);
        CHECK(other.right == reference.right);
    }
    CHECK(test::rms(reference.left) > 0.0001);
    CHECK(test::is_finite(reference.left));
}

TEST_CASE("the two channels differ and seeds differ, a seed repeats", "[ambience]") {
    const Rendering first = _render(1, 48000, 512);
    const Rendering again = _render(1, 48000, 512);
    const Rendering other = _render(2, 48000, 512);
    CHECK(first.left == again.left);
    CHECK(first.left != first.right);
    CHECK(first.left != other.left);
}

TEST_CASE("reset returns to the state after prepare", "[ambience]") {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 5);
    std::vector<float> first_left(4800);
    std::vector<float> first_right(4800);
    ambience.process(first_left.data(), first_right.data(), 4800);
    ambience.reset();
    std::vector<float> again_left(4800);
    std::vector<float> again_right(4800);
    ambience.process(again_left.data(), again_right.data(), 4800);
    CHECK(first_left == again_left);
    CHECK(first_right == again_right);
}

TEST_CASE("process accumulates into the buffers", "[ambience]") {
    const Rendering alone = _render(3, 4800, 512);
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 3);
    ambience.set({-54.0F, 0.0F});
    std::vector<float> left(4800, 0.5F);
    std::vector<float> right(4800, 0.5F);
    ambience.process(left.data(), right.data(), 4800);
    double largest_difference = 0.0;
    for (std::size_t index = 0; index < left.size(); ++index) {
        largest_difference = std::max(largest_difference, static_cast<double>(std::abs(left[index] - 0.5F - alone.left[index])));
    }
    CHECK(largest_difference < 1e-6);
}

TEST_CASE("a level of -120 dB leaves the buffers untouched", "[ambience]") {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 1);
    ambience.set({AMBIENCE_SILENT_DB});
    std::vector<float> left(4800, 0.25F);
    std::vector<float> right(4800, -0.25F);
    ambience.process(left.data(), right.data(), 4800);
    CHECK(left == std::vector<float>(4800, 0.25F));
    CHECK(right == std::vector<float>(4800, -0.25F));
}

TEST_CASE("a level change ramps without a click", "[ambience]") {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 1);
    std::vector<float> left(48000);
    std::vector<float> right(48000);
    ambience.process(left.data(), right.data(), 24000);
    ambience.set({-30.0F});
    ambience.process(left.data() + 24000, right.data() + 24000, 24000);
    double largest_step = 0.0;
    double peak = 0.0;
    for (std::size_t index = 1; index < left.size(); ++index) {
        largest_step = std::max(largest_step, static_cast<double>(std::abs(left[index] - left[index - 1])));
        peak = std::max(peak, static_cast<double>(std::abs(left[index])));
    }
    // The wobble is low-pass filtered at 800 Hz: a step per sample stays a fraction of its peak.
    CHECK(largest_step < 0.5 * peak);
}

TEST_CASE("no allocation after prepare", "[ambience]") {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 9);
    std::vector<float> left(1013);
    std::vector<float> right(1013);
    const long long before = test::allocation_count.load();
    for (int block = 0; block < 200; ++block) {
        if (block % 50 == 25) ambience.set({-48.0F + static_cast<float>(block) / 100.0F, 20.0F});
        ambience.process(left.data(), right.data(), 1013);
    }
    CHECK(test::allocation_count.load() == before);
}

TEST_CASE("single bubbles and bursts arrive at the prototype's rates", "[ambience][events]") {
    // 45 bubbles and 2 bursts per minute at scale 1; the swell clusters the bubbles, so the count of
    // one seed scatters by about a quarter at this length: twenty seeds of 40 s at the maximum rate (4x) (12 kHz
    // keeps the test short; the rates do not depend on the sample rate).
    constexpr double SCALE = 4.0;
    constexpr int SEEDS = 20;
    constexpr double SECONDS = 40.0;
    constexpr double RATE_HZ = 12000.0;
    std::uint64_t bubbles = 0;
    std::uint64_t bursts = 0;
    std::uint64_t dropped = 0;
    for (std::uint64_t seed = 1; seed <= SEEDS; ++seed) {
        Ambience ambience;
        ambience.prepare(RATE_HZ, seed);
        ambience.set({-54.0F, static_cast<float>(SCALE)});
        std::vector<float> left(512);
        std::vector<float> right(512);
        for (int done = 0; done < static_cast<int>(RATE_HZ * SECONDS); done += 512) ambience.process(left.data(), right.data(), 512);
        bubbles += ambience.bubbles_started();
        bursts += ambience.bursts_started();
        dropped += ambience.events_dropped();
    }
    const double minutes = SEEDS * SECONDS / 60.0;
    const double bubble_error = static_cast<double>(bubbles) / (45.0 * SCALE * minutes) - 1.0;
    const double burst_error = static_cast<double>(bursts) / (2.0 * SCALE * minutes) - 1.0;
    INFO(bubbles << " bubbles, " << bursts << " bursts, " << dropped << " dropped");
    CHECK(std::abs(bubble_error) < 0.25);
    CHECK(std::abs(burst_error) < 0.25);
}

TEST_CASE("the event pool never fills at the prototype rates", "[ambience][events]") {
    // Ten minutes at the default rate (12 kHz as above): no bubble or burst is skipped.
    std::uint64_t dropped = 0;
    for (std::uint64_t seed = 1; seed <= 5; ++seed) {
        Ambience ambience;
        ambience.prepare(12000.0, seed);
        std::vector<float> left(512);
        std::vector<float> right(512);
        for (int done = 0; done < 12000 * 120; done += 512) ambience.process(left.data(), right.data(), 512);
        dropped += ambience.events_dropped();
    }
    CHECK(dropped == 0);
}

TEST_CASE("events add energy above the wobble's low-pass only while they sound", "[ambience][events]") {
    const int samples = 48000 * 30;
    const Rendering wobble = _render(1, samples, 512, 0.0F);
    const Rendering both = _render(1, samples, 512, 2.0F);
    std::size_t silent = 0;
    for (std::size_t index = 0; index < both.left.size(); ++index) silent += (both.left[index] == wobble.left[index]);
    const double silent_share = static_cast<double>(silent) / static_cast<double>(samples);
    INFO("untouched share of the samples " << silent_share);
    // The events are added to the wobble and nothing else moves: outside them the output is bit-identical.
    CHECK(silent_share > 0.3);
    CHECK(silent_share < 0.999);
    double band_with = 0.0;
    double band_without = 0.0;
    for (const double hz : {1500.0, 2000.0, 2500.0, 3000.0}) {
        band_with += test::goertzel_power(both.left, hz);
        band_without += test::goertzel_power(wobble.left, hz);
    }
    INFO("1.5-3 kHz power ratio " << 10.0 * std::log10(band_with / band_without) << " dB");
    CHECK(band_with > 4.0 * band_without);
}

TEST_CASE("the events' power sits where the prototype puts it relative to the wobble", "[ambience][events]") {
    // ocean.generate, seeds 1-20 of 120 s: bubbles -9.1 dB, bursts -14.9 dB, both -8.1 dB re the
    // wobble (mean power). Here ten seeds of 120 s at 12 kHz give -9.1 dB (seeds 11-40: -7.6 dB);
    // the bursts are lumpy, hence the margin.
    double events_power = 0.0;
    double wobble_power = 0.0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        Ambience with;
        Ambience without;
        with.prepare(12000.0, seed);
        without.prepare(12000.0, seed);
        with.set({-54.0F, 1.0F});
        without.set({-54.0F, 0.0F});
        const Rendering both = [&with] {
            Rendering result{std::vector<float>(12000 * 120), std::vector<float>(12000 * 120)};
            with.process(result.left.data(), result.right.data(), 12000 * 120);
            return result;
        }();
        Rendering alone{std::vector<float>(12000 * 120), std::vector<float>(12000 * 120)};
        without.process(alone.left.data(), alone.right.data(), 12000 * 120);
        for (std::size_t index = 0; index < both.left.size(); ++index) {
            const double difference_left = both.left[index] - alone.left[index];
            const double difference_right = both.right[index] - alone.right[index];
            events_power += difference_left * difference_left + difference_right * difference_right;
            wobble_power += static_cast<double>(alone.left[index]) * alone.left[index] +
                            static_cast<double>(alone.right[index]) * alone.right[index];
        }
    }
    const double ratio_db = 10.0 * std::log10(events_power / wobble_power);
    INFO("events " << ratio_db << " dB re the wobble (stereo)");
    CHECK(std::abs(ratio_db - (-5.1)) < 2.0);  // -8.1 prototype + 3 dB (listening decision 2026-12-04)
}

TEST_CASE("events are deterministic per seed and return after reset", "[ambience][events]") {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 11);
    ambience.set({-54.0F, AMBIENCE_BUBBLES_MAX});
    const auto run = [&ambience] {
        Rendering result{std::vector<float>(48000 * 30), std::vector<float>(48000 * 30)};
        ambience.process(result.left.data(), result.right.data(), 48000 * 30);
        return result;
    };
    const Rendering first = run();
    const std::uint64_t bubbles = ambience.bubbles_started();
    const std::uint64_t bursts = ambience.bursts_started();
    CHECK(bubbles > 50);
    CHECK(bursts > 0);
    ambience.reset();
    const Rendering again = run();
    CHECK(again.left == first.left);
    CHECK(again.right == first.right);
    CHECK(ambience.bubbles_started() == bubbles);
    CHECK(ambience.bursts_started() == bursts);
    const Rendering other = _render(12, 48000 * 30, 512, AMBIENCE_BUBBLES_MAX);
    CHECK(other.left != first.left);
}

TEST_CASE("events at a scale of zero start nothing", "[ambience][events]") {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 2);
    ambience.set({-54.0F, 0.0F});
    std::vector<float> left(48000 * 5);
    std::vector<float> right(48000 * 5);
    ambience.process(left.data(), right.data(), 48000 * 5);
    CHECK(ambience.bubbles_started() == 0);
    CHECK(ambience.bursts_started() == 0);
}

TEST_CASE("with the background layer off the output is the part-2 output bit for bit", "[ambience][background]") {
    // Golden value of the engine before the layer existed (T9e part 2, commit f09e636): seed 7, 2 s, events x4; re-recorded 2026-12-04 when the events became 3 dB louder (layer off = nothing else moved).
    const Rendering rendering = _render(7, 48000 * 2, 512, 4.0F);
    INFO("hash " << test::fnv_hash(rendering.left) << " / " << test::fnv_hash(rendering.right));
    // The golden values were recorded with MSVC; libm differs from GCC's in the last bits, so GCC
    // has its own (recorded at commit 0277c67, ambience code unchanged since the values above).
#if defined(_MSC_VER)
    CHECK(test::fnv_hash(rendering.left) == 13581080758603366489ULL);
    CHECK(test::fnv_hash(rendering.right) == 15324965545488750831ULL);
#else
    CHECK(test::fnv_hash(rendering.left) == 10167656594775433521ULL);
    CHECK(test::fnv_hash(rendering.right) == 3805060039631158046ULL);
#endif
}

namespace {

// ocean.py BACKGROUND_SHAPE_DB: density in dB over Hz, joined linearly in Hz, -80 dB outside.
constexpr std::array<std::array<double, 2>, 18> BACKGROUND_TABLE = {{
    {56.0, -80.0}, {62.0, -60.0}, {68.0, -48.0}, {74.0, -34.0}, {80.0, -18.0}, {86.0, -5.5},
    {92.0, -1.2}, {100.0, 0.0}, {400.0, -1.0}, {441.0, -2.2}, {455.0, -6.6}, {470.0, -14.5},
    {485.0, -20.5}, {498.0, -26.0}, {500.0, -33.0}, {502.0, -46.0}, {506.0, -54.0}, {540.0, -80.0},
}};

double _table_density(double hz) {
    if (hz <= BACKGROUND_TABLE.front()[0] || hz >= BACKGROUND_TABLE.back()[0]) return std::pow(10.0, -8.0);
    for (std::size_t index = 1; index < BACKGROUND_TABLE.size(); ++index) {
        if (hz <= BACKGROUND_TABLE[index][0]) {
            const auto& low = BACKGROUND_TABLE[index - 1];
            const auto& high = BACKGROUND_TABLE[index];
            const double db = low[1] + (high[1] - low[1]) * (hz - low[0]) / (high[0] - low[0]);
            return std::pow(10.0, db / 10.0);
        }
    }
    return 0.0;
}

// The layer alone: output with it minus output without it (same seed, wobble at -54 dBFS, events off).
Rendering _layer(std::uint64_t seed, int samples, int block, float background_db, float events_rate_scale = 0.0F) {
    Rendering with = _render(seed, samples, block, events_rate_scale, -54.0F, background_db);
    const Rendering without = _render(seed, samples, block, events_rate_scale);
    for (std::size_t index = 0; index < with.left.size(); ++index) {
        with.left[index] -= without.left[index];
        with.right[index] -= without.right[index];
    }
    return with;
}

double _stereo_db(const Rendering& rendering) {
    const double left = test::rms(rendering.left);
    const double right = test::rms(rendering.right);
    return 10.0 * std::log10(0.5 * (left * left + right * right));
}

struct BackgroundMeasurement {
    std::vector<double> left_bins;
    double stereo_db = 0.0;
};

const BackgroundMeasurement& _background_measurement() {
    static const BackgroundMeasurement measurement = [] {
        const Rendering layer = _layer(1, 48000 * 120, 512, AMBIENCE_BACKGROUND_PMEL_DB);
        return BackgroundMeasurement{_welch_bin_power(layer.left), _stereo_db(layer)};
    }();
    return measurement;
}

}  // namespace

TEST_CASE("the background layer has the requested stereo RMS", "[ambience][background]") {
    // Wobble level -54 dBFS plus the PMEL offset = -34.1 dBFS; the NOAA offset gives -62.3 dBFS.
    CHECK(std::abs(_background_measurement().stereo_db - (-54.0 + AMBIENCE_BACKGROUND_PMEL_DB)) < 0.3);
    const double noaa_db = _stereo_db(_layer(2, 48000 * 60, 512, AMBIENCE_BACKGROUND_NOAA_DB));
    INFO("NOAA level " << noaa_db << " dBFS");
    CHECK(std::abs(noaa_db - (-54.0 + AMBIENCE_BACKGROUND_NOAA_DB)) < 0.3);
}

TEST_CASE("the background spectrum follows the PMEL table within 1 dB in 100-400 Hz", "[ambience][background]") {
    const BackgroundMeasurement& measurement = _background_measurement();
    double total = 0.0;
    for (double hz = 0.0; hz < 24000.0; hz += 0.05) total += _table_density(hz) * 0.05;
    const double bin_width = test::SAMPLE_RATE / WELCH_SIZE;
    const double level_power = std::pow(10.0, measurement.stereo_db / 10.0);
    double worst = 0.0;
    for (double low = 100.0; low < 400.0; low += 30.0) {
        double expected = 0.0;
        for (std::size_t bin = 0; bin < measurement.left_bins.size(); ++bin) {
            const double hz = static_cast<double>(bin) * bin_width;
            if (hz >= low && hz < low + 30.0) expected += level_power * _table_density(hz) / total * bin_width;
        }
        const double deviation = _band_db(measurement.left_bins, low, low + 30.0) - 10.0 * std::log10(expected);
        worst = std::max(worst, std::abs(deviation));
    }
    INFO("largest band deviation " << worst << " dB");
    CHECK(worst < 1.0);
}

TEST_CASE("the background skirts fall steeply outside the band", "[ambience][background]") {
    const std::vector<double>& bins = _background_measurement().left_bins;
    const double bin_width = test::SAMPLE_RATE / WELCH_SIZE;
    const auto density_db = [&](double low, double high) {
        return _band_db(bins, low, high) - 10.0 * std::log10((high - low) / bin_width);
    };
    const double passband = density_db(100.0, 400.0);
    INFO("30-56 Hz " << density_db(30.0, 56.0) - passband << ", 60-70 Hz " << density_db(60.0, 70.0) - passband << ", 520-1000 Hz "
                     << density_db(520.0, 1000.0) - passband << ", 1-24 kHz " << density_db(1000.0, 24000.0) - passband);
    CHECK(density_db(60.0, 70.0) < passband - 40.0);
    CHECK(density_db(30.0, 56.0) < passband - 50.0);
    CHECK(density_db(520.0, 1000.0) < passband - 55.0);
    CHECK(density_db(1000.0, 24000.0) < passband - 60.0);
}

TEST_CASE("the two background channels are independent", "[ambience][background]") {
    const Rendering layer = _layer(3, 48000 * 30, 512, 0.0F);
    double cross = 0.0;
    for (std::size_t index = 0; index < layer.left.size(); ++index) cross += static_cast<double>(layer.left[index]) * layer.right[index];
    const double left = test::rms(layer.left);
    const double right = test::rms(layer.right);
    const double correlation = cross / (static_cast<double>(layer.left.size()) * left * right);
    INFO("correlation " << correlation);
    CHECK(std::abs(correlation) < 0.02);
}

TEST_CASE("the background layer does not move the wobble or the events", "[ambience][background]") {
    const Rendering quiet = _layer(4, 48000 * 5, 512, 10.0F, 0.0F);
    const Rendering busy = _layer(4, 48000 * 5, 512, 10.0F, 20.0F);
    double largest = 0.0;
    for (std::size_t index = 0; index < quiet.left.size(); ++index) {
        largest = std::max(largest, static_cast<double>(std::abs(quiet.left[index] - busy.left[index])));
    }
    // Only the float rounding of (events + layer) - events remains.
    CHECK(largest < 1e-6);
}

TEST_CASE("output with the background layer is identical for every host block size", "[ambience][background]") {
    const Rendering reference = _render(42, 48000 * 10, 512, 4.0F, -54.0F, 10.0F);
    for (const int block : {1, 64, 1013}) {
        const Rendering other = _render(42, 48000 * 10, block, 4.0F, -54.0F, 10.0F);
        INFO("block " << block);
        CHECK(other.left == reference.left);
        CHECK(other.right == reference.right);
    }
    CHECK(reference.left != _render(42, 48000 * 10, 512, 4.0F).left);
    CHECK(test::is_finite(reference.left));
}

TEST_CASE("the background layer is deterministic per seed and returns after reset", "[ambience][background]") {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 6);
    ambience.set({-54.0F, 0.0F, 15.0F});
    const auto run = [&ambience] {
        Rendering result{std::vector<float>(48000), std::vector<float>(48000)};
        ambience.process(result.left.data(), result.right.data(), 48000);
        return result;
    };
    const Rendering first = run();
    ambience.reset();
    const Rendering again = run();
    CHECK(again.left == first.left);
    CHECK(again.right == first.right);
    CHECK(_layer(6, 48000, 512, 15.0F).left != _layer(7, 48000, 512, 15.0F).left);
}

TEST_CASE("switching the layer off ramps within a tick and then leaves the output as without it", "[ambience][background]") {
    Ambience with;
    with.prepare(test::SAMPLE_RATE, 8);
    with.set({-54.0F, 0.0F, 20.0F});
    Ambience without;
    without.prepare(test::SAMPLE_RATE, 8);
    without.set({-54.0F, 0.0F});
    std::vector<float> with_left(48000);
    std::vector<float> with_right(48000);
    std::vector<float> without_left(48000);
    std::vector<float> without_right(48000);
    with.process(with_left.data(), with_right.data(), 24000);
    without.process(without_left.data(), without_right.data(), 24000);
    with.set({-54.0F, 0.0F, AMBIENCE_SILENT_DB});
    with.process(with_left.data() + 24000, with_right.data() + 24000, 24000);
    without.process(without_left.data() + 24000, without_right.data() + 24000, 24000);
    CHECK(with_left[23000] != without_left[23000]);
    // 32 samples (one control tick) after the switch the layer is gone exactly.
    CHECK(std::equal(with_left.begin() + 24032, with_left.end(), without_left.begin() + 24032));
    CHECK(std::equal(with_right.begin() + 24032, with_right.end(), without_right.begin() + 24032));
    double largest_step = 0.0;
    for (std::size_t index = 23990; index < 24070; ++index) {
        largest_step = std::max(largest_step, static_cast<double>(std::abs(with_left[index] - with_left[index - 1])));
    }
    // A hard cut of the layer would jump by its peak; the ramp spreads it over 32 samples.
    CHECK(largest_step < 0.1 * 4.0 * test::rms(std::span<const float>(with_left.data(), 24000)));
}

TEST_CASE("no allocation after prepare with the background layer on", "[ambience][background]") {
    Ambience ambience;
    ambience.prepare(test::SAMPLE_RATE, 9);
    ambience.set({-54.0F, 1.0F, AMBIENCE_BACKGROUND_PMEL_DB});
    std::vector<float> left(1013);
    std::vector<float> right(1013);
    const long long before = test::allocation_count.load();
    for (int block = 0; block < 200; ++block) {
        if (block % 50 == 25) ambience.set({-50.0F, 1.0F, static_cast<float>(block % 100) - 20.0F});
        ambience.process(left.data(), right.data(), 1013);
    }
    CHECK(test::allocation_count.load() == before);
}

TEST_CASE("the background layer works at other sample rates", "[ambience][background]") {
    for (const double rate : {22050.0, 44100.0, 96000.0}) {
        Ambience ambience;
        ambience.prepare(rate, 1);
        ambience.set({-54.0F, 0.0F, 0.0F});
        std::vector<float> left(static_cast<std::size_t>(rate * 20.0));
        std::vector<float> right(left.size());
        ambience.process(left.data(), right.data(), static_cast<int>(left.size()));
        Ambience wobble;
        wobble.prepare(rate, 1);
        wobble.set({-54.0F, 0.0F});
        std::vector<float> reference(left.size());
        std::vector<float> reference_right(left.size());
        wobble.process(reference.data(), reference_right.data(), static_cast<int>(left.size()));
        for (std::size_t index = 0; index < left.size(); ++index) left[index] -= reference[index];
        INFO("rate " << rate << " level " << 20.0 * std::log10(test::rms(left)));
        CHECK(std::abs(20.0 * std::log10(test::rms(left)) - (-54.0)) < 0.5);
        CHECK(test::is_finite(left));
    }
}

TEST_CASE("the bubble scale is clamped to 0..4", "[ambience][controls]") {
    const Rendering at_maximum = _render(3, 48000 * 4, 512, AMBIENCE_BUBBLES_MAX);
    const Rendering above = _render(3, 48000 * 4, 512, 100.0F);
    CHECK(above.left == at_maximum.left);
    CHECK(above.right == at_maximum.right);
    const Rendering none = _render(3, 48000 * 4, 512, 0.0F);
    const Rendering below = _render(3, 48000 * 4, 512, -2.0F);
    CHECK(below.left == none.left);
    CHECK(at_maximum.left != none.left);
}
