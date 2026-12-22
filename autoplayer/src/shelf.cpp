// Shelf drawing and dragging.
#include "shelf.hpp"

#include "look.hpp"
#include "species_table.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace walsynth_autoplayer {

namespace {

constexpr float MARGIN = 14.0f;
constexpr float TAB_WIDTH = 150.0f, TAB_HEIGHT = 28.0f, TAB_GAP = 6.0f;
constexpr float TILE_HEIGHT = 100.0f, TILE_GAP = 8.0f;
constexpr float PICTURE_WIDTH = 104.0f, PICTURE_Y = 34.0f;

// Tiles while the scene is full, and the open shelf while something is thrown back.
constexpr double SEND_BACK_S = 10.0;   // like the undo of the clear button
constexpr float RECALL_SIZE = 22.0f, RECALL_MARGIN = 5.0f;
constexpr float FULL_OPACITY = 0.6f;
constexpr float DOT_GAP = 15.0f, DOT_SIZE = 7.0f, DOT_GROWTH = 5.0f;
// The dots light up one after the other, each for DOT_FLASH_S.
constexpr double DOT_FLASH_S = 0.6, DOT_DELAY_S = 0.04;
constexpr double FLASH_S = DOT_FLASH_S + DOT_DELAY_S * static_cast<double>(whale_engine::MAX_SCENE_ANIMALS);
const juce::Colour DROP_FILL{0xff1b5470};

juce::String _place_text(const std::string& profile) {
    if (is_seal(profile)) return "Wasser/Eis";
    return look_of(profile).habitat == Habitat::air ? "Luft" : juce::String();
}

}  // namespace

Shelf::Shelf(const std::vector<whale_engine::Profile>& profiles, ArtLibrary& art) : profiles_(profiles), art_(art), uses_(profiles.size()), offered_s_(profiles.size()) {
    for (std::size_t index = 0; index < profiles.size(); ++index) {
        if (profiles[index].id == SEAL_ON_ICE) continue;   // the seal's one tile is the one in the water
        species_[static_cast<std::size_t>(profiles[index].category)].push_back(index);
    }
    for (std::vector<std::size_t>& tab : species_) {
        std::ranges::sort(tab, {}, [&](std::size_t index) { return std::pair(profiles[index].display_depth_m, look_of(profiles[index].id).air_lane); });
    }
}

void Shelf::show(const std::vector<whale_engine::AnimalState>& animals) {
    std::vector<Use> uses(profiles_.size());
    std::set<std::uint32_t> groups;
    for (const whale_engine::AnimalState& animal : animals) {
        if (animal.is_leaving) continue;
        const std::string_view id = profiles_[animal.profile].id;
        const auto tile = std::ranges::find(profiles_, id == SEAL_ON_ICE ? SEAL_IN_WATER : id, &whale_engine::Profile::id);
        Use& use = uses[static_cast<std::size_t>(tile - profiles_.begin())];
        ++use.animals;
        if (groups.insert(animal.group).second) ++use.groups;
    }
    if (uses == uses_) return;
    uses_ = std::move(uses);
    repaint();
}

void Shelf::set_removal_hint(bool is_removing) {
    if (is_removing == is_removing_) return;
    is_removing_ = is_removing;
    repaint();
}

void Shelf::select(whale_engine::Category category) {
    open_tab_ = static_cast<std::size_t>(category);
    repaint();
}

int Shelf::_animal_count() const {
    return std::accumulate(uses_.begin(), uses_.end(), 0, [](int sum, const Use& use) { return sum + use.animals; });
}

void Shelf::flash_full() {
    flash_s_ = FLASH_S;
    repaint();
}

void Shelf::offer_send_back(std::size_t profile, bool is_offered) {
    offered_s_[profile] = is_offered ? SEND_BACK_S : 0.0;
    repaint();
}

void Shelf::advance(double seconds) {
    for (double& left_s : offered_s_) {
        if (left_s <= 0.0) continue;
        left_s = std::max(0.0, left_s - seconds);
        if (left_s <= 0.0) repaint();
    }
    if (flash_s_ <= 0.0) return;
    flash_s_ = std::max(0.0, flash_s_ - seconds);
    repaint();
}

juce::Rectangle<float> Shelf::picture_of(std::size_t profile) {
    const std::optional<juce::Rectangle<float>> tile = tile_of(profile);
    const juce::Point<float> middle = tile ? juce::Point<float>(tile->getCentreX(), tile->getY() + PICTURE_Y) : getLocalBounds().toFloat().getCentre();
    return juce::Rectangle<float>(PICTURE_WIDTH, PICTURE_WIDTH * art_.shape_of(look_of(profiles_[profile].id).art)).withCentre(middle);
}

