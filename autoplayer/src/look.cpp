// Widget drawing.
#include "look.hpp"

namespace walsynth_autoplayer {

namespace {

constexpr int THUMB_RADIUS = 9;
constexpr float CORNER = 8.0f;

}  // namespace

juce::Font text_font(float height, bool is_bold) {
    // The typeface is still open (STYLE.md section 7): Segoe UI as in the mockup, elsewhere the
    // system's sans serif.
#if JUCE_WINDOWS
    const juce::String name = "Segoe UI";
#else
    const juce::String name = juce::Font::getDefaultSansSerifFontName();
#endif
    // JUCE counts ascent plus descent, the mockup's pixel sizes the em square.
    constexpr float JUCE_HEIGHT_PER_EM = 1.25f;
    return juce::Font(juce::FontOptions(name, height * JUCE_HEIGHT_PER_EM, is_bold ? juce::Font::bold : juce::Font::plain));
}

void draw_surface(juce::Graphics& g, juce::Rectangle<float> area, float corner, juce::Colour fill) {
    juce::Path shape;
    shape.addRoundedRectangle(area, corner);
    g.setColour(fill);
    g.fillPath(shape);
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(shape);
    g.setColour(colours::WARM.withAlpha(0.07f));
    g.fillRect(area.withHeight(juce::jmin(9.0f, area.getHeight() * 0.3f)));
}

Look::Look() {
    setColour(juce::ResizableWindow::backgroundColourId, colours::PANEL);
    setColour(juce::DocumentWindow::textColourId, colours::WARM);
    setColour(juce::Label::textColourId, colours::WARM);
    setColour(juce::TextButton::buttonColourId, colours::SURFACE);
    setColour(juce::TextButton::textColourOffId, colours::WARM);
    setColour(juce::TextButton::textColourOnId, colours::DARK);
    setColour(juce::ComboBox::backgroundColourId, colours::SURFACE);
    setColour(juce::ComboBox::textColourId, colours::WARM);
    setColour(juce::ComboBox::arrowColourId, colours::WARM);
    setColour(juce::PopupMenu::backgroundColourId, colours::SURFACE);
    setColour(juce::PopupMenu::textColourId, colours::WARM);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::WARM);
    setColour(juce::PopupMenu::highlightedTextColourId, colours::DARK);
    setColour(juce::PopupMenu::headerTextColourId, colours::GREY);
    setColour(juce::TextEditor::backgroundColourId, colours::LIFT);
    setColour(juce::TextEditor::textColourId, colours::WARM);
    setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::TextEditor::focusedOutlineColourId, colours::WARM);
    setColour(juce::TextEditor::highlightColourId, colours::WARM);
    setColour(juce::TextEditor::highlightedTextColourId, colours::DARK);
    setColour(juce::CaretComponent::caretColourId, colours::WARM);
    setColour(juce::ListBox::backgroundColourId, colours::SURFACE);
    setColour(juce::ListBox::textColourId, colours::WARM);
}

void Look::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& fill, bool is_over, bool) {
    const juce::Colour resting = is_over ? colours::LIFT : fill;
    draw_surface(g, button.getLocalBounds().toFloat(), CORNER, button.getToggleState() ? colours::WARM : resting);
}

juce::Font Look::getTextButtonFont(juce::TextButton&, int) { return text_font(14.0f); }

void Look::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) {
    draw_surface(g, juce::Rectangle<int>(width, height).toFloat(), CORNER, box.findColour(juce::ComboBox::backgroundColourId));
    juce::Path arrow;
    const float x = static_cast<float>(width) - 22.0f;
    const float y = static_cast<float>(height) / 2.0f;
    arrow.addTriangle(x, y - 2.5f, x + 9.0f, y - 2.5f, x + 4.5f, y + 3.5f);
    g.setColour(colours::WARM);
    g.fillPath(arrow);
}

juce::Font Look::getComboBoxFont(juce::ComboBox&) { return text_font(14.0f); }

juce::Font Look::getPopupMenuFont() { return text_font(14.0f); }

juce::PopupMenu::Options Look::getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label& label) {
    return juce::PopupMenu::Options()
        .withTargetComponent(&box)
        .withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::downwards)
        .withInitiallySelectedItem(box.getSelectedId())
        .withMinimumWidth(box.getWidth())
        .withMaximumNumColumns(1)
        .withStandardItemHeight(label.getHeight());
}

int Look::getSliderThumbRadius(juce::Slider&) { return THUMB_RADIUS; }

void Look::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position, float, float,
                            juce::Slider::SliderStyle, juce::Slider& slider) {
    const float middle = static_cast<float>(y) + static_cast<float>(height) / 2.0f;
    const juce::Rectangle<float> track(static_cast<float>(x - THUMB_RADIUS), middle - 5.0f, static_cast<float>(width + 2 * THUMB_RADIUS), 10.0f);
    draw_surface(g, track, 5.0f, colours::SURFACE);
    const bool is_off = slider.getValue() <= slider.getMinimum();
    g.setColour(is_off ? colours::SLATE : colours::WARM);
    if (!is_off) g.fillRoundedRectangle(track.withRight(position), 5.0f);
    g.fillEllipse(juce::Rectangle<float>(2.0f * THUMB_RADIUS, 2.0f * THUMB_RADIUS).withCentre({position, middle}));
}

}  // namespace walsynth_autoplayer
