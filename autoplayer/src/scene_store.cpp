// Own scenes as files.
#include "scene_store.hpp"

#include <whale_profiles/scene_loader.hpp>

#include <algorithm>
#include <utility>

namespace walsynth_autoplayer {

namespace {

constexpr const char* EXTENSION = ".json";

juce::String _text(const std::string& utf8) { return juce::String::fromUTF8(utf8.c_str()); }

}  // namespace

SceneStore::SceneStore(juce::File folder) : folder_(std::move(folder)) { _reload(); }

juce::File SceneStore::usual_folder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Walsynth/Szenen");
}

juce::File SceneStore::_file(const whale_engine::Scene& scene) const { return folder_.getChildFile(_text(scene.id) + EXTENSION); }

void SceneStore::_reload() {
    scenes_.clear();
    unreadable_.clear();
    for (const juce::File& file : folder_.findChildFiles(juce::File::findFiles, false, juce::String("*") + EXTENSION)) {
        whale_profiles::SceneResult result = whale_profiles::load_scene(file.loadFileAsString().toStdString(), file.getFileName().toStdString());
        if (!result.scene) {
            unreadable_.add(file.getFileName());
            continue;
        }
        // The file name counts: a copied file still carries the old id.
        result.scene->id = file.getFileNameWithoutExtension().toStdString();
        scenes_.push_back(std::move(*result.scene));
    }
    std::ranges::sort(scenes_, [](const auto& left, const auto& right) { return _text(left.name).compareNatural(_text(right.name)) < 0; });
}

std::optional<std::size_t> SceneStore::find(const juce::String& name) const {
    const auto found = std::ranges::find_if(scenes_, [&](const auto& scene) { return _text(scene.name).equalsIgnoreCase(name); });
    if (found == scenes_.end()) return std::nullopt;
    return static_cast<std::size_t>(found - scenes_.begin());
}

bool SceneStore::save(whale_engine::Scene scene) {
    if (const auto old = find(_text(scene.name))) {
        scene.id = scenes_[*old].id;
    } else {
        // Two names may differ only in characters a file name cannot have.
        const juce::File wanted = folder_.getChildFile(juce::File::createLegalFileName(_text(scene.name)) + EXTENSION);
        scene.id = wanted.getNonexistentSibling().getFileNameWithoutExtension().toStdString();
    }
    if (!folder_.createDirectory()) return false;
    const bool is_written = _file(scene).replaceWithText(_text(whale_profiles::write_scene(scene)));
    _reload();
    return is_written;
}

bool SceneStore::remove(std::size_t index) {
    const juce::File file = _file(scenes_[index]);
    const juce::File removed = folder_.getChildFile(juce::String::fromUTF8("Gelöscht"));
    if (!removed.createDirectory()) return false;
    const bool is_moved = file.moveFileTo(removed.getChildFile(file.getFileName()).getNonexistentSibling());
    _reload();
    return is_moved;
}

}  // namespace walsynth_autoplayer
