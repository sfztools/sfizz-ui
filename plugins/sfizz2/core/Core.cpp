// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Core.h"
#include "sfizz/Buffer.h"
#include "sfizz/import/sfizz_import.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace sfizz2 {

namespace {

    constexpr uint32_t kDefaultBlockSize = 1024;
    constexpr size_t kMaxDeferredEvents = 1024;
    constexpr float kFilesCheckPeriod = 1.0f; // seconds between checks for modified files
    constexpr float kBypassRampTime = 0.005f; // seconds to fade in or out

    // Instrument and tuning used when no file is set
    constexpr const char* kDefaultSfz = "<region> sample=*sine ampeg_attack=0.02 ampeg_release=0.1";
    constexpr const char* kDefaultScala = "Equal temperament\n12\n"
                                          "100.0\n200.0\n300.0\n400.0\n500.0\n600.0\n"
                                          "700.0\n800.0\n900.0\n1000.0\n1100.0\n1200.0\n";

    // In the order of `Control`
    constexpr ControlSpec kControlSpecs[kNumControls] = {
        { 0.0f, -80.0f, 6.0f, false }, // volume
        { 64.0f, 1.0f, 256.0f, true }, // polyphony
        { 0.0f, 0.0f, 1.0f, true }, // sustain cancels release
        { 8192.0f, 1024.0f, 65536.0f, true }, // preload size
        { 2.0f, 0.0f, 10.0f, true }, // sample quality
        { 1.0f, 0.0f, 3.0f, true }, // oscillator quality
        { 10.0f, 0.0f, 10.0f, true }, // freewheeling sample quality
        { 3.0f, 0.0f, 3.0f, true }, // freewheeling oscillator quality
        { 440.0f, 300.0f, 500.0f, false }, // tuning frequency
        { 60.0f, 0.0f, 127.0f, true }, // Scala root key
        { 0.0f, 0.0f, 1.0f, false }, // stretched tuning
        { 0.0f, 0.0f, 1.0f, true }, // freewheeling
        { 0.0f, 0.0f, 1.0f, true }, // legacy levels
        { 1.0f, 0.0f, 1.0f, true }, // enabled
    };

    // The synth reallocates, or the instrument is reloaded, when these change.
    bool isWorkerControl(Control control)
    {
        switch (control) {
        case Control::Polyphony:
        case Control::PreloadSize:
        case Control::TuningFrequency:
        case Control::ScalaRootKey:
        case Control::LegacyLevels:
            return true;
        default:
            return false;
        }
    }

    float validValue(Control control, float value)
    {
        const ControlSpec& spec = controlSpec(control);
        value = std::isfinite(value) ? std::clamp(value, spec.min, spec.max) : spec.fallback;
        return spec.integer ? std::round(value) : value;
    }

    // A note on without velocity is a note off.
    bool isNoteOn(const uint8_t* data, uint32_t size)
    {
        return size >= 3 && (data[0] & 0xf0) == 0x90 && data[2] > 0;
    }

    // The synths share a file loading thread pool, whose creation is not fully
    // protected against the concurrent creation of synths.
    std::mutex synthLifecycleMutex;

} // namespace

const char* fileKindName(FileKind kind)
{
    static constexpr const char* names[kNumFiles] = { "SFZ file", "Scala file", "KBM file" };
    return names[enumIndex(kind)];
}

Settings::Settings()
{
    for (uint32_t i = 0; i < kNumControls; ++i)
        controls[i] = kControlSpecs[i].fallback;
}

const ControlSpec& controlSpec(Control control)
{
    return kControlSpecs[enumIndex(control)];
}

struct Core::WorkHeader {
    enum Type : uint32_t { LoadFile, // followed by the path
        ApplyControl,
        CheckFiles,
        NumTypes } type;
    uint32_t target; // the file or the control
};

// Only the used part of the path is sent: some hosts have small ring buffers,
// such as 4096 bytes in jalv.
struct Core::FileRequest {
    WorkHeader header;
    char path[kMaxPathSize];

    uint32_t size() const { return static_cast<uint32_t>(sizeof(header) + std::strlen(path) + 1); }
};

