// Window content: layout and wiring of the parts.
#include "autoplayer_view.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace walsynth_autoplayer {

namespace {

constexpr int BAR_HEIGHT = 48, CONTROLS_HEIGHT = 74, SHELF_HEIGHT = 146;
constexpr int LONGEST_NAME = 40;
// Item ids of the scene menu: shipped scenes from 1, own ones from OWN_ID.
constexpr int OWN_ID = 1000, REMOVE_ID = 100000, UNREADABLE_ID = 100001;
constexpr double UNDO_S = 10.0;
constexpr double MOUSE_REST_S = 2.5;   // then the exit button of the bare picture hides
constexpr int BARE_BUTTON = 32;

juce::String _scene_name(const whale_engine::Scene& scene) { return juce::String::fromUTF8(scene.name.c_str()); }

bool _has_invented(const whale_engine::Scene& scene, const std::vector<whale_engine::Profile>& profiles) {
    return std::ranges::any_of(scene.groups, [&](const whale_engine::SceneGroup& group) {
        const auto profile = std::ranges::find(profiles, group.profile, &whale_engine::Profile::id);
        return profile != profiles.end() && profile->category == whale_engine::Category::invented;
    });
}

}  // namespace

AutoplayerView::AutoplayerView(AutoplayerCore& core, const juce::File& scene_folder, const std::optional<LastScene>& last)
    : core_(core), store_(scene_folder), stage_(core, art_), shelf_(core.profiles(), art_) {
    setLookAndFeel(&look_);
    addAndMakeVisible(canvas_);
    for (juce::Component* part : std::initializer_list<juce::Component*>{&scene_box_, &save_button_, &clear_button_, &audio_button_, &pause_button_, &stage_,
                                                                                 &controls_, &shelf_, &bare_button_, &carry_layer_}) {
        canvas_.addAndMakeVisible(part);
    }

    scene_box_.setTitle("Szene");
    scene_box_.onChange = [this] { _choose(scene_box_.getSelectedId()); };
    canvas_.addChildComponent(name_editor_);
    name_editor_.setTitle("Name der Szene");
    name_editor_.setFont(text_font(14.0f));
    name_editor_.setJustification(juce::Justification::centredLeft);
    name_editor_.setInputRestrictions(LONGEST_NAME);
    name_editor_.setSelectAllWhenFocused(true);
    name_editor_.onTextChange = [this] { _update_save_button(); };
    name_editor_.onEscapeKey = [this] { cancel_naming(); };
    name_editor_.onFocusLost = [this] { cancel_naming(); };
    name_editor_.onReturnKey = [this] { save_button_.onClick(); };
    // A click on it must not take the focus from the field, which would close it.
    save_button_.setMouseClickGrabsKeyboardFocus(false);
    save_button_.onClick = [this] {
        if (!name_editor_.isVisible()) return start_naming();
        if (save_button_.isEnabled() && !save_as(name_editor_.getText())) save_button_.setButtonText("Ging nicht");
    };
    clear_button_.onClick = [this] { can_undo_clear() ? undo_clear() : clear_scene(); };
    audio_button_.onClick = [this] {
        if (on_audio_settings) on_audio_settings();
    };
    pause_button_.onClick = [this] { set_paused(!core_.is_paused()); };
    controls_.on_change = [this](const whale_engine::SceneControls& controls) {
        core_.set_controls(controls);
        _mark_edited();
    };
    stage_.on_edit = [this] {
        _forget_cleared();
        _mark_edited();
    };
    stage_.on_carry_out = [this](std::optional<CarriedPicture> picture) {
        shelf_.set_removal_hint(picture.has_value());
        if (picture) picture->area = canvas_.getLocalArea(&stage_, picture->area);
        carry_layer_.carry(std::move(picture));
    };
    shelf_.on_drag = [this](std::size_t profile, const juce::MouseEvent& event) { _drag_from_shelf(profile, event); };
    shelf_.on_recall = [this](std::size_t profile) { _recall(profile); };
    shelf_.on_send_back = [this](std::size_t profile) { _send_back(profile); };
    shelf_.on_drop = [this](std::size_t profile, const juce::MouseEvent& event) { _drop_from_shelf(profile, event); };

    bare_button_.onClick = [this] { is_bare_ ? static_cast<void>(press(juce::KeyPress(juce::KeyPress::escapeKey))) : set_bare(true); };
    setSize(VIEW_WIDTH, VIEW_HEIGHT);
    _fill_menu();
    if (last) _go_on(*last);
    else load_scene(0);
}

