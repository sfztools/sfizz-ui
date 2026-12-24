// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Core.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sfizz2 {

namespace {

    constexpr uint32_t kDefaultBlockSize = 1024;
    constexpr size_t kMaxDeferredEvents = 1024;
    constexpr float kFilesCheckPeriod = 1.0f; // seconds between checks for modified files
    constexpr float kBypassRampTime = 0.005f; // seconds to fade in or out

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

    // A note on without velocity is a note off.
    bool isNoteOn(const uint8_t* data, uint32_t size)
    {
        return size >= 3 && (data[0] & 0xf0) == 0x90 && data[2] > 0;
    }

    // Apply `Control::VelocityCurve` to a normalized velocity. The softer the
    // curve, the less force is needed to play loud. It goes from the first MIDI
    // velocity to the last one, which don't change: most instruments have no
    // sample below.
    float curvedVelocity(float curve, float velocity)
    {
        constexpr float lowest = 1.0f / 127.0f;
        if (velocity >= 1.0f)
            return 1.0f;
        if (curve == 0.0f || velocity <= lowest)
            return velocity;
        const float position = (velocity - lowest) / (1.0f - lowest);
        return lowest + (1.0f - lowest) * std::pow(position, std::pow(3.0f, curve));
    }

    // The synths share a file loading thread pool, whose creation is not fully
    // protected against the concurrent creation of synths.
    std::mutex synthLifecycleMutex;

} // namespace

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
        float value = controlSpec(control).fallback;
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
    if (wait) {
        std::lock_guard<std::mutex> loadLock(loadMutex_); // until the file is loaded
        synthMutex_.lock();
    } else if (!synthMutex_.try_lock())
        return;
    synthAvailable_ = true;

    if (resetPending_)
        sfizz_all_sound_off(synth_);
    resetPending_ = false;
    const int keyswitch = keyswitchToRestore_.exchange(-1);
    if (keyswitch >= 0)
        restoreKeyswitchLocked(keyswitch);
    sendDeferredLocked();
    applyControlsLocked();
}

void Core::noteOn(int delay, int key, float velocity)
{
    if (key < 0 || key > 127 || !(velocity >= 0.0f))
        return;
    setKeyDown(key, true);
    // Note ons are dropped rather than played late
    if (synthAvailable_ && control(Control::Enabled) != 0.0f)
        sfizz_send_hd_note_on(synth_, delay, key, curvedVelocity(control(Control::VelocityCurve), velocity));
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
            sfizz_send_hd_note_on(synth_, delay, data[1], curvedVelocity(control(Control::VelocityCurve), data[2] / 127.0f));
        break;
    case 0xa0:
        sfizz_send_poly_aftertouch(synth_, delay, data[1], data[2]);
        break;
    case 0xb0:
        sfizz_send_cc(synth_, delay, data[1], data[2]);
        if (data[1] == 121) { // reset all controllers
            controllers_.reset();
        } else if (data[1] < 120) {
            controllers_.set(data[1], data[2] / 127.0f);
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
        controllers_.set(cc, value);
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

// The functions called here send the events to the synth, since it is available.
void Core::sendDeferredLocked()
{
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

// Called by the replies to `message` and by keyswitches, in the thread which has
// the synth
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
    schedulePendingWork(frames);
}

// What the host can't take now is sent again at the end of the next cycle.
void Core::schedulePendingWork(uint32_t frames)
{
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

} // namespace sfizz2
