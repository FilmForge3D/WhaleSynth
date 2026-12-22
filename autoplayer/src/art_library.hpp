// Pictures of the autoplayer: the SVGs of design/ embedded in the program, rasterised once per size
// step and cached. Drawing scales the next larger step down, so distant animals stay smooth without
// filling hundreds of paths per frame.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace walsynth_autoplayer {

enum class ArtTone { full, grey };   // grey = muted animal (STYLE.md section 5)

// How an animal holds its fins right now.
struct Pose {
    float swim = 0.0f;       // phase of the tail beat, 0..1
    float strength = 0.0f;   // 0 = still, 1 = full strokes
    float mouth = 0.0f;      // 0 = closed, 1 = singing
};

class ArtLibrary {
public:
    // Draws `name` (SVG file name without extension) stretched into `area`, multiplied by `opacity`;
    // `facing` < 0 mirrors it, |facing| < 1 narrows it (an animal turning around).
    void draw(juce::Graphics& g, std::string_view name, juce::Rectangle<float> area, float opacity = 1.0f,
              ArtTone tone = ArtTone::full, float facing = 1.0f);
    // Lays `tint` over a picture just drawn into `area`, only where the picture is.
    void draw_tint(juce::Graphics& g, std::string_view name, juce::Rectangle<float> area, juce::Colour tint);
    // Same as draw() for an animal whose tail, flippers and jaw (groups of the SVG with `data-pivot`) follow `pose`.
    void draw_animal(juce::Graphics& g, std::string_view name, juce::Rectangle<float> area, float opacity, ArtTone tone, float facing, const Pose& pose);
    // Same as draw() for a large picture that seldom moves: the part of `area` inside `visible` is rasterised at
    // exactly its size on the screen, which is much cheaper to draw. While it changes from call to
    // call it is drawn like draw().
    void draw_still(juce::Graphics& g, std::string_view name, juce::Rectangle<float> area, juce::Rectangle<float> visible, float opacity = 1.0f);
    // Height of the picture per width.
    [[nodiscard]] float shape_of(std::string_view name);
    // True when the program carries this picture and could read it.
    [[nodiscard]] bool has(std::string_view name) { return _art(name).whole.drawable != nullptr; }

private:
    struct StillPlace {
        juce::Rectangle<float> area{};
        juce::Rectangle<float> visible{};
        float pixels_per_unit = 0.0f;
        bool operator==(const StillPlace&) const = default;
    };
    enum class Motion { none, tail, flipper_near, flipper_far, jaw, hem_near, hem_far };
    // A drawing with its rasterised sizes.
    struct Layer {
        std::unique_ptr<juce::Drawable> drawable;
        std::map<int, juce::Image> images;   // key: pixel width, negative = grey
        Motion motion = Motion::none;
        juce::Point<float> pivot{};
    };
    struct Art {
        Layer whole;
        std::vector<Layer> parts;            // from back to front, together the whole picture
        float width = 1.0f;   // of the viewBox
        float height = 1.0f;
        juce::Image still;                   // last picture of draw_still()
        StillPlace still_place{};            // where `still` belongs
        StillPlace last_place{};             // asked for in the last call
    };

    Art& _art(std::string_view name);
    static Motion _motion_of(const juce::String& group);
    static std::vector<Layer> _parts(const juce::XmlElement& svg);
    // How `layer` moves in the SVG's own coordinates.
    static juce::AffineTransform _movement(const Layer& layer, const Pose& pose);
    static const juce::Image& _image(const Art& art, Layer& layer, int pixel_width, ArtTone tone);
    static void _draw_layer(juce::Graphics& g, const Art& art, Layer& layer, juce::Rectangle<float> area, ArtTone tone, float facing,
                            const juce::AffineTransform& movement, bool is_mask = false);

    std::map<std::string, Art, std::less<>> arts_;
};

}  // namespace walsynth_autoplayer
