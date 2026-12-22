// WhaleVoice: profiles swap while rendering without clicks and without allocation in
// the audio path; output does not depend on the host block size. Allocations are counted by
// replacing the global operator new in this test executable.
#include "test_signals.hpp"

#include <whale_engine/whale_voice.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>
#include <span>
#include <vector>

namespace whale_engine::test {

std::atomic<long long> allocation_count{0};

}  // namespace whale_engine::test

using whale_engine::test::allocation_count;

#if defined(__GNUC__) && !defined(__clang__)
// GCC 13 inlines the replaced delete but not the new and then reports a mismatch that is none.
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

void* operator new(std::size_t size) {
    ++allocation_count;
    if (void* memory = std::malloc(size == 0 ? 1 : size)) return memory;
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

using namespace whale_engine;

// A short-unit profile so that many units pass in a few seconds.
std::unique_ptr<Profile> _profile(double base_hz, const ExcitationSettings& excitation = {}) {
    auto profile = std::make_unique<Profile>();
    profile->id = "test";
    profile->species.pitch_range_hz = {20.0, 5000.0};
    ProfileUnit unit;
    unit.id = "tone";
    unit.unit.excitation = excitation;
    unit.unit.contour.base_hz = base_hz;
    unit.unit.contour.duration_s = 0.4;
    unit.unit.envelope.attack_s = 0.05;
    unit.unit.envelope.release_s = 0.1;
    profile->units.push_back(unit);
    profile->phrases = {{"p", {0, 0}, {0.1, 0.2}}};
    profile->themes = {{"A", 0, 1, 2}};
    profile->song.order = {0};
    profile->song.pause_s = {0.2, 0.3};
    return profile;
}

std::vector<float> _render(WhaleVoice& voice, int samples, int block) {
    std::vector<float> left(static_cast<std::size_t>(samples));
    std::vector<float> right(left.size());
    std::vector<float> send(left.size());
    for (int done = 0; done < samples; done += block) {
        const int count = std::min(block, samples - done);
        voice.render(left.data() + done, right.data() + done, send.data() + done, count);
    }
    return left;
}

double _largest_step(const std::vector<float>& signal) {
    double largest = 0.0;
    for (std::size_t index = 1; index < signal.size(); ++index) {
        largest = std::max(largest, static_cast<double>(std::abs(signal[index] - signal[index - 1])));
    }
    return largest;
}

}  // namespace

TEST_CASE("output is identical for every host block size", "[whale_voice]") {
    const auto profile = _profile(300.0);
    std::vector<std::vector<float>> outputs;
    for (const int block : {64, 512, 1013}) {
        WhaleVoice voice;
        voice.prepare(test::SAMPLE_RATE, 42);
        voice.set_profile(profile.get());
        outputs.push_back(_render(voice, 48000 * 4, block));
    }
    CHECK(outputs[0] == outputs[1]);
    CHECK(outputs[0] == outputs[2]);
    CHECK(test::rms(outputs[0]) > 0.001);
}

TEST_CASE("profiles swap during rendering without clicks or allocation", "[whale_voice]") {
    ProfileExchange exchange;
    exchange.publish(_profile(300.0));
    WhaleVoice voice;
    voice.prepare(test::SAMPLE_RATE, 7);
    std::vector<float> left(512);
    std::vector<float> right(512);
    std::vector<float> send(512);
    std::vector<float> recording;
    recording.reserve(48000 * 12);
    long long audio_allocations = 0;
    for (int block = 0; block < 48000 * 12 / 512; ++block) {
        if (block % 150 == 75) exchange.publish(_profile(block % 300 == 75 ? 600.0 : 300.0));   // control thread
        if (block % 10 == 0) exchange.collect();
        std::fill(left.begin(), left.end(), 0.0F);
        const long long before = allocation_count.load();
        voice.set_profile(exchange.acquire());   // audio thread from here
        voice.render(left.data(), right.data(), send.data(), 512);
        audio_allocations += allocation_count.load() - before;
        recording.insert(recording.end(), left.begin(), left.end());
    }
    CHECK(audio_allocations == 0);
    CHECK(test::is_finite(recording));
    // A click is a sample step larger than the tones themselves produce: compare with
    // renders of each profile alone (no swap).
    double reference_step = 0.0;
    for (const double base_hz : {300.0, 600.0}) {
        const auto alone = _profile(base_hz);
        WhaleVoice reference;
        reference.prepare(test::SAMPLE_RATE, 7);
        reference.set_profile(alone.get());
        reference_step = std::max(reference_step, _largest_step(_render(reference, 48000 * 12, 512)));
    }
    CHECK(_largest_step(recording) < 1.25 * reference_step);
    CHECK(test::rms(recording) > 0.001);
}

