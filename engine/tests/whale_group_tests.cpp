// Whale group and scene engine: limits, joining and founding groups at the threshold,
// determinism and block sizes, animals coming and going without clicks, no allocation, the state
// for the picture.
#include "scene_test_profiles.hpp"
#include "test_signals.hpp"

#include <whale_engine/scene_engine.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace {

using namespace whale_engine;

constexpr std::size_t WHALE = 0;
constexpr std::size_t ORCA = 1;
constexpr std::size_t BIRD = 2;

struct Library {
    std::array<Profile, 3> profiles{test::scene_profile("whale", 200.0), test::scene_profile("orca", 700.0),
                                    test::scene_profile("bird", 1200.0, Medium::air)};
    std::array<const Profile*, 3> pointers{&profiles[0], &profiles[1], &profiles[2]};
};

const Library& _library() {
    static const Library library;
    return library;
}

SceneEngine& _prepared(SceneEngine& engine) {
    engine.prepare(test::SAMPLE_RATE, _library().pointers);
    return engine;
}

const AnimalState& _state(const SceneEngine& engine, std::uint32_t id) {
    const auto animals = engine.animals().animals();
    const auto found = std::ranges::find(animals, id, &AnimalState::id);
    REQUIRE(found != animals.end());
    return *found;
}

Scene _scene() {
    Scene scene;
    scene.groups = {{"whale", 2, 0.3}, {"orca", 1, 0.6}, {"bird", 1, 0.2}};
    scene.seed = 4;
    return scene;
}

}  // namespace

TEST_CASE("the scene never holds more than 12 animals or 4 per group", "[whale_group]") {
    SceneEngine engine;
    _prepared(engine);
    int added = 0;
    for (int index = 0; index < 16; ++index) added += engine.animals().add(WHALE, 0.5) != 0 ? 1 : 0;
    CHECK(added == 12);
    CHECK(engine.animals().animal_count() == MAX_SCENE_ANIMALS);
    std::array<int, 64> sizes{};
    for (const AnimalState& state : engine.animals().animals()) ++sizes[state.group];
    for (const int size : sizes) CHECK(size <= static_cast<int>(MAX_GROUP_ANIMALS));
    CHECK(engine.animals().add(99, 0.5) == 0);
}

TEST_CASE("animals swim and leave while the sound stands still", "[whale_group][scene_engine]") {
    SceneEngine engine;
    _prepared(engine);
    WhaleGroup& animals = engine.animals();
    const std::uint32_t whale = animals.add(WHALE, 0.3);
    const std::uint32_t orca = animals.add(ORCA, 0.5);
    animals.place(whale, 0.8);
    animals.remove(orca);
    for (int block = 0; block < 1000; ++block) engine.move_silently(480);   // 10 s, no multiple of the control block
    CHECK(animals.animals().size() == 1);
    CHECK(_state(engine, whale).distance == Catch::Approx(0.8).margin(0.05));
}

TEST_CASE("an animal joins within the group distance and founds its own group beyond it", "[whale_group]") {
    const double reach = _library().profiles[WHALE].group_distance;
    SceneEngine engine;
    _prepared(engine);
    WhaleGroup& animals = engine.animals();
    const std::uint32_t first = animals.add(WHALE, 0.5);
    const std::uint32_t near = animals.add(WHALE, 0.5 + 0.9 * reach);
    const std::uint32_t far = animals.add(WHALE, 0.5 - 1.1 * reach);
    const std::uint32_t other_species = animals.add(ORCA, 0.5);
    CHECK(_state(engine, near).group == _state(engine, first).group);
    CHECK(_state(engine, far).group != _state(engine, first).group);
    CHECK(_state(engine, other_species).group != _state(engine, first).group);
    // It lands where it was dropped and swims over; two groups end up clearly apart.
    CHECK(_state(engine, near).distance == Catch::Approx(0.5 + 0.9 * reach));
    test::render_stereo(engine, 10.0, 512);
    CHECK(std::abs(_state(engine, near).distance - _state(engine, first).distance) < 0.7 * reach);
    CHECK(std::abs(_state(engine, far).distance - 0.5) > 1.0 * reach);
}

TEST_CASE("a dragged animal follows the hand and changes its group when let go", "[whale_group]") {
    SceneEngine engine;
    _prepared(engine);
    WhaleGroup& animals = engine.animals();
    const std::uint32_t first = animals.add(WHALE, 0.2);
    const std::uint32_t second = animals.add(WHALE, 0.2);
    const std::uint32_t old_group = _state(engine, first).group;
    animals.hold(second, 0.8);
    test::render_stereo(engine, 1.0, 512);
    CHECK(_state(engine, second).distance == Catch::Approx(0.8).margin(0.03));
    CHECK(_state(engine, second).group == old_group);
    animals.place(second, 0.8);
    CHECK(_state(engine, second).group != old_group);
    animals.place(second, 0.22);
    CHECK(_state(engine, second).group == old_group);
    // Moving alone within its own reach keeps the group.
    animals.remove(first);
    animals.place(second, 0.3);
    CHECK(_state(engine, second).group == old_group);
}