AutoplayerView::~AutoplayerView() { setLookAndFeel(nullptr); }

void AutoplayerView::advance(double seconds) {
    stage_.advance(seconds);
    shelf_.show(stage_.animals());
    shelf_.advance(seconds);
    carry_layer_.advance(seconds);
    undo_left_s_ = std::max(0.0, undo_left_s_ - seconds);
    _update_clear_button();
    if (is_bare_) _show_exit(seconds);
}

void AutoplayerView::_drag_from_shelf(std::size_t profile, const juce::MouseEvent& event) {
    const juce::Point<float> point = event.getEventRelativeTo(&stage_).position;
    stage_.hover(profile, point);
    if (stage_.is_inside(point)) return carry_layer_.carry(std::nullopt);
    CarriedPicture picture = stage_.picture_at(profile, point);
    picture.area = canvas_.getLocalArea(&stage_, picture.area);
    carry_layer_.carry(std::move(picture));
}

void AutoplayerView::_drop_from_shelf(std::size_t profile, const juce::MouseEvent& event) {
    const juce::Point<float> point = event.getEventRelativeTo(&stage_).position;
    carry_layer_.carry(std::nullopt);
    const bool is_staying = stage_.drop(profile, point);
    // A new one of the species: from now on the button calls back again.
    if (is_staying) shelf_.offer_send_back(profile, false);
    if (is_staying || event.getDistanceFromDragStart() == 0) return;
    CarriedPicture picture = stage_.picture_at(profile, point);
    picture.area = canvas_.getLocalArea(&stage_, picture.area);
    carry_layer_.glide_home(std::move(picture), canvas_.getLocalArea(&shelf_, shelf_.picture_of(profile)));
    if (stage_.is_full() && stage_.is_inside(point)) shelf_.flash_full();
}

void AutoplayerView::_recall(std::size_t profile) {
    const juce::Rectangle<float> home = canvas_.getLocalArea(&shelf_, shelf_.picture_of(profile));
    Stage::Recalled recalled = stage_.recall(profile);
    recalled_[profile] = std::move(recalled.animals);
    shelf_.offer_send_back(profile, true);
    for (CarriedPicture& picture : recalled.pictures) {
        picture.area = canvas_.getLocalArea(&stage_, picture.area);
        carry_layer_.glide_home(std::move(picture), home);
    }
}

void AutoplayerView::_send_back(std::size_t profile) {
    if (stage_.send_back(recalled_[profile])) shelf_.offer_send_back(profile, false);
    else shelf_.flash_full();
}

void AutoplayerView::clear_scene() {
    cleared_ = core_.animals();
    undo_left_s_ = UNDO_S;
    core_.clear();
    _mark_edited();
    _update_clear_button();
}

void AutoplayerView::undo_clear() {
    core_.restore(cleared_);
    _forget_cleared();
}

void AutoplayerView::_forget_cleared() {
    undo_left_s_ = 0.0;
    _update_clear_button();
}

void AutoplayerView::_update_clear_button() {
    clear_button_.setButtonText(can_undo_clear() ? juce::String::fromUTF8("Rückgängig") : "Leeren");
    // Animals still fading take places in the engine: a second clearing waits until undoing it has room.
    clear_button_.setEnabled(can_undo_clear() || (stage_.animal_count() > 0 && stage_.animals().size() <= whale_engine::MAX_SCENE_ANIMALS));
}