juce::Rectangle<float> Shelf::_tab(std::size_t category) const {
    return {MARGIN + static_cast<float>(category) * (TAB_WIDTH + TAB_GAP), 0.0f, TAB_WIDTH, TAB_HEIGHT};
}

std::optional<juce::Rectangle<float>> Shelf::tile_of(std::size_t profile) const {
    const std::vector<std::size_t>& tab = species_[open_tab_];
    const auto found = std::ranges::find(tab, profile);
    if (found == tab.end()) return std::nullopt;
    // The fullest tab fills the width, the others keep its tile size.
    const auto columns = static_cast<float>(std::ranges::max(species_, {}, &std::vector<std::size_t>::size).size());
    const float width = (static_cast<float>(getWidth()) - 2.0f * MARGIN + TILE_GAP) / columns - TILE_GAP;
    const auto column = static_cast<float>(found - tab.begin());
    return juce::Rectangle<float>(MARGIN + column * (width + TILE_GAP), TAB_HEIGHT + 8.0f, width, TILE_HEIGHT);
}

std::optional<juce::Rectangle<float>> Shelf::recall_button_of(std::size_t profile) const {
    const std::optional<juce::Rectangle<float>> tile = tile_of(profile);
    if (!tile || (uses_[profile].animals == 0 && offered_s_[profile] <= 0.0)) return std::nullopt;
    return juce::Rectangle<float>(tile->getRight() - RECALL_MARGIN - RECALL_SIZE, tile->getY() + RECALL_MARGIN, RECALL_SIZE, RECALL_SIZE);
}

std::optional<std::size_t> Shelf::_recall_at(juce::Point<float> point) const {
    for (const std::size_t profile : species_[open_tab_]) {
        const std::optional<juce::Rectangle<float>> button = recall_button_of(profile);
        if (button && button->contains(point)) return profile;
    }
    return std::nullopt;
}

std::optional<std::size_t> Shelf::_species_at(juce::Point<float> point) const {
    for (const std::size_t profile : species_[open_tab_]) {
        if (tile_of(profile)->contains(point)) return profile;
    }
    return std::nullopt;
}

void Shelf::paint(juce::Graphics& g) {
    g.setColour(is_removing_ ? DROP_FILL : colours::PANEL);
    g.fillRect(getLocalBounds().toFloat().withTrimmedTop(TAB_HEIGHT));
    _paint_tabs(g);
    for (const std::size_t profile : species_[open_tab_]) _paint_tile(g, profile, *tile_of(profile));
}

void Shelf::_paint_tabs(juce::Graphics& g) const {
    for (std::size_t index = 0; index < CATEGORIES; ++index) {
        const juce::Rectangle<float> area = _tab(index);
        const bool is_open = index == open_tab_;
        juce::Path shape;
        shape.addRoundedRectangle(area.getX(), area.getY(), area.getWidth(), area.getHeight(), 8.0f, 8.0f, true, true, false, false);
        g.setColour(is_open ? colours::WARM : colours::SURFACE);
        g.fillPath(shape);
        g.setColour(is_open ? colours::DARK : colours::WARM);
        g.setFont(text_font(13.0f));
        g.drawText(category_name(static_cast<whale_engine::Category>(index)), area, juce::Justification::centred, false);
    }
    _paint_dots(g);
}

void Shelf::_paint_dots(juce::Graphics& g) const {
    constexpr auto PLACES = static_cast<int>(whale_engine::MAX_SCENE_ANIMALS);
    const int count = _animal_count();
    for (int index = 0; index < PLACES; ++index) {
        const double time_s = FLASH_S - flash_s_ - DOT_DELAY_S * index;
        const bool is_lit = flash_s_ > 0.0 && time_s > 0.0 && time_s < DOT_FLASH_S;
        const float light = is_lit ? std::sin(juce::MathConstants<float>::pi * static_cast<float>(time_s / DOT_FLASH_S)) : 0.0f;
        const juce::Point<float> middle(static_cast<float>(getWidth()) - MARGIN - DOT_SIZE / 2.0f - DOT_GAP * static_cast<float>(PLACES - 1 - index), TAB_HEIGHT / 2.0f);
        const auto dot = juce::Rectangle<float>(DOT_SIZE + DOT_GROWTH * light, DOT_SIZE + DOT_GROWTH * light).withCentre(middle);
        g.setColour(colours::WARM.withAlpha(0.3f * light));
        g.fillEllipse(dot.expanded(3.0f * light));
        g.setColour(index < count ? colours::GREY.interpolatedWith(colours::WARM, light) : colours::GREY.withAlpha(0.45f));
        if (index < count) g.fillEllipse(dot);
        else g.drawEllipse(dot.reduced(0.6f), 1.2f);
    }
}

