// The scene as a picture you can touch: animals at their distance on their lanes, drawn over the
// backdrop. Drag an animal to move it, drag it beyond the edge of the stage to remove it, click it to
// mute it, drag a seal across the surface to change between ice and water, click a microphone to
// switch it. The picture follows the engine's state; only the height on the stage and the direction
// an animal faces are its own.
#pragma once

#include "art_library.hpp"
#include "autoplayer_core.hpp"
#include "carry_layer.hpp"
#include "stage_backdrop.hpp"
#include "stage_layout.hpp"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace walsynth_autoplayer {

class Stage : public juce::Component {
public:
    Stage(AutoplayerCore& core, ArtLibrary& art);

    // Moves the picture on by `seconds` and repaints.
    void advance(double seconds);
    // Animals not leaving, as of the last advance().
    [[nodiscard]] std::size_t animal_count() const;
    [[nodiscard]] const std::vector<whale_engine::AnimalState>& animals() const { return animals_; }
    // Middle of an animal's picture; nullopt when it is not there.
    [[nodiscard]] std::optional<juce::Point<float>> position_of(std::uint32_t id) const;

    // Ice under the seals, back to front.
    [[nodiscard]] std::vector<juce::Rectangle<float>> floes() const;

    // An animal of `profile` hovers over the stage, dragged from the shelf; outside it shows nothing.
    void hover(std::size_t profile, juce::Point<float> point);
    // Lets it go; true when it stays: on the stage, and the scene has room.
    bool drop(std::size_t profile, juce::Point<float> point);
    // What recall() took away: the animals as they were, and their pictures.
    struct Recalled {
        std::vector<whale_engine::AnimalState> animals;
        std::vector<CarriedPicture> pictures;
    };
    // Takes every animal of the species away (a seal in both its places).
    Recalled recall(std::size_t profile);
    // Brings recalled animals back to where they were; false when the scene has no room for all.
    bool send_back(const std::vector<whale_engine::AnimalState>& animals);
    [[nodiscard]] bool is_full() const { return animal_count() >= whale_engine::MAX_SCENE_ANIMALS; }
    // On the stage and not on the edge strip of the bare picture.
    [[nodiscard]] bool is_inside(juce::Point<float> point) const;
    // Only the picture: no names, no lanes.
    void set_bare(bool is_bare);
    // Size of the stage and the part of sky and sea it shows now.
    [[nodiscard]] const Frame& frame() const { return frame_; }
    [[nodiscard]] const Mood& mood() const { return backdrop_state_.mood; }
    // Picture of an animal of `profile` with its middle at `point`.
    [[nodiscard]] CarriedPicture picture_at(std::size_t profile, juce::Point<float> point);

    // The dragged animal is beyond the edge, where letting go removes it; nullopt = no longer.
    std::function<void(std::optional<CarriedPicture>)> on_carry_out;
    // The user changed the animals of the scene.
    std::function<void()> on_edit;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;

private:
    // What the picture knows about an animal beyond the engine's state.
    struct Sprite {
        std::uint32_t id = 0;
        juce::Point<float> position{};
        float facing = -1.0f;     // the pictures look to the right, the boat is on the left
        double turned_s = 0.0;    // time left looking away from the boat
        double ring_phase = 0.0;
        Pose pose{};
        bool is_gone = false;     // left the picture at once, while its voice still fades
    };
    struct Drag {
        std::uint32_t id = 0;
        juce::Point<float> grip{};       // from the middle of the animal to the pointer
        juce::Point<float> position{};
        bool is_moving = false;          // further than a click
        bool is_outside = false;         // letting go removes it
    };
    struct Hover {
        std::size_t profile = 0;
        juce::Point<float> point{};
    };
    struct Drop {
        std::size_t profile = 0;
        float y = 0.0f;
    };
    struct Floe {
        juce::Rectangle<float> area{};
        float opacity = 0.0f;
    };
    using Layer = void (Stage::*)(juce::Graphics&);

