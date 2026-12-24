// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ClapPlugin.h"
#include "../platform/SfizzFileScan.h"
#include <clap/helpers/host-proxy.hh>
#include <clap/helpers/host-proxy.hxx>
#include <clap/helpers/plugin.hxx>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace sfizz2 {

using Kind = Parameter::Kind;

namespace {

    template <size_t N>
    void copyText(char (&destination)[N], const std::string& source)
    {
        std::snprintf(destination, N, "%s", source.c_str());
    }

    // The files of a session may have moved, or come from another computer: look
    // for them in the SFZ folders.
    void locateFiles(State& state)
    {
        for (std::string& file : state.files) {
            if (file.empty())
                continue;
            try {
                const fs::path path = utf8ToPath(file);
                std::error_code ec;
                fs::path found;
                if (!fs::is_regular_file(path, ec) && SfzFileScan::getInstance().locateRealFile(path, found))
                    file = pathToUtf8(found);
            } catch (const std::exception&) {
                // such as without a home directory
            }
        }
    }

} // namespace

ClapPlugin::ClapPlugin(const clap_plugin_descriptor* descriptor, const clap_host* host, const Format& format, int numOutputs)
    : ClapPluginBase(descriptor, host)
    , format_(format)
    , numOutputs_(numOutputs)
{
    for (const Parameter& parameter : allParameters()) {
        if (parameter.kind != Kind::Unused || format.unusedParameters)
            parameters_.push_back(parameter);
    }
    values_.reset(new std::atomic<float>[parameters_.size()]);
    for (size_t i = 0; i < parameters_.size(); ++i)
        values_[i] = static_cast<float>(parameters_[i].fallback);
}

// --- Plugin

