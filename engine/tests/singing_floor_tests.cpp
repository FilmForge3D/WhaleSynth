// Singing floor: shares of overlapping singing time near the targets of AP4, more animals sing
// more with shorter pauses, distant animals ignore each other, a lone voice is untouched.
#include "scene_test_profiles.hpp"
#include "test_signals.hpp"

#include <whale_engine/singing_floor.hpp>
#include <whale_engine/whale_voice.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

namespace {

using namespace whale_engine;

struct Animal {
    std::size_t species;
    double distance;
};

struct Outcome {
    std::vector<double> overlap;   // per animal: share of its singing time with a near animal of `relation` singing
    double busy_share = 0.0;       // share of the time in which anyone sings
    double singing_share = 0.0;    // singing time of all animals per second
    double longest_silence_s = 0.0;
};

// Plays the phrases of `animals` for `hours` on a coarse 10 ms grid: phrases of 4 to 12 s, pauses of
// `pause_s` to twice that. Only the floor is under test, so no sound is made.
Outcome _play(const std::vector<Animal>& animals, double hours, double pause_s, SingerRelation relation, std::uint64_t seed = 3) {
    constexpr double TICK_S = 0.01;
    SingingFloor floor;
    floor.prepare(CONTROL_BLOCK_SIZE / TICK_S, seed);
    Random random(seed + 100);
    struct State {
        double wait_s = 0.0;
        double sing_s = 0.0;
        double sung_s = 0.0;
        double overlapped_s = 0.0;
    };
    std::vector<State> states(animals.size());
    for (std::size_t slot = 0; slot < animals.size(); ++slot) {
        floor.set_singer(slot, animals[slot].species, animals[slot].distance);
        states[slot].wait_s = random.uniform(0.0, 10.0);
    }
    const auto ticks = static_cast<std::int64_t>(hours * 3600.0 / TICK_S);
    Outcome outcome;
    double silence_s = 0.0;
    for (std::int64_t tick = 0; tick < ticks; ++tick) {
        floor.advance_tick();
        for (std::size_t slot = 0; slot < states.size(); ++slot) {
            State& state = states[slot];
            if (state.sing_s > 0.0) {
                state.sing_s -= TICK_S;
                if (state.sing_s <= 0.0) state.wait_s = random.uniform(pause_s, 2.0 * pause_s);
            } else if (state.wait_s > 0.0) {
                state.wait_s -= TICK_S;
            } else if (floor.may_begin(slot)) {
                state.sing_s = random.uniform(4.0, 12.0);
            }
            floor.report(slot, state.sing_s > 0.0);
        }
        int singing = 0;
        for (std::size_t slot = 0; slot < states.size(); ++slot) {
            if (states[slot].sing_s <= 0.0) continue;
            ++singing;
            states[slot].sung_s += TICK_S;
            for (std::size_t other = 0; other < states.size(); ++other) {
                const bool is_same = animals[slot].species == animals[other].species;
                if (other == slot || states[other].sing_s <= 0.0 || is_same != (relation == SingerRelation::same_species)) continue;
                states[slot].overlapped_s += TICK_S;
                break;
            }
        }
        outcome.busy_share += singing > 0 ? 1.0 / static_cast<double>(ticks) : 0.0;
        outcome.singing_share += static_cast<double>(singing) / static_cast<double>(ticks);
        silence_s = singing > 0 ? 0.0 : silence_s + TICK_S;
        outcome.longest_silence_s = std::max(outcome.longest_silence_s, silence_s);
    }
    for (const State& state : states) outcome.overlap.push_back(state.overlapped_s / state.sung_s);
    return outcome;
}

}  // namespace

TEST_CASE("animals of one species overlap for about 20 % of their singing", "[singing_floor]") {
    for (const std::size_t count : {std::size_t{2}, std::size_t{3}, MAX_GROUP_ANIMALS}) {
        for (const double pause_s : {1.0, 4.0}) {
            const Outcome outcome = _play(std::vector<Animal>(count, {1, 0.4}), 4.0, pause_s, SingerRelation::same_species);
            for (const double share : outcome.overlap) {
                INFO(count << " animals, pause " << pause_s << " s: " << share);
                CHECK(share == Catch::Approx(0.20).margin(0.05));
            }
        }
    }
}