void AutoplayerView::load_scene(std::size_t index) {
    core_.load_scene(index);
    _begin(core_.scenes()[index]);
}

void AutoplayerView::load_own_scene(std::size_t index) {
    core_.play(store_.scenes()[index]);
    _begin(store_.scenes()[index]);
}

void AutoplayerView::_begin(const whale_engine::Scene& scene) {
    _forget_cleared();
    for (const auto& [profile, animals] : recalled_) shelf_.offer_send_back(profile, false);
    scene_ = scene;
    is_edited_ = false;
    controls_.show(core_.controls());
    _show_scene();
}

void AutoplayerView::_go_on(const LastScene& last) {
    const juce::String name = _scene_name(last.scene);
    const auto shipped = std::ranges::find(core_.scenes(), last.scene.name, &whale_engine::Scene::name);
    if (!last.is_edited && shipped != core_.scenes().end()) return load_scene(static_cast<std::size_t>(shipped - core_.scenes().begin()));
    if (const auto own = store_.find(name); !last.is_edited && own) return load_own_scene(*own);
    // Edited, or its file is gone.
    core_.play(last.scene);
    _begin(last.scene);
    _mark_edited();
}

LastScene AutoplayerView::last_scene() const { return {is_edited_ ? core_.present_scene(scene_) : scene_, is_edited_}; }

juce::String AutoplayerView::scene_text() const { return _scene_name(scene_) + (is_edited_ ? juce::String::fromUTF8(" (verändert)") : juce::String()); }

void AutoplayerView::_mark_edited() {
    is_edited_ = true;
    _show_scene();
}

void AutoplayerView::_fill_menu() {
    scene_box_.clear(juce::dontSendNotification);
    // The invented species stand at the end.
    bool is_invented = false;
    for (std::size_t index = 0; index < core_.scenes().size(); ++index) {
        if (!is_invented && _has_invented(core_.scenes()[index], core_.profiles())) {
            scene_box_.addSectionHeading("Fantasy");
            is_invented = true;
        }
        scene_box_.addItem(_scene_name(core_.scenes()[index]), static_cast<int>(index) + 1);
    }
    if (!store_.scenes().empty()) scene_box_.addSectionHeading("Eigene Szenen");
    for (std::size_t index = 0; index < store_.scenes().size(); ++index) {
        scene_box_.addItem(_scene_name(store_.scenes()[index]), OWN_ID + static_cast<int>(index));
    }
    for (int index = 0; index < store_.unreadable().size(); ++index) {
        scene_box_.addItem(store_.unreadable()[index] + juce::String::fromUTF8(" (nicht lesbar)"), UNREADABLE_ID + index);
        scene_box_.setItemEnabled(UNREADABLE_ID + index, false);
    }
}

void AutoplayerView::_show_scene() {
    const juce::String name = _scene_name(scene_);
    const auto own = store_.find(name);
    // Only the current own scene can be removed.
    if (scene_box_.indexOfItemId(REMOVE_ID) >= 0) _fill_menu();
    if (own) {
        scene_box_.addSeparator();
        scene_box_.addItem(juce::String::fromUTF8("„") + name + juce::String::fromUTF8("“ löschen"), REMOVE_ID);
    }
    // Edited it is no longer the scene of the menu; choosing that again brings it back.
    scene_box_.setTextWhenNothingSelected(scene_text());
    const auto shipped = std::ranges::find(core_.scenes(), scene_.name, &whale_engine::Scene::name);
    int id = 0;
    if (own) id = OWN_ID + static_cast<int>(*own);
    else if (shipped != core_.scenes().end()) id = static_cast<int>(shipped - core_.scenes().begin()) + 1;
    scene_box_.setSelectedId(is_edited_ ? 0 : id, juce::dontSendNotification);
}

