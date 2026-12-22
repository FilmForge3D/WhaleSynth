// Plays and operates the autoplayer without a window or an audio device: every scene sounds, the
// mouse adds, moves, mutes and removes animals, microphones, sliders and pause work, and the picture
// is drawn. Writes the pictures into the folder given as argument. Exit code 0 = everything held.
#include "autoplayer_core.hpp"
#include "autoplayer_view.hpp"
#include "species_table.hpp"

#include <whale_profiles/scene_loader.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

namespace {

using namespace walsynth_autoplayer;

constexpr int BLOCK = 480;
constexpr double FRAME_S = 1.0 / 30.0;

int failures = 0;

void check(bool is_true, const juce::String& what) {
    if (is_true) return;
    ++failures;
    std::cerr << "FAILED: " << what << "\n";
}

// The app as the test holds it: time passes in frames, sound comes out of render().
class Bench {
public:
    explicit Bench(const juce::File& scene_folder, const std::optional<LastScene>& last = std::nullopt) : view(core, scene_folder, last) {}

    // Runs `seconds` and returns the largest sample.
    float run(double seconds) {
        float peak = 0.0f;
        for (double time = 0.0; time < seconds; time += FRAME_S) {
            for (int done = 0; done < static_cast<int>(rate_ * FRAME_S); done += BLOCK) {
                core.render(left_.data(), right_.data(), BLOCK);
                if (is_recording) recorded.insert(recorded.end(), left_.begin(), left_.end());
                for (int index = 0; index < BLOCK; ++index) {
                    if (!std::isfinite(left_[static_cast<std::size_t>(index)])) return INFINITY;
                    peak = std::max({peak, std::abs(left_[static_cast<std::size_t>(index)]), std::abs(right_[static_cast<std::size_t>(index)])});
                }
            }
            view.advance(FRAME_S);
        }
        return peak;
    }

    void change_rate(double rate) {
        rate_ = rate;
        core.set_sample_rate(rate);
    }

    // Presses at `from`, drags to `to` and lets go, both relative to `component`.
    static void drag(juce::Component& component, juce::Point<float> from, juce::Point<float> to) {
        component.mouseDown(_event(component, from, from));
        if (from != to) component.mouseDrag(_event(component, to, from));
        component.mouseUp(_event(component, to, from));
    }

    [[nodiscard]] std::size_t profile(std::string_view id) const {
        const auto found = std::ranges::find(core.profiles(), id, &whale_engine::Profile::id);
        return static_cast<std::size_t>(found - core.profiles().begin());
    }

    [[nodiscard]] const whale_engine::AnimalState* first_of(std::string_view id) {
        const auto found = std::ranges::find_if(view.stage().animals(), [&](const whale_engine::AnimalState& animal) {
            return animal.profile == profile(id) && !animal.is_leaving;
        });
        return found == view.stage().animals().end() ? nullptr : &*found;
    }

    // Drags a species from its shelf tile to a point of the stage.
    void add_from_shelf(std::string_view id, juce::Point<float> point) {
        view.shelf().select(core.profiles()[profile(id)].category);
        const juce::Point<float> tile = view.shelf().tile_of(profile(id))->getCentre();
        drag(view.shelf(), tile, view.shelf().getLocalPoint(&view.stage(), point));
    }

    AutoplayerCore core;
    AutoplayerView view;
    bool is_recording = false;
    std::vector<float> recorded{};

private:
    static juce::MouseEvent _event(juce::Component& component, juce::Point<float> position, juce::Point<float> pressed) {
        const juce::Time now = juce::Time::getCurrentTime();
        return {juce::Desktop::getInstance().getMainMouseSource(), position, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f,
                0.0f, &component, &component, now, pressed, now, 1, position != pressed};
    }

