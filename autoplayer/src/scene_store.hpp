// The user's own scenes: one JSON file each in a folder of the user, in the format of the
// shipped scenes, so they can be copied and edited by hand. Unreadable files are listed, not touched;
// a removed scene moves into a subfolder instead of disappearing.
#pragma once

#include <whale_engine/scene.hpp>

#include <juce_core/juce_core.h>

#include <cstddef>
#include <optional>
#include <vector>

namespace walsynth_autoplayer {

class SceneStore {
public:
    // Reads the scenes in `folder`, which need not exist yet.
    explicit SceneStore(juce::File folder);

    // The usual place: Walsynth/Szenen beside the program's settings.
    [[nodiscard]] static juce::File usual_folder();

    // Ordered by name.
    [[nodiscard]] const std::vector<whale_engine::Scene>& scenes() const { return scenes_; }
    // Names of files that hold no valid scene.
    [[nodiscard]] const juce::StringArray& unreadable() const { return unreadable_; }
    // Place in scenes(), upper and lower case alike.
    [[nodiscard]] std::optional<std::size_t> find(const juce::String& name) const;
    // Writes `scene` under its name, replacing the one of that name; its id becomes the file name.
    // False when the file could not be written.
    bool save(whale_engine::Scene scene);
    // Moves the file of scene `index` into the subfolder of removed scenes.
    bool remove(std::size_t index);

private:
    void _reload();
    [[nodiscard]] juce::File _file(const whale_engine::Scene& scene) const;

    juce::File folder_;
    std::vector<whale_engine::Scene> scenes_;
    juce::StringArray unreadable_;
};

}  // namespace walsynth_autoplayer
