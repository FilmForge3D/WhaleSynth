// Everything on the stage that is not an animal: sky, clouds, water, waves, bubbles, wind and the
// boat with its two microphones, one function per layer so the stage decides the order. Moves with
// the time it is given and follows the weather, bubbles, ocean and wind dials and the stage's frame. Look and numbers of
// mockup v5.
#pragma once

#include "art_library.hpp"
#include "stage_layout.hpp"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

namespace walsynth_autoplayer {

// Tint of sky and water; the alpha is its strength, transparent = the usual blue.
struct Mood {
    juce::Colour sky{};
    juce::Colour water{};
};

struct BackdropState {
    Frame frame{};
    double time_s = 0.0;
    double drift_s = 0.0;   // runs faster in a storm: waves, clouds and wind lines
    double bubbles = 0.5;   // coarse controls, 0..1
    double wind = 0.5;
    double ocean = 0.5;   // how much light falls into the water
    double storm = 0.0;   // glides after the weather dial
    bool is_hydrophone_on = true;
    bool is_air_microphone_on = true;
    bool has_labels = true;
    Mood mood{};

    // Moves the times on and the storm towards `weather`.
    void advance(double seconds, double weather);
};

class StageBackdrop {
public:
    explicit StageBackdrop(ArtLibrary& art);

    void paint_sky(juce::Graphics& g, const BackdropState& state);
    void paint_water(juce::Graphics& g, const BackdropState& state);
    void paint_boat(juce::Graphics& g, const BackdropState& state);
    // The wave that hides the keel and the floes' lower edge, drawn over the light.
    void paint_front_wave(juce::Graphics& g, const BackdropState& state);
    // Cable and hydrophone, in front of the wave.
    void paint_hydrophone(juce::Graphics& g, const BackdropState& state);

    // Areas that switch a microphone when clicked, its label included.
    [[nodiscard]] static bool is_on_hydrophone(const Frame& frame, juce::Point<float> point);
    [[nodiscard]] static bool is_on_air_microphone(const Frame& frame, juce::Point<float> point);
    // Where the two hang.
    [[nodiscard]] static juce::Rectangle<float> hydrophone(const Frame& frame);
    [[nodiscard]] static juce::Rectangle<float> air_microphone(const Frame& frame);

private:
    struct Bubble {
        float x = 0.0f, speed = 0.0f, radius = 0.0f, phase = 0.0f;   // x as a share of the width
    };
    struct Gust {
        float y = 0.0f, speed = 0.0f, length = 0.0f, phase = 0.0f;   // y as a share of the sky
    };

    struct Drop {
        float x = 0.0f, period_s = 0.0f, height = 0.0f, drift = 0.0f, radius = 0.0f, phase = 0.0f;   // x and phase as shares
    };

    // Shines in calm weather.
    void _paint_sun(juce::Graphics& g, const BackdropState& state);
    // Light in the water, behind the front wave.
    void _paint_rays(juce::Graphics& g, const BackdropState& state);
    // A row of waves.svg tiles.
    struct WaveRow {
        float length = 300.0f;   // of a tile
        float offset = 0.0f;     // left edge of the first one
        float scale = 1.0f;      // of its height
        float line_y = 0.0f;     // middle of the wave's line
    };
    static WaveRow _back_wave(const BackdropState& state);
    static WaveRow _front_wave(const BackdropState& state);
    // The area between `bottom` (or a top) and the curve `depth` below the wave's line.
    static juce::Path _along(const WaveRow& wave, float depth, float width, float bottom);

    void _paint_clouds(juce::Graphics& g, const BackdropState& state);
    void _paint_waves(juce::Graphics& g, const BackdropState& state, const WaveRow& wave);
    // Drops thrown up by the crests of the front wave.
    void _paint_spray(juce::Graphics& g, const BackdropState& state);
    void _paint_bubbles(juce::Graphics& g, const BackdropState& state);
    void _paint_wind(juce::Graphics& g, const BackdropState& state);

    ArtLibrary& art_;
    std::array<Bubble, 40> bubbles_{};
    std::array<Gust, 24> gusts_{};
    std::array<Drop, 70> drops_{};
};

}  // namespace walsynth_autoplayer