TEST_CASE("the source mixture renders units, block sizes and unit starts without allocation", "[whale_voice][excitation]") {
    for (const MixingMode mixing : {MixingMode::sum, MixingMode::common_phase}) {
        ExcitationSettings excitation;
        excitation.amount = 0.7;
        excitation.mixing = mixing;
        const auto profile = _profile(300.0, excitation);
        std::vector<std::vector<float>> outputs;
        long long allocations = 0;
        for (const int block : {64, 512, 1013}) {
            WhaleVoice voice;
            voice.prepare(test::SAMPLE_RATE, 42);
            voice.set_profile(profile.get());
            const int samples = 48000 * 4;
            std::vector<float> left(static_cast<std::size_t>(samples));
            std::vector<float> right(left.size());
            std::vector<float> send(left.size());
            const long long before = allocation_count.load();
            for (int done = 0; done < samples; done += block) {
                const int count = std::min(block, samples - done);
                voice.render(left.data() + done, right.data() + done, send.data() + done, count);
            }
            allocations += allocation_count.load() - before;
            outputs.push_back(left);
        }
        CHECK(outputs[0] == outputs[1]);
        CHECK(outputs[0] == outputs[2]);
        CHECK(test::rms(outputs[0]) > 0.001);
        CHECK(test::is_finite(outputs[0]));
        CHECK(allocations == 0);
    }
}

TEST_CASE("profile exchange frees what it retires", "[whale_voice]") {
    ProfileExchange exchange;
    exchange.publish(_profile(300.0));
    const Profile* first = exchange.acquire();
    CHECK(first != nullptr);
    exchange.publish(_profile(400.0));
    CHECK(exchange.acquire() != first);
    exchange.publish(_profile(500.0));
    const Profile* held = exchange.acquire();   // retire slot still full: keeps the current one
    CHECK(held->units[0].unit.contour.base_hz == 400.0);
    exchange.collect();
    CHECK(exchange.acquire()->units[0].unit.contour.base_hz == 500.0);
}

TEST_CASE("bubble units (G7): switch off = silence of the same length, the song unchanged", "[whale_voice][bubbles]") {
    auto profile = _profile(300.0);
    ProfileUnit bubbles;
    bubbles.id = "bubbles";
    bubbles.unit.contour.duration_s = 2.0;
    bubbles.unit.bubbles.is_active = true;
    profile->units.push_back(bubbles);
    profile->phrases = {{"p", {0, 1}, {0.1, 0.2}}};
    struct Run {
        std::vector<float> output;
        std::vector<std::size_t> units;   // unit index per 32-sample block
        std::vector<bool> sounding;
    };
    const auto run = [&](bool is_bubbles_on, int block) {
        WhaleVoice voice;
        voice.prepare(test::SAMPLE_RATE, 42);
        VoiceSettings settings;
        settings.grammar.is_bubbles_on = is_bubbles_on;
        voice.set(settings);
        voice.set_profile(profile.get());
        Run result;
        std::vector<float> right(static_cast<std::size_t>(block));
        std::vector<float> send(right.size());
        const int samples = 48000 * 12;
        result.output.resize(static_cast<std::size_t>(samples));
        for (int done = 0; done < samples; done += block) {
            voice.render(result.output.data() + done, right.data(), send.data(), std::min(block, samples - done));
            result.units.push_back(voice.current_event().unit_index);
            result.sounding.push_back(voice.is_sounding());
        }
        return result;
    };
    const Run on = run(true, 32);
    const Run off = run(false, 32);
    CHECK(on.units == off.units);
    CHECK(on.sounding == off.sounding);
    CHECK(std::find(on.units.begin(), on.units.end(), 1) != on.units.end());
    CHECK(test::rms(on.output) > test::rms(off.output));
    // Off: well inside a bubble unit (0.6 s past its start, after tone tail and echoes) it is silent.
    for (std::size_t block = 1; block < off.units.size(); ++block) {
        if (off.units[block] != 1 || off.units[block - 1] == 1) continue;
        const std::size_t start = block * 32 + static_cast<std::size_t>(0.6 * test::SAMPLE_RATE);
        if (start + 24000 > off.output.size()) continue;
        const auto quiet = std::span<const float>(off.output).subspan(start, 24000);
        const auto busy = std::span<const float>(on.output).subspan(start, 24000);
        CHECK(test::rms(quiet) < 1e-5);
        CHECK(test::rms(busy) > 1e-3);
    }
    CHECK(run(true, 1013).output == on.output);
}

TEST_CASE("a swaying profile moves between the ears at its period, for any block size", "[whale_voice][sway]") {
    auto profile = _profile(300.0);
    profile->environment.sway_width = 0.8;
    profile->environment.sway_period_s = 8.0;
    const auto render = [&](int block) {
        WhaleVoice voice;
        voice.prepare(48000.0, 3);
        voice.set_profile(profile.get());
        std::vector<float> both(2 * 48000 * 8);
        std::vector<float> left(48000 * 8);
        std::vector<float> right(left.size());
        std::vector<float> send(left.size());
        const int samples = static_cast<int>(left.size());
        for (int done = 0; done < samples; done += block) {
            voice.render(left.data() + done, right.data() + done, send.data() + done, std::min(block, samples - done));
        }
        std::ranges::copy(left, both.begin());
        std::ranges::copy(right, both.begin() + samples);
        return both;
    };
    const auto both = render(512);
    CHECK(render(1013) == both);
    const auto balance = [&](std::size_t from_s) {   // right against left over two seconds
        const auto window = [&](std::size_t start) { return whale_engine::test::rms(std::span(both).subspan(start, 96000)); };
        return window(48000 * (8 + from_s)) / window(48000 * from_s);
    };
    CHECK(balance(1) > 1.5);         // right around 2 s
    CHECK(balance(5) < 1.0 / 1.5);   // left around 6 s
}