    [[nodiscard]] const std::string& _profile_id(const whale_engine::AnimalState& animal) const;
    [[nodiscard]] Sprite* _sprite(std::uint32_t id);
    [[nodiscard]] const Sprite* _sprite(std::uint32_t id) const;
    [[nodiscard]] const whale_engine::AnimalState* _animal(std::uint32_t id) const;
    // Topmost animal under `point`.
    [[nodiscard]] const whale_engine::AnimalState* _animal_at(juce::Point<float> point) const;
    [[nodiscard]] juce::Point<float> _target(const whale_engine::AnimalState& animal) const;
    // The profile an animal would have when let go at height `y`: only the seal changes.
    [[nodiscard]] std::size_t _form_at(std::size_t profile, float y) const;
    [[nodiscard]] std::size_t _shown_profile(const whale_engine::AnimalState& animal) const;
    [[nodiscard]] juce::Rectangle<float> _picture(const std::string& profile, juce::Point<float> middle);
    [[nodiscard]] juce::Rectangle<float> _click_area(const whale_engine::AnimalState& animal, const Sprite& sprite) const;
    [[nodiscard]] bool _is_heard(const whale_engine::AnimalState& animal) const;
    [[nodiscard]] bool _is_dragged(std::uint32_t id) const { return drag_ && drag_->is_moving && drag_->id == id; }
    // One per group of seals on the ice.
    [[nodiscard]] std::vector<Floe> _floes() const;
    [[nodiscard]] float _opacity(const whale_engine::AnimalState& animal) const;

    void _update_sprites(double seconds, float surface_moved);
    // Beats tail and flippers, faster while the animal gets on; opens the mouth to sing.
    void _move_fins(Sprite& sprite, const whale_engine::AnimalState& animal, float moved, double seconds);
    [[nodiscard]] bool _is_singing(const whale_engine::AnimalState& animal) const;
    void _add_sprite(const whale_engine::AnimalState& animal);
    void _turn_someone(double seconds);
    void _update_lanes();
    void _update_mood(double seconds);
    // Tint the animals ask for: those of `medium` count fully, the others half.
    [[nodiscard]] juce::Colour _mood_of(whale_engine::Medium medium) const;
    void _notify_edit() const;
    void _carry_out(bool is_outside);

    // Layers from back to front; a decoration layer becomes one more entry in paint()'s list.
    void _paint_sky(juce::Graphics& g) { backdrop_.paint_sky(g, backdrop_state_); }
    void _paint_water(juce::Graphics& g) { backdrop_.paint_water(g, backdrop_state_); }
    // A soft light in its mood colour behind every animal that has one, on sky and water only.
    void _paint_glow(juce::Graphics& g);
    void _paint_lanes(juce::Graphics& g);
    void _paint_boat(juce::Graphics& g) { backdrop_.paint_boat(g, backdrop_state_); }
    void _paint_floes(juce::Graphics& g);
    void _paint_front_wave(juce::Graphics& g) { backdrop_.paint_front_wave(g, backdrop_state_); }
    void _paint_hydrophone(juce::Graphics& g) { backdrop_.paint_hydrophone(g, backdrop_state_); }
    void _paint_animals(juce::Graphics& g);
    void _paint_ring(juce::Graphics& g, const Sprite& sprite, juce::Rectangle<float> area) const;
    void _paint_hover(juce::Graphics& g);
    // Where letting go removes, while something is dragged in the bare picture.
    void _paint_edge(juce::Graphics& g);

    AutoplayerCore& core_;
    ArtLibrary& art_;
    StageBackdrop backdrop_;
    BackdropState backdrop_state_{};
    std::vector<whale_engine::AnimalState> animals_;   // in drawing order
    std::vector<Sprite> sprites_;
    std::vector<Drop> drops_;   // added, but not yet seen in the engine's state
    Frame frame_{};
    float sky_strength_ = 0.0f, water_strength_ = 0.0f;   // of the mood; finer than a colour's 8 bits
    Lanes lanes_{};
    bool is_bare_ = false;
    std::optional<Drag> drag_;
    std::optional<Hover> hover_;
    double turn_wait_s_ = 0.0;
    juce::Random random_;
};

}  // namespace walsynth_autoplayer
