// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../ui/DeviceSettings.h"
#include "../ui/EditorHost.h"
#include "Audio.h"
#include "Midi.h"
#include <clap/clap.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sfizz2 {

class ClapPlugin;

/**
 * @brief The standalone application, without its window
 *
 * It is a host for the CLAP plugin, which gets the audio and MIDI devices of the
 * system, and saves the session to a file. Everything runs on the main thread,
 * but for the functions of `AudioOutput::Client`.
 */
class App final : public DeviceSettings, private AudioOutput::Client {
public:
    struct Settings {
        AudioOutput::Settings audio;
        std::string midiInput = MidiInputs::kAll;
    };

    /// @param sessionPath where the session is saved, or empty to not save it
    App(const Settings& settings, const std::string& sessionPath);
    ~App() override;
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    /**
     * @brief Open the last session, then the devices
     * @param instrument loaded instead of the one of the session, unless empty
     */
    void start(const std::string& instrument);
    /// To be called regularly
    void update();
    /// Save the session if it changed
    void save();

    MidiQueue& midiQueue() { return midiQueue_; }

    EditorHost& editorHost();
    void setEditorOpen(bool open);

    /// Called when the user changes the devices
    std::function<void(const Settings&)> onSettingsChanged;

    // Settings of the devices
    std::vector<Choice> choices(Setting setting) override;
    std::string currentName(Setting setting) override;
    void choose(Setting setting, const std::string& id) override;
    bool audioRunning() override { return audio_.running(); }
    std::string audioStatus() override { return audio_.running() ? audio_.status() : "Not working, trying again"; }
    std::string audioDetails() override { return audio_.details(); }
    void retryAudio() override;
    std::string midiStatus() override { return midi_.status(); }
    bool midiConnected() override { return midi_.connected(); }
    size_t midiMessages() override { return midiQueue_.received(); }
    void stopNotes() override { stopWanted_ = true; }

private:
    using Clock = std::chrono::steady_clock;

    void prepareAudio(double sampleRate) override;
    void renderAudio(float* output, uint32_t frames) override;
    void finishAudio() override;
    void takeMidi(uint32_t frames);
    void openAudio();
    /// Handle the changes made in the UI, while there is no audio thread to do it
    void flushUi();

    std::string currentId(Setting setting) const;
    static std::string nameOf(Setting setting, const std::string& id);

    static App& self(const clap_host* host) { return *static_cast<App*>(host->host_data); }
    static const void* hostExtension(const clap_host* host, const char* id);

    Settings settings_;
    const std::string sessionPath_;
    std::string savedSession_;
    Clock::time_point nextSave_ {};
    Clock::time_point nextUpdate_;
    // When there is no audio device
    static constexpr std::chrono::seconds kMinRetryDelay { 1 };
    static constexpr std::chrono::seconds kMaxRetryDelay { 32 };
    std::chrono::seconds retryDelay_ = kMinRetryDelay;
    Clock::time_point nextRetry_ {};

    std::atomic<bool> stopWanted_ { false }; // asked by the UI

    // Asked by the plugin, from any thread
    std::atomic<bool> callbackWanted_ { false };
    std::atomic<bool> flushWanted_ { false };
    std::atomic<bool> sessionChanged_ { false };

    const clap_host host_;
    const clap_output_events outputEvents_; // tells that the session changed
    struct DestroyPlugin {
        void operator()(ClapPlugin* plugin) const;
    };
    std::unique_ptr<ClapPlugin, DestroyPlugin> pluginObject_;
    const clap_plugin* plugin_ = nullptr; // the same
    const clap_plugin_params* params_ = nullptr;
    const clap_plugin_state* state_ = nullptr;

    // Audio thread
    double sampleRate_ = 0.0;
    int64_t steadyTime_ = 0;
    std::vector<float> channels_[2];
    std::vector<clap_event_midi> events_; // of the current buffer, whose times are in its frames

    MidiQueue midiQueue_;
    MidiInputs midi_ { midiQueue_, settings_.midiInput };
    AudioOutput audio_ { *this }; // the last one, since it uses everything
};

} // namespace sfizz2
