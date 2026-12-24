// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "../core/Core.h"
#include "InlineDisplay.h"
#include "Lv2Ids.h"
#include "ModHmi.h"
#include "Ports.h"
#include <ardour/lv2_extensions.h>
#include <lv2/atom/atom.h>
#include <lv2/atom/forge.h>
#include <lv2/atom/util.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/core/lv2.h>
#include <lv2/core/lv2_util.h>
#include <lv2/log/log.h>
#include <lv2/log/logger.h>
#include <lv2/midi/midi.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/patch/patch.h>
#include <lv2/state/state.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>
#include <lv2/worker/worker.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sfizz2 {
namespace {

    static_assert(kNumCCs == 512, "Update the parameters of the controllers in CMakeLists.txt");

    constexpr float kDisplayPeriod = 1.0f / 15; // seconds between Inline Display redraws, at least
    constexpr float kHmiPeriod = 1.0f / 10; // seconds between MOD HMI updates, at least
    constexpr float kLevelsPeriod = 1.0f / 30; // seconds between updates of the UI, at least
    constexpr uint32_t kUpdateHmi = Core::kFirstHostWork; // work which is not for the core

    struct Uris {
        LV2_URID atomBlank, atomBool, atomDouble, atomFloat, atomInt, atomLong, atomObject, atomPath, atomString, atomUrid;
        LV2_URID maxBlockLength, sampleRate;
        LV2_URID midiEvent;
        LV2_URID patchGet, patchSet, patchProperty, patchValue;
        LV2_URID stateChanged;
        LV2_URID timePosition, timeBar, timeBarBeat, timeBeatUnit, timeBeatsPerBar, timeBeatsPerMinute, timeSpeed;
        LV2_URID uiActive, oscBlob, audioLevels, keysDown, filesFailed, controllerValue, descriptionPart;

        explicit Uris(LV2_URID_Map* m)
        {
            const auto map = [m](const char* uri) { return m->map(m->handle, uri); };
            atomBlank = map(LV2_ATOM__Blank);
            atomBool = map(LV2_ATOM__Bool);
            atomDouble = map(LV2_ATOM__Double);
            atomFloat = map(LV2_ATOM__Float);
            atomInt = map(LV2_ATOM__Int);
            atomLong = map(LV2_ATOM__Long);
            atomObject = map(LV2_ATOM__Object);
            atomPath = map(LV2_ATOM__Path);
            atomString = map(LV2_ATOM__String);
            atomUrid = map(LV2_ATOM__URID);
            maxBlockLength = map(LV2_BUF_SIZE__maxBlockLength);
            sampleRate = map(LV2_PARAMETERS__sampleRate);
            midiEvent = map(LV2_MIDI__MidiEvent);
            patchGet = map(LV2_PATCH__Get);
            patchSet = map(LV2_PATCH__Set);
            patchProperty = map(LV2_PATCH__property);
            patchValue = map(LV2_PATCH__value);
            stateChanged = map(LV2_STATE__StateChanged);
            timePosition = map(LV2_TIME__Position);
            timeBar = map(LV2_TIME__bar);
            timeBarBeat = map(LV2_TIME__barBeat);
            timeBeatUnit = map(LV2_TIME__beatUnit);
            timeBeatsPerBar = map(LV2_TIME__beatsPerBar);
            timeBeatsPerMinute = map(LV2_TIME__beatsPerMinute);
            timeSpeed = map(LV2_TIME__speed);
            uiActive = map(SFIZZ2__uiActive);
            oscBlob = map(SFIZZ2__OSCBlob);
            audioLevels = map(SFIZZ2__AudioLevels);
            keysDown = map(SFIZZ2__KeysDown);
            filesFailed = map(SFIZZ2__FilesFailed);
            controllerValue = map(SFIZZ2__ControllerValue);
            descriptionPart = map(SFIZZ2__DescriptionPart);
        }
    };

    struct HostOptions {
        double sampleRate = 0.0; // 0 if not given
        uint32_t maxBlockSize = 0; // 0 if not given
    };

    /// @return an LV2_Options_Status, with a flag for each kind of problem
    uint32_t readOptions(const Uris& uris, const LV2_Options_Option* options, HostOptions& result)
    {
        uint32_t status = LV2_OPTIONS_SUCCESS;
        for (const LV2_Options_Option* o = options; o && (o->key || o->value); ++o) {
            if (o->context != LV2_OPTIONS_INSTANCE)
                status |= LV2_OPTIONS_ERR_BAD_SUBJECT;
            else if (o->key != uris.maxBlockLength && o->key != uris.sampleRate)
                status |= LV2_OPTIONS_ERR_BAD_KEY;
            else if (!o->value || o->size != (o->type == uris.atomDouble ? 8 : 4))
                status |= LV2_OPTIONS_ERR_BAD_VALUE;
            else if (o->key == uris.maxBlockLength && o->type == uris.atomInt)
                result.maxBlockSize = std::max(0, *static_cast<const int32_t*>(o->value));
            else if (o->key == uris.sampleRate && o->type == uris.atomFloat)
                result.sampleRate = *static_cast<const float*>(o->value);
            else if (o->key == uris.sampleRate && o->type == uris.atomDouble)
                result.sampleRate = *static_cast<const double*>(o->value);
            else if (o->key == uris.sampleRate && o->type == uris.atomInt)
                result.sampleRate = *static_cast<const int32_t*>(o->value);
            else
                status |= LV2_OPTIONS_ERR_BAD_VALUE;
        }
        return status;
    }

