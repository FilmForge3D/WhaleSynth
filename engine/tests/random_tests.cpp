// Random: golden values identical under MSVC and GCC, ranges, stream independence.
#include <whale_engine/random.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

using whale_engine::Random;

namespace {

constexpr std::uint64_t GOLDEN_BITS = 0x15f7dfa1282b3625ULL;
constexpr std::uint64_t GOLDEN_UNIFORM_BITS = 0x3fe494516fe39b1aULL;  // bit pattern: exact comparison
constexpr std::uint64_t GOLDEN_NORMAL_BITS = 0xbfe1c9edb3c81a4dULL;
constexpr std::int64_t GOLDEN_INTEGER = 5;
constexpr std::size_t GOLDEN_WEIGHTED = 1;

}  // namespace

TEST_CASE("mt19937_64 raw bits match the C++ standard's reference value") {
    // [rand.predef]: the 10000th output of a default-seeded mt19937_64.
    Random random(5489);
    std::uint64_t value = 0;
    for (int index = 0; index < 10000; ++index) {
        value = random.next_bits();
    }
    CHECK(value == 9981545732273789042ULL);
}

TEST_CASE("Golden values of the distributions") {
    // Recorded on MSVC; must come out bit-identical on GCC.
    Random random = Random::for_stream(42, 3);
    CHECK(random.next_bits() == GOLDEN_BITS);
    CHECK(std::bit_cast<std::uint64_t>(random.uniform()) == GOLDEN_UNIFORM_BITS);
    CHECK(std::bit_cast<std::uint64_t>(random.normal(0.0, 1.0)) == GOLDEN_NORMAL_BITS);
    CHECK(random.integer(-5, 5) == GOLDEN_INTEGER);
    const std::array<double, 3> weights{1.0, 2.0, 3.0};
    CHECK(random.weighted(weights) == GOLDEN_WEIGHTED);
}

TEST_CASE("Streams from one seed differ, the same stream repeats") {
    Random first = Random::for_stream(7, 0);
    Random second = Random::for_stream(7, 1);
    Random again = Random::for_stream(7, 0);
    const std::uint64_t first_value = first.next_bits();
    CHECK(first_value != second.next_bits());
    CHECK(first_value == again.next_bits());
}

TEST_CASE("Ranges hold") {
    Random random(1);
    bool has_low = false;
    bool has_high = false;
    for (int index = 0; index < 10000; ++index) {
        const double value = random.uniform(2.0, 3.0);
        REQUIRE(value >= 2.0);
        REQUIRE(value < 3.0);
        const std::int64_t integer = random.integer(-2, 2);
        REQUIRE(integer >= -2);
        REQUIRE(integer <= 2);
        has_low = has_low || integer == -2;
        has_high = has_high || integer == 2;
    }
    CHECK(has_low);
    CHECK(has_high);
}

TEST_CASE("Normal distribution has the requested mean and spread") {
    Random random(2);
    constexpr int COUNT = 100000;
    double sum = 0.0;
    double square_sum = 0.0;
    for (int index = 0; index < COUNT; ++index) {
        const double value = random.normal(10.0, 2.0);
        sum += value;
        square_sum += value * value;
    }
    const double mean = sum / COUNT;
    const double deviation = std::sqrt(square_sum / COUNT - mean * mean);
    CHECK_THAT(mean, Catch::Matchers::WithinAbs(10.0, 0.05));
    CHECK_THAT(deviation, Catch::Matchers::WithinAbs(2.0, 0.05));
}

TEST_CASE("Weighted choice follows the weights and skips zero weights") {
    Random random(3);
    const std::array<double, 3> weights{1.0, 0.0, 3.0};
    std::array<int, 3> counts{};
    for (int index = 0; index < 40000; ++index) {
        ++counts[random.weighted(weights)];
    }
    CHECK(counts[1] == 0);
    CHECK_THAT(static_cast<double>(counts[2]) / counts[0], Catch::Matchers::WithinAbs(3.0, 0.2));
    const std::array<double, 2> empty_weights{0.0, 0.0};
    CHECK(random.weighted(empty_weights) == 0);
}