TEST_CASE("different species at a similar distance overlap for about 25 %", "[singing_floor]") {
    for (const std::size_t count : {std::size_t{2}, std::size_t{4}}) {
        for (const double pause_s : {1.0, 4.0}) {
            std::vector<Animal> animals;
            for (std::size_t species = 0; species < count; ++species) animals.push_back({species, 0.4});
            const Outcome outcome = _play(animals, 4.0, pause_s, SingerRelation::other_species);
            for (const double share : outcome.overlap) {
                INFO(count << " species, pause " << pause_s << " s: " << share);
                CHECK(share == Catch::Approx(0.25).margin(0.05));
            }
        }
    }
}

TEST_CASE("the regard fades with the difference in distance", "[singing_floor]") {
    SingingFloor floor;
    CHECK(floor.regard(0.0) == 1.0);
    CHECK(floor.regard(0.15) == 1.0);
    CHECK(floor.regard(-0.30) == Catch::Approx(0.5));
    CHECK(floor.regard(0.45) == 0.0);
    // Far apart two animals of one species overlap as if the other were not there: its share of singing.
    const Outcome far = _play({{1, 0.1}, {1, 0.9}}, 4.0, 2.0, SingerRelation::same_species);
    const Outcome alone = _play({{1, 0.1}}, 4.0, 2.0, SingerRelation::same_species);
    CHECK(far.overlap[0] == Catch::Approx(alone.busy_share).margin(0.05));
}

TEST_CASE("more animals sing more, with shorter pauses, and none starves", "[singing_floor]") {
    double busy = 0.0;
    double singing = 0.0;
    for (std::size_t count = 1; count <= 3; ++count) {
        const Outcome outcome = _play(std::vector<Animal>(count, {1, 0.4}), 4.0, 8.0, SingerRelation::same_species);
        CHECK(outcome.busy_share > busy);
        CHECK(outcome.singing_share > singing);
        busy = outcome.busy_share;
        singing = outcome.singing_share;
    }
    // A full scene of one species at one place: everyone still gets a turn.
    const Outcome crowd = _play(std::vector<Animal>(MAX_SCENE_ANIMALS, {1, 0.4}), 1.0, 2.0, SingerRelation::same_species);
    CHECK(crowd.overlap.size() == MAX_SCENE_ANIMALS);
    for (const double share : crowd.overlap) CHECK(share >= 0.0);   // NaN = never sang
}

TEST_CASE("a free pass begins at once and is used up", "[singing_floor]") {
    SingingFloor floor;
    floor.prepare(48000.0, 1);
    floor.set({.same_species_share = 0.0, .other_species_share = 0.0});
    floor.set_singer(0, 1, 0.4);
    floor.set_singer(1, 1, 0.4);
    floor.report(0, true);
    floor.give_free_pass(1);
    CHECK(floor.may_begin(1));
    CHECK_FALSE(floor.may_begin(1));
    floor.clear_singer(0);
    bool has_begun = false;
    for (int tick = 0; tick < 3000 && !has_begun; ++tick) {
        floor.advance_tick();
        has_begun = floor.may_begin(1);
    }
    CHECK(has_begun);
}

TEST_CASE("a lone voice on the floor renders bit for bit as without a floor", "[singing_floor][whale_voice]") {
    const Profile profile = test::scene_profile("a", 300.0);
    std::array<std::vector<float>, 2> outputs;
    for (const bool has_floor : {false, true}) {
        SingingFloor floor;
        floor.prepare(test::SAMPLE_RATE, 9);
        floor.set_singer(0, 1, 0.4);
        WhaleVoice voice;
        voice.prepare(test::SAMPLE_RATE, 42);
        voice.set_profile(&profile);
        if (has_floor) voice.set_floor(&floor, 0);
        std::vector<float>& left = outputs[has_floor ? 1 : 0];
        left.assign(48000 * 20 / 32 * 32, 0.0F);
        std::vector<float> right(left.size());
        std::vector<float> send(left.size());
        for (std::size_t done = 0; done < left.size(); done += CONTROL_BLOCK_SIZE) {
            floor.advance_tick();
            voice.render(left.data() + done, right.data() + done, send.data() + done, CONTROL_BLOCK_SIZE);
            floor.report(0, voice.is_in_phrase());
        }
    }
    CHECK(outputs[0] == outputs[1]);
    CHECK(test::rms(outputs[0]) > 0.001);
}