    char* mallocCopy(const std::string& text)
    {
        char* copy = static_cast<char*>(std::malloc(text.size() + 1));
        if (copy)
            std::memcpy(copy, text.c_str(), text.size() + 1);
        return copy;
    }

    class Plugin final : public Host {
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

        Plugin(const Variant& variant, double sampleRate, const Features& features);

        void connectPort(uint32_t port, void* data);
        void activate() { core_->activate(); }
        void deactivate() { core_->deactivate(); }
        void run(uint32_t frames);

        LV2_Worker_Status work(uint32_t size, const void* data);
        uint32_t setOptions(const LV2_Options_Option* options);
        LV2_State_Status save(LV2_State_Store_Function store, LV2_State_Handle handle, const LV2_Feature* const* features) const;
        LV2_State_Status restore(LV2_State_Retrieve_Function retrieve, LV2_State_Handle handle, const LV2_Feature* const* features);
        const std::string& midnamModel() const { return midnamModel_; }
        std::string noteNames() const { return core_->noteNames(); }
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
        void renderCycle(const Buffers& buffers, uint32_t frames);
        void writeStatusPorts();

        // Input events
        void handleEvent(const LV2_Atom_Event& event, int delay);
        void handleSet(const LV2_Atom_Object& object, int delay);
        void handleGet(const LV2_Atom_Object& object);
        void handleTransport(const LV2_Atom_Object& object, int delay);
        bool readNumber(const LV2_Atom* atom, double& value) const;

        // Output events
        template <class F>
        bool writeEvent(F&& write);
        template <class F>
        bool writeObject(LV2_URID type, F&& writeProperties);
        template <class F>
        bool writeProperty(LV2_URID property, F&& writeValue);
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
        double sampleRate_;

        // Audio thread
        bool sendDescription_ = false;
        bool sendStateChanged_ = false;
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

    Plugin::Plugin(const Variant& variant, double sampleRate, const Features& features)
        : variant_(variant)
        , features_(features)
        , uris_(features.map)
        , properties_(features.map, variant.sfizz1)
        , otherProperties_(features.map, !variant.sfizz1)
        , midnamModel_([this] {
            char model[32]; // hosts expect a short name
            std::snprintf(model, sizeof(model), "sfizz:%p", static_cast<void*>(this));
            return std::string(model);
        }())
        , ports_(variant.ports.size())
        , sampleRate_(sampleRate)
    {
        lv2_log_logger_init(&logger_, features.map, features.log);
        lv2_atom_forge_init(&forge_, features.map);
        for (int cc = 0; cc < kNumCCs; ++cc)
            controllerOfProperty_[properties_.controllers[cc]] = cc;
        if (features.hmi)
            hmi_ = std::make_unique<ModHmi>(variant, features.hmi);

        Core::Options options;
        options.sampleRate = sampleRate;
        HostOptions given;
        readOptions(uris_, features.options, given); // with others which are not for us
        options.maxBlockSize = given.maxBlockSize;
        options.channels = variant.channels;
        options.legacyLevels = variant.sfizz1;
        options.log = features.log != nullptr;
        options.midnamModel = midnamModel_;
        core_ = std::make_unique<Core>(*this, options);
        unconnected_.resize(static_cast<size_t>(variant.channels) * sfz::config::maxBlockSize);
    }

    void Plugin::connectPort(uint32_t port, void* data)
    {
        if (port < ports_.size())
            ports_[port] = data;
    }

    Plugin::Buffers Plugin::readPorts()
    {
        Buffers buffers;
        for (size_t i = 0; i < ports_.size(); ++i) {
            const Port& port = variant_.ports[i];
            if (port.role == Port::EventsIn)
                buffers.in = static_cast<const LV2_Atom_Sequence*>(ports_[i]);
            else if (port.role == Port::EventsOut)
                buffers.out = static_cast<LV2_Atom_Sequence*>(ports_[i]);
            else if (port.role == Port::Audio)
                buffers.audio[port.number] = static_cast<float*>(ports_[i]);
            else if (port.role == Port::ControlIn && ports_[i]) {
                const float value = *static_cast<const float*>(ports_[i]);
                core_->setControl(port.control, std::isfinite(value) ? port.decode(value) : value);
            }
        }
        return buffers;
    }

    void Plugin::run(uint32_t frames)
    {
        const Buffers buffers = readPorts();
        LV2_Atom_Forge_Frame outFrame;
        lv2_atom_forge_set_buffer(&forge_, reinterpret_cast<uint8_t*>(buffers.out), buffers.out ? buffers.out->atom.size : 0);
        const bool outOpen = buffers.out && lv2_atom_forge_sequence_head(&forge_, &outFrame, 0);

        // An export must not go on while an instrument loads
        core_->beginCycle(core_->control(Control::Freewheeling) != 0.0f);
        renderCycle(buffers, frames);
        core_->endCycle(frames);

        writeChanges();
        if (core_->uiActive())
            writeUiStatus(frames);
        if (outOpen)
            lv2_atom_forge_pop(&forge_, &outFrame);

        writeStatusPorts();
        if (features_.midnam && core_->takeNoteNamesChanged())
            features_.midnam->update(features_.midnam->handle);
        updateDisplays(frames);
    }

