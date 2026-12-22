// All animals of a scene: a pool of WhaleVoices prepared up front, groups of
// animals with close anchors, joining and founding groups, slow bobbing around the anchor, and
// fades when animals come and go. Sideways position is the distance to the boat and shapes the
// sound; the stereo position is separate and wanders on its own. The state of every animal can be
// read for the picture. Runs in whole control blocks on one thread; no allocation after prepare().
#pragma once

#include <whale_engine/control_clock.hpp>
#include <whale_engine/microphone_mix.hpp>
#include <whale_engine/profile.hpp>
#include <whale_engine/random.hpp>
#include <whale_engine/scene.hpp>
#include <whale_engine/singing_floor.hpp>
#include <whale_engine/whale_voice.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace whale_engine {

// Animals in the scene plus those still fading out after a removal or a scene change.
inline constexpr std::size_t MAX_ANIMAL_RECORDS = 2 * MAX_SCENE_ANIMALS;

// One animal as the picture needs it.
struct AnimalState {
    std::uint32_t id = 0;        // unique within a run; 0 = none
    std::size_t profile = 0;     // index into the library
    std::uint32_t group = 0;     // id of its group
    std::size_t place = 0;       // position in the group, 0..MAX_GROUP_ANIMALS - 1
    double distance = 0.0;       // current distance with drift and bobbing, 0..1
    double lift = 0.0;           // bobbing up and down, -1..1
    double pan = 0.0;            // current stereo position, -1..1
    double layer = 0.0;          // 0..1, higher = drawn in front; drawn once, stays
    bool is_muted = false;
    bool is_sounding = false;    // a unit is sounding right now
    bool is_leaving = false;     // removed, still fading out
    double presence = 1.0;       // fade of the picture and the sound, 1 = fully there
};

class WhaleGroup {
public:
    // `library` holds every profile an animal can have and must outlive the group.
    void prepare(double sample_rate, std::span<const Profile* const> library);
    // Restarts the random sequence; the same calls after it give the same scene.
    void set_seed(std::uint64_t seed);

    // Fades all animals out.
    void clear();
    // Adds `count` animals as one group of their own, starting to sing within the first seconds;
    // `muted` has a bit per place.
    void add_group(std::size_t profile, int count, double distance, std::uint32_t muted = 0);
    // Adds one animal that swims to a group of its species closer than the profile's
    // group_distance, or founds its own; it sings at once. Returns its id, 0 when the scene is full.
    std::uint32_t add(std::size_t profile, double distance);
    // Fades the animal out.
    void remove(std::uint32_t id);
    // Leads the animal to `distance` while it is dragged, without changing groups.
    void hold(std::uint32_t id, double distance);
    // Lets it go there: joins, stays with or founds a group like add().
    void place(std::uint32_t id, double distance);
    void set_muted(std::uint32_t id, bool is_muted);

    // Level of all voices and the grammar controls.
    void set_controls(double whale_gain, const GrammarControls& grammar);
    // Whether the microphone of `medium` is on; animals nobody hears are not waited for.
    void set_heard(Medium medium, bool is_heard) { is_heard_[static_cast<std::size_t>(medium)] = is_heard; }
    void set_floor(const SingingFloorSettings& settings) { floor_.set(settings); }

    // One control tick of swimming and fading without sound, while the scene is paused.
    void move_tick();
    // Adds the next CONTROL_BLOCK_SIZE samples of every voice to the buses of `mix`.
    void render_tick(MicrophoneMix& mix);

    // Animals including leaving ones; valid until the next call that changes the group.
    [[nodiscard]] std::span<const AnimalState> animals() const { return {states_.data(), count_}; }
    // Animals that are not leaving.
    [[nodiscard]] std::size_t animal_count() const;
    [[nodiscard]] const SingingFloor& floor() const { return floor_; }

private:
    static constexpr std::size_t NO_VOICE = SIZE_MAX;

    struct Bob {
        double phase = 0.0;    // 0..1
        double rate_hz = 0.0;
        double advance(double seconds);   // moves on and returns the sine
    };
    // What belongs to one animal beside its visible state.
    struct Swimmer {
        double anchor = 0.0;       // distance of the group
        double position = 0.0;     // swims towards the anchor plus its place
        double held_at = -1.0;     // >= 0 while dragged
        double base_pan = 0.0;
        std::array<Bob, 2> sideways{};
        Bob upwards{};
        Bob panning{};
        std::uint64_t seed = 0;
        std::int64_t wait_ticks = 0;   // until it gets a voice
        bool is_eager = false;         // sings at once
        std::size_t voice = NO_VOICE;
        double audible = 1.0;          // mute fade
        double gain = 0.0;             // at the end of the last tick
        double sent_distance = -1.0;   // last distance given to the voice
    };

    AnimalState* _find(std::uint32_t id);
    Swimmer& _swimmer(const AnimalState& state) { return swimmers_[static_cast<std::size_t>(&state - states_.data())]; }
    std::uint32_t _create(std::size_t profile, double distance);
    void _assign_group(AnimalState& state, double distance);
    [[nodiscard]] std::size_t _group_size(std::uint32_t group) const;
    [[nodiscard]] double _separated(const AnimalState& state, double distance) const;
    void _renumber();
    void _erase_gone();
    void _swim(AnimalState& state, Swimmer& swimmer);
    void _give_voices();
    void _place_voice(const AnimalState& state, Swimmer& swimmer);
    void _render_voice(AnimalState& state, Swimmer& swimmer, MicrophoneMix& mix);
    void _glide_reverb(MicrophoneMix& mix);

    double sample_rate_ = 48000.0;
    double tick_s_ = 0.0;
    std::span<const Profile* const> library_{};
    Random random_{0};
    std::uint32_t next_id_ = 1;
    double pan_sequence_ = 0.0;
    std::array<AnimalState, MAX_ANIMAL_RECORDS> states_{};
    std::array<Swimmer, MAX_ANIMAL_RECORDS> swimmers_{};
    std::size_t count_ = 0;
    std::vector<WhaleVoice> voices_;   // MAX_SCENE_ANIMALS; on the heap, a voice is large
    std::array<bool, MAX_SCENE_ANIMALS> is_voice_taken_{};
    SingingFloor floor_{};
    std::array<bool, 2> is_heard_{true, true};   // index = Medium
    std::array<double, 2> reverb_s_{};           // index = Medium; 0 = no animal there yet
    double whale_gain_ = 1.0;
    double whale_gain_now_ = 1.0;
    GrammarControls grammar_{};
    std::array<float, CONTROL_BLOCK_SIZE> left_{};
    std::array<float, CONTROL_BLOCK_SIZE> right_{};
    std::array<float, CONTROL_BLOCK_SIZE> send_{};
};

}  // namespace whale_engine
