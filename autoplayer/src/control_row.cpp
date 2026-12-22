// Coarse control sliders.
#include "control_row.hpp"

#include "look.hpp"

namespace walsynth_autoplayer {

namespace {

struct Control {
    const char* name;   // UTF-8
    double whale_engine::SceneControls::* value;
};
constexpr std::array<Control, 6> CONTROLS = {{
    {"Wetter", &whale_engine::SceneControls::weather},
    {"Blasen", &whale_engine::SceneControls::bubbles},
    {"Aktivität", &whale_engine::SceneControls::activity},
    {"Wale", &whale_engine::SceneControls::whales},
    {"Ozean", &whale_engine::SceneControls::ocean},
    {"Wind", &whale_engine::SceneControls::wind},
}};
constexpr int LABEL_HEIGHT = 20;
// Titles over the first slider of each group, a line between the groups.
constexpr std::array<const char*, 2> GROUPS = {"SZENE", "LAUTSTÄRKE"};
constexpr std::size_t GROUP_SIZE = CONTROLS.size() / GROUPS.size();
constexpr int TITLE_HEIGHT = 20, MARGIN = 14;

}  // namespace

ControlRow::ControlRow() {
    for (std::size_t index = 0; index < COUNT; ++index) {
        juce::Slider& slider = sliders_[index];
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange(0.0, 1.0);
        slider.setDoubleClickReturnValue(true, whale_engine::SceneControls{}.*CONTROLS[index].value);
        slider.setTitle(juce::String::fromUTF8(CONTROLS[index].name));
        slider.onValueChange = [this] {
            whale_engine::SceneControls controls;
            for (std::size_t each = 0; each < COUNT; ++each) controls.*CONTROLS[each].value = sliders_[each].getValue();
            if (on_change) on_change(controls);
        };
        addAndMakeVisible(slider);
    }
}

void ControlRow::show(const whale_engine::SceneControls& controls) {
    for (std::size_t index = 0; index < COUNT; ++index) sliders_[index].setValue(controls.*CONTROLS[index].value, juce::dontSendNotification);
}

void ControlRow::resized() {
    const int width = getWidth() / static_cast<int>(COUNT);
    for (std::size_t index = 0; index < COUNT; ++index) {
        sliders_[index].setBounds(juce::Rectangle<int>(static_cast<int>(index) * width, TITLE_HEIGHT, width, getHeight() - TITLE_HEIGHT - LABEL_HEIGHT).reduced(MARGIN, 0));
    }
}

void ControlRow::paint(juce::Graphics& g) {
    g.setColour(colours::GREY);
    g.setFont(text_font(11.0f, true));
    for (std::size_t group = 0; group < GROUPS.size(); ++group) {
        const int left = sliders_[group * GROUP_SIZE].getX();
        g.drawText(juce::String::fromUTF8(GROUPS[group]), left, 4, getWidth() / 2 - 2 * MARGIN, TITLE_HEIGHT - 4, juce::Justification::centredLeft, false);
    }
    g.setColour(colours::LIFT);
    g.fillRect(sliders_[GROUP_SIZE].getX() - MARGIN, 8, 1, getHeight() - 14);
    g.setColour(colours::WARM);
    g.setFont(text_font(13.0f));
    for (std::size_t index = 0; index < COUNT; ++index) {
        g.drawText(juce::String::fromUTF8(CONTROLS[index].name), sliders_[index].getBounds().withY(getHeight() - LABEL_HEIGHT).withHeight(LABEL_HEIGHT),
                   juce::Justification::centredTop, false);
    }
}

}  // namespace walsynth_autoplayer
