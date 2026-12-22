// Colours and widget looks of the autoplayer after design/STYLE.md section 5: surfaces instead of
// frames, a band of light at the top edge, warm white as the only accent.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace walsynth_autoplayer {

namespace colours {

inline const juce::Colour WARM{0xfff2ead2};      // accent, text, light
inline const juce::Colour GREY{0xffc9d3d6};      // secondary text
inline const juce::Colour DARK{0xff14202e};      // text on warm white
inline const juce::Colour SLATE{0xff3d5266};     // knob of a control that is off
inline const juce::Colour PANEL{0xff062536};
inline const juce::Colour SURFACE{0xff0a3348};
inline const juce::Colour LIFT{0xff0f465f};      // hovered, or a species that is on stage

}  // namespace colours

juce::Font text_font(float height, bool is_bold = false);
// Fills `area` as a control surface with its band of light.
void draw_surface(juce::Graphics& g, juce::Rectangle<float> area, float corner, juce::Colour fill);

class Look : public juce::LookAndFeel_V4 {
public:
    Look();
    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& fill, bool is_over, bool is_down) override;
    juce::Font getTextButtonFont(juce::TextButton& button, int height) override;
    void drawComboBox(juce::Graphics& g, int width, int height, bool is_down, int button_x, int button_y, int button_width,
                      int button_height, juce::ComboBox& box) override;
    juce::Font getComboBoxFont(juce::ComboBox& box) override;
    juce::Font getPopupMenuFont() override;
    // Below the box whatever is selected; JUCE would lay the selected item over the box.
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label& label) override;
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position, float low, float high,
                          juce::Slider::SliderStyle style, juce::Slider& slider) override;
    int getSliderThumbRadius(juce::Slider& slider) override;
};

}  // namespace walsynth_autoplayer
