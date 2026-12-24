// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../core/Core.h"
#include "../ui/Editor.h"
#include "Format.h"
#include "Parameters.h"
#include "Session.h"
#include "Worker.h"
#include <clap/helpers/plugin.hh>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace sfizz2 {

using ClapPluginBase = clap::helpers::Plugin<clap::helpers::MisbehaviourHandler::Ignore, clap::helpers::CheckingLevel::Minimal>;

/**
 * @brief The CLAP plugin, from which clap-wrapper also makes those in the VST3
 *        and AU formats
 */
class ClapPlugin final : public ClapPluginBase, private Host, private EditorHost {
public:
    ClapPlugin(const clap_plugin_descriptor* descriptor, const clap_host* host, const Format& format, int numOutputs);

    /**
     * @brief For the standalone application, which opens the UI in a window of
     *        its own instead of having the plugin do it
     */
    EditorHost& editorHost() { return *this; }
    void setEditorOpen(bool open) { uiActive_ = open; }

private:
    // Plugin
    bool init() noexcept override;
    bool activate(double sampleRate, uint32_t minFrames, uint32_t maxFrames) noexcept override;
    void deactivate() noexcept override;
    void reset() noexcept override;
    clap_process_status process(const clap_process* process) noexcept override;
    void onMainThread() noexcept override;

    // Ports
    bool implementsAudioPorts() const noexcept override { return true; }
    uint32_t audioPortsCount(bool isInput) const noexcept override;
    bool audioPortsInfo(uint32_t index, bool isInput, clap_audio_port_info* info) const noexcept override;
    bool implementsNotePorts() const noexcept override { return true; }
    uint32_t notePortsCount(bool isInput) const noexcept override { return isInput ? 1 : 0; }
    bool notePortsInfo(uint32_t index, bool isInput, clap_note_port_info* info) const noexcept override;
    bool implementsNoteName() const noexcept override { return true; }
    uint32_t noteNameCount() noexcept override;
    bool noteNameGet(uint32_t index, clap_note_name* noteName) noexcept override;

    // Parameters
    bool implementsParams() const noexcept override { return true; }
    uint32_t paramsCount() const noexcept override;
    bool paramsInfo(uint32_t index, clap_param_info* info) const noexcept override;
    bool paramsValue(clap_id id, double* value) noexcept override;
    bool paramsValueToText(clap_id id, double value, char* text, uint32_t size) noexcept override;
    bool paramsTextToValue(clap_id id, const char* text, double* value) noexcept override;
    // Those of the base class go through all the parameters
    int32_t getParamIndexForParamId(clap_id id) const noexcept override;
    bool isValidParamId(clap_id id) const noexcept override { return getParamIndexForParamId(id) >= 0; }
    bool implementRemoteControls() const noexcept override { return true; }
    uint32_t remoteControlsPageCount() noexcept override;
    bool remoteControlsPageGet(uint32_t index, clap_remote_controls_page* page) noexcept override;
    void paramsFlush(const clap_input_events* in, const clap_output_events* out) noexcept override;

    // Session
    bool implementsState() const noexcept override { return true; }
    bool stateSave(const clap_ostream* stream) noexcept override;
    bool stateLoad(const clap_istream* stream) noexcept override;
    bool implementsPresetLoad() const noexcept override { return true; }
    bool presetLoadFromLocation(uint32_t kind, const char* location, const char* loadKey) noexcept override;

    bool implementsRender() const noexcept override { return true; }
    bool renderSetMode(clap_plugin_render_mode mode) noexcept override;

    // Window
    bool implementsGui() const noexcept override { return true; }
    bool guiIsApiSupported(const char* api, bool isFloating) noexcept override;
    bool guiGetPreferredApi(const char** api, bool* isFloating) noexcept override;
    bool guiCreate(const char* api, bool isFloating) noexcept override;
    void guiDestroy() noexcept override;
    bool guiSetParent(const clap_window* window) noexcept override;
    bool guiSetScale(double) noexcept override { return false; } // Visage asks the system
    bool guiShow() noexcept override { return true; }
    bool guiHide() noexcept override { return true; }
    bool guiCanResize() const noexcept override { return true; }
    bool guiGetResizeHints(clap_gui_resize_hints_t* hints) noexcept override;
    bool guiAdjustSize(uint32_t* width, uint32_t* height) noexcept override;
    bool guiSetSize(uint32_t width, uint32_t height) noexcept override;
    bool guiGetSize(uint32_t* width, uint32_t* height) noexcept override;
#ifdef __linux__
    bool implementsPosixFdSupport() const noexcept override { return true; }
    void onPosixFd(int fd, clap_posix_fd_flags_t flags) noexcept override;
    bool implementsTimerSupport() const noexcept override { return true; }
    void onTimer(clap_id timer) noexcept override;
#endif