TEST_CASE("a scene renders the same for every block size and seed, and differently for another seed", "[whale_group][scene_engine]") {
    const auto render = [](int block, std::uint64_t seed) {
        SceneEngine engine;
        _prepared(engine);
        Scene scene = _scene();
        scene.seed = seed;
        engine.load(scene);
        return test::render_stereo(engine, 12.0, block);
    };
    const auto reference = render(512, 4);
    CHECK(test::rms(reference.left) > 0.001);
    CHECK(test::is_finite(reference.left));
    for (const int block : {1, 64, 512, 1013}) CHECK(render(block, 4) == reference);
    CHECK_FALSE(render(512, 5) == reference);
}

TEST_CASE("animals come and go without clicks or allocation; removed ones vanish", "[whale_group][scene_engine]") {
    SceneEngine quiet;
    _prepared(quiet);
    quiet.load(_scene());
    const double reference = test::largest_step(test::render_stereo(quiet, 30.0, 512).left);
    SceneEngine engine;
    _prepared(engine);
    const Scene scene = _scene();
    test::Stereo output{std::vector<float>(48000 * 40), std::vector<float>(48000 * 40)};
    const long long before = test::allocation_count.load();
    engine.load(scene);
    for (std::size_t block = 0; block < output.left.size() / 512; ++block) {
        WhaleGroup& animals = engine.animals();
        if (block % 90 == 60) animals.remove(animals.animals()[0].id);
        if (block % 130 == 100) animals.add(block % 260 == 100 ? WHALE : BIRD, 0.4);
        if (block % 170 == 50) animals.set_muted(animals.animals().back().id, true);
        if (block == 2000) engine.load(scene);
        engine.render(output.left.data() + block * 512, output.right.data() + block * 512, 512);
        CHECK(animals.animal_count() <= MAX_SCENE_ANIMALS);
    }
    CHECK(test::allocation_count.load() == before);
    CHECK(test::is_finite(output.left));
    CHECK(test::largest_step(output.left) < 1.5 * reference);
    engine.animals().clear();
    test::render_stereo(engine, 2.0, 512);
    CHECK(engine.animals().animals().empty());
}

TEST_CASE("microphones and mutes silence their animals only", "[whale_group][scene_engine]") {
    const auto power = [](bool is_water_on, bool is_air_on, bool is_orca_muted) {
        SceneEngine engine;
        _prepared(engine);
        const std::uint32_t orca = engine.animals().add(ORCA, 0.1);
        engine.animals().add(BIRD, 0.1);
        engine.animals().set_muted(orca, is_orca_muted);
        engine.set_controls({.whales = 0.5, .ocean = 0.0, .bubbles = 0.0, .wind = 0.0});
        MicrophoneMixSettings microphones;
        microphones.microphones[0].is_on = is_water_on;
        microphones.microphones[1].is_on = is_air_on;
        engine.set_microphones(microphones);
        test::render_stereo(engine, 3.0, 512);
        return test::rms(test::render_stereo(engine, 20.0, 512).left);
    };
    CHECK(power(true, true, false) > 0.001);
    CHECK(power(false, false, false) < 1e-6);
    CHECK(power(true, false, true) < 1e-4);
    CHECK(power(false, true, true) > 0.001);
    CHECK(power(true, false, false) > 0.001);
}

TEST_CASE("the picture can read places, layers and bobbing", "[whale_group]") {
    SceneEngine engine;
    _prepared(engine);
    engine.load(_scene());
    std::set<double> layers;
    double lowest = 1.0;
    double highest = 0.0;
    bool has_sounded = false;
    for (int step = 0; step < 300; ++step) {
        test::render_stereo(engine, 0.1, 512);
        const AnimalState& state = engine.animals().animals()[0];
        lowest = std::min(lowest, state.distance);
        highest = std::max(highest, state.distance);
        has_sounded = has_sounded || state.is_sounding;
        layers.insert(state.layer);
        CHECK(std::abs(state.lift) <= 1.0);
    }
    CHECK(layers.size() == 1);
    CHECK(has_sounded);
    CHECK(highest > lowest);
    CHECK(highest - lowest < 0.3 * _library().profiles[WHALE].group_distance);
    CHECK(engine.animals().animals()[1].place == 1);
}