    // Renders in blocks which the core accepts, each after its events
    void Plugin::renderCycle(const Buffers& buffers, uint32_t frames)
    {
        const LV2_Atom_Sequence* in = buffers.in;
        const LV2_Atom_Event* event = in ? lv2_atom_sequence_begin(&in->body) : nullptr;
        uint32_t offset = 0;
        do { // once at least, for the events
            const uint32_t block = std::min(frames - offset, core_->maxBlockSize());
            const uint32_t end = offset + block;
            for (; event && !lv2_atom_sequence_is_end(&in->body, in->atom.size, event); event = lv2_atom_sequence_next(event)) {
                if (end < frames && event->time.frames >= static_cast<int64_t>(end))
                    break;
                const int64_t last = block > 0 ? block - 1 : 0;
                handleEvent(*event, static_cast<int>(std::clamp<int64_t>(event->time.frames - offset, 0, last)));
            }

            float* outputs[kMaxChannels];
            for (int c = 0; c < variant_.channels; ++c)
                outputs[c] = buffers.audio[c] ? buffers.audio[c] + offset : &unconnected_[static_cast<size_t>(c) * sfz::config::maxBlockSize];
            core_->render(outputs, block);
            offset = end;
        } while (offset < frames);
    }

    void Plugin::writeStatusPorts()
    {
        const Core::Counts& counts = core_->counts();
        for (size_t i = 0; i < ports_.size(); ++i) {
            const auto set = [&](int value) {
                if (ports_[i])
                    *static_cast<float*>(ports_[i]) = static_cast<float>(value);
            };
            switch (variant_.ports[i].role) {
            case Port::ActiveVoices:
                set(core_->activeVoices());
                break;
            case Port::NumCurves:
                set(counts.curves);
                break;
            case Port::NumMasters:
                set(counts.masters);
                break;
            case Port::NumGroups:
                set(counts.groups);
                break;
            case Port::NumRegions:
                set(counts.regions);
                break;
            case Port::NumSamples:
                set(counts.samples);
                break;
            default:
                break;
            }
        }
    }

    // --- Input events

    void Plugin::handleEvent(const LV2_Atom_Event& event, int delay)
    {
        const LV2_Atom& body = event.body;
        if (body.type == uris_.midiEvent) {
            const auto* data = reinterpret_cast<const uint8_t*>(&event + 1);
            core_->midi(delay, data, body.size);
            if (core_->uiActive() && body.size >= 3 && lv2_midi_message_type(data) == LV2_MIDI_MSG_CONTROLLER) {
                if (data[1] < 120)
                    core_->notifyController(data[1]);
                else if (data[1] == LV2_MIDI_CTL_RESET_CONTROLLERS)
                    core_->notifyControllers();
            }
        } else if (body.type == uris_.oscBlob) {
            core_->message(delay, LV2_ATOM_BODY_CONST(&body), body.size);
        } else if (body.type == uris_.atomObject || body.type == uris_.atomBlank) {
            const auto& object = reinterpret_cast<const LV2_Atom_Object&>(body);
            if (object.body.otype == uris_.patchSet)
                handleSet(object, delay);
            else if (object.body.otype == uris_.patchGet)
                handleGet(object);
            else if (object.body.otype == uris_.timePosition)
                handleTransport(object, delay);
        }
    }

    bool Plugin::readNumber(const LV2_Atom* atom, double& value) const
    {
        if (!atom)
            return false;
        if (atom->type == uris_.atomFloat && atom->size >= sizeof(float))
            value = reinterpret_cast<const LV2_Atom_Float*>(atom)->body;
        else if (atom->type == uris_.atomDouble && atom->size >= sizeof(double))
            value = reinterpret_cast<const LV2_Atom_Double*>(atom)->body;
        else if ((atom->type == uris_.atomInt || atom->type == uris_.atomBool) && atom->size >= sizeof(int32_t))
            value = reinterpret_cast<const LV2_Atom_Int*>(atom)->body;
        else if (atom->type == uris_.atomLong && atom->size >= sizeof(int64_t))
            value = static_cast<double>(reinterpret_cast<const LV2_Atom_Long*>(atom)->body);
        else
            return false;
        return std::isfinite(value);
    }

