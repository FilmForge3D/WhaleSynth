// Consideration while singing: who is singing right now, and whether a voice may
// begin its next phrase. A voice that wants to begin over another one either waits or sings anyway;
// the chance to sing anyway is steered so that the share of its singing time under which others
// sing settles near the target of AP4 (same species, other species). The regard for another animal
// fades with the difference in distance. Waiting voices go in the order they came, with a short
// breath between two singers, so the turns do not click into place.
// Called by one thread, once per control tick; deterministic per seed; no allocation.
#pragma once

#include <whale_engine/random.hpp>
#include <whale_engine/scene.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace whale_engine {

struct SingingFloorSettings {
    // Target share of a voice's singing time during which another regarded voice sings.
    double same_species_share = 0.20;
    double other_species_share = 0.25;
    // Difference on the distance control up to which the regard is full, and from which there is none.
    double near_difference = 0.15;
    double far_difference = 0.45;
};

enum class SingerRelation : std::uint8_t { same_species, other_species };

class SingingFloor {
public:
    void prepare(double sample_rate, std::uint64_t seed);
    void set(const SingingFloorSettings& settings) { settings_ = settings; }

    // Puts the singer of `slot` on the floor or moves it; `species` is any id equal for one species.
    void set_singer(std::size_t slot, std::size_t species, double distance);
    // Takes it off: it neither waits nor is waited for.
    void clear_singer(std::size_t slot);
    // The singer's next phrase begins without waiting (an animal just put into the scene).
    void give_free_pass(std::size_t slot);

    // Once per control tick, before the voices.
    void advance_tick();
    // A voice with a phrase ready asks every tick until it may begin.
    bool may_begin(std::size_t slot);
    // After a voice's tick: whether it is inside a phrase.
    void report(std::size_t slot, bool is_singing);

    // Share of the singer's recent singing time under which others of `relation` sang.
    [[nodiscard]] double overlap_share(std::size_t slot, SingerRelation relation) const;
    // 1 = full regard, 0 = none, for two animals this far apart on the distance control.
    [[nodiscard]] double regard(double distance_difference) const;

private:
    struct Singer {
        bool is_present = false;
        std::size_t species = 0;
        double distance = 0.0;
        bool is_singing = false;
        bool has_free_pass = false;
        bool is_waiting = false;
        std::uint64_t waiting_since = 0;
        double regard_draw = 0.0;   // regards another animal when its regard exceeds this draw
        int breath_ticks = -1;      // -1 = not drawn yet
        double singing_time = 0.0;                    // seconds, fading
        std::array<double, 2> overlapped_time{};      // index = SingerRelation
    };

    void _reset_tally(Singer& singer) const;
    [[nodiscard]] bool _regards(const Singer& singer, const Singer& other) const;
    // True when `other` sings or has waited longer than `singer`.
    [[nodiscard]] bool _is_ahead(const Singer& singer, const Singer& other) const;
    // True when a regarded singer is ahead.
    [[nodiscard]] bool _is_occupied(std::size_t slot) const;
    // Chance to begin over the singers now ahead (1 = nobody ahead).
    [[nodiscard]] double _chance_to_begin(std::size_t slot) const;
    [[nodiscard]] double _target(SingerRelation relation) const;

    SingingFloorSettings settings_{};
    double tick_s_ = 0.0;
    double fade_ = 1.0;
    std::uint64_t tick_ = 0;
    Random random_{0};
    std::array<Singer, MAX_SCENE_ANIMALS> singers_{};
};

}  // namespace whale_engine
