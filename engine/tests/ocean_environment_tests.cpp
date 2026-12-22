// OceanEnvironment: measured RT60 within ±15 % of the setting, dense impulse response
// (no metallic ringing), noise bed and shrimp clicks present and bounded.
#include "test_signals.hpp"

#include <whale_engine/ocean_environment.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <vector>

namespace {

using namespace whale_engine;

// Mono impulse response (left + right) of the reverb alone, `seconds` long.
std::vector<float> _impulse_response(double reverb_s, double seconds) {
    OceanEnvironment ocean;
    ocean.prepare(test::SAMPLE_RATE, 1);
    OceanSettings settings;
    settings.reverb_s = reverb_s;
    settings.noise_bed = 0.0;
    ocean.set(settings);
    std::vector<float> response(static_cast<std::size_t>(seconds * test::SAMPLE_RATE));
    for (std::size_t index = 0; index < response.size(); ++index) {
        float left = 0.0F;
        float right = 0.0F;
        ocean.process(index == 0 ? 1.0F : 0.0F, left, right);
        response[index] = left + right;
    }
    return response;
}

// RT60 from the Schroeder decay curve: time from -5 dB to -35 dB, times two.
double _rt60(const std::vector<float>& response) {
    std::vector<double> remaining(response.size() + 1, 0.0);
    for (std::size_t index = response.size(); index-- > 0;) {
        remaining[index] = remaining[index + 1] + static_cast<double>(response[index]) * response[index];
    }
    const auto time_at = [&](double decibels) {
        const double level = remaining[0] * std::pow(10.0, decibels / 10.0);
        std::size_t index = 0;
        while (index < response.size() && remaining[index] > level) ++index;
        return static_cast<double>(index) / test::SAMPLE_RATE;
    };
    return 2.0 * (time_at(-35.0) - time_at(-5.0));
}

// Normalised echo density (Abel & Huang 2006) of a window: share of samples beyond one
// standard deviation, divided by the Gaussian share 0.3173. ~1 = diffuse, low = sparse echoes.
double _echo_density(const std::vector<float>& response, std::size_t start, std::size_t length) {
    double energy = 0.0;
    for (std::size_t index = start; index < start + length; ++index) energy += response[index] * response[index];
    const double deviation = std::sqrt(energy / static_cast<double>(length));
    std::size_t beyond = 0;
    for (std::size_t index = start; index < start + length; ++index) beyond += std::abs(response[index]) > deviation;
    return static_cast<double>(beyond) / static_cast<double>(length) / 0.3173;
}

}  // namespace

TEST_CASE("measured RT60 matches the setting within 15 percent", "[ocean]") {
    const double reverb_s = GENERATE(4.0, 6.0, 8.0);
    const auto response = _impulse_response(reverb_s, 1.5 * reverb_s);
    const double measured = _rt60(response);
    INFO("set " << reverb_s << " s, measured " << measured << " s");
    CHECK(std::abs(measured / reverb_s - 1.0) < 0.15);
    CHECK(test::is_finite(response));
}

TEST_CASE("impulse response is dense, not metallic", "[ocean]") {
    const auto response = _impulse_response(6.0, 1.0);
    const auto window = static_cast<std::size_t>(0.05 * test::SAMPLE_RATE);
    CHECK(_echo_density(response, static_cast<std::size_t>(0.3 * test::SAMPLE_RATE), window) > 0.8);
    CHECK(_echo_density(response, static_cast<std::size_t>(0.6 * test::SAMPLE_RATE), window) > 0.8);
}

TEST_CASE("high frequencies decay faster than low ones (dark)", "[ocean]") {
    const auto response = _impulse_response(6.0, 3.0);
    const std::span late(response.data() + static_cast<std::size_t>(2.0 * test::SAMPLE_RATE), 24000);
    const std::span early(response.data() + static_cast<std::size_t>(0.2 * test::SAMPLE_RATE), 24000);
    const double low_ratio = test::goertzel_power(late, 200.0) / test::goertzel_power(early, 200.0);
    const double high_ratio = test::goertzel_power(late, 6000.0) / test::goertzel_power(early, 6000.0);
    CHECK(high_ratio < 0.1 * low_ratio);
}

TEST_CASE("noise bed and shrimp clicks are present and bounded", "[ocean]") {
    OceanEnvironment ocean;
    ocean.prepare(test::SAMPLE_RATE, 3);
    OceanSettings settings;
    settings.noise_bed = 0.05;
    settings.noise_color = NoiseColor::pink;
    settings.shrimp_rate_per_s = 20.0;
    ocean.set(settings);
    std::vector<float> left(48000);
    std::vector<float> right(48000);
    for (std::size_t index = 0; index < left.size(); ++index) ocean.process(0.0F, left[index], right[index]);
    CHECK(test::is_finite(left));
    CHECK(test::rms(left) > 0.005);
    CHECK(test::rms(left) < 0.1);
    CHECK(left[1000] != right[1000]);   // decorrelated noise per channel
}
