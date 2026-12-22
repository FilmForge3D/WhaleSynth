// The whole window content: scene choice, saving under a name typed in its place, clearing with undo, audio and pause buttons, stage, coarse controls and shelf
// on one canvas. The canvas is scaled so that its reference size fits the window, and the stage takes
// the room that is left, so there are no empty borders. Bare, only the stage is there. Works without
// a window and without an audio device, which is how the smoke test uses it.
#pragma once

#include "art_library.hpp"
#include "autoplayer_core.hpp"
#include "carry_layer.hpp"
#include "control_row.hpp"
#include "look.hpp"
#include "scene_store.hpp"
#include "shelf.hpp"
#include "stage.hpp"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace walsynth_autoplayer {

// Reference size.
inline constexpr int VIEW_WIDTH = 1180;
inline constexpr int VIEW_HEIGHT = 884;

// What the program goes on with at the next start.
struct LastScene {
    whale_engine::Scene scene{};
    bool is_edited = false;   // against the scene of that name
};

// Switches the bare picture on and off: four corners, pointing outwards or inwards.
class BareButton : public juce::Button {
public:
    BareButton() : juce::Button("Nur Bild") {}
    void paintButton(juce::Graphics& g, bool is_over, bool is_down) override;
};

class AutoplayerView : public juce::Component {
public:
    // Goes on with `last` or loads the first shipped scene; own scenes live in `scene_folder`.
    AutoplayerView(AutoplayerCore& core, const juce::File& scene_folder, const std::optional<LastScene>& last = std::nullopt);
    ~AutoplayerView() override;

    // Moves the picture on by `seconds`.
    void advance(double seconds);
    // A shipped scene by its place in AutoplayerCore::scenes().
    void load_scene(std::size_t index);
    // An own one by its place in own_scenes().
    void load_own_scene(std::size_t index);
    [[nodiscard]] const SceneStore& own_scenes() const { return store_; }
    // Opens the field for the name with a suggestion; save_as() or cancel_naming() close it.
    void start_naming();
    void cancel_naming();
    // Saves what is playing as an own scene; false for the name of a shipped scene or a failed write.
    bool save_as(const juce::String& name);
    // Takes the current own scene out of the menu; it goes on playing.
    void remove_own_scene();
    [[nodiscard]] LastScene last_scene() const;
    // Name of the scene, with a mark when it was edited.
    [[nodiscard]] juce::String scene_text() const;
    void set_paused(bool is_paused);
    // Lets all animals go; undo_clear() brings them back for the next seconds, until the scene is edited.
    void clear_scene();
    void undo_clear();
    [[nodiscard]] bool can_undo_clear() const { return undo_left_s_ > 0.0; }
    // Bare: the picture fills the window, everything else is hidden.
    void set_bare(bool is_bare);
    [[nodiscard]] bool is_bare() const { return is_bare_; }
    // F11 = bare on the whole screen and back, Esc = back; true when the key was one of them.
    bool press(const juce::KeyPress& key);
    // Without sound the audio button says so.
    void set_has_sound(bool has_sound);

    std::function<void()> on_audio_settings;
    // The window should fill the whole screen, or no longer.
    std::function<void(bool)> on_full_screen;
    // The app's icon as a picture, for window systems that want one from the window.
    [[nodiscard]] juce::Image icon();

    [[nodiscard]] Stage& stage() { return stage_; }
    [[nodiscard]] Shelf& shelf() { return shelf_; }
    [[nodiscard]] ControlRow& controls() { return controls_; }
    [[nodiscard]] juce::ComboBox& scene_box() { return scene_box_; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void _lay_out();
    void _show_exit(double seconds);
    void _mark_edited();
    void _begin(const whale_engine::Scene& scene);
    void _go_on(const LastScene& last);
    void _fill_menu();
    void _show_scene();
    void _choose(int menu_id);
    [[nodiscard]] bool _is_shipped(const juce::String& name) const;
    [[nodiscard]] juce::String _suggested_name() const;
    void _update_save_button();
    void _forget_cleared();
    void _update_clear_button();
    void _drag_from_shelf(std::size_t profile, const juce::MouseEvent& event);
    void _recall(std::size_t profile);
    void _send_back(std::size_t profile);
    void _drop_from_shelf(std::size_t profile, const juce::MouseEvent& event);

    AutoplayerCore& core_;
    Look look_;
    ArtLibrary art_;
    juce::Component canvas_;   // scaled to the window
    SceneStore store_;
    juce::ComboBox scene_box_;
    juce::TextEditor name_editor_;   // in the place of the scene box while naming
    juce::TextButton save_button_{"Speichern"};
    juce::TextButton clear_button_{"Leeren"};
    juce::TextButton audio_button_{"Audio"};
    juce::TextButton pause_button_{"Pause"};
    BareButton bare_button_;
    Stage stage_;
    ControlRow controls_;
    Shelf shelf_;
    CarryLayer carry_layer_{art_};
    whale_engine::Scene scene_{};   // as loaded or saved last
    bool is_edited_ = false;        // since then
    std::vector<whale_engine::AnimalState> cleared_;   // for undo_clear()
    double undo_left_s_ = 0.0;
    std::map<std::size_t, std::vector<whale_engine::AnimalState>> recalled_;   // last recall per shelf tile
    bool is_bare_ = false;
    bool is_full_screen_ = false;
    juce::Point<int> last_mouse_{};
    double mouse_rest_s_ = 0.0;   // since the mouse moved in the bare picture
};

}  // namespace walsynth_autoplayer