    void Plugin::handleSet(const LV2_Atom_Object& object, int delay)
    {
        const LV2_Atom* propertyAtom = nullptr;
        const LV2_Atom* value = nullptr;
        lv2_atom_object_get(&object, uris_.patchProperty, &propertyAtom, uris_.patchValue, &value, 0);
        if (!propertyAtom || propertyAtom->type != uris_.atomUrid || !value)
            return;
        const LV2_URID property = reinterpret_cast<const LV2_Atom_URID*>(propertyAtom)->body;

        double number;
        const auto controller = controllerOfProperty_.find(property);
        if (controller != controllerOfProperty_.end()) {
            if (readNumber(value, number)) {
                core_->controller(delay, controller->second, static_cast<float>(number));
                if (core_->uiActive())
                    core_->notifyController(controller->second);
            }
            return;
        }
        if (property == uris_.uiActive) {
            if (readNumber(value, number)) {
                core_->setUiActive(number != 0.0);
                sentKeysDown_ = {};
                sentFilesFailed_ = 0;
                restartDescription();
            }
            return;
        }
        if (value->type == uris_.atomPath || value->type == uris_.atomString) {
            const char* path = static_cast<const char*>(LV2_ATOM_BODY_CONST(value));
            for (uint32_t k = 0; k < kNumFiles; ++k) {
                if (properties_.files[k] && property == properties_.files[k])
                    core_->requestFile(kAllFiles[k], path, strnlen(path, value->size));
            }
        }
    }

    // The replies are written at the end of the cycle.
    void Plugin::handleGet(const LV2_Atom_Object& object)
    {
        const LV2_Atom* propertyAtom = nullptr;
        lv2_atom_object_get(&object, uris_.patchProperty, &propertyAtom, 0);
        if (!propertyAtom) {
            for (bool& send : sendFile_)
                send = true;
            core_->notifyControllers();
            return;
        }
        if (propertyAtom->type != uris_.atomUrid)
            return;

        const LV2_URID property = reinterpret_cast<const LV2_Atom_URID*>(propertyAtom)->body;
        const auto controller = controllerOfProperty_.find(property);
        if (controller != controllerOfProperty_.end())
            core_->notifyController(controller->second);
        else if (property == properties_.description) {
            sendDescription_ = true;
            restartDescription();
        }
        for (uint32_t k = 0; k < kNumFiles; ++k) {
            if (property == properties_.files[k])
                sendFile_[k] = true;
        }
    }

    void Plugin::handleTransport(const LV2_Atom_Object& object, int delay)
    {
        const LV2_Atom* bar = nullptr;
        const LV2_Atom* barBeat = nullptr;
        const LV2_Atom* beatUnit = nullptr;
        const LV2_Atom* beatsPerBar = nullptr;
        const LV2_Atom* beatsPerMinute = nullptr;
        const LV2_Atom* speed = nullptr;
        lv2_atom_object_get(&object,
            uris_.timeBar, &bar,
            uris_.timeBarBeat, &barBeat,
            uris_.timeBeatUnit, &beatUnit,
            uris_.timeBeatsPerBar, &beatsPerBar,
            uris_.timeBeatsPerMinute, &beatsPerMinute,
            uris_.timeSpeed, &speed,
            0);

        // Hosts can send only what changed
        Transport transport;
        double value;
        const auto readInteger = [&](const LV2_Atom* atom, int min, int& result) {
            constexpr double max = 1 << 30;
            if (!readNumber(atom, value) || std::round(value) < min || value > max)
                return false;
            result = static_cast<int>(std::lround(value));
            return true;
        };
        if (readInteger(bar, -(1 << 30), transport.bar))
            transport.valid |= Transport::kBar;
        if (readNumber(barBeat, transport.barBeat))
            transport.valid |= Transport::kBarBeat;
        if (readInteger(beatsPerBar, 1, transport.beatsPerBar))
            transport.valid |= Transport::kBeatsPerBar;
        if (readInteger(beatUnit, 1, transport.beatUnit))
            transport.valid |= Transport::kBeatUnit;
        if (readNumber(beatsPerMinute, value) && value > 0.0) {
            transport.tempo = static_cast<float>(value);
            transport.valid |= Transport::kTempo;
        }
        if (readNumber(speed, value)) {
            transport.playing = value > 0.0;
            transport.valid |= Transport::kPlaying;
        }
        core_->transport(delay, transport);
    }

    // --- Output events

    // Writes an event entirely, or not at all if it does not fit in the buffer.
    template <class F>
    bool Plugin::writeEvent(F&& write)
    {
        if (!forge_.buf || !forge_.stack)
            return false;

        const uint32_t start = forge_.offset;
        LV2_Atom_Forge_Frame* const parent = forge_.stack;
        // Events are padded to 8 bytes. The forge does not tell if this did not fit.
        if (lv2_atom_forge_frame_time(&forge_, 0) && write() && forge_.offset % 8 == 0)
            return true;

        // The sequence has grown by what was written
        lv2_atom_forge_deref(&forge_, parent->ref)->size -= forge_.offset - start;
        forge_.stack = parent;
        forge_.offset = start;
        return false;
    }

    template <class F>
    bool Plugin::writeObject(LV2_URID type, F&& writeProperties)
    {
        return writeEvent([&] {
            LV2_Atom_Forge_Frame frame;
            if (!lv2_atom_forge_object(&forge_, &frame, 0, type))
                return false;
            const bool ok = writeProperties();
            lv2_atom_forge_pop(&forge_, &frame);
            return ok;
        });
    }

    template <class F>
    bool Plugin::writeProperty(LV2_URID property, F&& writeValue)
    {
        return writeObject(uris_.patchSet, [&] {
            return lv2_atom_forge_key(&forge_, uris_.patchProperty)
                && lv2_atom_forge_urid(&forge_, property)
                && lv2_atom_forge_key(&forge_, uris_.patchValue)
                && writeValue();
        });
    }