Core::Core(Host& host, const Options& options)
    : host_(host)
    , options_(options)
    , channels_(std::min(options.channels, kMaxChannels))
    , sampleRate_(static_cast<float>(options.sampleRate))
    , maxBlockSize_(kDefaultBlockSize)
    , pendingLoads_(new FileRequest[kNumFiles])
{
    static_assert(offsetof(FileRequest, path) == sizeof(WorkHeader), "Unexpected padding");
    static_assert(WorkHeader::NumTypes <= kFirstHostWork, "Work types which overlap those of the hosts");

    deferredEvents_.reserve(kMaxDeferredEvents);
    for (int cc = 0; cc < kNumCCs; ++cc) {
        ccValues_[cc] = unusedDefault(cc);
        ccDefaults_[cc] = unusedDefault(cc);
    }
    for (size_t i = 0; i < std::size(ccUsed_); ++i) {
        ccUsed_[i] = 0;
        ccChanged_[i] = 0;
    }

    {
        std::lock_guard<std::mutex> lock(synthLifecycleMutex);
        synth_ = sfizz_create_synth();
    }
    client_ = sfizz_create_client(this);
    sfizz_set_receive_callback(client_, &Core::receive);
    sfizz_subscribe(synth_, SFIZZ_PATH_EVENT_KEYSWITCH, client_);
    if (options.log)
        sfizz_set_log_buffering_enabled(synth_, true);

    sfizz_set_sample_rate(synth_, sampleRate_);
    setMaxBlockSize(options.maxBlockSize);
    rms_.setNumOutputs(channels_);
    rms_.init(sampleRate_);

    for (uint32_t i = 0; i < kNumControls; ++i) {
        const Control control = static_cast<Control>(i);
        float value = kControlSpecs[i].fallback;
        if (control == Control::LegacyLevels)
            value = options.legacyLevels ? 1.0f : 0.0f;
        wanted_[i] = value;
        applied_[i] = value;
        setSynthControl(control, value);
    }
    tuningFrequency_ = wanted_[enumIndex(Control::TuningFrequency)];
    scalaRootKey_ = wanted_[enumIndex(Control::ScalaRootKey)];

    for (FileKind kind : kAllFiles)
        loadFile(kind, "");
    transportLocked(0, Transport::kAll);
}

Core::~Core()
{
    pumpSynthLog();
    std::lock_guard<std::mutex> lock(synthLifecycleMutex);
    sfizz_free(synth_);
    sfizz_delete_client(client_);
}

void Core::activate()
{
    std::lock_guard<SpinMutex> lock(synthMutex_);
    sfizz_all_sound_off(synth_);
    rms_.clear();
    clearPeaks();
    noteNamesChanged_ = true;
    bypassGain_ = control(Control::Enabled);
    bypassSoundOff_ = false;
    activeVoices_ = 0;
    // The keys can be released without this plugin knowing. The events deferred
    // are kept: they can hold the last value of a controller.
    keysDown_[0] = keysDown_[1] = 0;
}

void Core::deactivate()
{
    std::lock_guard<SpinMutex> lock(synthMutex_);
    sfizz_all_sound_off(synth_);
}

// --- Audio thread

void Core::reset()
{
    keysDown_[0] = keysDown_[1] = 0;
    rms_.clear();
    clearPeaks();
    activeVoices_ = 0;
    resetPending_ = !synthMutex_.try_lock();
    if (!resetPending_) {
        sfizz_all_sound_off(synth_);
        synthMutex_.unlock();
    }
}

void Core::setControl(Control control, float value)
{
    wanted_[enumIndex(control)] = validValue(control, value);
}

void Core::beginCycle(bool wait)
{
    if (wait)
        synthMutex_.lock();
    else if (!synthMutex_.try_lock())
        return;
    synthAvailable_ = true;

    if (resetPending_)
        sfizz_all_sound_off(synth_);
    resetPending_ = false;
    for (const DeferredEvent& event : deferredEvents_) {
        switch (event.type) {
        case DeferredEvent::Midi:
            midiLocked(0, event.data, event.size);
            break;
        case DeferredEvent::Controller:
            controller(0, event.number, event.value);
            break;
        case DeferredEvent::PolyAftertouch:
            polyAftertouch(0, event.number, event.value);
            break;
        case DeferredEvent::ChannelAftertouch:
            channelAftertouch(0, event.value);
            break;
        case DeferredEvent::PitchBend:
            pitchBend(0, event.value);
            break;
        }
    }
    deferredEvents_.clear();
    transportLocked(0, deferredTransport_);
    deferredTransport_ = 0;
    applyControlsLocked();
}

void Core::noteOn(int delay, int key, float velocity)
{
    if (key < 0 || key > 127 || !(velocity >= 0.0f))
        return;
    setKeyDown(key, true);
    // Note ons are dropped rather than played late
    if (synthAvailable_ && control(Control::Enabled) != 0.0f)
        sfizz_send_hd_note_on(synth_, delay, key, std::min(velocity, 1.0f));
}

void Core::noteOff(int delay, int key, float velocity)
{
    if (key < 0 || key > 127)
        return;
    setKeyDown(key, false);
    velocity = (velocity >= 0.0f) ? std::min(velocity, 1.0f) : 0.0f;
    if (synthAvailable_) {
        sfizz_send_hd_note_off(synth_, delay, key, velocity);
    } else {
        const uint8_t data[] = { 0x80, static_cast<uint8_t>(key), static_cast<uint8_t>(velocity * 127.0f) };
        midi(delay, data, sizeof(data));
    }
}

