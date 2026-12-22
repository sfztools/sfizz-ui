// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../core/Core.h"
#include "Format.h"
#include "Parameters.h"
#include "Session.h"
#include "Worker.h"
#include <clap/helpers/plugin.hh>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace sfizz2 {

using ClapPluginBase = clap::helpers::Plugin<clap::helpers::MisbehaviourHandler::Ignore, clap::helpers::CheckingLevel::Minimal>;

/**
 * @brief The CLAP plugin, from which clap-wrapper also makes those in the VST3
 *        and AU formats
 */
class ClapPlugin final : public ClapPluginBase, private Host {
public:
    ClapPlugin(const clap_plugin_descriptor* descriptor, const clap_host* host, const Format& format, int numOutputs);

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
    void paramsFlush(const clap_input_events* in, const clap_output_events* out) noexcept override;

    // Session
    bool implementsState() const noexcept override { return true; }
    bool stateSave(const clap_ostream* stream) noexcept override;
    bool stateLoad(const clap_istream* stream) noexcept override;
    bool implementsPresetLoad() const noexcept override { return true; }
    bool presetLoadFromLocation(uint32_t kind, const char* location, const char* loadKey) noexcept override;

    bool implementsRender() const noexcept override { return true; }
    bool renderSetMode(clap_plugin_render_mode mode) noexcept override;

    // Host of the core
    bool scheduleWork(const void* data, uint32_t size) override;
    void log(LogLevel level, const char* text) override;
    void sendMessage(const void*, uint32_t) override { }

    size_t indexOf(const Parameter& parameter) const { return static_cast<size_t>(&parameter - parameters_.data()); }
    std::string nameOf(const Parameter& parameter) const;
    /// From the value seen by the host, and back
    double plainValue(const Parameter& parameter, double value) const;
    double hostValue(const Parameter& parameter, double value) const;
    double sessionValue(const Parameter& parameter, const Session& session) const;
    void setParameter(int delay, const Parameter& parameter, double value);

    void beginCycle(bool offline);
    void handleEvent(int delay, const clap_event_header* event);
    void handleTransport(int delay, const clap_event_transport* transport);
    void applyStoredValues();
    void runEmptyCycle();
    void instrumentChanged();

    const Format format_;
    const int numOutputs_; // stereo pairs
    std::vector<Parameter> parameters_;

    // The plain values, with the precision of a session. The core has those of
    // the controllers. Any thread.
    std::unique_ptr<std::atomic<float>[]> values_;
    // Controllers last set by a parameter of the host, not by a MIDI event
    std::atomic<bool> setByParameter_[128] {};
    // Whether the audio thread must apply all of them again
    std::atomic<bool> valuesChanged_ { false };
    std::atomic<bool> offline_ { false };

    struct NoteName {
        int key;
        std::string name;
    };
    std::vector<NoteName> noteNames_; // main thread

    std::vector<float> discardedOutput_; // for the ports without a buffer
    std::unique_ptr<Core> core_;
    std::unique_ptr<Worker> worker_; // the last one, since it uses the core
};

} // namespace sfizz2