    bool Plugin::writeController(int cc)
    {
        const float value = core_->controllerValue(cc);
        if (cc >= kFirstControllerProperty)
            return writeProperty(properties_.controllers[cc], [&] { return lv2_atom_forge_float(&forge_, value) != 0; });

        // Hosts don't know the others as properties. Ardour prints a warning for
        // each of them from its audio thread.
        if (!core_->uiActive())
            return true;
        const ControllerValue data { cc, value };
        return writeEvent([&] {
            return lv2_atom_forge_atom(&forge_, sizeof(data), uris_.controllerValue)
                && lv2_atom_forge_write(&forge_, &data, sizeof(data));
        });
    }

    // What can't be written is kept for the next cycle.
    void Plugin::writeChanges()
    {
        for (uint32_t k = 0; k < kNumFiles; ++k) {
            if (core_->takeFileChanged(kAllFiles[k]))
                sendFile_[k] = true;
            if (!sendFile_[k])
                continue;
            if (!properties_.files[k]) {
                sendFile_[k] = false;
                continue;
            }
            bool written = false;
            core_->tryWithPath(kAllFiles[k], [&](const char* path) {
                written = writeProperty(properties_.files[k], [&] {
                    return lv2_atom_forge_path(&forge_, path, static_cast<uint32_t>(std::strlen(path)));
                });
            });
            if (written)
                sendFile_[k] = false;
        }

        if (core_->takeStateChanged())
            sendStateChanged_ = true;
        if (sendStateChanged_ && writeObject(uris_.stateChanged, [] { return true; }))
            sendStateChanged_ = false;

        if (core_->takeDescriptionChanged()) {
            sendDescription_ = true;
            restartDescription();
        }
        if (sendDescription_) {
            char text[1024];
            const Core::Counts& counts = core_->counts();
            const int size = std::snprintf(text, sizeof(text), "%d regions, %d groups, %d samples",
                counts.regions.load(), counts.groups.load(), counts.samples.load());
            if (writeProperty(properties_.description, [&] {
                    return lv2_atom_forge_string(&forge_, text, static_cast<uint32_t>(size)) != 0;
                }))
                sendDescription_ = false;
        }

        while (sendController_ >= 0 || (sendController_ = core_->takeControllerChanged()) >= 0) {
            if (!writeController(sendController_))
                break;
            sendController_ = -1;
        }
    }

    void Plugin::writeUiStatus(uint32_t frames)
    {
        writeDescriptionPart();

        const std::array<uint64_t, 2> keysDown = core_->keysDown();
        if (keysDown != sentKeysDown_ && writeEvent([&] {
                return lv2_atom_forge_atom(&forge_, sizeof(keysDown), uris_.keysDown)
                    && lv2_atom_forge_write(&forge_, keysDown.data(), sizeof(keysDown));
            }))
            sentKeysDown_ = keysDown;

        const uint32_t filesFailed = core_->failedFiles();
        if (filesFailed != sentFilesFailed_ && writeEvent([&] {
                return lv2_atom_forge_atom(&forge_, sizeof(filesFailed), uris_.filesFailed)
                    && lv2_atom_forge_write(&forge_, &filesFailed, sizeof(filesFailed));
            }))
            sentFilesFailed_ = filesFailed;

        framesSinceLevels_ += std::min(frames, 1u << 30);
        if (framesSinceLevels_ < kLevelsPeriod * sampleRate_)
            return;
        framesSinceLevels_ = 0;
        float levels[2 * kMaxChannels];
        core_->levels(levels);
        core_->takePeaks(levels + variant_.channels);
        writeEvent([&] {
            // `lv2_atom_forge_vector` does not tell when the values don't fit
            const LV2_Atom_Vector_Body vector { sizeof(float), uris_.atomFloat };
            const uint32_t size = 2 * static_cast<uint32_t>(variant_.channels) * sizeof(float);
            return lv2_atom_forge_atom(&forge_, sizeof(vector) + size, uris_.audioLevels)
                && lv2_atom_forge_raw(&forge_, &vector, sizeof(vector))
                && lv2_atom_forge_write(&forge_, levels, size);
        });
    }

    // The description can be larger than the buffers of the host, so it is sent
    // over several cycles.
    void Plugin::writeDescriptionPart()
    {
        if (!sendDescriptionParts_)
            return;

        uint8_t data[4096];
        DescriptionPart part = nextPart_;
        const uint32_t overhead = sizeof(LV2_Atom_Event) + sizeof(part);
        const uint32_t available = (forge_.size - forge_.offset) & ~7u; // with the padding
        if (available <= overhead)
            return;
        const uint32_t size = core_->readDescriptionBlob(
            part.offset, data, std::min<uint32_t>(sizeof(data), available - overhead), part.serial, part.total);
        if (size == 0)
            return;
        if (part.offset > 0 && part.serial != nextPart_.serial) { // changed meanwhile
            nextPart_ = {};
            return;
        }
        if (!writeEvent([&] {
                if (!lv2_atom_forge_atom(&forge_, sizeof(part) + size, uris_.descriptionPart)
                    || !lv2_atom_forge_raw(&forge_, &part, sizeof(part))
                    || !lv2_atom_forge_raw(&forge_, data, size))
                    return false;
                lv2_atom_forge_pad(&forge_, sizeof(part) + size);
                return true;
            }))
            return;
        nextPart_ = part;
        nextPart_.offset += size;
        sendDescriptionParts_ = nextPart_.offset < part.total;
    }