void Core::setKeyDown(int key, bool down)
{
    if (key < 0 || key >= 128)
        return;
    const uint64_t bit = uint64_t(1) << (key % 64);
    if (down)
        keysDown_[key / 64].fetch_or(bit, std::memory_order_relaxed);
    else
        keysDown_[key / 64].fetch_and(~bit, std::memory_order_relaxed);
}

void Core::midi(int delay, const uint8_t* data, uint32_t size)
{
    if (size == 0)
        return;

    const uint8_t status = data[0] & 0xf0;
    if (size >= 3 && (status == 0x80 || status == 0x90))
        setKeyDown(data[1], isNoteOn(data, size));
    else if (size >= 3 && status == 0xb0 && (data[1] == 120 || data[1] >= 123)) // all sound or notes off
        keysDown_[0] = keysDown_[1] = 0;

    if (synthAvailable_)
        midiLocked(delay, data, size);
    // Note ons are dropped rather than played late
    else if (size <= sizeof(DeferredEvent::data) && !isNoteOn(data, size)) {
        DeferredEvent event {};
        event.type = DeferredEvent::Midi;
        event.size = static_cast<uint8_t>(size);
        std::copy_n(data, size, event.data);
        defer(event);
    }
}

void Core::midiLocked(int delay, const uint8_t* data, uint32_t size)
{
    const uint8_t status = data[0] & 0xf0;
    const uint32_t expectedSize = (status == 0xc0 || status == 0xd0) ? 2 : 3;
    if (size < expectedSize)
        return;

    switch (status) {
    case 0x80:
        sfizz_send_note_off(synth_, delay, data[1], data[2]);
        break;
    case 0x90:
        if (!isNoteOn(data, size))
            sfizz_send_note_off(synth_, delay, data[1], 0);
        else if (control(Control::Enabled) != 0.0f)
            sfizz_send_note_on(synth_, delay, data[1], data[2]);
        break;
    case 0xa0:
        sfizz_send_poly_aftertouch(synth_, delay, data[1], data[2]);
        break;
    case 0xb0:
        sfizz_send_cc(synth_, delay, data[1], data[2]);
        if (data[1] == 121) { // reset all controllers
            for (int cc = 0; cc < kNumCCs; ++cc)
                ccValues_[cc].store(ccDefaults_[cc].load(std::memory_order_relaxed), std::memory_order_relaxed);
        } else if (data[1] < 120) {
            ccValues_[data[1]].store(data[2] / 127.0f, std::memory_order_relaxed);
        }
        break;
    case 0xc0:
        sfizz_send_program_change(synth_, delay, data[1]);
        break;
    case 0xd0:
        sfizz_send_channel_aftertouch(synth_, delay, data[1]);
        break;
    case 0xe0:
        sfizz_send_pitch_wheel(synth_, delay, ((data[2] << 7) | data[1]) - 8192);
        break;
    }
}

void Core::controller(int delay, int cc, float value)
{
    if (cc < 0 || cc >= kNumCCs || !std::isfinite(value))
        return;

    if (synthAvailable_) {
        sfizz_automate_hdcc(synth_, delay, cc, value);
        ccValues_[cc].store(value, std::memory_order_relaxed);
    } else {
        defer({ DeferredEvent::Controller, {}, 0, cc, value });
    }
}

void Core::polyAftertouch(int delay, int key, float value)
{
    if (key < 0 || key > 127 || !std::isfinite(value))
        return;
    value = std::clamp(value, 0.0f, 1.0f);
    if (synthAvailable_)
        sfizz_send_hd_poly_aftertouch(synth_, delay, key, value);
    else
        defer({ DeferredEvent::PolyAftertouch, {}, 0, key, value });
}

void Core::channelAftertouch(int delay, float value)
{
    if (!std::isfinite(value))
        return;
    value = std::clamp(value, 0.0f, 1.0f);
    if (synthAvailable_)
        sfizz_send_hd_channel_aftertouch(synth_, delay, value);
    else
        defer({ DeferredEvent::ChannelAftertouch, {}, 0, 0, value });
}

void Core::pitchBend(int delay, float value)
{
    if (!std::isfinite(value))
        return;
    value = std::clamp(value, -1.0f, 1.0f);
    if (synthAvailable_)
        sfizz_send_hd_pitch_wheel(synth_, delay, value);
    else
        defer({ DeferredEvent::PitchBend, {}, 0, 0, value });
}

void Core::defer(const DeferredEvent& event)
{
    if (deferredEvents_.size() < kMaxDeferredEvents)
        deferredEvents_.push_back(event);
}

