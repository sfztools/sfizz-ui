// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../core/Core.h"
#include "InlineDisplay.h"
#include "Lv2Uris.h"
#include "ModHmi.h"
#include "Ports.h"
#include <ardour/lv2_extensions.h>
#include <lv2/atom/atom.h>
#include <lv2/atom/forge.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/log/log.h>
#include <lv2/log/logger.h>
#include <lv2/options/options.h>
#include <lv2/state/state.h>
#include <lv2/urid/urid.h>
#include <lv2/worker/worker.h>
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace sfizz2 {

/**
 * @brief The LV2 plugin
 *
 * Lv2Plugin.cpp has the audio cycle and the events from the host, Lv2Output.cpp
 * the events to the host and the UI, and Lv2State.cpp the sessions.
 * Lv2Entry.cpp gives all this to the host as C functions.
 */
class Lv2Plugin final : public Host {
public:
    struct Features {
        LV2_URID_Map* map = nullptr;
        LV2_Worker_Schedule* worker = nullptr;
        LV2_Log_Log* log = nullptr;
        LV2_Midnam* midnam = nullptr;
        LV2_Inline_Display* inlineDisplay = nullptr;
        MOD_HMI_WidgetControl* hmi = nullptr;
        const LV2_Options_Option* options = nullptr;
    };

    Lv2Plugin(const Variant& variant, double sampleRate, const Features& features);

    void connectPort(uint32_t port, void* data);
    void activate()
    {
        core_->activate();
        midnamChanged_ = true;
    }
    void run(uint32_t frames);

    LV2_Worker_Status work(uint32_t size, const void* data);
    uint32_t setOptions(const LV2_Options_Option* options);
    LV2_State_Status save(LV2_State_Store_Function store, LV2_State_Handle handle, const LV2_Feature* const* features) const;
    LV2_State_Status restore(LV2_State_Retrieve_Function retrieve, LV2_State_Handle handle, const LV2_Feature* const* features);
    const std::string& midnamModel() const { return midnamModel_; }
    /// Made when the host asks for it. This only waits for a pointer to be copied,
    /// even while an instrument loads.
    std::string midnam() const;
    LV2_Inline_Display_Image_Surface* renderDisplay(uint32_t width, uint32_t height);
    void hmiAddressed(uint32_t port, MOD_HMI_Addressing addressing, const MOD_HMI_AddressingInfo* info);
    void hmiUnaddressed(uint32_t port);

private:
    // Host
    bool scheduleWork(const void* data, uint32_t size) override
    {
        return features_.worker->schedule_work(features_.worker->handle, size, data) == LV2_WORKER_SUCCESS;
    }
    void log(LogLevel level, const char* text) override;
    void sendMessage(const void* data, uint32_t size) override;

    /// What the host connected to the ports for a cycle, null if nothing
    struct Buffers {
        const LV2_Atom_Sequence* in = nullptr;
        LV2_Atom_Sequence* out = nullptr;
        float* audio[kMaxChannels] {};
    };
    /// Also applies the values of the control ports
    Buffers readPorts();
    void loadSession(bool offline);
    void renderCycle(const Buffers& buffers, uint32_t frames);
    void writeStatusPorts();

    // Input events
    void handleEvent(const LV2_Atom_Event& event, int delay);
    void handleController(int cc, float value, int delay);
    void handleSet(const LV2_Atom_Object& object, int delay);
    void handleGet(const LV2_Atom_Object& object);
    void handleTransport(const LV2_Atom_Object& object, int delay);
    bool readNumber(const LV2_Atom* atom, double& value) const;

    // Output events
    bool writeController(int cc);
    void writeChanges();
    void writeUiStatus(uint32_t frames);
    void writeDescriptionPart();
    void restartDescription()
    {
        sendDescriptionParts_ = true;
        nextPart_ = {};
    }

    void updateDisplays(uint32_t frames);
    HmiStatus hmiStatus() const;

    const Variant& variant_;
    const Features features_;
    const Uris uris_;
    const Properties properties_;
    const Properties otherProperties_; // those of the other version
    std::unordered_map<LV2_URID, int> controllerOfProperty_;
    const std::string midnamModel_;
    LV2_Log_Logger logger_ {};
    LV2_Atom_Forge forge_ {};
    std::unique_ptr<Core> core_;

    std::vector<void*> ports_;
    std::vector<float> unconnected_; // output of the channels which are not connected

    std::atomic<bool> sessionToLoad_ { false }; // from `restore` to the next `run`

    // Audio thread
    bool sendDescription_ = false;
    bool sendStateChanged_ = false;
    bool midnamChanged_ = false; // the host must ask for it again. Also set by `activate`.
    bool sendFile_[kNumFiles] {};
    int sendController_ = -1; // whose event did not fit in the last cycle

    // For the UI. Audio thread.
    bool sendDescriptionParts_ = false;
    DescriptionPart nextPart_ {};
    std::array<uint64_t, 2> sentKeysDown_ {};
    uint32_t sentFilesFailed_ = 0;
    uint32_t framesSinceLevels_ = 0;

    // What the Inline Display and the MOD HMI show from the audio thread
    std::atomic<int> activeVoices_ { 0 };
    std::atomic<int> maxVoices_ { 64 };
    std::atomic<int> rootKey_ { 60 };
    std::atomic<bool> enabled_ { true };
    uint32_t loadSerial_ = 0; // audio thread, as those below
    uint32_t statusSerial_ = 0; // increases when any of these changes
    uint32_t displaySerial_ = 0;
    uint32_t hmiSerial_ = 0;
    uint32_t framesSinceDisplay_ = 0;
    uint32_t framesSinceHmi_ = 0;
    std::atomic<bool> hmiPending_ { false };

    InlineDisplayRenderer displayRenderer_; // thread of the host which draws
    std::unique_ptr<ModHmi> hmi_;
};

} // namespace sfizz2
