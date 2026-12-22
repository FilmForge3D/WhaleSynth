// Lies over the whole window and shows an animal on its way outside the stage: in the user's hand
// beyond the stage's edge, or gliding back to its place on the shelf when it could not stay.
#pragma once

#include "art_library.hpp"

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>
#include <string>
#include <vector>

namespace walsynth_autoplayer {

// A picture and where it is.
struct CarriedPicture {
    std::string art;
    juce::Rectangle<float> area{};
};

class CarryLayer : public juce::Component {
public:
    explicit CarryLayer(ArtLibrary& art);

    // Shows the animal in the hand; nullopt = the hand is empty or over the stage.
    void carry(std::optional<CarriedPicture> picture);
    // Sends `picture` to `home`, where it turns to the right like the tiles and is gone.
    void glide_home(CarriedPicture picture, juce::Rectangle<float> home);
    void advance(double seconds);
    [[nodiscard]] bool is_empty() const { return !carried_ && glides_.empty(); }

    void paint(juce::Graphics& g) override;

private:
    struct Glide {
        CarriedPicture picture{};
        juce::Rectangle<float> home{};
        double time_s = 0.0;
    };

    ArtLibrary& art_;
    std::optional<CarriedPicture> carried_;
    std::vector<Glide> glides_;
};

}  // namespace walsynth_autoplayer
