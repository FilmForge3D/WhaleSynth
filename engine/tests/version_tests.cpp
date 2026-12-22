// Tests for the engine's build identity.
#include <algorithm>

#include <catch2/catch_test_macros.hpp>
#include <whale_engine/version.hpp>

TEST_CASE("version is a dotted triple", "[version]") {
    const auto text = whale_engine::version();
    REQUIRE_FALSE(text.empty());
    CHECK(std::count(text.begin(), text.end(), '.') == 2);
}