void AutoplayerView::_choose(int menu_id) {
    if (menu_id == REMOVE_ID) remove_own_scene();
    else if (menu_id >= OWN_ID) load_own_scene(static_cast<std::size_t>(menu_id - OWN_ID));
    else if (menu_id > 0) load_scene(static_cast<std::size_t>(menu_id - 1));
}

bool AutoplayerView::_is_shipped(const juce::String& name) const {
    return std::ranges::any_of(core_.scenes(), [&](const whale_engine::Scene& scene) { return _scene_name(scene).equalsIgnoreCase(name); });
}

juce::String AutoplayerView::_suggested_name() const {
    const juce::String name = _scene_name(scene_);
    if (!_is_shipped(name)) return name;
    int number = 2;
    while (store_.find(name + " " + juce::String(number))) ++number;
    return name + " " + juce::String(number);
}

void AutoplayerView::start_naming() {
    name_editor_.setText(_suggested_name(), juce::dontSendNotification);
    name_editor_.setVisible(true);
    scene_box_.setVisible(false);
    _update_save_button();
    name_editor_.grabKeyboardFocus();
}

void AutoplayerView::cancel_naming() {
    if (!name_editor_.isVisible()) return;
    // The box first: hiding the field loses its focus, which calls this again.
    scene_box_.setVisible(!is_bare_);
    name_editor_.setVisible(false);
    _update_save_button();
}

void AutoplayerView::_update_save_button() {
    const juce::String name = name_editor_.getText().trim();
    const bool is_naming = name_editor_.isVisible();
    const bool is_taken = is_naming && _is_shipped(name);
    save_button_.setEnabled(!is_naming || (name.isNotEmpty() && !is_taken));
    save_button_.setButtonText(is_taken ? "Vergeben" : is_naming && store_.find(name) ? "Ersetzen" : "Speichern");
}

bool AutoplayerView::save_as(const juce::String& name) {
    whale_engine::Scene scene = last_scene().scene;
    scene.name = name.trim().toStdString();
    if (scene.name.empty() || _is_shipped(name.trim()) || !store_.save(scene)) return false;
    // What was saved now is the scene, with the id its file gave it.
    scene_ = store_.scenes()[*store_.find(name.trim())];
    is_edited_ = false;
    _fill_menu();
    _show_scene();
    cancel_naming();
    return true;
}

void AutoplayerView::remove_own_scene() {
    if (const auto own = store_.find(_scene_name(scene_))) store_.remove(*own);
    _fill_menu();
    _mark_edited();
}

void AutoplayerView::set_paused(bool is_paused) {
    core_.set_paused(is_paused);
    pause_button_.setButtonText(is_paused ? "Weiter" : "Pause");
    pause_button_.setToggleState(is_paused, juce::dontSendNotification);
}

void AutoplayerView::set_has_sound(bool has_sound) {
    audio_button_.setButtonText(has_sound ? "Audio" : juce::String::fromUTF8("Kein Ton – Gerät wählen"));
}

juce::Image AutoplayerView::icon() {
    juce::Image image(juce::Image::ARGB, 128, 128, true, juce::SoftwareImageType());
    juce::Graphics g(image);
    art_.draw(g, "icon", image.getBounds().toFloat());
    return image;
}

void AutoplayerView::paint(juce::Graphics& g) { g.fillAll(colours::PANEL); }

void AutoplayerView::resized() { _lay_out(); }