    void Plugin::sendMessage(const void* data, uint32_t size)
    {
        writeEvent([&] {
            if (!lv2_atom_forge_atom(&forge_, size, uris_.oscBlob) || !lv2_atom_forge_raw(&forge_, data, size))
                return false;
            lv2_atom_forge_pad(&forge_, size);
            return true;
        });
    }

    // --- Inline Display and MOD HMI

    HmiStatus Plugin::hmiStatus() const
    {
        return { activeVoices_, maxVoices_, rootKey_ };
    }

    void Plugin::updateDisplays(uint32_t frames)
    {
        if (!features_.inlineDisplay && !hmi_)
            return;

        const auto update = [this](auto& shown, auto value) {
            if (shown.load(std::memory_order_relaxed) != value) {
                shown.store(value, std::memory_order_release);
                ++statusSerial_;
            }
        };
        update(activeVoices_, core_->activeVoices());
        update(maxVoices_, static_cast<int>(core_->control(Control::Polyphony)));
        update(rootKey_, static_cast<int>(core_->control(Control::ScalaRootKey)));
        update(enabled_, core_->control(Control::Enabled) != 0.0f);
        if (loadSerial_ != core_->loadSerial()) {
            loadSerial_ = core_->loadSerial();
            ++statusSerial_;
        }

        constexpr uint32_t maxFrames = 1u << 30;
        framesSinceDisplay_ = std::min(framesSinceDisplay_ + frames, maxFrames);
        framesSinceHmi_ = std::min(framesSinceHmi_ + frames, maxFrames);

        if (features_.inlineDisplay && displaySerial_ != statusSerial_ && framesSinceDisplay_ >= kDisplayPeriod * sampleRate_) {
            displaySerial_ = statusSerial_;
            framesSinceDisplay_ = 0;
            features_.inlineDisplay->queue_draw(features_.inlineDisplay->handle);
        }

        if (hmi_ && hmi_->addressed() && hmiSerial_ != statusSerial_ && framesSinceHmi_ >= kHmiPeriod * sampleRate_
            && !hmiPending_.exchange(true)) {
            if (scheduleWork(&kUpdateHmi, sizeof(kUpdateHmi))) {
                hmiSerial_ = statusSerial_;
                framesSinceHmi_ = 0;
            } else {
                hmiPending_ = false;
            }
        }
    }

    LV2_Inline_Display_Image_Surface* Plugin::renderDisplay(uint32_t width, uint32_t height)
    {
        const auto files = core_->files();
        const std::string& scala = files[enumIndex(FileKind::Scala)].path;
        const std::string& kbm = files[enumIndex(FileKind::Kbm)].path;
        const auto failed = std::find_if(files.begin(), files.end(), [](const auto& file) { return file.failed; });

        DisplayInfo info;
        info.title = files[0].path.empty() ? "Default sine" : fileStem(files[0].path);
        info.activeVoices = activeVoices_;
        info.maxVoices = maxVoices_;
        if (!enabled_) {
            info.tone = DisplayInfo::kBypassed;
            info.detail = "Bypassed";
        } else if (failed != files.end()) {
            info.tone = DisplayInfo::kError;
            info.detail = std::string("Cannot load ") + fileKindName(kAllFiles[failed - files.begin()]);
        } else if (!scala.empty()) {
            info.detail = "Scala: " + fileStem(scala);
        } else if (!kbm.empty()) {
            info.detail = "KBM: " + fileStem(kbm);
        }
        return displayRenderer_.render(info, width, height);
    }

    void Plugin::hmiAddressed(uint32_t port, MOD_HMI_Addressing addressing, const MOD_HMI_AddressingInfo* info)
    {
        if (hmi_)
            hmi_->address(port, addressing, info, hmiStatus(), core_->loadSerial());
    }

    void Plugin::hmiUnaddressed(uint32_t port)
    {
        if (hmi_)
            hmi_->unaddress(port);
    }

    // --- Non real-time threads

    void Plugin::log(LogLevel level, const char* text)
    {
        switch (level) {
        case LogLevel::Debug:
            lv2_log_trace(&logger_, "[sfizz] %s\n", text);
            break;
        case LogLevel::Info:
            lv2_log_note(&logger_, "[sfizz] %s\n", text);
            break;
        case LogLevel::Warning:
            lv2_log_warning(&logger_, "[sfizz] %s\n", text);
            break;
        case LogLevel::Error:
            lv2_log_error(&logger_, "[sfizz] %s\n", text);
            break;
        }
    }

    LV2_Worker_Status Plugin::work(uint32_t size, const void* data)
    {
        uint32_t type = 0;
        if (!data || size < sizeof(type))
            return LV2_WORKER_ERR_UNKNOWN;
        std::memcpy(&type, data, sizeof(type));
        if (type == kUpdateHmi) {
            hmiPending_ = false;
            if (hmi_)
                hmi_->update(hmiStatus(), core_->loadSerial(), core_->files());
        } else {
            core_->work(data, size);
        }
        return LV2_WORKER_SUCCESS;
    }

