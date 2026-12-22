// The shelf: one tab per category, one tile per species (one for both seals) with its picture
// and how many of it are on the stage. A tile is dragged into the scene; an animal dragged back
// lights the shelf up; a button on the tile calls all of a species back. A row of dots, one per place in the scene, shows how full it is.
#pragma once

#include "art_library.hpp"
#include "autoplayer_core.hpp"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

namespace walsynth_autoplayer {

class Shelf : public juce::Component {
public:
    Shelf(const std::vector<whale_engine::Profile>& profiles, ArtLibrary& art);

    // Counts animals per species; repaints only when something changed.
    void show(const std::vector<whale_engine::AnimalState>& animals);
    void set_removal_hint(bool is_removing);
    // Makes the dots light up: somebody tried to add an animal to a full scene.
    void flash_full();
    void advance(double seconds);
    void select(whale_engine::Category category);
    // Place of a species' tile; nullopt while another tab is open.
    [[nodiscard]] std::optional<juce::Rectangle<float>> tile_of(std::size_t profile) const;
    // The button on it: calls all animals of the species back while some are on the stage, and for some
    // seconds after that sends them out again. nullopt = no button.
    [[nodiscard]] std::optional<juce::Rectangle<float>> recall_button_of(std::size_t profile) const;
    // Its picture there; the middle of the shelf while another tab is open.
    [[nodiscard]] juce::Rectangle<float> picture_of(std::size_t profile);

    // A tile is dragged, and let go; the event is relative to the shelf.
    std::function<void(std::size_t, const juce::MouseEvent&)> on_drag;
    std::function<void(std::size_t, const juce::MouseEvent&)> on_drop;

    std::function<void(std::size_t)> on_recall;
    std::function<void(std::size_t)> on_send_back;
    // Offers to send the species out again for the next seconds, or no longer.
    void offer_send_back(std::size_t profile, bool is_offered);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;

private:
    struct Use {
        int animals = 0;
        int groups = 0;
        bool operator==(const Use&) const = default;
    };
    static constexpr std::size_t CATEGORIES = 3;

    [[nodiscard]] juce::Rectangle<float> _tab(std::size_t category) const;
    [[nodiscard]] int _animal_count() const;
    // Species under `point`.
    [[nodiscard]] std::optional<std::size_t> _species_at(juce::Point<float> point) const;
    // Species whose recall button is under `point`.
    [[nodiscard]] std::optional<std::size_t> _recall_at(juce::Point<float> point) const;
    void _paint_recall(juce::Graphics& g, std::size_t profile) const;
    void _paint_tabs(juce::Graphics& g) const;
    void _paint_dots(juce::Graphics& g) const;
    void _paint_tile(juce::Graphics& g, std::size_t profile, juce::Rectangle<float> area);

    const std::vector<whale_engine::Profile>& profiles_;
    ArtLibrary& art_;
    std::array<std::vector<std::size_t>, CATEGORIES> species_{};   // profile indices per category, from the air down to the deep
    std::vector<Use> uses_;
    std::size_t open_tab_ = 0;
    std::optional<std::size_t> dragged_;
    std::optional<std::size_t> recall_hovered_;
    std::vector<double> offered_s_;   // per profile: time left to send it out again
    bool is_removing_ = false;
    double flash_s_ = 0.0;   // left
};

}  // namespace walsynth_autoplayer