    double rate_ = 48000.0;
    std::vector<float> left_ = std::vector<float>(BLOCK);
    std::vector<float> right_ = std::vector<float>(BLOCK);
};

void save_picture(Bench& bench, const juce::File& folder, const juce::String& name) {
    const juce::Image image = bench.view.createComponentSnapshot(bench.view.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
    // The panel in the corner against the light water below the surface.
    check(image.getPixelAt(4, 4) != image.getPixelAt(image.getWidth() / 2, image.getHeight() / 2), name + " is empty");
    const juce::File file = folder.getChildFile(name + ".png");
    file.deleteFile();
    juce::FileOutputStream stream(file);
    check(stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream), "writing " + name);
}

void test_pictures_exist(Bench& bench) {
    ArtLibrary art;
    for (const whale_engine::Profile& profile : bench.core.profiles()) {
        check(look_of(profile.id).profile == profile.id, juce::String(profile.id) + " has no look");
        check(art.has(look_of(profile.id).art), juce::String(profile.id) + " has no picture");
    }
}

// Every animal at both ends of its strokes, for looking at the joints; at rest the parts make up the whole picture.
void test_poses(Bench& bench, const juce::File& folder) {
    constexpr int COLUMNS = 3, WIDTH = 400, HEIGHT = 230;
    ArtLibrary art;
    const auto count = static_cast<int>(bench.core.profiles().size());
    juce::Image sheet(juce::Image::RGB, COLUMNS * WIDTH, count * HEIGHT, true, juce::SoftwareImageType());
    {
        juce::Graphics g(sheet);
        g.fillAll(juce::Colour(0xff2f8fa8));
        for (int row = 0; row < count; ++row) {
            const std::string_view name = look_of(bench.core.profiles()[static_cast<std::size_t>(row)].id).art;
            const auto cell = [&](int column) { return juce::Rectangle<int>(column * WIDTH, row * HEIGHT, WIDTH, HEIGHT).toFloat().reduced(15.0f); };
            const auto area = [&](int column) { return juce::Rectangle<float>(370.0f, 370.0f * art.shape_of(name)).withCentre(cell(column).getCentre()); };
            art.draw(g, name, area(0));
            art.draw_animal(g, name, area(1), 1.0f, ArtTone::full, 1.0f, {0.25f, 1.0f, 1.0f});
            art.draw_animal(g, name, area(2), 1.0f, ArtTone::full, 1.0f, {0.75f, 1.0f, 0.0f});
        }
    }
    const juce::File file = folder.getChildFile("poses.png");
    file.deleteFile();
    juce::FileOutputStream stream(file);
    check(juce::PNGImageFormat().writeImageToStream(sheet, stream), "writing poses");
    juce::Image whole(juce::Image::ARGB, 400, 200, true, juce::SoftwareImageType()), parts(juce::Image::ARGB, 400, 200, true, juce::SoftwareImageType());
    juce::Graphics whole_g(whole), parts_g(parts);
    art.draw(whole_g, "humpback", {0.0f, 0.0f, 400.0f, 200.0f});
    art.draw_animal(parts_g, "humpback", {0.0f, 0.0f, 400.0f, 200.0f}, 1.0f, ArtTone::full, 1.0f, {});
    for (int x = 20; x < 400; x += 40) {
        for (int y = 20; y < 200; y += 20) {
            const juce::Colour a = whole.getPixelAt(x, y), b = parts.getPixelAt(x, y);
            check(std::abs(a.getAlpha() - b.getAlpha()) < 40 && std::abs(a.getRed() - b.getRed()) < 40, "the parts make up the humpback");
        }
    }
}

void test_scenes(Bench& bench, const juce::File& folder) {
    for (std::size_t index = 0; index < bench.core.scenes().size(); ++index) {
        const whale_engine::Scene& scene = bench.core.scenes()[index];
        bench.view.load_scene(index);
        const float peak = bench.run(12.0);
        check(peak > 0.001f && peak <= 1.0f, juce::String(scene.id) + ": peak " + juce::String(peak));
        std::size_t expected = 0;
        for (const whale_engine::SceneGroup& group : scene.groups) expected += static_cast<std::size_t>(group.count);
        check(bench.view.stage().animal_count() == expected, juce::String(scene.id) + ": animal count");
        save_picture(bench, folder, "scene_" + juce::String(scene.id));
    }
    // Scenes changed faster than they fade must still arrive complete.
    for (std::size_t round = 0; round < 6; ++round) {
        bench.view.load_scene(1);
        bench.run(FRAME_S);
    }
    bench.run(3.0);
    check(bench.view.stage().animal_count() == 8, "fast scene changes");
}

void test_mouse(Bench& bench, const juce::File& folder) {
    Stage& stage = bench.view.stage();
    bench.view.load_scene(2);   // a single whale
    bench.run(3.0);
    const std::size_t before = stage.animal_count();
    bench.add_from_shelf("orca", {700.0f, 300.0f});
    bench.add_from_shelf("seal_water", {500.0f, 130.0f});
    bench.add_from_shelf("star", {900.0f, 60.0f});
    bench.run(3.0);
    check(stage.animal_count() == before + 3, "adding from the shelf");
    save_picture(bench, folder, "mouse_added");

    const std::uint32_t orca = bench.first_of("orca")->id;
    const juce::Point<float> start = *stage.position_of(orca);
    check(std::abs(start.x - 700.0f) < 40.0f, "orca lands where it was dropped");
    Bench::drag(stage, start, start + juce::Point<float>(-300.0f, 10.0f));
    bench.run(4.0);
    check(std::abs(stage.position_of(orca)->x - (start.x - 300.0f)) < 40.0f, "dragging moves the animal");

    const juce::Point<float> middle = *stage.position_of(orca);
    Bench::drag(stage, middle, middle);
    bench.run(0.5);
    check(bench.first_of("orca")->is_muted, "a click mutes");
    bench.change_rate(44100.0);
    bench.run(0.5);
    check(stage.animal_count() == before + 3 && bench.first_of("orca")->is_muted, "another sample rate keeps the scene");
    save_picture(bench, folder, "mouse_muted");

    // The seal's one tile gave the one on the ice; dragged into the water it is the other one.
    const juce::Point<float> ice = *stage.position_of(bench.first_of("seal_air")->id);
    Bench::drag(stage, ice, ice + juce::Point<float>(60.0f, 90.0f));
    bench.run(0.2);
    check(stage.floes().empty(), "no floe under water while the seal changes");
    bench.run(3.0);
    check(bench.first_of("seal_air") == nullptr && bench.first_of("seal_water") != nullptr, "the seal changes into the water");
    check(stage.animal_count() == before + 3, "still one seal");

    const juce::Point<float> now = *stage.position_of(bench.first_of("orca")->id);
    Bench::drag(stage, now, now + juce::Point<float>(0.0f, 120.0f));
    bench.run(3.0);
    check(bench.first_of("orca") != nullptr && std::abs(stage.position_of(bench.first_of("orca")->id)->y - now.y) < 20.0f,
          "let go off its lane it swims back");
    Bench::drag(stage, *stage.position_of(bench.first_of("orca")->id), {400.0f, -90.0f});   // above the window
    bench.run(3.0);
    check(bench.first_of("orca") == nullptr, "dragging out of the window removes");
    Bench::drag(stage, *stage.position_of(bench.first_of("seal_water")->id), {400.0f, STAGE_HEIGHT + 150.0f});
    bench.run(3.0);
    check(bench.first_of("seal_water") == nullptr, "dragging onto the shelf removes");
}

// The button on a tile calls all animals of its species back, a seal from the ice too, and nobody else.
void test_recall(Bench& bench, const juce::File& folder) {
    Stage& stage = bench.view.stage();
    Shelf& shelf = bench.view.shelf();
    bench.view.load_scene(1);
    bench.run(2.0);
    bench.add_from_shelf("seal_water", {700.0f, 100.0f});
    bench.run(1.0);
    const std::size_t before = stage.animal_count();
    check(bench.first_of("seal_air") != nullptr, "a seal on the ice to call back");
    const auto press = [&](std::string_view id) {
        const juce::Point<float> button = shelf.recall_button_of(bench.profile(id))->getCentre();
        Bench::drag(shelf, button, button);
    };
    save_picture(bench, folder, "recall_before");
    press("orca");
    press("seal_water");
    bench.run(0.2);
    save_picture(bench, folder, "recall");
    bench.run(2.0);
    check(stage.animal_count() == before - 3 && bench.first_of("orca") == nullptr && bench.first_of("seal_air") == nullptr, "calling species back");
    press("orca");
    bench.run(2.0);
    check(stage.animal_count() == before - 1 && bench.first_of("orca") != nullptr, "the same button sends the orcas out again");
    press("orca");
    bench.run(12.0);
    check(bench.first_of("orca") == nullptr && !shelf.recall_button_of(bench.profile("orca")).has_value(), "after ten seconds there is no button left");
}

// Fills the scene, tries one more, clears it and brings it back.
void test_full_and_clear(Bench& bench, const juce::File& folder) {
    Stage& stage = bench.view.stage();
    bench.view.load_scene(1);
    bench.run(2.0);
    for (float x = 260.0f; stage.animal_count() < whale_engine::MAX_SCENE_ANIMALS; x += 200.0f) {
        bench.add_from_shelf("minke", {x, 300.0f});
        bench.run(0.1);
    }
    bench.add_from_shelf("minke", {500.0f, 300.0f});
    bench.run(0.25);
    check(stage.animal_count() == whale_engine::MAX_SCENE_ANIMALS, "a full scene takes no more");
    save_picture(bench, folder, "full_trying");
    bench.run(3.0);
    save_picture(bench, folder, "full");

    const std::uint32_t muted = stage.animals().front().id;
    bench.core.set_muted(muted, true);
    bench.run(0.2);
    bench.view.clear_scene();
    bench.run(2.0);
    check(stage.animal_count() == 0 && bench.view.can_undo_clear(), "clearing");
    save_picture(bench, folder, "cleared");
    bench.view.undo_clear();
    bench.run(2.0);
    check(stage.animal_count() == whale_engine::MAX_SCENE_ANIMALS && !bench.view.can_undo_clear(), "undo brings all back");
    check(std::ranges::count_if(stage.animals(), &whale_engine::AnimalState::is_muted) == 1, "undo keeps the muted one muted");
    bench.view.clear_scene();
    bench.run(11.0);
    check(!bench.view.can_undo_clear(), "undo ends after ten seconds");
}

// All invented species at once: their pictures differ in height, and the lanes must keep apart.
void test_invented(Bench& bench, const juce::File& folder) {
    bench.view.load_scene(2);
    bench.run(2.0);
    constexpr std::array<std::string_view, 7> SPECIES = {"star", "helium", "sfx_drift", "crystal", "metal", "sfx_nightmare", "sfx_abyss"};
    float x = 260.0f;
    for (const std::string_view id : SPECIES) {
        bench.add_from_shelf(id, {x, 300.0f});
        bench.run(0.1);
        x += 115.0f;
    }
    bench.view.shelf().select(whale_engine::Category::invented);
    bench.run(4.0);
    check(bench.view.stage().animal_count() == 8, "eight animals");
    const auto height = [&](std::string_view id) { return bench.view.stage().position_of(bench.first_of(id)->id)->y; };
    check(height("star") < height("helium") && height("humpback") < height("crystal") && height("crystal") < height("sfx_drift")
              && height("sfx_drift") < height("metal") && height("metal") < height("sfx_nightmare") && height("sfx_nightmare") < height("sfx_abyss"),
          "display depths order the lanes");
    save_picture(bench, folder, "invented");
}

void test_microphones_and_controls(Bench& bench, const juce::File& folder) {
    Stage& stage = bench.view.stage();
    bench.view.load_scene(0);
    bench.run(6.0);
    const juce::Point<float> hydrophone = StageBackdrop::hydrophone(stage.frame()).getCentre();
    const juce::Point<float> air_microphone = StageBackdrop::air_microphone(stage.frame()).getCentre();
    Bench::drag(stage, hydrophone, hydrophone);
    Bench::drag(stage, air_microphone, air_microphone);
    bench.run(2.0);
    check(!bench.core.is_microphone_on(whale_engine::Medium::water) && !bench.core.is_microphone_on(whale_engine::Medium::air), "microphones off");
    check(bench.run(1.0) < 1.0e-6f, "both microphones off is silence");
    save_picture(bench, folder, "microphones_off");
    Bench::drag(stage, hydrophone, hydrophone);
    check(bench.run(2.0) > 0.0f, "hydrophone on again");

    bench.view.controls().slider(4).setValue(0.9, juce::sendNotificationSync);
    check(std::abs(bench.core.controls().ocean - 0.9) < 1.0e-9, "ocean slider");
    bench.run(0.1);
    save_picture(bench, folder, "ocean_loud");
    bench.view.controls().slider(4).setValue(0.1, juce::sendNotificationSync);
    bench.run(0.1);
    save_picture(bench, folder, "ocean_quiet");
    bench.view.controls().slider(4).setValue(0.9, juce::sendNotificationSync);
    bench.view.controls().slider(0).setValue(1.0, juce::sendNotificationSync);
    check(bench.core.controls().weather == 1.0 && std::abs(bench.core.controls().ocean - 0.9) < 1.0e-9, "weather slider");
    Bench::drag(stage, air_microphone, air_microphone);
    bench.run(5.0);
    save_picture(bench, folder, "storm");
    bench.view.controls().slider(0).setValue(0.3, juce::sendNotificationSync);
    bench.run(5.0);
    save_picture(bench, folder, "storm_light");
    bench.view.controls().slider(0).setValue(0.0, juce::sendNotificationSync);
    Bench::drag(stage, air_microphone, air_microphone);
    bench.run(2.0);

    bench.view.set_paused(true);
    check(bench.run(1.0) > 0.0f, "the pause fades");
    bench.run(1.2);
    check(bench.run(0.5) == 0.0f, "pause is silence");
    bench.add_from_shelf("dolphin", {400.0f, 480.0f});
    bench.run(3.0);
    check(bench.first_of("dolphin") != nullptr && stage.position_of(bench.first_of("dolphin")->id)->y < 300.0f, "swims to its lane while paused");
    bench.view.set_paused(false);
    check(bench.run(FRAME_S) < 0.02f, "comes back without a jump");
    check(bench.run(4.0) > 0.001f, "goes on after the pause");
}

// The part of sky and sea in the picture follows the species.
void test_views(Bench& bench) {
    const std::vector<whale_engine::Profile>& profiles = bench.core.profiles();
    const View empty = view_for({}, profiles), shallow = view_for({"dolphin", "orca"}, profiles), deep = view_for({"humpback", "sfx_abyss"}, profiles);
    const View air = view_for({"helium"}, profiles), mixed = view_for({"helium", "humpback"}, profiles);
    check(empty.surface_share == 0.25f, "an empty scene keeps the usual surface");
    check(shallow.bottom_m == 100.0 && deep.bottom_m == 4000.0, "the view ends below the deepest animal");
    check(air.surface_share == LOWEST_SURFACE && mixed.surface_share > 0.25f && mixed.surface_share < LOWEST_SURFACE, "animals of the air get more sky");
    for (const View& view : {empty, shallow, deep, air, mixed}) {
        for (const float height : {600.0f, 1100.0f}) {
            const Frame frame{1180.0f, height, view};
            check(StageBackdrop::hydrophone(frame).getBottom() < height && StageBackdrop::air_microphone(frame).getY() > 0.0f, "both microphones in the picture");
            const Lanes lanes(frame, {"dolphin", "orca", "humpback", "sperm", "sfx_abyss"}, profiles);
            check(lanes.y_of("dolphin") > frame.surface_y() && lanes.y_of("sfx_abyss") < height, "every lane in the water");
        }
    }
    Frame gliding;
    for (int frame = 0; frame < 90; ++frame) gliding.follow(air, FRAME_S);
    check(std::abs(gliding.view.surface_share - LOWEST_SURFACE) < 0.03f, "the surface arrives after 3 s");
}

// Fantasy animals tint the scene, real ones leave it blue.
void test_mood(Bench& bench, const juce::File& folder) {
    constexpr std::array<std::array<std::string_view, 3>, 3> SETS = {{{"metal", "sfx_nightmare", "humpback"}, {"crystal", "sfx_drift", "humpback"}, {"helium", "star", "humpback"}}};
    Stage& stage = bench.view.stage();
    for (std::size_t set = 0; set < SETS.size(); ++set) {
        bench.view.load_scene(2);
        bench.run(8.0);
        check(stage.mood().water.getAlpha() == 0 && stage.mood().sky.getAlpha() == 0, "a real whale leaves the sea blue");
        float x = 380.0f;
        for (const std::string_view id : SETS[set]) {
            bench.add_from_shelf(id, {x, 300.0f});
            bench.run(0.1);
            x += 200.0f;
        }
        bench.core.set_microphone(whale_engine::Medium::air, true);
        bench.run(8.0);
        check(stage.mood().water.getFloatAlpha() > 0.05f && stage.mood().sky.getFloatAlpha() > 0.05f, "fantasy whales tint sky and water");
        save_picture(bench, folder, "mood_" + juce::String(static_cast<int>(set)));
    }
}

// Windows of other shapes are filled to their edges, and the bare picture fills them alone.
void test_window_shapes(Bench& bench, const juce::File& folder) {
    bench.view.load_scene(1);
    const auto fills = [&](const juce::String& name) {
        const juce::Rectangle<int> stage = bench.view.getLocalArea(&bench.view.stage(), bench.view.stage().getLocalBounds());
        check(stage.getX() <= 0 && stage.getRight() >= bench.view.getWidth(), name + ": the stage fills the width");
        check(bench.view.is_bare() ? stage.getHeight() >= bench.view.getHeight() : stage.getHeight() > bench.view.getHeight() / 2, name + ": height");
        save_picture(bench, folder, name);
    };
    bench.view.setSize(1700, 800);
    bench.run(4.0);
    fills("window_wide");
    bench.view.setSize(760, 1000);
    bench.run(4.0);
    fills("window_tall");
    bench.view.setSize(1280, 720);
    bool is_full_screen = false;
    bench.view.on_full_screen = [&](bool is_full) { is_full_screen = is_full; };
    check(bench.view.press(juce::KeyPress(juce::KeyPress::F11Key)) && bench.view.is_bare() && is_full_screen, "F11");
    bench.run(4.0);
    fills("bare");
    // Dropped on the edge strip, still inside the window, it is gone.
    const std::size_t before = bench.view.stage().animal_count();
    Bench::drag(bench.view.stage(), *bench.view.stage().position_of(bench.first_of("orca")->id), {600.0f, 10.0f});
    bench.run(2.0);
    check(bench.view.stage().animal_count() == before - 1, "the edge removes in the bare picture");
    check(bench.view.press(juce::KeyPress(juce::KeyPress::escapeKey)) && !bench.view.is_bare() && !is_full_screen, "Esc");
    check(!bench.view.press(juce::KeyPress(juce::KeyPress::escapeKey)), "Esc without a bare picture");
    bench.view.on_full_screen = nullptr;
    bench.view.setSize(VIEW_WIDTH, VIEW_HEIGHT);
}

// Saving, starting again and removing own scenes.
void test_own_scenes(Bench& bench, const juce::File& folder, const juce::File& scenes) {
    bench.view.load_scene(1);
    bench.run(4.0);
    bench.core.set_muted(bench.first_of("orca")->id, true);
    bench.add_from_shelf("helium", {700.0f, 40.0f});
    bench.view.controls().slider(0).setValue(0.35, juce::sendNotificationSync);
    bench.run(3.0);
    const juce::String edited = bench.view.scene_text();
    check(edited.startsWith("Aktiv") && edited.endsWith(juce::String::fromUTF8("(verändert)")), "edited scene is marked");
    bench.view.start_naming();
    save_picture(bench, folder, "naming");
    bench.view.cancel_naming();
    check(!bench.view.save_as("aktiv") && !bench.view.save_as("  "), "shipped scenes cannot be replaced");
    const juce::String name = juce::String::fromUTF8("Größe: 1/2?");
    check(bench.view.save_as(name) && bench.view.scene_text() == name, "saving");
    check(!bench.view.last_scene().is_edited, "saved is not edited");
    const whale_engine::Scene saved = bench.view.last_scene().scene;
    check(saved.groups.size() == bench.core.present_scene(saved).groups.size() && saved.controls.weather == 0.35, "saved as it was");
    check(std::ranges::any_of(saved.groups, [](const whale_engine::SceneGroup& group) { return group.profile == "orca" && group.muted != 0; }), "muted animals stay muted");

    // Two new starts and the bare engine with the file's scene play the same, bit by bit.
    const LastScene last = bench.view.last_scene();
    std::array<std::vector<float>, 2> starts;
    for (std::vector<float>& start : starts) {
        Bench next(scenes, last);
        check(next.view.scene_text() == name, "starts with the last scene");
        next.is_recording = true;
        check(next.run(6.0) > 0.001f, "the saved scene sounds");
        start = std::move(next.recorded);
    }
    whale_engine::SceneEngine engine;
    std::vector<const whale_engine::Profile*> library;
    for (const whale_engine::Profile& profile : bench.core.profiles()) library.push_back(&profile);
    engine.prepare(48000.0, library);
    engine.load(*whale_profiles::load_scene(whale_profiles::write_scene(saved)).scene);
    std::vector<float> direct(starts[0].size()), right(starts[0].size());
    engine.render(direct.data(), right.data(), static_cast<int>(direct.size()));
    check(starts[0] == starts[1] && starts[0] == direct, "a new start plays the saved scene bit by bit");

    // Edited and not saved, the next start still goes on with it.
    bench.view.controls().slider(0).setValue(0.8, juce::sendNotificationSync);
    {
        Bench next(scenes, bench.view.last_scene());
        next.run(1.0);
        check(next.view.scene_text() == name + juce::String::fromUTF8(" (verändert)") && next.core.controls().weather == 0.8, "unsaved changes survive");
        next.view.load_own_scene(0);
        check(next.core.controls().weather == 0.35, "the saved scene is unchanged");
    }
    check(bench.view.save_as(name) && bench.view.own_scenes().scenes().size() == 1, "the same name replaces");

    scenes.getChildFile("kaputt.json").replaceWithText("{");
    const juce::String second = "Zweite";
    check(bench.view.save_as(second) && bench.view.own_scenes().scenes().size() == 2 && bench.view.own_scenes().unreadable().size() == 1, "a broken file is only listed");
    bench.view.remove_own_scene();
    check(bench.view.own_scenes().scenes().size() == 1 && scenes.getChildFile(juce::String::fromUTF8("Gelöscht/Zweite.json")).existsAsFile(), "removing keeps the file");
    check(bench.run(1.0) > 0.0f && bench.view.stage().animal_count() > 0, "a removed scene goes on playing");
}

#if JUCE_WINDOWS   // JUCE's menu windows need a window manager, which the headless X server lacks
// The menu opens below its box, also with the last of many scenes chosen.
void test_scene_menu(Bench& bench) {
    for (int number = 1; number <= 8; ++number) check(bench.view.save_as("Szene " + juce::String(number)), "saving many");
    juce::Desktop& desktop = juce::Desktop::getInstance();
    if (desktop.getDisplays().getPrimaryDisplay() == nullptr) return;
    bench.view.setTopLeftPosition(60, 60);
    bench.view.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    bench.view.setVisible(true);
    juce::ComboBox& box = bench.view.scene_box();
    const int before = desktop.getNumComponents();
    box.showPopup();
    check(desktop.getNumComponents() > before, "the scene menu opens");
    const juce::Rectangle<int> menu = desktop.getComponent(desktop.getNumComponents() - 1)->getScreenBounds();
    std::cout << "scene box " << box.getScreenBounds().toString() << ", menu " << menu.toString() << "\n";
    check(menu.getY() >= box.getScreenBounds().getBottom() - 2 && menu.getHeight() > 200, "the scene menu lies below its box");
    juce::PopupMenu::dismissAllActiveMenus();
    bench.view.removeFromDesktop();
}
#endif

// How long one frame takes to draw, in the software renderer.
void measure_drawing(Bench& bench) {
    bench.view.load_scene(1);
    bench.run(3.0);
    juce::Image image(juce::Image::RGB, VIEW_WIDTH, VIEW_HEIGHT, true, juce::SoftwareImageType());
    juce::Graphics g(image);
    constexpr int FRAMES = 30;
    const double start = juce::Time::getMillisecondCounterHiRes();
    for (int frame = 0; frame < FRAMES; ++frame) bench.view.paintEntireComponent(g, true);
    std::cout << "one frame: " << (juce::Time::getMillisecondCounterHiRes() - start) / FRAMES << " ms\n";
}

}  // namespace

int main(int count, char** arguments) {
    const juce::ScopedJuceInitialiser_GUI gui;
    const juce::File folder = juce::File::getCurrentWorkingDirectory().getChildFile(count > 1 ? arguments[1] : "smoke");
    folder.createDirectory();
    const juce::File scenes = folder.getChildFile("scenes");   // written by this test only
    scenes.deleteRecursively();
    Bench bench(scenes);
    test_pictures_exist(bench);
    test_poses(bench, folder);
    test_scenes(bench, folder);
    test_mouse(bench, folder);
    test_recall(bench, folder);
    test_full_and_clear(bench, folder);
    test_invented(bench, folder);
    test_microphones_and_controls(bench, folder);
    test_views(bench);
    test_mood(bench, folder);
    test_window_shapes(bench, folder);
    test_own_scenes(bench, folder, scenes);
#if JUCE_WINDOWS
    test_scene_menu(bench);
#endif
    measure_drawing(bench);
    std::cout << (failures == 0 ? "ok" : "failed") << ", pictures in " << folder.getFullPathName() << "\n";
    return failures == 0 ? 0 : 1;
}