void Core::transport(int delay, const Transport& transport)
{
    if (transport.valid & Transport::kBar)
        transport_.bar = transport.bar;
    if (transport.valid & Transport::kBarBeat)
        transport_.barBeat = transport.barBeat;
    if (transport.valid & Transport::kBeatsPerBar)
        transport_.beatsPerBar = transport.beatsPerBar;
    if (transport.valid & Transport::kBeatUnit)
        transport_.beatUnit = transport.beatUnit;
    if (transport.valid & Transport::kTempo)
        transport_.tempo = transport.tempo;
    if (transport.valid & Transport::kPlaying)
        transport_.playing = transport.playing;

    if (synthAvailable_)
        transportLocked(delay, transport.valid);
    else
        deferredTransport_ |= transport.valid;
}

void Core::transportLocked(int delay, uint32_t parts)
{
    if (parts & (Transport::kBar | Transport::kBarBeat))
        sfizz_send_time_position(synth_, delay, transport_.bar, transport_.barBeat);
    if (parts & (Transport::kBeatsPerBar | Transport::kBeatUnit))
        sfizz_send_time_signature(synth_, delay, transport_.beatsPerBar, transport_.beatUnit);
    if (parts & Transport::kTempo)
        sfizz_send_bpm_tempo(synth_, delay, transport_.tempo);
    if (parts & Transport::kPlaying)
        sfizz_send_playback_state(synth_, delay, transport_.playing);
}

void Core::message(int delay, const void* data, uint32_t size)
{
    const char* path;
    const char* sig;
    const sfizz_arg_t* args;
    alignas(sfizz_arg_t) uint8_t buffer[1024];
    if (synthAvailable_ && sfizz_extract_message(data, size, buffer, sizeof(buffer), &path, &sig, &args) > 0)
        sfizz_send_message(synth_, client_, delay, path, sig, args);
}

// Called in the audio thread by the replies to `message` and by keyswitches, or
// in another one which holds the synth, by the replies to `instrumentLoaded`.
void Core::receive(void* data, int, const char* path, const char* sig, const sfizz_arg_t* args)
{
    Core& self = *static_cast<Core*>(data);
    if (!std::strcmp(path, SFIZZ_PATH_EVENT_KEYSWITCH) || !std::strcmp(path, "/sw/last/current"))
        self.lastKeyswitch_ = (sig[0] == 'i') ? args[0].i : -1;

    if (self.synthAvailable_ && self.uiActive_) {
        uint8_t buffer[8192];
        const uint32_t size = sfizz_prepare_message(buffer, sizeof(buffer), path, sig, args);
        if (size <= sizeof(buffer))
            self.host_.sendMessage(buffer, size);
    }
}

void Core::applyControlsLocked()
{
    for (uint32_t i = 0; i < kNumControls; ++i) {
        const Control control = static_cast<Control>(i);
        const float value = wanted_[i];
        if (value != applied_[i] && !isWorkerControl(control)) {
            setSynthControl(control, value);
            applied_[i] = value;
        }
    }
}

void Core::render(float* const* outputs, uint32_t frames)
{
    if (frames == 0)
        return;

    if (!synthAvailable_) {
        for (int c = 0; c < channels_; ++c)
            std::fill_n(outputs[c], frames, 0.0f);
        return;
    }

    applyControlsLocked();
    sfizz_render_block(synth_, const_cast<float**>(outputs), channels_, static_cast<int>(frames));
    bypassLocked(outputs, frames);

    if (uiActive_)
        measureLevels(outputs, frames);
}

void Core::measureLevels(float* const* outputs, uint32_t frames)
{
    rms_.process(const_cast<const float**>(outputs), frames, channels_);
    for (int c = 0; c < channels_; ++c) {
        float peak = 0.0f;
        for (uint32_t i = 0; i < frames; ++i)
            peak = std::max(peak, std::abs(outputs[c][i]));
        // If the UI takes it meanwhile, it can only get the same peak again
        if (peak > peaks_[c].load(std::memory_order_relaxed))
            peaks_[c].store(peak, std::memory_order_relaxed);
    }
}

void Core::takePeaks(float* peaks)
{
    for (int c = 0; c < channels_; ++c)
        peaks[c] = peaks_[c].exchange(0.0f, std::memory_order_relaxed);
}

void Core::clearPeaks()
{
    for (std::atomic<float>& peak : peaks_)
        peak.store(0.0f, std::memory_order_relaxed);
}

void Core::setUiActive(bool active)
{
    if (active && !uiActive_)
        clearPeaks();
    uiActive_ = active;
}

void Core::bypassLocked(float* const* outputs, uint32_t frames)
{
    const float target = control(Control::Enabled);
    if (bypassGain_ == target) {
        if (target == 0.0f) {
            for (int c = 0; c < channels_; ++c)
                std::fill_n(outputs[c], frames, 0.0f);
        }
        return;
    }

    const float step = 1.0f / std::max(1.0f, kBypassRampTime * sampleRate_);
    float gain = bypassGain_;
    for (uint32_t i = 0; i < frames; ++i) {
        gain = (target > gain) ? std::min(target, gain + step) : std::max(target, gain - step);
        for (int c = 0; c < channels_; ++c)
            outputs[c][i] *= gain;
    }
    bypassGain_ = gain;

    if (gain == 0.0f && !bypassSoundOff_)
        sfizz_all_sound_off(synth_);
    bypassSoundOff_ = (gain == 0.0f);
}

