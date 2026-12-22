// The six coarse controls as sliders without numbers, in two titled groups: the scene (weather,
// bubbles, activity) and the volumes (whales, ocean, wind). A double click returns to the default
// sound: the middle, for the weather calm.
#pragma once

#include <whale_engine/scene.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

namespace walsynth_autoplayer {

class ControlRow : public juce::Component {
public:
    ControlRow();

    // Shows `controls` without calling on_change.
    void show(const whale_engine::SceneControls& controls);
    [[nodiscard]] juce::Slider& slider(std::size_t index) { return sliders_[index]; }

    std::function<void(const whale_engine::SceneControls&)> on_change;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    static constexpr std::size_t COUNT = 6;

    std::array<juce::Slider, COUNT> sliders_;
};

}  // namespace walsynth_autoplayer