void AutoplayerView::_lay_out() {
    const auto width = static_cast<float>(getWidth()), height = static_cast<float>(getHeight());
    const float scale = juce::jmin(width / static_cast<float>(VIEW_WIDTH), height / (is_bare_ ? STAGE_HEIGHT : static_cast<float>(VIEW_HEIGHT)));
    if (scale <= 0.0f) return;
    canvas_.setTransform(juce::AffineTransform::scale(scale));
    canvas_.setBounds(0, 0, static_cast<int>(std::ceil(width / scale)), static_cast<int>(std::ceil(height / scale)));
    auto area = canvas_.getLocalBounds();
    carry_layer_.setBounds(area);
    if (is_bare_) {
        stage_.setBounds(area);
        bare_button_.setBounds(area.removeFromTop(BARE_BUTTON + 40).removeFromRight(BARE_BUTTON + 40).reduced(20));
        return;
    }
    auto bar = area.removeFromTop(BAR_HEIGHT).reduced(14, 8);
    scene_box_.setBounds(bar.removeFromLeft(260));
    bar.removeFromLeft(10);
    name_editor_.setBounds(scene_box_.getBounds());
    save_button_.setBounds(bar.removeFromLeft(110));
    bar.removeFromLeft(10);
    clear_button_.setBounds(bar.removeFromLeft(110));
    bare_button_.setBounds(bar.removeFromRight(BARE_BUTTON));
    bar.removeFromRight(10);
    pause_button_.setBounds(bar.removeFromRight(100));
    bar.removeFromRight(10);
    audio_button_.setBounds(bar.removeFromRight(210));
    shelf_.setBounds(area.removeFromBottom(SHELF_HEIGHT));
    controls_.setBounds(area.removeFromBottom(CONTROLS_HEIGHT));
    stage_.setBounds(area.withTrimmedBottom(8));
}

void AutoplayerView::set_bare(bool is_bare) {
    is_bare_ = is_bare;
    mouse_rest_s_ = 0.0;
    cancel_naming();
    for (juce::Component* part : std::initializer_list<juce::Component*>{&scene_box_, &save_button_, &clear_button_, &audio_button_, &pause_button_, &controls_, &shelf_}) {
        part->setVisible(!is_bare);
    }
    bare_button_.setVisible(true);
    bare_button_.setToggleState(is_bare, juce::dontSendNotification);
    stage_.set_bare(is_bare);
    _lay_out();
}

void AutoplayerView::_show_exit(double seconds) {
    const juce::Point<int> mouse = getMouseXYRelative();
    mouse_rest_s_ = mouse == last_mouse_ ? mouse_rest_s_ + seconds : 0.0;
    last_mouse_ = mouse;
    bare_button_.setVisible(mouse_rest_s_ < MOUSE_REST_S);
}

bool AutoplayerView::press(const juce::KeyPress& key) {
    const bool is_leaving = key == juce::KeyPress::escapeKey && is_bare_;
    if (key != juce::KeyPress::F11Key && !is_leaving) return false;
    const bool was_full_screen = std::exchange(is_full_screen_, !is_leaving && !is_full_screen_);
    set_bare(is_full_screen_);
    if (was_full_screen != is_full_screen_ && on_full_screen) on_full_screen(is_full_screen_);
    return true;
}

void BareButton::paintButton(juce::Graphics& g, bool is_over, bool is_down) {
    const juce::Rectangle<float> area = getLocalBounds().toFloat();
    draw_surface(g, area, 8.0f, (is_over || is_down ? colours::LIFT : colours::SURFACE).withAlpha(getToggleState() ? 0.75f : 1.0f));
    const juce::Rectangle<float> square = juce::Rectangle<float>(14.0f, 14.0f).withCentre(area.getCentre());
    constexpr float ARM = 4.5f;
    juce::Path corners;
    for (const float side_x : {-1.0f, 1.0f}) {
        for (const float side_y : {-1.0f, 1.0f}) {
            const juce::Point<float> outer = square.getCentre() + juce::Point<float>(side_x, side_y) * (square.getWidth() / 2.0f);
            const juce::Point<float> inner = outer - juce::Point<float>(side_x, side_y) * ARM;
            const juce::Point<float> tip = getToggleState() ? inner : outer;
            corners.startNewSubPath(getToggleState() ? outer.x : inner.x, tip.y);
            corners.lineTo(tip);
            corners.lineTo(tip.x, getToggleState() ? outer.y : inner.y);
        }
    }
    g.setColour(colours::WARM);
    g.strokePath(corners, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

}  // namespace walsynth_autoplayer