void Core::endCycle(uint32_t frames)
{
    if (synthAvailable_) {
        activeVoices_ = sfizz_get_num_active_voices(synth_);
        synthAvailable_ = false;
        synthMutex_.unlock();
    }

    // The synth is released first, since the host can run the work right away:
    // Ardour and REAPER do when they export.
    for (uint32_t i = 0; i < kNumControls; ++i) {
        const float value = wanted_[i];
        if (value == applied_[i] || !isWorkerControl(static_cast<Control>(i)))
            continue;
        const WorkHeader work { WorkHeader::ApplyControl, i };
        if (host_.scheduleWork(&work, sizeof(work)))
            applied_[i] = value;
    }
    for (uint32_t k = 0; k < kNumFiles; ++k) {
        if (pendingLoad_[k] && host_.scheduleWork(&pendingLoads_[k], pendingLoads_[k].size()))
            pendingLoad_[k] = false;
    }

    framesSinceFilesCheck_ += frames;
    if (framesSinceFilesCheck_ >= kFilesCheckPeriod * sampleRate_ && !filesCheckPending_) {
        filesCheckPending_ = true;
        const WorkHeader work { WorkHeader::CheckFiles, 0 };
        if (host_.scheduleWork(&work, sizeof(work)))
            framesSinceFilesCheck_ = 0;
        else
            filesCheckPending_ = false;
    }
}

void Core::requestFile(FileKind kind, const char* path, size_t length)
{
    FileRequest& request = pendingLoads_[enumIndex(kind)];
    request.header = { WorkHeader::LoadFile, enumIndex(kind) };
    length = std::min(length, kMaxPathSize - 1);
    std::memcpy(request.path, path, length);
    request.path[length] = '\0';
    pendingLoad_[enumIndex(kind)] = true;
}

int Core::takeControllerChanged()
{
    for (size_t i = 0; i < std::size(ccChanged_); ++i) {
        const uint64_t bits = ccChanged_[i].load(std::memory_order_acquire);
        if (bits == 0)
            continue;
        int bit = 0;
        while (!((bits >> bit) & 1))
            ++bit;
        ccChanged_[i].fetch_and(~(uint64_t(1) << bit), std::memory_order_acq_rel);
        return static_cast<int>(i) * 64 + bit;
    }
    return -1;
}

void Core::notifyController(int cc)
{
    ccChanged_[cc / 64].fetch_or(uint64_t(1) << (cc % 64), std::memory_order_acq_rel);
}

void Core::notifyControllers()
{
    for (size_t i = 0; i < std::size(ccUsed_); ++i)
        ccChanged_[i].fetch_or(ccUsed_[i].load(std::memory_order_acquire), std::memory_order_acq_rel);
}

// --- Non real-time threads