void Shelf::_paint_tile(juce::Graphics& g, std::size_t profile, juce::Rectangle<float> area) {
    const SpeciesLook& look = look_of(profiles_[profile].id);
    const Use& use = uses_[profile];
    const float opacity = _animal_count() >= static_cast<int>(whale_engine::MAX_SCENE_ANIMALS) ? FULL_OPACITY : 1.0f;
    draw_surface(g, area, 8.0f, use.animals > 0 ? colours::LIFT : colours::SURFACE);
    art_.draw(g, look.art, picture_of(profile), opacity);

    const juce::String name = juce::String::fromUTF8(display_name(profiles_[profile]).c_str());
    g.setColour(colours::WARM.withAlpha(opacity));
    g.setFont(text_font(12.0f));
    g.drawText(name, area.withTop(area.getY() + 60.0f).withHeight(18.0f), juce::Justification::centred, false);

    _paint_recall(g, profile);

    juce::StringArray notes;
    if (use.animals > 0) notes.add(juce::String(use.animals) + (use.animals == 1 ? " Tier" : " Tiere"));
    if (use.groups > 1) notes.add(juce::String(use.groups) + " Gruppen");
    if (_place_text(profiles_[profile].id).isNotEmpty()) notes.add(_place_text(profiles_[profile].id));
    g.setColour(colours::GREY.withAlpha(opacity * 0.8f));
    g.setFont(text_font(10.5f));
    g.drawText(notes.joinIntoString(juce::String::fromUTF8(" · ")), area.withTop(area.getY() + 78.0f).withHeight(16.0f),
               juce::Justification::centred, false);
}

// An arrow that turns round and comes back; mirrored, it goes out again.
void Shelf::_paint_recall(juce::Graphics& g, std::size_t profile) const {
    const std::optional<juce::Rectangle<float>> button = recall_button_of(profile);
    if (!button) return;
    const bool is_hovered = recall_hovered_ == profile;
    g.setColour(is_hovered ? colours::WARM : colours::SURFACE);
    g.fillEllipse(*button);
    const float x = button->getCentreX(), y = button->getCentreY();
    juce::Path arrow;
    arrow.startNewSubPath(x - 4.0f, y + 4.5f);
    arrow.lineTo(x + 1.5f, y + 4.5f);
    arrow.addCentredArc(x + 1.5f, y + 1.0f, 3.5f, 3.5f, 0.0f, juce::MathConstants<float>::pi, 0.0f);
    arrow.lineTo(x - 5.0f, y - 2.5f);
    arrow.startNewSubPath(x - 2.2f, y - 5.3f);
    arrow.lineTo(x - 5.0f, y - 2.5f);
    arrow.lineTo(x - 2.2f, y + 0.3f);
    g.setColour(is_hovered ? colours::DARK : colours::WARM);
    if (offered_s_[profile] > 0.0) arrow.applyTransform(juce::AffineTransform::scale(-1.0f, 1.0f, x, y));
    g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void Shelf::mouseExit(const juce::MouseEvent&) {
    recall_hovered_.reset();
    repaint();
}

void Shelf::mouseDown(const juce::MouseEvent& event) {
    for (std::size_t index = 0; index < CATEGORIES; ++index) {
        if (_tab(index).contains(event.position)) return select(static_cast<whale_engine::Category>(index));
    }
    if (const auto recalled = _recall_at(event.position)) {
        // Recalled ones count until they have faded, so the offer goes first.
        const auto& action = offered_s_[*recalled] > 0.0 ? on_send_back : on_recall;
        if (action) action(*recalled);
        return;
    }
    dragged_ = _species_at(event.position);
}

void Shelf::mouseDrag(const juce::MouseEvent& event) {
    if (dragged_ && on_drag) on_drag(*dragged_, event);
}

void Shelf::mouseUp(const juce::MouseEvent& event) {
    if (dragged_ && on_drop) on_drop(*dragged_, event);
    dragged_.reset();
}

void Shelf::mouseMove(const juce::MouseEvent& event) {
    const auto recall = _recall_at(event.position);
    if (recall != recall_hovered_) repaint();
    recall_hovered_ = recall;
    if (recall) return setMouseCursor(juce::MouseCursor::PointingHandCursor);
    const bool is_on_tab = event.position.y < TAB_HEIGHT && event.position.x < _tab(CATEGORIES - 1).getRight();
    const bool is_on_tile = _species_at(event.position).has_value();
    if (is_on_tile) setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    else setMouseCursor(is_on_tab ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

}  // namespace walsynth_autoplayer