bool ClapPlugin::init() noexcept
{
    Core::Options options;
    options.channels = 2 * numOutputs_;
    options.log = _host.canUseHostLog();
    try {
        core_ = std::make_unique<Core>(static_cast<Host&>(*this), options);
        worker_ = std::make_unique<Worker>([this](const void* data, uint32_t size) {
            core_->work(data, size);
            if (core_->hasChanged())
                _host.requestCallback();
        });
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

bool ClapPlugin::activate(double sampleRate, uint32_t, uint32_t maxFrames) noexcept
{
    core_->setSampleRate(sampleRate);
    core_->setMaxBlockSize(maxFrames);
    discardedOutputs_.resize(static_cast<size_t>(2 * numOutputs_) * core_->maxBlockSize());
    core_->activate();
    return true;
}

void ClapPlugin::deactivate() noexcept
{
    core_->deactivate();
}

void ClapPlugin::reset() noexcept
{
    core_->reset();
    voices_ = 0;
    for (std::atomic<float>& level : levels_)
        level = 0.0f;
}

// The buffer of a channel of the core, or null if the host gave none
static float* outputBuffer(const clap_process& process, int channel)
{
    const auto port = static_cast<uint32_t>(channel / 2);
    const auto side = static_cast<uint32_t>(channel % 2);
    if (port >= process.audio_outputs_count)
        return nullptr;
    const clap_audio_buffer& buffer = process.audio_outputs[port];
    return buffer.data32 && side < buffer.channel_count ? buffer.data32[side] : nullptr;
}

clap_process_status ClapPlugin::process(const clap_process* process) noexcept
{
    beginCycle(offline_);
    handleUiEvents(process->out_events);
    if (process->transport)
        handleTransport(0, process->transport);

    const uint32_t frames = process->frames_count;
    const uint32_t numEvents = process->in_events->size(process->in_events);
    uint32_t event = 0;

    uint32_t start = 0;
    do { // once at least, for the events
        const uint32_t blockSize = std::min(frames - start, core_->maxBlockSize());
        for (; event < numEvents; ++event) {
            const clap_event_header* header = process->in_events->get(process->in_events, event);
            if (header->time >= start + blockSize && start + blockSize < frames)
                break;
            // Events which are out of the buffer are kept in it
            const uint32_t time = std::clamp(header->time, start, start + std::max(blockSize, 1u) - 1);
            handleEvent(static_cast<int>(time - start), header);
        }

        float* outputs[kMaxChannels];
        for (int c = 0; c < 2 * numOutputs_; ++c) {
            float* data = outputBuffer(*process, c);
            outputs[c] = data ? data + start : &discardedOutputs_[static_cast<size_t>(c) * core_->maxBlockSize()];
        }
        core_->render(outputs, blockSize);
        start += blockSize;
    } while (start < frames);
    for (uint32_t port = 0; port < process->audio_outputs_count; ++port)
        process->audio_outputs[port].constant_mask = 0;

    core_->endCycle(frames);
    voices_.store(core_->activeVoices(), std::memory_order_relaxed);
    if (core_->uiActive()) {
        float levels[kMaxChannels];
        core_->levels(levels);
        for (int c = 0; c < 2 * numOutputs_; ++c)
            levels_[c].store(levels[c], std::memory_order_relaxed);
    }
    return CLAP_PROCESS_CONTINUE;
}

void ClapPlugin::beginCycle(bool offline)
{
    // Offline, the files must be there before going on
    if (offline)
        worker_->wait();
    core_->setUiActive(uiActive_.load(std::memory_order_relaxed));
    core_->setControl(Control::Freewheeling, offline ? 1.0f : 0.0f);
    core_->beginCycle(offline);
}

void ClapPlugin::handleEvent(int delay, const clap_event_header* event)
{
    if (event->space_id != CLAP_CORE_EVENT_SPACE_ID)
        return;

    switch (event->type) {
    case CLAP_EVENT_NOTE_ON: {
        const auto* note = reinterpret_cast<const clap_event_note*>(event);
        core_->noteOn(delay, note->key, static_cast<float>(note->velocity));
        break;
    }
    case CLAP_EVENT_NOTE_OFF:
    case CLAP_EVENT_NOTE_CHOKE: {
        // A negative key is all of them
        const auto* note = reinterpret_cast<const clap_event_note*>(event);
        const uint8_t all[] = { 0xb0, static_cast<uint8_t>(event->type == CLAP_EVENT_NOTE_OFF ? 123 : 120), 0 };
        if (note->key < 0)
            core_->midi(delay, all, sizeof(all));
        else
            core_->noteOff(delay, note->key, static_cast<float>(note->velocity));
        break;
    }
    case CLAP_EVENT_NOTE_EXPRESSION: {
        const auto* expression = reinterpret_cast<const clap_event_note_expression*>(event);
        if (expression->expression_id == CLAP_NOTE_EXPRESSION_PRESSURE)
            core_->polyAftertouch(delay, expression->key, static_cast<float>(expression->value));
        break;
    }
    case CLAP_EVENT_MIDI: {
        const uint8_t* data = reinterpret_cast<const clap_event_midi*>(event)->data;
        if ((data[0] & 0xf0) == 0xb0 && data[1] < 128)
            setByParameter_[data[1]].store(false, std::memory_order_relaxed);
        core_->midi(delay, data, 3);
        break;
    }
    case CLAP_EVENT_PARAM_VALUE: {
        const auto* change = reinterpret_cast<const clap_event_param_value*>(event);
        // Those for a single note don't apply
        const bool global = change->note_id < 0 && change->key < 0;
        const Parameter* parameter = global ? findParameter(parameters_, change->param_id) : nullptr;
        if (parameter && std::isfinite(change->value))
            setParameter(delay, *parameter, plainValue(*parameter, change->value));
        break;
    }
    case CLAP_EVENT_TRANSPORT:
        handleTransport(delay, reinterpret_cast<const clap_event_transport*>(event));
        break;
    }
}

void ClapPlugin::handleTransport(int delay, const clap_event_transport* event)
{
    Transport transport = core_->transport(); // for the signature, if it is not given
    transport.valid = Transport::kPlaying;
    transport.playing = (event->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
    if ((event->flags & CLAP_TRANSPORT_HAS_TEMPO) && std::isfinite(event->tempo) && event->tempo > 0.0) {
        transport.valid |= Transport::kTempo;
        transport.tempo = static_cast<float>(event->tempo);
    }
    const bool hasSignature = (event->flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE) && event->tsig_num > 0 && event->tsig_denom > 0;
    if (hasSignature) {
        transport.valid |= Transport::kBeatsPerBar | Transport::kBeatUnit;
        transport.beatsPerBar = event->tsig_num;
        transport.beatUnit = event->tsig_denom;
    }
    if (event->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) {
        // The host counts quarter notes
        const double beatsPerQuarter = 0.25 * transport.beatUnit;
        const double beats = static_cast<double>(event->song_pos_beats) / CLAP_BEATTIME_FACTOR * beatsPerQuarter;
        double barStart = static_cast<double>(event->bar_start) / CLAP_BEATTIME_FACTOR * beatsPerQuarter;
        // Not all the hosts tell where the bar starts, and each value is rounded
        constexpr double tolerance = 1e-6;
        const bool barGiven = beats >= barStart - tolerance && beats < barStart + transport.beatsPerBar + tolerance;
        if (!barGiven)
            barStart = std::floor(beats / transport.beatsPerBar) * transport.beatsPerBar;
        transport.valid |= Transport::kBar | Transport::kBarBeat;
        // The bars before can have another signature: only the host knows their number
        transport.bar = barGiven && event->bar_number != 0
            ? event->bar_number
            : static_cast<int>(std::floor((barStart + tolerance) / transport.beatsPerBar));
        transport.barBeat = std::max(0.0, beats - barStart);
    }
    core_->transport(delay, transport);
}

bool ClapPlugin::renderSetMode(clap_plugin_render_mode mode) noexcept
{
    offline_ = (mode == CLAP_RENDER_OFFLINE);
    return true;
}

bool ClapPlugin::scheduleWork(const void* data, uint32_t size)
{
    return worker_->send(data, size);
}

void ClapPlugin::log(LogLevel level, const char* text)
{
    clap_log_severity severity = CLAP_LOG_ERROR;
    if (level == LogLevel::Debug)
        severity = CLAP_LOG_DEBUG;
    else if (level == LogLevel::Info)
        severity = CLAP_LOG_INFO;
    else if (level == LogLevel::Warning)
        severity = CLAP_LOG_WARNING;
    _host.log(severity, text);
}

// --- Ports

uint32_t ClapPlugin::audioPortsCount(bool isInput) const noexcept
{
    return isInput ? 0 : static_cast<uint32_t>(numOutputs_);
}

bool ClapPlugin::audioPortsInfo(uint32_t index, bool isInput, clap_audio_port_info* info) const noexcept
{
    if (index >= audioPortsCount(isInput))
        return false;
    *info = {};
    info->id = index;
    copyText(info->name, numOutputs_ == 1 ? "Output" : "Output " + std::to_string(index + 1));
    info->flags = index == 0 ? CLAP_AUDIO_PORT_IS_MAIN : 0;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}

bool ClapPlugin::notePortsInfo(uint32_t index, bool isInput, clap_note_port_info* info) const noexcept
{
    if (index >= notePortsCount(isInput))
        return false;
    *info = {};
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    copyText(info->name, "Notes");
    return true;
}

// The host asks for the count first: the names are read then, so that they are
// not replaced while it asks for each of them.
uint32_t ClapPlugin::noteNameCount() noexcept
{
    noteNames_.clear();
    const auto instrument = core_->description();
    for (unsigned key = 0; key < 128; ++key) {
        const bool keyswitch = instrument->keyswitchUsed.test(key);
        if (!keyswitch && format_.keyswitchNamesOnly)
            continue;
        const std::string& name = (keyswitch ? instrument->keyswitchLabel : instrument->keyLabel)[key];
        if (!name.empty())
            noteNames_.push_back({ static_cast<int>(key), name });
    }
    return static_cast<uint32_t>(noteNames_.size());
}

bool ClapPlugin::noteNameGet(uint32_t index, clap_note_name* noteName) noexcept
{
    if (index >= noteNames_.size())
        return false;
    *noteName = {};
    copyText(noteName->name, noteNames_[index].name);
    noteName->port = -1;
    noteName->key = static_cast<int16_t>(noteNames_[index].key);
    noteName->channel = -1;
    return true;
}

// --- Parameters

uint32_t ClapPlugin::paramsCount() const noexcept
{
    return static_cast<uint32_t>(parameters_.size());
}

int32_t ClapPlugin::getParamIndexForParamId(clap_id id) const noexcept
{
    const Parameter* parameter = findParameter(parameters_, id);
    return parameter ? static_cast<int32_t>(indexOf(*parameter)) : -1;
}

std::string ClapPlugin::nameOf(const Parameter& parameter) const
{
    if (parameter.kind != Kind::Controller)
        return parameter.name;
    const std::string number = std::to_string(parameter.target);
    const std::string label = core_->description()->ccLabel[static_cast<size_t>(parameter.target)];
    return label.empty() ? "Controller " + number : label + " (CC " + number + ")";
}

bool ClapPlugin::isHidden(const Parameter& parameter) const
{
    if (parameter.kind != Kind::Controller)
        return parameter.kind == Kind::Unused;
    // Some hosts may drop the automation of a parameter once it is hidden
    if (setByHost_[parameter.target].load(std::memory_order_relaxed))
        return false;
    // Nothing is known about the controllers of an instrument which is missing
    const Core::FileStatus file = core_->file(FileKind::Sfz);
    if (file.failed || (file.path.empty() && !format_.hideControllersAtFirst))
        return false;
    const auto instrument = core_->description();
    const auto cc = static_cast<size_t>(parameter.target);
    return !instrument->ccUsed.test(cc) && !(cc < 128 && instrument->sustainOrSostenuto.test(cc));
}

double ClapPlugin::plainValue(const Parameter& parameter, double value) const
{
    if (format_.normalizedParameters)
        value = parameter.min + value * (parameter.max - parameter.min);
    value = std::clamp(value, parameter.min, parameter.max);
    return (parameter.flags & CLAP_PARAM_IS_STEPPED) ? std::round(value) : value;
}

double ClapPlugin::hostValue(const Parameter& parameter, double value) const
{
    return format_.normalizedParameters ? (value - parameter.min) / (parameter.max - parameter.min) : value;
}

bool ClapPlugin::paramsInfo(uint32_t index, clap_param_info* info) const noexcept
{
    if (index >= parameters_.size())
        return false;
    const Parameter& parameter = parameters_[index];
    *info = {};
    info->id = parameter.id;
    info->flags = parameter.flags;
    if (isHidden(parameter))
        info->flags |= CLAP_PARAM_IS_HIDDEN;
    // Once normalized, only switches still have a step of 1
    if (format_.normalizedParameters && parameter.max - parameter.min != 1.0)
        info->flags &= ~static_cast<uint32_t>(CLAP_PARAM_IS_STEPPED);
    copyText(info->name, nameOf(parameter));
    if (parameter.kind == Kind::Controller)
        copyText(info->module, "Controllers");
    info->min_value = hostValue(parameter, parameter.min);
    info->max_value = hostValue(parameter, parameter.max);
    double fallback = parameter.fallback;
    if (parameter.kind == Kind::Controller) {
        const auto instrument = core_->description();
        const auto cc = static_cast<size_t>(parameter.target);
        const float value = instrument->ccUsed.test(cc) ? instrument->ccDefault[cc] : Core::unusedDefault(parameter.target);
        fallback = std::clamp<double>(value, parameter.min, parameter.max);
    }
    info->default_value = hostValue(parameter, fallback);
    return true;
}

bool ClapPlugin::paramsValue(clap_id id, double* value) noexcept
{
    const Parameter* parameter = findParameter(parameters_, id);
    if (!parameter)
        return false;
    const double plain = parameter->kind == Kind::Controller ? core_->controllerValue(parameter->target)
                                                             : values_[indexOf(*parameter)].load(std::memory_order_relaxed);
    *value = hostValue(*parameter, std::clamp(plain, parameter->min, parameter->max));
    return true;
}

bool ClapPlugin::paramsValueToText(clap_id id, double value, char* text, uint32_t size) noexcept
{
    const Parameter* parameter = findParameter(parameters_, id);
    if (!parameter)
        return false;
    const double plain = plainValue(*parameter, value);
    if ((parameter->flags & CLAP_PARAM_IS_STEPPED) && parameter->max - parameter->min == 1.0)
        std::snprintf(text, size, "%s", plain != 0.0 ? "On" : "Off");
    else
        std::snprintf(text, size, "%.*f%s%s", parameter->decimals, plain, parameter->unit[0] ? " " : "", parameter->unit);
    return true;
}

bool ClapPlugin::paramsTextToValue(clap_id id, const char* text, double* value) noexcept
{
    const Parameter* parameter = findParameter(parameters_, id);
    if (!parameter)
        return false;
    double plain;
    if (!std::strcmp(text, "On") || !std::strcmp(text, "Off")) {
        plain = !std::strcmp(text, "On");
    } else {
        char* end = nullptr;
        plain = std::strtod(text, &end);
        if (end == text || !std::isfinite(plain))
            return false;
    }
    *value = hostValue(*parameter, std::clamp(plain, parameter->min, parameter->max));
    return true;
}

void ClapPlugin::setParameter(int delay, const Parameter& parameter, double value)
{
    if (parameter.kind == Kind::Controller) {
        core_->controller(delay, parameter.target, static_cast<float>(value));
        setByHost_[parameter.target].store(true, std::memory_order_relaxed);
        if (parameter.target < 128)
            setByParameter_[parameter.target].store(true, std::memory_order_relaxed);
        return;
    }

    values_[indexOf(parameter)].store(static_cast<float>(value), std::memory_order_relaxed);
    switch (parameter.kind) {
    case Kind::Control:
        core_->setControl(static_cast<Control>(parameter.target), static_cast<float>(value));
        break;
    case Kind::Bypass:
        core_->setControl(Control::Enabled, value != 0.0 ? 0.0f : 1.0f);
        break;
    case Kind::Aftertouch:
        core_->channelAftertouch(delay, static_cast<float>(value));
        break;
    case Kind::PitchBend:
        core_->pitchBend(delay, static_cast<float>(value));
        break;
    case Kind::Controller:
    case Kind::Unused:
        break;
    }
}

// As for the note names, the pages are made when the host asks for the count.
// First those of the instrument, in the order of the UI, then the general one.
uint32_t ClapPlugin::remoteControlsPageCount() noexcept
{
    constexpr size_t size = CLAP_REMOTE_CONTROLS_COUNT;
    const auto instrument = core_->description();
    const auto controllerId = [&](int cc) {
        const bool used = instrument->ccUsed.test(static_cast<size_t>(cc));
        return used ? kFirstControllerId + static_cast<clap_id>(cc) : CLAP_INVALID_ID;
    };

    std::vector<clap_id> ids;
    for (int cc = 0; cc < kNumCCs; ++cc) {
        if (isInstrumentControl(*instrument, cc))
            ids.push_back(controllerId(cc));
    }

    remotePages_.clear();
    const auto addPage = [this](clap_id id, const char* section, const std::string& name, bool forPreset) -> clap_remote_controls_page& {
        clap_remote_controls_page page {};
        copyText(page.section_name, section);
        copyText(page.page_name, name);
        page.page_id = id;
        page.is_for_preset = forPreset;
        std::fill(std::begin(page.param_ids), std::end(page.param_ids), CLAP_INVALID_ID);
        remotePages_.push_back(page);
        return remotePages_.back();
    };
    for (size_t first = 0; first < ids.size(); first += size) {
        const size_t number = first / size + 1;
        const std::string name = ids.size() <= size ? "Instrument" : "Instrument " + std::to_string(number);
        auto& page = addPage(static_cast<clap_id>(number), "Instrument", name, true);
        std::copy(ids.begin() + first, ids.begin() + std::min(first + size, ids.size()), page.param_ids);
    }

    const auto controlId = [this](Control control) {
        const Parameter* parameter = parameterOf(static_cast<ParamId>(control));
        return parameter ? parameter->id : CLAP_INVALID_ID;
    };
    const clap_id general[size] = {
        controllerId(7),
        controllerId(10),
        controlId(Control::Volume),
        controlId(Control::Polyphony),
        controlId(Control::SustainCancelsRelease),
        controlId(Control::TuningFrequency),
        controlId(Control::ScalaRootKey),
        controlId(Control::StretchedTuning),
    };
    std::copy(std::begin(general), std::end(general), addPage(0, "sfizz", "General", false).param_ids);
    return static_cast<uint32_t>(remotePages_.size());
}

bool ClapPlugin::remoteControlsPageGet(uint32_t index, clap_remote_controls_page* page) noexcept
{
    if (index >= remotePages_.size())
        return false;
    *page = remotePages_[index];
    return true;
}

// Called by the audio thread if the plugin is active, otherwise by the main one
void ClapPlugin::paramsFlush(const clap_input_events* in, const clap_output_events* out) noexcept
{
    beginCycle(offline_ || !isActive());
    handleUiEvents(out);
    const uint32_t numEvents = in->size(in);
    for (uint32_t i = 0; i < numEvents; ++i)
        handleEvent(0, in->get(in, i));
    core_->endCycle(0);
}

// --- Session

void ClapPlugin::instrumentChanged()
{
    if (_host.canUseParams())
        _host.paramsRescan(CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_INFO);
    if (_host.canUseNoteName())
        _host.noteNameChanged();
    if (_host.canUseRemoteControls())
        _host.remoteControlsChanged();
}

// After the work of the worker
void ClapPlugin::onMainThread() noexcept
{
    if (core_->takeDescriptionChanged())
        instrumentChanged();
    if (core_->takeStateChanged() && _host.canUseState())
        _host.stateMarkDirty();
}

void ClapPlugin::storeValues(Session& session) const
{
    for (const Parameter& parameter : parameters_) {
        const float value = values_[indexOf(parameter)];
        if (parameter.kind == Kind::Control)
            session.control(static_cast<Control>(parameter.target)) = value;
        else if (parameter.kind == Kind::Bypass)
            session.control(Control::Enabled) = value != 0.0f ? 0.0f : 1.0f;
        else if (parameter.kind == Kind::Aftertouch)
            session.aftertouch = value;
        else if (parameter.kind == Kind::PitchBend)
            session.pitchBend = value;
        else if (parameter.kind == Kind::Unused)
            session.oversampling = static_cast<int>(value);
    }
}

bool ClapPlugin::stateSave(const clap_ostream* stream) noexcept
{
    Session session;
    session.state = core_->state(true);
    // The core leaves out the pedals, which should not be pressed when a session
    // opens. Except if this is what the host asked for.
    const auto instrument = core_->description();
    for (unsigned cc = 0; cc < 128; ++cc) {
        const float value = core_->controllerValue(static_cast<int>(cc));
        if (instrument->sustainOrSostenuto.test(cc) && setByParameter_[cc] && value != 0.0f)
            session.state.controllers.emplace_back(static_cast<int>(cc), value);
    }
    storeValues(session);

    const std::string data = session.serialize();
    for (size_t done = 0; done < data.size();) {
        const int64_t written = stream->write(stream, data.data() + done, data.size() - done);
        if (written <= 0)
            return false;
        done += static_cast<size_t>(written);
    }
    return true;
}

double ClapPlugin::sessionValue(const Parameter& parameter, const Session& session) const
{
    switch (parameter.kind) {
    case Kind::Control:
        return session.control(static_cast<Control>(parameter.target));
    case Kind::Bypass:
        return session.control(Control::Enabled) != 0.0f ? 0.0 : 1.0;
    case Kind::Aftertouch:
        return session.aftertouch;
    case Kind::PitchBend:
        return session.pitchBend;
    case Kind::Unused:
        return session.oversampling;
    case Kind::Controller:
        break;
    }
    return parameter.fallback;
}

bool ClapPlugin::stateLoad(const clap_istream* stream) noexcept
{
    std::string data;
    char buffer[4096];
    int64_t read;
    while ((read = stream->read(stream, buffer, sizeof(buffer))) > 0)
        data.append(buffer, static_cast<size_t>(read));
    Session session;
    if (read < 0 || !session.deserialize(data))
        return false;

    for (const Parameter& parameter : parameters_) {
        const double value = sessionValue(parameter, session);
        values_[indexOf(parameter)] = static_cast<float>(
            std::isfinite(value) ? std::clamp(value, parameter.min, parameter.max) : parameter.fallback);
    }
    for (auto& setByParameter : setByParameter_)
        setByParameter = false;
    for (auto& setByHost : setByHost_)
        setByHost = false;
    for (const auto& [cc, value] : session.state.controllers) {
        if (cc >= 0 && cc < kNumCCs)
            setByHost_[cc] = true;
        if (cc >= 0 && cc < 128)
            setByParameter_[cc] = true;
    }
    // Those with a parameter are limited to its range
    storeValues(session);

    locateFiles(session.state);
    worker_->wait(); // for what was asked before
    core_->setState(session.state, &session);

    core_->takeDescriptionChanged();
    instrumentChanged();
    return true;
}

bool ClapPlugin::presetLoadFromLocation(uint32_t kind, const char* location, const char* loadKey) noexcept
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_FILE || !location)
        return false;

    core_->setFile(FileKind::Sfz, location);
    core_->takeDescriptionChanged();
    instrumentChanged();
    if (core_->takeStateChanged() && _host.canUseState())
        _host.stateMarkDirty();

    if (core_->file(FileKind::Sfz).failed) {
        if (_host.canUsePresetLoad())
            _host.presetLoadOnError(kind, location, loadKey, 0, "Cannot load this instrument");
        return false;
    }
    if (_host.canUsePresetLoad())
        _host.presetLoadLoaded(kind, location, loadKey);
    return true;
}

// --- Window

namespace {
#if defined(_WIN32)
    constexpr const char* kWindowApi = CLAP_WINDOW_API_WIN32;
#elif defined(__APPLE__)
    constexpr const char* kWindowApi = CLAP_WINDOW_API_COCOA;
#else
    constexpr const char* kWindowApi = CLAP_WINDOW_API_X11;
#endif
} // namespace

bool ClapPlugin::guiIsApiSupported(const char* api, bool isFloating) noexcept
{
    return !isFloating && !std::strcmp(api, kWindowApi) && Editor::supported();
}

bool ClapPlugin::guiGetPreferredApi(const char** api, bool* isFloating) noexcept
{
    *api = kWindowApi;
    *isFloating = false;
    return Editor::supported();
}

bool ClapPlugin::guiCreate(const char* api, bool isFloating) noexcept
{
    if (!guiIsApiSupported(api, isFloating))
        return false;
    editor_ = std::make_unique<Editor>(static_cast<EditorHost&>(*this), editorState_);
    editor_->onResizeRequest = [this] {
        return !_host.canUseGui() || _host.guiRequestResize(editor_->width(), editor_->height());
    };
    uiActive_ = true;
    return true;
}

void ClapPlugin::guiDestroy() noexcept
{
    uiActive_ = false;
#ifdef __linux__
    if (editorFd_ >= 0)
        _host.posixFdSupportUnregister(editorFd_);
    if (editorTimer_ != CLAP_INVALID_ID)
        _host.timerSupportUnregister(editorTimer_);
    editorFd_ = -1;
    editorTimer_ = CLAP_INVALID_ID;
#endif
    editor_.reset();
}

bool ClapPlugin::guiSetParent(const clap_window* window) noexcept
{
    if (!editor_ || !editor_->attach(window->ptr))
        return false;
#ifdef __linux__
    const int fd = editor_->fileDescriptor();
    if (fd >= 0 && _host.canUsePosixFdSupport() && _host.posixFdSupportRegister(fd, CLAP_POSIX_FD_READ | CLAP_POSIX_FD_ERROR))
        editorFd_ = fd;
    else if (!_host.canUseTimerSupport() || !_host.timerSupportRegister(16, &editorTimer_))
        return false;
#endif
    return true;
}

bool ClapPlugin::guiGetResizeHints(clap_gui_resize_hints_t* hints) noexcept
{
    *hints = {};
    hints->can_resize_horizontally = true;
    hints->can_resize_vertically = true;
    return true;
}

bool ClapPlugin::guiAdjustSize(uint32_t* width, uint32_t* height) noexcept
{
    if (editor_)
        editor_->adjustSize(*width, *height);
    return editor_ != nullptr;
}

bool ClapPlugin::guiSetSize(uint32_t width, uint32_t height) noexcept
{
    if (editor_)
        editor_->setSize(width, height);
    return editor_ != nullptr;
}

bool ClapPlugin::guiGetSize(uint32_t* width, uint32_t* height) noexcept
{
    if (!editor_)
        return false;
    *width = editor_->width();
    *height = editor_->height();
    return true;
}

#ifdef __linux__
void ClapPlugin::onPosixFd(int, clap_posix_fd_flags_t) noexcept
{
    if (editor_)
        editor_->processEvents();
}

void ClapPlugin::onTimer(clap_id) noexcept
{
    if (editor_)
        editor_->processEvents();
}
#endif

// --- Host of the UI

const Parameter* ClapPlugin::parameterOf(ParamId param) const
{
    if (isController(param))
        return findParameter(parameters_, kFirstControllerId + static_cast<clap_id>(controllerOf(param)));
    const auto it = std::find_if(parameters_.begin(), parameters_.end(),
        [param](const Parameter& parameter) { return parameter.kind == Kind::Control && parameter.target == param; });
    return it != parameters_.end() ? &*it : nullptr;
}

bool ClapPlugin::hasControl(Control control) const
{
    const bool offline = control == Control::FreewheelingSampleQuality || control == Control::FreewheelingOscillatorQuality;
    return format_.offlineRendering || !offline;
}

float ClapPlugin::value(ParamId param)
{
    if (isController(param))
        return core_->controllerValue(controllerOf(param));
    const Parameter* parameter = parameterOf(param);
    return parameter ? values_[indexOf(*parameter)].load(std::memory_order_relaxed) : 0.0f;
}

void ClapPlugin::beginEdit(ParamId param)
{
    sendUiEvent({ UiEvent::Begin, parameterOf(param), 0, 0.0f });
}

void ClapPlugin::setValue(ParamId param, float value)
{
    const Parameter* parameter = parameterOf(param);
    if (parameter)
        value = std::clamp(value, static_cast<float>(parameter->min), static_cast<float>(parameter->max));
    if (parameter && parameter->kind != Kind::Controller)
        values_[indexOf(*parameter)].store(value, std::memory_order_relaxed);
    sendUiEvent({ UiEvent::Value, parameter, 0, value });
}

void ClapPlugin::endEdit(ParamId param)
{
    sendUiEvent({ UiEvent::End, parameterOf(param), 0, 0.0f });
}

void ClapPlugin::note(int key, float velocity)
{
    sendUiEvent({ UiEvent::Note, nullptr, key, velocity });
}

std::string ClapPlugin::file(FileKind kind)
{
    WantedFile& wanted = wantedFiles_[enumIndex(kind)];
    wanted.active = wanted.active && wanted.loadSerial == core_->loadSerial();
    return wanted.active ? wanted.path : core_->file(kind).path;
}

void ClapPlugin::setFile(FileKind kind, const std::string& path)
{
    wantedFiles_[enumIndex(kind)] = { path, true, core_->loadSerial() };
    {
        std::lock_guard<std::mutex> lock(uiMutex_);
        uiFiles_[enumIndex(kind)] = path;
        uiFileSet_[enumIndex(kind)] = true;
    }
    requestUiFlush();
}

bool ClapPlugin::fileFailed(FileKind kind)
{
    file(kind); // forgets the wanted file once it is loaded
    return !wantedFiles_[enumIndex(kind)].active && ((core_->failedFiles() >> enumIndex(kind)) & 1);
}

void ClapPlugin::levels(float* levels)
{
    for (int c = 0; c < 2 * numOutputs_; ++c)
        levels[c] = levels_[c].load(std::memory_order_relaxed);
}

void ClapPlugin::sendUiEvent(const UiEvent& event)
{
    {
        std::lock_guard<std::mutex> lock(uiMutex_);
        uiEvents_.push_back(event);
    }
    requestUiFlush();
}

void ClapPlugin::requestUiFlush()
{
    if (_host.canUseParams())
        _host.paramsRequestFlush();
    else
        _host.requestProcess();
}

// In the same threads as `paramsFlush`
void ClapPlugin::handleUiEvents(const clap_output_events* out)
{
    if (!takeUiEvents())
        return;
    for (const UiEvent& event : uiEventsTaken_) {
        if (event.type == UiEvent::Note) {
            if (event.value > 0.0f)
                core_->noteOn(0, event.key, event.value);
            else
                core_->noteOff(0, event.key, 0.0f);
        } else if (event.parameter) {
            if (event.type == UiEvent::Value)
                setParameter(0, *event.parameter, event.value);
            tellHost(event, out);
        }
    }
    uiEventsTaken_.clear();
}

// Moves the events to `uiEventsTaken_`, and requests the files
bool ClapPlugin::takeUiEvents()
{
    std::unique_lock<std::mutex> lock(uiMutex_, std::try_to_lock);
    if (!lock)
        return false;
    uiEventsTaken_.swap(uiEvents_);
    for (FileKind kind : kAllFiles) {
        const auto index = enumIndex(kind);
        if (uiFileSet_[index])
            core_->requestFile(kind, uiFiles_[index].c_str(), uiFiles_[index].size());
        uiFileSet_[index] = false;
    }
    return true;
}

// So that the host records what the user does to a parameter
void ClapPlugin::tellHost(const UiEvent& event, const clap_output_events* out) const
{
    if (event.type == UiEvent::Value) {
        clap_event_param_value change {};
        change.header = { sizeof(change), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        change.param_id = event.parameter->id;
        change.note_id = change.port_index = change.channel = change.key = -1;
        change.value = hostValue(*event.parameter, event.value);
        out->try_push(out, &change.header);
        return;
    }
    clap_event_param_gesture gesture {};
    const auto type = static_cast<uint16_t>(event.type == UiEvent::Begin ? CLAP_EVENT_PARAM_GESTURE_BEGIN : CLAP_EVENT_PARAM_GESTURE_END);
    gesture.header = { sizeof(gesture), 0, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
    gesture.param_id = event.parameter->id;
    out->try_push(out, &gesture.header);
}

} // namespace sfizz2