    uint32_t Plugin::setOptions(const LV2_Options_Option* options)
    {
        HostOptions given;
        const uint32_t status = readOptions(uris_, options, given);
        if (given.maxBlockSize > 0)
            core_->setMaxBlockSize(given.maxBlockSize);
        if (given.sampleRate > 0.0 && given.sampleRate != sampleRate_) {
            sampleRate_ = given.sampleRate;
            core_->setSampleRate(sampleRate_);
        }
        return status;
    }

    /// Converts the paths between the session and the machine
    class PathMapper {
    public:
        explicit PathMapper(const LV2_Feature* const* features)
            : map_(static_cast<LV2_State_Map_Path*>(lv2_features_data(features, LV2_STATE__mapPath)))
            , free_(static_cast<LV2_State_Free_Path*>(lv2_features_data(features, LV2_STATE__freePath)))
        {
        }

        bool toSession(std::string& path) const { return !map_ || convert(map_->abstract_path, path); }
        bool toMachine(std::string& path) const { return !map_ || convert(map_->absolute_path, path); }

    private:
        bool convert(char* (*function)(LV2_State_Map_Path_Handle, const char*), std::string& path) const
        {
            char* converted = function(map_->handle, path.c_str());
            if (!converted)
                return false;
            path = converted;
            // Without the feature, the paths are freed with free()
            if (free_)
                free_->free_path(free_->handle, converted);
            else
                std::free(converted);
            return true;
        }

        LV2_State_Map_Path* const map_;
        LV2_State_Free_Path* const free_;
    };

    LV2_State_Status Plugin::save(LV2_State_Store_Function store, LV2_State_Handle handle, const LV2_Feature* const* features) const
    {
        constexpr uint32_t flags = LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE;
        const State state = core_->state();
        const PathMapper mapper(features);

        for (uint32_t k = 0; k < kNumFiles; ++k) {
            std::string path = state.files[k];
            if (path.empty() || !properties_.files[k])
                continue;
            if (!mapper.toSession(path))
                return LV2_STATE_ERR_UNKNOWN;
            const LV2_State_Status status = store(handle, properties_.files[k], path.c_str(), path.size() + 1, uris_.atomPath, flags);
            if (status != LV2_STATE_SUCCESS)
                return status;
        }
        if (state.lastKeyswitch >= 0) {
            const int32_t key = state.lastKeyswitch;
            const LV2_State_Status status = store(handle, properties_.lastKeyswitch, &key, sizeof(key), uris_.atomInt, flags);
            if (status != LV2_STATE_SUCCESS)
                return status;
        }
        for (const auto& [cc, value] : state.controllers) {
            const LV2_State_Status status = store(handle, properties_.controllers[cc], &value, sizeof(value), uris_.atomFloat, flags);
            if (status != LV2_STATE_SUCCESS)
                return status;
        }
        return LV2_STATE_SUCCESS;
    }

    // sfizz 1 saved the paths of the default files, which were in its bundle.
    bool isDefaultOfSfizz1(std::string path)
    {
        std::replace(path.begin(), path.end(), '\\', '/');
        for (const char* name : { "/Contents/Resources/DefaultInstrument.sfz", "/Contents/Resources/DefaultScale.scl" }) {
            const size_t size = std::strlen(name);
            if (path.size() >= size && path.compare(path.size() - size, size, name) == 0)
                return true;
        }
        return false;
    }

    LV2_State_Status Plugin::restore(LV2_State_Retrieve_Function retrieve, LV2_State_Handle handle, const LV2_Feature* const* features)
    {
        // A host can replace a plugin of sfizz 1 by its successor, and give it the
        // same state.
        const auto get = [&](LV2_URID property, LV2_URID otherProperty, size_t& size, uint32_t& type) {
            const void* value = nullptr;
            for (LV2_URID key : { property, otherProperty }) {
                uint32_t flags = 0;
                if (!value && key)
                    value = retrieve(handle, key, &size, &type, &flags);
            }
            return value;
        };

        const PathMapper mapper(features);
        State state;
        LV2_State_Status status = LV2_STATE_SUCCESS;
        size_t size = 0;
        uint32_t type = 0;
        for (uint32_t k = 0; k < kNumFiles; ++k) {
            const void* value = get(properties_.files[k], otherProperties_.files[k], size, type);
            if (!value || (type != uris_.atomPath && type != uris_.atomString))
                continue;
            const char* text = static_cast<const char*>(value);
            std::string path(text, strnlen(text, size));
            if (path.empty())
                continue;
            if (!mapper.toMachine(path))
                status = LV2_STATE_ERR_UNKNOWN;
            else if (!isDefaultOfSfizz1(path))
                state.files[k] = path;
        }

        if (const void* value = get(properties_.lastKeyswitch, otherProperties_.lastKeyswitch, size, type)) {
            if (type == uris_.atomInt && size == sizeof(int32_t))
                state.lastKeyswitch = *static_cast<const int32_t*>(value);
        }
        for (int cc = 0; cc < kNumCCs; ++cc) {
            const void* value = get(properties_.controllers[cc], otherProperties_.controllers[cc], size, type);
            if (value && type == uris_.atomFloat && size == sizeof(float))
                state.controllers.emplace_back(cc, *static_cast<const float*>(value));
        }

        core_->setState(state);
        return status;
    }

