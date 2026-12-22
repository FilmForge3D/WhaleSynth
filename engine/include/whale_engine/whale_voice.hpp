// One singing whale: song grammar → voice renderer → granular delay (N19, if the profile
// has one) → propagation (distance, Doppler,
// echoes; one per medium, N14) → stereo placer (bubble units: BubbleBurst instead of the
// renderer), plus a reverb send for OceanEnvironment. Internally it always works
// in control blocks of 32 samples and buffers them, so the output is identical for every
// host block size. Profiles are exchanged without locks: ProfileExchange takes a
// profile parsed elsewhere, the audio thread picks it up with a pointer swap, and the old
// instance is freed later on the non-audio thread. A new profile takes over at the next
// unit; the sounding unit plays out, so the swap does not click. No allocation after
// prepare().
#pragma once

#include <whale_engine/bubble_burst.hpp>
#include <whale_engine/control_clock.hpp>
#include <whale_engine/granular_delay.hpp>
#include <whale_engine/profile.hpp>
#include <whale_engine/propagation.hpp>
#include <whale_engine/singing_floor.hpp>
#include <whale_engine/song_grammar.hpp>
#include <whale_engine/stereo_placer.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

namespace whale_engine {

// Lock-free hand-over of profiles between a control thread and the audio thread. The
// control thread publishes and collects; the audio thread only acquires. One profile can
// wait and one can be retired at a time.
class ProfileExchange {
public:
    ProfileExchange() = default;
    ProfileExchange(const ProfileExchange&) = delete;
    ProfileExchange& operator=(const ProfileExchange&) = delete;
    ~ProfileExchange();

    // Control thread: offers `profile`; replaces (and frees) one still waiting.
    void publish(std::unique_ptr<Profile> profile);
    // Control thread: frees profiles the audio thread has retired.
    void collect();
    // Audio thread: the profile to use now. Takes a waiting one if the retire slot is free
    // and moves the previous one there. Never allocates or frees.
    const Profile* acquire();

private:
    std::atomic<Profile*> waiting_{nullptr};
    std::atomic<Profile*> retired_{nullptr};
    Profile* current_ = nullptr;   // owned; touched by the audio thread only (and the destructor)
};

// Per-voice controls (synthesis §6).
struct VoiceSettings {
    GrammarControls grammar{};
    double distance = 0.4;
    double pan = 0.0;
    double transpose_octaves = -1.0;   // < 0: the profile's audibleOctaves
    std::optional<double> fill{};         // N15 helium share 0..1, from the next unit on; unset: the profile's
    std::optional<double> altitude_m{};   // N15; unset: the profile's
    std::optional<bool> is_doppler_on{};   // unset: on in air, off in water
};

class WhaleVoice {
public:
    void prepare(double sample_rate, std::uint64_t seed);
    void set(const VoiceSettings& settings);
    // Audio thread: profile for the next unit (nullptr = fall silent after the current one).
    void set_profile(const Profile* profile);
    // Audio thread: the unit after the sounding one begins theme `theme` without a gap.
    void trigger_theme(std::size_t theme);
    // A5: asks `floor` as singer `slot` before every phrase; nullptr (the start) = sings when it likes.
    // With a floor the caller renders whole control blocks and reports is_in_phrase() after each.
    void set_floor(SingingFloor* floor, std::size_t slot);
    // Adds `samples` of stereo output to left/right and of reverb send to `send`.
    void render(float* left, float* right, float* send, int samples);

    // Where the grammar is (for displays): the event of the sounding or next pending unit.
    [[nodiscard]] const UnitEvent& current_event() const { return event_; }
    // Units started so far (joined ones included) and the last one started: with legato the
    // next unit is drawn while this one sounds, so `current_event()` may already be the next.
    [[nodiscard]] std::uint64_t units_started() const { return units_started_; }
    [[nodiscard]] std::size_t started_unit_index() const { return started_unit_index_; }
    [[nodiscard]] std::size_t started_theme() const { return started_theme_; }
    [[nodiscard]] std::size_t started_phrase() const { return started_phrase_; }
    // True from the first unit of a phrase to the end of its last one, gaps between the units included.
    [[nodiscard]] bool is_in_phrase() const { return is_sounding() || (has_pending_ && event_.position > 0); }
    [[nodiscard]] bool is_sounding() const { return renderer_.is_active() || bubbles_.is_running(); }

private:
    void _render_block();
    void _draw_next_unit();
    void _move_formants();
    void _set_altitude();
    void _set_doppler();
    // N21: moves the pan one control block along the profile's sway.
    void _sway();
    void _wander();   // N21f: advances the slow pitch wander and moves the sounding unit with it
    void _begin_propagation();
    void _propagate();

    double sample_rate_ = 48000.0;
    std::uint64_t seed_ = 0;
    std::uint64_t profile_count_ = 0;
    VoiceSettings settings_{};
    const Profile* profile_ = nullptr;   // the grammar's profile
    const Profile* next_profile_ = nullptr;
    SongGrammar grammar_{};
    VoiceRenderer renderer_{};
    BubbleBurst bubbles_{};   // G7 bubble units
    GranularDelay granular_{};   // N19
    std::array<Propagation, 2> propagations_{};   // index = Medium
    Medium medium_ = Medium::water;               // of the sounding unit
    bool has_sounded_ = false;
    StereoPlacer placer_{};
    double sway_phase_ = 0.0;   // 0..1
    double wander_phase_ = 0.0;     // N21f: 0..1, random start per seed
    float level_gain_ = 1.0f;   // N21h: environment.levelDb of the current profile
    double wander_octaves_ = 0.0;   // N21f: current offset of the transposition
    Unit sounding_unit_{};          // N21f: the started unit, moved by the wander while it sounds
    double sounding_transpose_ = 0.0;
    UnitEvent event_{};
    std::int64_t gap_samples_ = 0;   // silence left before the pending unit starts
    bool has_pending_ = false;
    void _count_start();   // records the unit that starts now (`units_started` and the started_*)
    std::uint64_t units_started_ = 0;
    bool is_join_queued_ = false;   // a join waits in the renderer; counted when it switches
    std::size_t started_unit_index_ = 0;
    std::size_t started_theme_ = 0;
    std::size_t started_phrase_ = 0;
    bool is_join_sent_ = false;   // N9b: the pending unit was handed to renderer_.connect()
    double transpose_octaves_ = 0.0;
    std::array<float, CONTROL_BLOCK_SIZE> mono_{};
    std::array<float, CONTROL_BLOCK_SIZE> left_{};
    std::array<float, CONTROL_BLOCK_SIZE> right_{};
    std::array<float, CONTROL_BLOCK_SIZE> send_{};
    SingingFloor* floor_ = nullptr;   // A5
    std::size_t floor_slot_ = 0;
    int read_ = CONTROL_BLOCK_SIZE;   // position in the buffered block; at the end = empty
};

}  // namespace whale_engine
