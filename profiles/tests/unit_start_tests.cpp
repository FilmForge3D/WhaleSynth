// The voice reports which unit it started (renderer --events): with legato the next unit is drawn
// while one sounds, so the started unit must be recorded at its start, not read from the pending
// event. Checked on a shipped profile with joins against the same profile without them, whose
// draw always follows the end (same grammar draws, so the same unit sequence).
#include <whale_engine/whale_voice.hpp>
#include <whale_profiles/profile_loader.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

// Unit indices in start order over `seconds`, read at every control block.
std::vector<std::size_t> _started_units(const whale_engine::Profile& profile, double seconds, bool is_pending_read) {
    whale_engine::WhaleVoice voice;
    voice.prepare(48000.0, 1);
    voice.set_profile(&profile);
    std::vector<float> left(32);
    std::vector<float> right(32);
    std::vector<float> send(32);
    std::vector<std::size_t> started;
    std::uint64_t seen = 0;
    for (int done = 0; done < static_cast<int>(seconds * 48000.0); done += 32) {
        voice.render(left.data(), right.data(), send.data(), 32);
        if (voice.units_started() == seen) continue;
        seen = voice.units_started();
        started.push_back(is_pending_read ? voice.current_event().unit_index : voice.started_unit_index());
    }
    return started;
}

}  // namespace

TEST_CASE("the voice names the unit it started, also when legato draws ahead", "[events]") {
    const auto loaded = whale_profiles::load_embedded_profile("humpback");
    REQUIRE(loaded.profile);
    whale_engine::Profile joined = *loaded.profile;
    REQUIRE(joined.song.legato.share > 0.0);
    whale_engine::Profile separate = joined;
    separate.song.legato.share = 0.0;
    for (auto& phrase : separate.phrases) phrase.legato.reset();
    const auto expected = _started_units(separate, 120.0, true);
    const auto started = _started_units(joined, 120.0, false);
    REQUIRE(expected.size() > 20);
    const std::size_t count = std::min(expected.size(), started.size());
    CHECK(std::vector(started.begin(), started.begin() + static_cast<std::ptrdiff_t>(count)) ==
          std::vector(expected.begin(), expected.begin() + static_cast<std::ptrdiff_t>(count)));
}