    // --- LV2 interfaces

    Plugin& self(LV2_Handle handle) { return *static_cast<Plugin*>(handle); }

    LV2_Handle instantiate(const LV2_Descriptor* descriptor, double sampleRate, const char*, const LV2_Feature* const* featureList)
    {
        Plugin::Features features;
        // clang-format off
    const char* missing = lv2_features_query(featureList,
        LV2_LOG__log, &features.log, false,
        LV2_URID__map, &features.map, true,
        LV2_WORKER__schedule, &features.worker, true,
        LV2_OPTIONS__options, &features.options, false,
        LV2_MIDNAM__update, &features.midnam, false,
        LV2_INLINEDISPLAY__queue_draw, &features.inlineDisplay, false,
        MOD_HMI__WidgetControl, &features.hmi, false,
        static_cast<const char*>(nullptr));
        // clang-format on
        if (missing) {
            LV2_Log_Logger logger;
            lv2_log_logger_init(&logger, features.map, features.log);
            lv2_log_error(&logger, "[sfizz] Missing feature <%s>\n", missing);
            return nullptr;
        }

        for (const Variant& variant : variants()) {
            if (!std::strcmp(variant.uri, descriptor->URI))
                return new Plugin(variant, sampleRate, features);
        }
        return nullptr;
    }

    void connectPort(LV2_Handle handle, uint32_t port, void* data) { self(handle).connectPort(port, data); }
    void activate(LV2_Handle handle) { self(handle).activate(); }
    void run(LV2_Handle handle, uint32_t frames) { self(handle).run(frames); }
    void deactivate(LV2_Handle handle) { self(handle).deactivate(); }
    void cleanup(LV2_Handle handle) { delete &self(handle); }

    const void* extensionData(const char* uri)
    {
        static const LV2_Options_Interface options = {
            [](LV2_Handle, LV2_Options_Option*) -> uint32_t { return LV2_OPTIONS_ERR_UNKNOWN; }, // all come from the host
            [](LV2_Handle handle, const LV2_Options_Option* options) { return self(handle).setOptions(options); },
        };
        static const LV2_State_Interface state = {
            [](LV2_Handle handle, LV2_State_Store_Function store, LV2_State_Handle stateHandle, uint32_t,
                const LV2_Feature* const* features) { return self(handle).save(store, stateHandle, features); },
            [](LV2_Handle handle, LV2_State_Retrieve_Function retrieve, LV2_State_Handle stateHandle, uint32_t,
                const LV2_Feature* const* features) { return self(handle).restore(retrieve, stateHandle, features); },
        };
        static const LV2_Worker_Interface worker = {
            [](LV2_Handle handle, LV2_Worker_Respond_Function, LV2_Worker_Respond_Handle, uint32_t size, const void* data) {
                return self(handle).work(size, data);
            },
            [](LV2_Handle, uint32_t, const void*) { return LV2_WORKER_SUCCESS; }, // no response is sent
            nullptr,
        };
        static const LV2_Midnam_Interface midnam = {
            [](LV2_Handle handle) { return mallocCopy(self(handle).noteNames()); },
            [](LV2_Handle handle) { return mallocCopy(self(handle).midnamModel()); },
            [](char* text) { std::free(text); },
        };
        static const LV2_Inline_Display_Interface inlineDisplay = {
            [](LV2_Handle handle, uint32_t width, uint32_t height) { return self(handle).renderDisplay(width, height); },
        };
        static const MOD_HMI_PluginNotification hmi = {
            [](LV2_Handle handle, uint32_t port, MOD_HMI_Addressing addressing, const MOD_HMI_AddressingInfo* info) {
                self(handle).hmiAddressed(port, addressing, info);
            },
            [](LV2_Handle handle, uint32_t port) { self(handle).hmiUnaddressed(port); },
        };

        const std::pair<const char*, const void*> interfaces[] = {
            { LV2_OPTIONS__interface, &options },
            { LV2_STATE__interface, &state },
            { LV2_WORKER__interface, &worker },
            { LV2_MIDNAM__interface, &midnam },
            { LV2_INLINEDISPLAY__interface, &inlineDisplay },
            { MOD_HMI__PluginNotification, &hmi },
        };
        for (const auto& [interfaceUri, data] : interfaces) {
            if (!std::strcmp(uri, interfaceUri))
                return data;
        }
        return nullptr;
    }

} // namespace
} // namespace sfizz2

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index)
{
    using namespace sfizz2;
    static const std::vector<LV2_Descriptor> descriptors = [] {
        std::vector<LV2_Descriptor> result;
        for (const Variant& variant : variants())
            result.push_back({ variant.uri, instantiate, connectPort, activate, run, deactivate, cleanup, extensionData });
        return result;
    }();
    return index < descriptors.size() ? &descriptors[index] : nullptr;
}
