// N21f slow pitch wander: the transposition follows a slow sine across calls, also inside a long
// call; without it the voice is unchanged; out-of-range values are refused.
// N21h: environment.levelDb trims the whole voice; 0 leaves it untouched.
#include <whale_engine/whale_voice.hpp>
#include <whale_profiles/profile_loader.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr double RATE = 48000.0;

// One steady 400 Hz sine call of 40 s, plain (no excitation, noise or drift), dry and close.
std::string _profile(const std::string& wander) {
    return R"({"schemaVersion": 1, "id": "w", "name": "w", "category": "baleen",
      "species": {"pitchRangeHz": [50, 2000], "audibleOctaves": 0},
      "units": [{"id": "hold", "contour": {"baseHz": 400, "durationS": 40, "jitter": 0,
                 "points": [[0, 0, "linear"], [1, 0, "linear"]]},
                 "envelope": {"attackS": 0.05, "releaseS": 0.1},
                 "spectrum": {"partials": 1, "detuneCents": 0, "driftDepth": 0, "microFmCents": 0}}],
      "phrases": [{"id": "p", "units": ["hold"], "gapsS": [0, 0]}],
      "themes": [{"id": "t", "phrase": "p", "repeat": [1, 1]}],
      "song": {"order": ["t"], "stayProbability": 1, "pauseS": [0, 0]},
      "environment": {"reverbS": 1, "noiseBed": 0, "distance": 0.05)" + wander + "}}";
}

std::vector<float> _render(const whale_engine::Profile& profile, double seconds) {
    whale_engine::WhaleVoice voice;
    voice.prepare(RATE, 3);
    voice.set_profile(&profile);
    std::vector<float> left(static_cast<std::size_t>(seconds * RATE));
    std::vector<float> right(left.size());
    std::vector<float> send(left.size());
    voice.render(left.data(), right.data(), send.data(), static_cast<int>(left.size()));
    return left;
}

// Frequency of a sine from its rising zero crossings in [start, start + length) seconds.
double _frequency(const std::vector<float>& signal, double start, double length) {
    const auto first = static_cast<std::size_t>(start * RATE);
    const auto last = static_cast<std::size_t>((start + length) * RATE);
    double first_crossing = -1.0;
    double last_crossing = -1.0;
    int crossings = 0;
    for (std::size_t index = first + 1; index < last; ++index) {
        if (signal[index - 1] >= 0.0F || signal[index] < 0.0F) continue;
        const double at = static_cast<double>(index) - signal[index] / (signal[index] - signal[index - 1]);
        if (first_crossing < 0.0) first_crossing = at; else ++crossings;
        last_crossing = at;
    }
    return crossings * RATE / (last_crossing - first_crossing);
}

}  // namespace

TEST_CASE("N21f: the pitch wanders slowly by its depth and period, off = unchanged", "[wander]") {
    const auto plain = whale_profiles::load_profile(_profile(""), "plain");
    const auto wandering = whale_profiles::load_profile(_profile(R"(, "pitchWanderSemitones": 3, "pitchWanderPeriodS": 20)"), "wander");
    REQUIRE(plain.profile);
    REQUIRE(wandering.profile);
    const std::vector<float> steady = _render(*plain.profile, 30.0);
    const std::vector<float> moving = _render(*wandering.profile, 30.0);
    std::vector<double> steady_hz;
    std::vector<double> moving_hz;
    for (double start = 1.0; start < 29.0; start += 0.5) {
        steady_hz.push_back(_frequency(steady, start, 0.25));
        moving_hz.push_back(_frequency(moving, start, 0.25));
    }
    // The plain voice sits a little below 400 Hz (its own pitch coupling); the wander moves around it.
    std::vector<double> sorted = steady_hz;
    std::sort(sorted.begin(), sorted.end());
    const double centre = sorted[sorted.size() / 2];
    for (const double hz : steady_hz) CHECK(hz == Catch::Approx(centre).epsilon(0.005));
    // +-3 semitones; the sine reaches both ends within 28 s of a 20 s period.
    CHECK(*std::max_element(moving_hz.begin(), moving_hz.end()) == Catch::Approx(centre * std::exp2(0.25)).epsilon(0.02));
    CHECK(*std::min_element(moving_hz.begin(), moving_hz.end()) == Catch::Approx(centre * std::exp2(-0.25)).epsilon(0.02));
    // Slow: neighbouring half seconds differ by far less than a semitone (no steps).
    for (std::size_t index = 1; index < moving_hz.size(); ++index) CHECK(std::abs(std::log2(moving_hz[index] / moving_hz[index - 1])) * 12.0 < 0.6);
}

TEST_CASE("N21f: pitch wander values out of range are refused", "[wander]") {
    CHECK_FALSE(whale_profiles::load_profile(_profile(R"(, "pitchWanderSemitones": 13)"), "deep").profile);
    CHECK_FALSE(whale_profiles::load_profile(_profile(R"(, "pitchWanderPeriodS": 2)"), "fast").profile);
}

TEST_CASE("N21h: environment.levelDb scales the voice and is range checked", "[profiles][level]") {
    const auto plain = whale_profiles::load_profile(_profile(""), "plain");
    const auto louder = whale_profiles::load_profile(_profile(R"(, "levelDb": 6.0206)"), "louder");
    REQUIRE(plain.profile);
    REQUIRE(louder.profile);
    const auto quiet = _render(*plain.profile, 2.0);
    const auto loud = _render(*louder.profile, 2.0);
    double largest_error = 0.0;
    for (std::size_t index = 0; index < quiet.size(); ++index) largest_error = std::max(largest_error, std::abs(loud[index] - 2.0 * quiet[index]));
    CHECK(largest_error < 1e-4);
    CHECK(*std::max_element(quiet.begin(), quiet.end()) > 0.01F);
    CHECK_FALSE(whale_profiles::load_profile(_profile(R"(, "levelDb": 25)"), "too_loud").profile);
}