    // Host of the UI
    const char* formatName() const override { return format_.name; }
    bool hasControl(Control control) const override;
    float value(ParamId param) override;
    void beginEdit(ParamId param) override;
    void setValue(ParamId param, float value) override;
    void endEdit(ParamId param) override;
    std::string file(FileKind kind) override;
    void setFile(FileKind kind, const std::string& path) override;
    bool fileFailed(FileKind kind) override;
    std::shared_ptr<const InstrumentDescription> description() override { return core_->description(); }
    void note(int key, float velocity) override;
    bool keyDown(int key) override { return (core_->keysDown()[static_cast<size_t>(key / 64)] >> (key % 64)) & 1; }
    int keyswitch() override { return core_->keyswitch(); }
    int voices() override { return voices_; }
    size_t memory() override { return Core::memory(); }
    int channels() const override { return 2 * numOutputs_; }
    void levels(float* levels) override;
    void takePeaks(float* peaks) override { core_->takePeaks(peaks); }

    // Host of the core
    bool scheduleWork(const void* data, uint32_t size) override;
    void log(LogLevel level, const char* text) override;
    void sendMessage(const void*, uint32_t) override { }

    size_t indexOf(const Parameter& parameter) const { return static_cast<size_t>(&parameter - parameters_.data()); }
    std::string nameOf(const Parameter& parameter) const;
    bool isHidden(const Parameter& parameter) const;
    /// From the value seen by the host, and back
    double plainValue(const Parameter& parameter, double value) const;
    double hostValue(const Parameter& parameter, double value) const;
    double sessionValue(const Parameter& parameter, const Session& session) const;
    void storeValues(Session& session) const;
    void setParameter(int delay, const Parameter& parameter, double value);

    /// What the user does in the UI, for the audio thread
    struct UiEvent {
        enum Type {
            Begin,
            Value,
            End,
            Note,
        } type;
        const Parameter* parameter; // or null
        int key;
        float value;
    };
    const Parameter* parameterOf(ParamId param) const;
    void sendUiEvent(const UiEvent& event);
    void requestUiFlush();
    void handleUiEvents(const clap_output_events* out);
    bool takeUiEvents();
    void tellHost(const UiEvent& event, const clap_output_events* out) const;

    void beginCycle(bool offline);
    void handleEvent(int delay, const clap_event_header* event);
    void handleTransport(int delay, const clap_event_transport* transport);
    void instrumentChanged();

    const Format format_;
    const int numOutputs_; // stereo pairs
    std::vector<Parameter> parameters_;

    // The plain values, with the precision of a session. The core has those of
    // the controllers. Any thread.
    std::unique_ptr<std::atomic<float>[]> values_;
    // Controllers last set by a parameter of the host, not by a MIDI event
    std::atomic<bool> setByParameter_[128] {};
    // Controllers set by a parameter since the session was opened, or in it.
    // They may be automated, so they stay shown.
    std::atomic<bool> setByHost_[kNumCCs] {};
    std::atomic<bool> offline_ { false };

    struct NoteName {
        int key;
        std::string name;
    };
    std::vector<NoteName> noteNames_; // main thread

    std::vector<clap_remote_controls_page> remotePages_; // main thread

    std::vector<float> discardedOutputs_; // for the channels without a buffer
    std::unique_ptr<Core> core_;
    std::unique_ptr<Worker> worker_; // after the core, which it uses

    // The audio thread tries again later if it can't take it at once
    std::mutex uiMutex_;
    std::vector<UiEvent> uiEvents_;
    std::string uiFiles_[kNumFiles]; // to load
    bool uiFileSet_[kNumFiles] {};
    // What the UI shows until the file is loaded. Main thread.
    struct WantedFile {
        std::string path;
        bool active = false;
        uint32_t loadSerial = 0;
    };
    WantedFile wantedFiles_[kNumFiles];
    std::vector<UiEvent> uiEventsTaken_; // audio thread

    std::atomic<bool> uiActive_ { false };
    std::atomic<int> voices_ { 0 };
    std::atomic<float> levels_[kMaxChannels] {};
    EditorState editorState_;
    std::unique_ptr<Editor> editor_; // the last one, since it uses everything
#ifdef __linux__
    int editorFd_ = -1;
    clap_id editorTimer_ = CLAP_INVALID_ID;
#endif
};

/// The plugin of the standalone application, to destroy with `clap_plugin::destroy`
ClapPlugin* createStandalonePlugin(const clap_host* host);

} // namespace sfizz2