void Core::log(LogLevel level, const char* format, ...)
{
    if (!options_.log)
        return;
    char text[kMaxPathSize + 256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    host_.log(level, text);
}

void Core::pumpSynthLog()
{
    if (!options_.log)
        return;
    sfizz_pump_log(
        synth_,
        [](void* data, const sfizz_log_record_t* record) {
            LogLevel level = LogLevel::Error;
            if (record->level == SFIZZ_LOG_DEBUG)
                level = LogLevel::Debug;
            else if (record->level == SFIZZ_LOG_INFO)
                level = LogLevel::Info;
            else if (record->level == SFIZZ_LOG_WARNING)
                level = LogLevel::Warning;
            static_cast<Core*>(data)->log(level, "%.*s", static_cast<int>(record->length), record->text);
        },
        this);
}

// Also called by the audio thread, for those which are not worker controls.
void Core::setSynthControl(Control control, float value)
{
    const int integer = static_cast<int>(value);
    switch (control) {
    case Control::Volume:
        sfizz_set_volume(synth_, value);
        break;
    case Control::Polyphony:
        sfizz_set_num_voices(synth_, integer);
        break;
    case Control::SustainCancelsRelease:
        sfizz_set_sustain_cancels_release(synth_, integer != 0);
        break;
    case Control::PreloadSize:
        sfizz_set_preload_size(synth_, static_cast<unsigned>(integer));
        break;
    case Control::SampleQuality:
        sfizz_set_sample_quality(synth_, SFIZZ_PROCESS_LIVE, integer);
        break;
    case Control::OscillatorQuality:
        sfizz_set_oscillator_quality(synth_, SFIZZ_PROCESS_LIVE, integer);
        break;
    case Control::FreewheelingSampleQuality:
        sfizz_set_sample_quality(synth_, SFIZZ_PROCESS_FREEWHEELING, integer);
        break;
    case Control::FreewheelingOscillatorQuality:
        sfizz_set_oscillator_quality(synth_, SFIZZ_PROCESS_FREEWHEELING, integer);
        break;
    case Control::TuningFrequency:
        sfizz_set_tuning_frequency(synth_, value);
        break;
    case Control::ScalaRootKey:
        sfizz_set_scala_root_key(synth_, integer);
        break;
    case Control::StretchedTuning:
        sfizz_load_stretch_tuning_by_ratio(synth_, value);
        break;
    case Control::Freewheeling:
        if (integer != 0)
            sfizz_enable_freewheeling(synth_);
        else
            sfizz_disable_freewheeling(synth_);
        break;
    case Control::LegacyLevels:
        sfizz_set_legacy_levels(synth_, integer != 0);
        break;
    case Control::Enabled:
        break;
    }
}

void Core::work(const void* data, uint32_t size)
{
    WorkHeader header;
    if (!data || size < sizeof(header))
        return;
    std::memcpy(&header, data, sizeof(header));

    switch (header.type) {
    case WorkHeader::LoadFile: {
        const char* path = static_cast<const char*>(data) + sizeof(header);
        if (header.target >= kNumFiles || !std::memchr(path, '\0', size - sizeof(header)))
            return;
        setFile(static_cast<FileKind>(header.target), path);
        break;
    }
    case WorkHeader::ApplyControl:
        if (header.target < kNumControls)
            applyWorkerControl(static_cast<Control>(header.target));
        break;
    case WorkHeader::CheckFiles:
        reloadModifiedFiles();
        filesCheckPending_ = false;
        break;
    case WorkHeader::NumTypes:
        break;
    }
}

void Core::applyWorkerControl(Control control)
{
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    std::lock_guard<SpinMutex> lock(synthMutex_);
    // It may have changed since the request
    const float value = wanted_[enumIndex(control)];
    // The connection of CC 11 only changes with the next file: load it again,
    // so that a session with legacy levels sounds as it did.
    const bool reload = control == Control::LegacyLevels && sfizz_get_legacy_levels(synth_) != (value != 0.0f);
    setControlLocked(control, value);
    if (reload)
        loadFile(FileKind::Sfz, path(FileKind::Sfz));
}

// The caller must hold both `loadMutex_` and `synthMutex_`.
void Core::setControlLocked(Control control, float value)
{
    if (control == Control::TuningFrequency || control == Control::ScalaRootKey) {
        (control == Control::TuningFrequency ? tuningFrequency_ : scalaRootKey_) = value;
        if (kbmLoaded_)
            return;
    }
    setSynthControl(control, value);
}

// The synth makes a new mapping from these when either is set, which also
// clears the KBM file.
void Core::applyMappingControls()
{
    setSynthControl(Control::ScalaRootKey, scalaRootKey_);
    setSynthControl(Control::TuningFrequency, tuningFrequency_);
}

bool Core::loadContents(FileKind kind, const char* path, bool sameFile)
{
    const bool isDefault = path[0] == '\0';
    switch (kind) {
    case FileKind::Sfz: {
        const bool ok = isDefault ? sfizz_load_string(synth_, "default.sfz", kDefaultSfz)
                                  : sfizz_load_or_import_file(synth_, path, nullptr);
        instrumentLoaded(ok, sameFile);
        return ok;
    }
    case FileKind::Scala:
        return isDefault ? sfizz_load_scala_string(synth_, kDefaultScala)
                         : sfizz_load_scala_file(synth_, path);
    case FileKind::Kbm:
        // Without a valid file, the mapping follows the tuning controls.
        kbmLoaded_ = !isDefault && sfizz_load_kbm_file(synth_, path);
        if (!kbmLoaded_)
            applyMappingControls();
        return isDefault || kbmLoaded_;
    }
    return false;
}

// The caller must hold both `loadMutex_` and `synthMutex_`.
void Core::loadFile(FileKind kind, const std::string& path)
{
    // A file which fails to load is kept, since it may only be missing for now:
    // the session must not lose it.
    File& file = files_[enumIndex(kind)];
    bool sameFile;
    {
        std::lock_guard<SpinMutex> lock(pathsMutex_);
        sameFile = path == file.path;
        const size_t length = std::min(path.size(), kMaxPathSize - 1);
        std::memcpy(file.path, path.data(), length);
        file.path[length] = '\0';
    }

    const bool ok = loadContents(kind, path.c_str(), sameFile);
    pumpSynthLog();
    const char* name = path.empty() ? "default" : path.c_str();
    if (ok)
        log(LogLevel::Info, "Loaded %s: %s", fileKindName(kind), name);
    else
        log(LogLevel::Error, "Failed to load %s: %s", fileKindName(kind), name);

    if (ok && kind == FileKind::Sfz) {
        log(LogLevel::Info, "%d regions, %d preloaded samples", counts_.regions.load(), counts_.samples.load());
        char* unknown = sfizz_get_unknown_opcodes(synth_);
        if (unknown && unknown[0] != '\0')
            log(LogLevel::Info, "Unknown opcodes: %s", unknown);
        sfizz_free_memory(unknown);
    }

    {
        std::lock_guard<SpinMutex> lock(pathsMutex_);
        file.failed = !ok;
    }
    const uint32_t bit = 1u << enumIndex(kind);
    ok ? failedFiles_.fetch_and(~bit) : failedFiles_.fetch_or(bit);
    if (kind == FileKind::Sfz)
        descriptionChanged_ = true;
    loadSerial_.fetch_add(1, std::memory_order_release);
}

void Core::setFile(FileKind kind, const std::string& path)
{
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    std::lock_guard<SpinMutex> lock(synthMutex_);
    loadFile(kind, path);
    files_[enumIndex(kind)].changed = true;
    stateChanged_ = true;
}

// The same file is loaded again if it is modified, or if a control requires it.
// The musician must then find what was set before, even if the file is missing.
void Core::instrumentLoaded(bool ok, bool sameFile)
{
    std::string blob = getDescriptionBlob(synth_);
    auto description = std::make_shared<InstrumentDescription>(parseDescriptionBlob(blob));
    for (int cc = 0; cc < kNumCCs; ++cc) {
        const bool used = description->ccUsed.test(cc);
        // The synth keeps what the host set, if it loads the same file again
        if (used || !sameFile)
            ccValues_[cc].store(used ? description->ccValue[cc] : unusedDefault(cc), std::memory_order_relaxed);
        ccDefaults_[cc].store(used ? description->ccDefault[cc] : unusedDefault(cc), std::memory_order_relaxed);
        const uint64_t bit = uint64_t(1) << (cc % 64);
        if (used)
            ccUsed_[cc / 64].fetch_or(bit, std::memory_order_acq_rel);
        else
            ccUsed_[cc / 64].fetch_and(~bit, std::memory_order_acq_rel);
    }
    notifyControllers();
    counts_.curves = sfizz_get_num_curves(synth_);
    counts_.masters = sfizz_get_num_masters(synth_);
    counts_.groups = sfizz_get_num_groups(synth_);
    counts_.regions = sfizz_get_num_regions(synth_);
    counts_.samples = static_cast<int>(sfizz_get_num_preloaded_samples(synth_));

    const int previousKeyswitch = sameFile ? lastKeyswitch_.load() : -1;
    lastKeyswitch_ = -1;
    sfizz_send_message(synth_, client_, 0, "/sw/last/current", "", nullptr);
    if (previousKeyswitch >= 0 && (!ok || description->keyswitchUsed.test(previousKeyswitch)))
        restoreKeyswitch(previousKeyswitch);

    std::string noteNames;
    if (!options_.midnamModel.empty()) {
        char* xml = sfizz_export_midnam(synth_, options_.midnamModel.c_str());
        if (xml)
            noteNames = xml;
        sfizz_free_memory(xml);
    }

    {
        std::lock_guard<std::mutex> lock(descriptionMutex_);
        description_ = std::move(description);
        descriptionBlob_ = std::move(blob);
        ++descriptionSerial_;
        noteNames_ = std::move(noteNames);
        if (ok || !sameFile)
            missingControllers_.clear();
    }
    noteNamesChanged_ = true;
}

// The checks don't need the synth, which stays available to the audio thread
// unless a file must be loaded again.
void Core::reloadModifiedFiles()
{
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    pumpSynthLog();
    const bool modified[kNumFiles] = {
        sfizz_should_reload_file(synth_),
        sfizz_should_reload_scala(synth_),
        sfizz_should_reload_kbm(synth_),
    };

    for (FileKind kind : kAllFiles) {
        if (!modified[enumIndex(kind)])
            continue;
        const std::string modifiedPath = path(kind);
        log(LogLevel::Info, "Reloading modified file: %s", modifiedPath.c_str());
        std::lock_guard<SpinMutex> lock(synthMutex_);
        loadFile(kind, modifiedPath);
    }
}

void Core::setSampleRate(double sampleRate)
{
    std::lock_guard<SpinMutex> lock(synthMutex_);
    sampleRate_ = static_cast<float>(sampleRate);
    sfizz_set_sample_rate(synth_, sampleRate_);
    rms_.init(sampleRate_);
}

void Core::setMaxBlockSize(uint32_t maxBlockSize)
{
    std::lock_guard<SpinMutex> lock(synthMutex_);
    if (maxBlockSize > 0)
        maxBlockSize_ = std::min<uint32_t>(maxBlockSize, sfz::config::maxBlockSize);
    sfizz_set_samples_per_block(synth_, static_cast<int>(maxBlockSize_));
}

std::string Core::path(FileKind kind) const
{
    std::lock_guard<SpinMutex> lock(pathsMutex_);
    return files_[enumIndex(kind)].path;
}

State Core::state(bool unusedControllers) const
{
    State state;
    for (FileKind kind : kAllFiles)
        state.files[enumIndex(kind)] = path(kind);
    state.lastKeyswitch = lastKeyswitch_;

    {
        std::lock_guard<std::mutex> lock(descriptionMutex_);
        state.controllers = missingControllers_;
        if (!state.controllers.empty())
            return state;
    }

    // Leave out the default values: they follow the instrument if it is edited.
    // The pedals are not a part of the sound: a session must not open with one
    // pressed.
    const auto instrument = description();
    for (int cc = 0; cc < kNumCCs; ++cc) {
        const bool pedal = cc < 128 && instrument->sustainOrSostenuto.test(cc);
        const float value = controllerValue(cc);
        const bool saved = instrument->ccUsed.test(cc) ? value != instrument->ccDefault[cc] : unusedControllers && value != unusedDefault(cc);
        if (saved && !pedal)
            state.controllers.emplace_back(cc, value);
    }
    return state;
}

void Core::restoreKeyswitch(int key)
{
    sfizz_send_hd_note_on(synth_, 0, key, 1.0f);
    sfizz_send_hd_note_off(synth_, 1, key, 0.0f);
    lastKeyswitch_ = key;
}

void Core::setState(const State& state, const Settings* settings)
{
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    std::lock_guard<SpinMutex> lock(synthMutex_);

    for (uint32_t i = 0; settings && i < kNumControls; ++i) {
        const Control control = static_cast<Control>(i);
        if (control == Control::Freewheeling) // not a setting
            continue;
        const float value = validValue(control, settings->controls[i]);
        setControlLocked(control, value);
        wanted_[i] = value;
        applied_[i] = value;
    }

    // Values set by the host stay when a file is loaded again: load another one
    // first, so that the controllers missing in the state get their default.
    sfizz_load_string(synth_, "empty.sfz", "<region> sample=*silence");
    for (int cc = 0; cc < kNumCCs; ++cc)
        ccValues_[cc].store(unusedDefault(cc), std::memory_order_relaxed);
    lastKeyswitch_ = -1;
    {
        std::lock_guard<std::mutex> descriptionLock(descriptionMutex_);
        missingControllers_.clear();
    }
    for (FileKind kind : kAllFiles) {
        loadFile(kind, state.files[enumIndex(kind)]);
        files_[enumIndex(kind)].changed = true;
    }

    for (const auto& [cc, value] : state.controllers) {
        if (cc < 0 || cc >= kNumCCs || !std::isfinite(value))
            continue;
        sfizz_automate_hdcc(synth_, 0, cc, value);
        ccValues_[cc].store(value, std::memory_order_relaxed);
        notifyController(cc);
    }
    if (state.lastKeyswitch >= 0 && state.lastKeyswitch < 128)
        restoreKeyswitch(state.lastKeyswitch);
    if (settings) {
        sfizz_send_hd_channel_aftertouch(synth_, 0, std::clamp(settings->aftertouch, 0.0f, 1.0f));
        sfizz_send_hd_pitch_wheel(synth_, 0, std::clamp(settings->pitchBend, -1.0f, 1.0f));
    }

    if (files()[enumIndex(FileKind::Sfz)].failed) {
        std::lock_guard<std::mutex> descriptionLock(descriptionMutex_);
        missingControllers_ = state.controllers;
    }
}

std::array<Core::FileStatus, kNumFiles> Core::files() const
{
    std::array<FileStatus, kNumFiles> result;
    std::lock_guard<SpinMutex> lock(pathsMutex_);
    for (uint32_t k = 0; k < kNumFiles; ++k)
        result[k] = { files_[k].path, files_[k].failed };
    return result;
}

Core::FileStatus Core::file(FileKind kind) const
{
    std::lock_guard<SpinMutex> lock(pathsMutex_);
    const File& file = files_[enumIndex(kind)];
    return { file.path, file.failed };
}

std::string Core::noteNames() const
{
    std::lock_guard<std::mutex> lock(descriptionMutex_);
    return noteNames_;
}

size_t Core::memory()
{
    return static_cast<size_t>(sfz::BufferCounter::counter().getTotalBytes());
}

uint32_t Core::readDescriptionBlob(uint32_t offset, void* data, uint32_t size, uint32_t& serial, uint32_t& total) const
{
    std::unique_lock<std::mutex> lock(descriptionMutex_, std::try_to_lock);
    if (!lock || offset >= descriptionBlob_.size())
        return 0;
    serial = descriptionSerial_;
    total = static_cast<uint32_t>(descriptionBlob_.size());
    size = std::min(size, total - offset);
    std::memcpy(data, descriptionBlob_.data() + offset, size);
    return size;
}

std::shared_ptr<const InstrumentDescription> Core::description() const
{
    std::lock_guard<std::mutex> lock(descriptionMutex_);
    return description_;
}

} // namespace sfizz2
