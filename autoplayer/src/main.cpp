// The autoplayer application: window, audio device and the clock that moves the picture. The chosen
// device and the window size are remembered between starts, and so is what was playing.
#include "autoplayer_core.hpp"
#include "autoplayer_view.hpp"

#include <whale_profiles/scene_loader.hpp>

#include <juce_audio_utils/juce_audio_utils.h>

#include <memory>
#include <optional>
#include <utility>

namespace walsynth_autoplayer {

namespace {

constexpr int FRAMES_PER_S = 30;
constexpr double LONGEST_FRAME_S = 0.2;   // after a stall (window moved, computer asleep) go on instead of catching up
constexpr const char* DEVICE_KEY = "audioDevice";
constexpr const char* WINDOW_KEY = "window";
constexpr const char* SCENE_KEY = "scene";
constexpr const char* EDITED_KEY = "isSceneEdited";

juce::PropertiesFile::Options _settings_options() {
    juce::PropertiesFile::Options options;
    options.applicationName = "Walsynth Autoplayer";
    options.folderName = "Walsynth";
    options.filenameSuffix = ".settings";
    options.osxLibrarySubFolder = "Application Support";
    return options;
}

std::optional<LastScene> _last_scene(const juce::PropertiesFile& settings) {
    whale_profiles::SceneResult result = whale_profiles::load_scene(settings.getValue(SCENE_KEY).toStdString());
    if (!result.scene) return std::nullopt;
    return LastScene{std::move(*result.scene), settings.getBoolValue(EDITED_KEY)};
}

class AutoplayerWindow : public juce::DocumentWindow, private juce::Timer {
public:
    AutoplayerWindow()
        : juce::DocumentWindow("Walsynth Autoplayer", colours::PANEL, juce::DocumentWindow::allButtons), settings_(_settings_options()), view_(core_, SceneStore::usual_folder(), _last_scene(settings_)) {
        const auto saved_device = settings_.getXmlValue(DEVICE_KEY);
        devices_.initialise(0, 2, saved_device.get(), true);
        devices_.addAudioCallback(&core_);
        view_.on_audio_settings = [this] { _show_audio_settings(); };
        view_.on_full_screen = [this](bool is_full) { juce::Desktop::getInstance().setKioskModeComponent(is_full ? this : nullptr, false); };

        setUsingNativeTitleBar(true);
        setContentNonOwned(&view_, true);
        setResizable(true, false);
        setResizeLimits(VIEW_WIDTH / 2, VIEW_HEIGHT / 2, 8 * VIEW_WIDTH, 8 * VIEW_HEIGHT);
        if (!restoreWindowStateFromString(settings_.getValue(WINDOW_KEY))) _fit_to_screen();
        setVisible(true);
#if JUCE_LINUX
        // Windows takes the icon from the EXE; here the window has to bring its own.
        getPeer()->setIcon(view_.icon());
#endif
        last_frame_ms_ = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(FRAMES_PER_S);
    }

    ~AutoplayerWindow() override {
        stopTimer();
        juce::Desktop::getInstance().setKioskModeComponent(nullptr);   // so that the usual window is remembered
        devices_.removeAudioCallback(&core_);
        settings_.setValue(WINDOW_KEY, getWindowStateAsString());
        const LastScene last = view_.last_scene();
        settings_.setValue(SCENE_KEY, juce::String::fromUTF8(whale_profiles::write_scene(last.scene).c_str()));
        settings_.setValue(EDITED_KEY, last.is_edited);
        // Null while the default device is in use, which then stays the default.
        if (const auto device = devices_.createStateXml()) settings_.setValue(DEVICE_KEY, device.get());
        clearContentComponent();
    }

    bool keyPressed(const juce::KeyPress& key) override { return view_.press(key) || juce::DocumentWindow::keyPressed(key); }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    void timerCallback() override {
        const double now_ms = juce::Time::getMillisecondCounterHiRes();
        const double seconds = juce::jmin(LONGEST_FRAME_S, (now_ms - last_frame_ms_) / 1000.0);
        last_frame_ms_ = now_ms;
        const juce::AudioIODevice* device = devices_.getCurrentAudioDevice();
        const bool has_sound = device != nullptr && const_cast<juce::AudioIODevice*>(device)->isPlaying();
        if (!has_sound) core_.run_without_device(seconds);
        view_.set_has_sound(has_sound);
        view_.advance(seconds);
    }

    void _fit_to_screen() {
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto room = display != nullptr ? display->userBounds.reduced(40) : juce::Rectangle<float>(VIEW_WIDTH, VIEW_HEIGHT);
        const double scale = juce::jmin(1.25, static_cast<double>(room.getWidth()) / VIEW_WIDTH, static_cast<double>(room.getHeight()) / VIEW_HEIGHT);
        centreWithSize(juce::roundToInt(VIEW_WIDTH * scale), juce::roundToInt(VIEW_HEIGHT * scale));
    }

    void _show_audio_settings() {
        auto selector = std::make_unique<juce::AudioDeviceSelectorComponent>(devices_, 0, 0, 1, 2, false, false, true, false);
        selector->setLookAndFeel(&dialog_look_);
        selector->setSize(520, 300);
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(selector.release());
        options.dialogTitle = juce::String::fromUTF8("Audiogerät");
        options.dialogBackgroundColour = colours::PANEL;
        options.useNativeTitleBar = true;
        options.resizable = false;
        options.componentToCentreAround = this;
        dialog_.reset(options.create());
        dialog_->enterModalState(true, nullptr, false);
        dialog_->setVisible(true);
    }

    juce::PropertiesFile settings_;
    AutoplayerCore core_;
    juce::AudioDeviceManager devices_;
    Look dialog_look_;
    AutoplayerView view_;
    std::unique_ptr<juce::DialogWindow> dialog_;
    double last_frame_ms_ = 0.0;
};

class AutoplayerApplication : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }
    void initialise(const juce::String&) override { window_ = std::make_unique<AutoplayerWindow>(); }
    void shutdown() override { window_.reset(); }
    void systemRequestedQuit() override { quit(); }

private:
    std::unique_ptr<AutoplayerWindow> window_;
};

}  // namespace

}  // namespace walsynth_autoplayer

START_JUCE_APPLICATION(walsynth_autoplayer::AutoplayerApplication)
