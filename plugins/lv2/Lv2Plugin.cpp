// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Lv2Plugin.h"
#include "Midnam.h"
#include <lv2/midi/midi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace sfizz2 {
namespace {

    static_assert(kNumCCs == 512, "Update the parameters of the controllers in CMakeLists.txt");

    constexpr float kDisplayPeriod = 1.0f / 15; // seconds between Inline Display redraws, at least
    constexpr float kHmiPeriod = 1.0f / 10; // seconds between MOD HMI updates, at least
    // Work which is not for `Core::work`
    constexpr uint32_t kUpdateHmi = Core::kFirstHostWork;
    constexpr uint32_t kLoadSession = Core::kFirstHostWork + 1;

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

} // namespace

Lv2Plugin::Lv2Plugin(const Variant& variant, double sampleRate, const Features& features)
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
    core_ = std::make_unique<Core>(*this, options);
    unconnected_.resize(static_cast<size_t>(variant.channels) * sfz::config::maxBlockSize);
}

void Lv2Plugin::connectPort(uint32_t port, void* data)
{
    if (port < ports_.size())
        ports_[port] = data;
}

Lv2Plugin::Buffers Lv2Plugin::readPorts()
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

void Lv2Plugin::run(uint32_t frames)
{
    const Buffers buffers = readPorts();
    LV2_Atom_Forge_Frame outFrame;
    lv2_atom_forge_set_buffer(&forge_, reinterpret_cast<uint8_t*>(buffers.out), buffers.out ? buffers.out->atom.size : 0);
    const bool outOpen = buffers.out && lv2_atom_forge_sequence_head(&forge_, &outFrame, 0);

    // An export must not go on while an instrument loads
    const bool offline = core_->control(Control::Freewheeling) != 0.0f;
    loadSession(offline);
    core_->beginCycle(offline);
    renderCycle(buffers, frames);
    core_->endCycle(frames);

    writeChanges();
    if (core_->uiActive())
        writeUiStatus(frames);
    if (outOpen)
        lv2_atom_forge_pop(&forge_, &outFrame);

    writeStatusPorts();
    if (features_.midnam && midnamChanged_)
        features_.midnam->update(features_.midnam->handle);
    midnamChanged_ = false;
    updateDisplays(frames);
}

// Has the files loaded for the last session that the host restored
void Lv2Plugin::loadSession(bool offline)
{
    if (!sessionToLoad_.exchange(false))
        return;
    if (offline)
        core_->finishState();
    else if (!scheduleWork(&kLoadSession, sizeof(kLoadSession)))
        sessionToLoad_ = true; // again in the next cycle
}

// Renders in blocks which the core accepts, each after its events
void Lv2Plugin::renderCycle(const Buffers& buffers, uint32_t frames)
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

void Lv2Plugin::writeStatusPorts()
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

void Lv2Plugin::handleEvent(const LV2_Atom_Event& event, int delay)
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
    } else if (body.type == uris_.controllerValue && body.size == sizeof(ControllerValue)) {
        ControllerValue data;
        std::memcpy(&data, LV2_ATOM_BODY_CONST(&body), sizeof(data));
        if (data.controller >= 0 && data.controller < kNumCCs && std::isfinite(data.value))
            handleController(data.controller, data.value, delay);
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

void Lv2Plugin::handleController(int cc, float value, int delay)
{
    core_->controller(delay, cc, value);
    if (core_->uiActive())
        core_->notifyController(cc);
}

bool Lv2Plugin::readNumber(const LV2_Atom* atom, double& value) const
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

void Lv2Plugin::handleSet(const LV2_Atom_Object& object, int delay)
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
        if (readNumber(value, number))
            handleController(controller->second, static_cast<float>(number), delay);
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
void Lv2Plugin::handleGet(const LV2_Atom_Object& object)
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

void Lv2Plugin::handleTransport(const LV2_Atom_Object& object, int delay)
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

// --- Inline Display and MOD HMI

HmiStatus Lv2Plugin::hmiStatus() const
{
    return { activeVoices_, maxVoices_, rootKey_ };
}

void Lv2Plugin::updateDisplays(uint32_t frames)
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

    if (features_.inlineDisplay && displaySerial_ != statusSerial_ && framesSinceDisplay_ >= kDisplayPeriod * core_->sampleRate()) {
        displaySerial_ = statusSerial_;
        framesSinceDisplay_ = 0;
        features_.inlineDisplay->queue_draw(features_.inlineDisplay->handle);
    }

    if (hmi_ && hmi_->addressed() && hmiSerial_ != statusSerial_ && framesSinceHmi_ >= kHmiPeriod * core_->sampleRate()
        && !hmiPending_.exchange(true)) {
        if (scheduleWork(&kUpdateHmi, sizeof(kUpdateHmi))) {
            hmiSerial_ = statusSerial_;
            framesSinceHmi_ = 0;
        } else {
            hmiPending_ = false;
        }
    }
}

LV2_Inline_Display_Image_Surface* Lv2Plugin::renderDisplay(uint32_t width, uint32_t height)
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

void Lv2Plugin::hmiAddressed(uint32_t port, MOD_HMI_Addressing addressing, const MOD_HMI_AddressingInfo* info)
{
    if (hmi_)
        hmi_->address(port, addressing, info, hmiStatus(), core_->loadSerial());
}

void Lv2Plugin::hmiUnaddressed(uint32_t port)
{
    if (hmi_)
        hmi_->unaddress(port);
}

// --- Non real-time threads

std::string Lv2Plugin::midnam() const
{
    return midnamDocument(*core_->description(), midnamModel_);
}

void Lv2Plugin::log(LogLevel level, const char* text)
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

LV2_Worker_Status Lv2Plugin::work(uint32_t size, const void* data)
{
    uint32_t type = 0;
    if (!data || size < sizeof(type))
        return LV2_WORKER_ERR_UNKNOWN;
    std::memcpy(&type, data, sizeof(type));
    if (type == kUpdateHmi) {
        hmiPending_ = false;
        if (hmi_)
            hmi_->update(hmiStatus(), core_->loadSerial(), core_->files());
    } else if (type == kLoadSession) {
        core_->finishState();
    } else {
        core_->work(data, size);
    }
    return LV2_WORKER_SUCCESS;
}

uint32_t Lv2Plugin::setOptions(const LV2_Options_Option* options)
{
    HostOptions given;
    const uint32_t status = readOptions(uris_, options, given);
    if (given.maxBlockSize > 0)
        core_->setMaxBlockSize(given.maxBlockSize);
    if (given.sampleRate > 0.0 && static_cast<float>(given.sampleRate) != core_->sampleRate())
        core_->setSampleRate(given.sampleRate);
    return status;
}

} // namespace sfizz2
