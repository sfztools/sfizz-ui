// SPDX-License-Identifier: BSD-2-Clause
#include "Editor.h"
#include "TrialSynth.h"
#include <clap/helpers/host-proxy.hh>
#include <clap/helpers/host-proxy.hxx>
#include <clap/helpers/plugin.hh>
#include <clap/helpers/plugin.hxx>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace trial;
using Base = clap::helpers::Plugin<clap::helpers::MisbehaviourHandler::Ignore, clap::helpers::CheckingLevel::Minimal>;

const char* const kFeatures[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SAMPLER, nullptr };
const clap_plugin_descriptor kDescriptor = { CLAP_VERSION, "tools.sfz.sfizz-visage-trial", "sfizz Visage trial",
    "SFZTools", "https://sfztools.github.io/sfizz/", "", "https://github.com/sfztools/sfizz-ui/issues", "0.1.0",
    "Trial of the Visage toolkit for the sfizz UI", kFeatures };

struct UiEvent {
    enum Type { Begin, Value, End, Note } type;
    int index;
    float value;
};

// Single producer (UI thread), single consumer (audio thread)
class UiQueue {
public:
    void push(UiEvent event)
    {
        const unsigned write = write_.load(std::memory_order_relaxed);
        if (write - read_.load(std::memory_order_acquire) == kSize)
            return;
        events_[write % kSize] = event;
        write_.store(write + 1, std::memory_order_release);
    }

    bool pop(UiEvent& event)
    {
        const unsigned read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire))
            return false;
        event = events_[read % kSize];
        read_.store(read + 1, std::memory_order_release);
        return true;
    }

private:
    static constexpr unsigned kSize = 1024;
    UiEvent events_[kSize];
    std::atomic<unsigned> write_ { 0 };
    std::atomic<unsigned> read_ { 0 };
};

class ClapPlugin final : public Base, private EditorHost {
public:
    explicit ClapPlugin(const clap_host* host) : Base(&kDescriptor, host)
    {
        for (int i = 0; i < kNumParams; ++i)
            values_[i] = kParams[i].def;
    }

private:
    // Audio
    bool activate(double sampleRate, uint32_t, uint32_t maxFrames) noexcept override
    {
        sampleRate_ = sampleRate;
        synth_.prepare(sampleRate, static_cast<int>(maxFrames));
        return true;
    }
    void reset() noexcept override { synth_.allSoundOff(); }

    bool implementsAudioPorts() const noexcept override { return true; }
    uint32_t audioPortsCount(bool isInput) const noexcept override { return isInput ? 0 : 1; }
    bool audioPortsInfo(uint32_t index, bool isInput, clap_audio_port_info* info) const noexcept override
    {
        if (isInput || index > 0)
            return false;
        *info = {};
        std::snprintf(info->name, sizeof(info->name), "Output");
        info->flags = CLAP_AUDIO_PORT_IS_MAIN;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        info->in_place_pair = CLAP_INVALID_ID;
        return true;
    }

    bool implementsNotePorts() const noexcept override { return true; }
    uint32_t notePortsCount(bool isInput) const noexcept override { return isInput ? 1 : 0; }
    bool notePortsInfo(uint32_t index, bool isInput, clap_note_port_info* info) const noexcept override
    {
        if (!isInput || index > 0)
            return false;
        *info = {};
        std::snprintf(info->name, sizeof(info->name), "Notes");
        info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
        info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
        return true;
    }

    clap_process_status process(const clap_process* process) noexcept override
    {
        handleEvents(process->in_events, process->out_events);
        float* left = process->audio_outputs[0].data32[0];
        float* right = process->audio_outputs[0].data32[1];
        const int frames = static_cast<int>(process->frames_count);
        synth_.render(left, right, frames);
        voices_.store(synth_.voices(), std::memory_order_relaxed);
        levels_[0].store(TrialSynth::follow(levels_[0], left, frames, sampleRate_), std::memory_order_relaxed);
        levels_[1].store(TrialSynth::follow(levels_[1], right, frames, sampleRate_), std::memory_order_relaxed);
        return CLAP_PROCESS_CONTINUE;
    }

    void handleEvents(const clap_input_events* in, const clap_output_events* out) noexcept
    {
        if (reload_.exchange(false, std::memory_order_acquire)) {
            for (int i = 0; i < kNumParams; ++i)
                synth_.setParam(0, i, values_[i]);
        }

        UiEvent event;
        while (queue_.pop(event)) {
            if (event.type == UiEvent::Note) {
                synth_.note(0, event.index, event.value);
            }
            else if (event.type == UiEvent::Value) {
                synth_.setParam(0, event.index, event.value);
                clap_event_param_value value {};
                value.header = { sizeof(value), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
                value.param_id = static_cast<clap_id>(event.index);
                value.note_id = value.port_index = value.channel = value.key = -1;
                value.value = event.value;
                out->try_push(out, &value.header);
            }
            else {
                clap_event_param_gesture gesture {};
                const uint16_t type = event.type == UiEvent::Begin ? CLAP_EVENT_PARAM_GESTURE_BEGIN : CLAP_EVENT_PARAM_GESTURE_END;
                gesture.header = { sizeof(gesture), 0, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
                gesture.param_id = static_cast<clap_id>(event.index);
                out->try_push(out, &gesture.header);
            }
        }

        const uint32_t count = in->size(in);
        for (uint32_t i = 0; i < count; ++i) {
            const clap_event_header* header = in->get(in, i);
            if (header->space_id != CLAP_CORE_EVENT_SPACE_ID)
                continue;
            const int time = static_cast<int>(header->time);
            switch (header->type) {
            case CLAP_EVENT_NOTE_ON:
            case CLAP_EVENT_NOTE_OFF:
            case CLAP_EVENT_NOTE_CHOKE: {
                const auto* note = reinterpret_cast<const clap_event_note*>(header);
                if (note->key >= 0)
                    synth_.note(time, note->key, header->type == CLAP_EVENT_NOTE_ON ? static_cast<float>(note->velocity) : 0.0f);
                break;
            }
            case CLAP_EVENT_MIDI: {
                const uint8_t* data = reinterpret_cast<const clap_event_midi*>(header)->data;
                const int status = data[0] & 0xf0;
                if (status == 0x90 || status == 0x80)
                    synth_.note(time, data[1], status == 0x90 ? data[2] / 127.0f : 0.0f);
                break;
            }
            case CLAP_EVENT_PARAM_VALUE: {
                const auto* value = reinterpret_cast<const clap_event_param_value*>(header);
                if (value->param_id < kNumParams) {
                    values_[value->param_id] = static_cast<float>(value->value);
                    synth_.setParam(time, static_cast<int>(value->param_id), static_cast<float>(value->value));
                }
                break;
            }
            }
        }
    }

    // Parameters
    bool implementsParams() const noexcept override { return true; }
    uint32_t paramsCount() const noexcept override { return kNumParams; }
    bool paramsInfo(uint32_t index, clap_param_info* info) const noexcept override
    {
        if (index >= kNumParams)
            return false;
        const ParamInfo& param = kParams[index];
        *info = {};
        info->id = index;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE;
        if (param.kind == ParamKind::Choice)
            info->flags |= CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;
        std::snprintf(info->name, sizeof(info->name), "%s", param.name);
        info->min_value = param.min;
        info->max_value = param.max;
        info->default_value = param.def;
        return true;
    }
    bool paramsValue(clap_id id, double* value) noexcept override
    {
        if (id >= kNumParams)
            return false;
        *value = values_[id];
        return true;
    }
    bool paramsValueToText(clap_id id, double value, char* text, uint32_t size) noexcept override
    {
        if (id >= kNumParams)
            return false;
        if (id == kInstrument)
            std::snprintf(text, size, "%s", kInstruments[static_cast<size_t>(std::clamp(value, 0.0, 3.0))]);
        else
            std::snprintf(text, size, id == kVolume ? "%.1f dB" : "%.0f", value);
        return true;
    }
    bool paramsTextToValue(clap_id id, const char* text, double* value) noexcept override
    {
        if (id >= kNumParams)
            return false;
        if (id == kInstrument) {
            for (size_t i = 0; i < kInstruments.size(); ++i) {
                if (!std::strcmp(text, kInstruments[i])) {
                    *value = static_cast<double>(i);
                    return true;
                }
            }
        }
        char* end = nullptr;
        *value = std::strtod(text, &end);
        return end != text;
    }
    void paramsFlush(const clap_input_events* in, const clap_output_events* out) noexcept override { handleEvents(in, out); }

    // State
    bool implementsState() const noexcept override { return true; }
    bool stateSave(const clap_ostream* stream) noexcept override
    {
        float state[kNumParams];
        for (int i = 0; i < kNumParams; ++i)
            state[i] = values_[i];
        const char* data = reinterpret_cast<const char*>(state);
        for (size_t done = 0; done < sizeof(state);) {
            const int64_t written = stream->write(stream, data + done, sizeof(state) - done);
            if (written <= 0)
                return false;
            done += static_cast<size_t>(written);
        }
        return true;
    }
    bool stateLoad(const clap_istream* stream) noexcept override
    {
        float state[kNumParams];
        char* data = reinterpret_cast<char*>(state);
        for (size_t done = 0; done < sizeof(state);) {
            const int64_t read = stream->read(stream, data + done, sizeof(state) - done);
            if (read <= 0)
                return false;
            done += static_cast<size_t>(read);
        }
        for (int i = 0; i < kNumParams; ++i)
            values_[i] = std::clamp(state[i], kParams[i].min, kParams[i].max);
        reload_.store(true, std::memory_order_release);
        if (_host.canUseParams()) {
            _host.paramsRescan(CLAP_PARAM_RESCAN_VALUES);
            _host.paramsRequestFlush();
        }
        return true;
    }

    // Window
    static bool isNativeApi(const char* api)
    {
#if defined(_WIN32)
        return !std::strcmp(api, CLAP_WINDOW_API_WIN32);
#elif defined(__APPLE__)
        return !std::strcmp(api, CLAP_WINDOW_API_COCOA);
#else
        return !std::strcmp(api, CLAP_WINDOW_API_X11);
#endif
    }

    bool implementsGui() const noexcept override { return true; }
    bool guiIsApiSupported(const char* api, bool isFloating) noexcept override
    {
        return !isFloating && isNativeApi(api) && Editor::supported();
    }
    bool guiGetPreferredApi(const char** api, bool* isFloating) noexcept override
    {
#if defined(_WIN32)
        *api = CLAP_WINDOW_API_WIN32;
#elif defined(__APPLE__)
        *api = CLAP_WINDOW_API_COCOA;
#else
        *api = CLAP_WINDOW_API_X11;
#endif
        *isFloating = false;
        return Editor::supported();
    }
    bool guiCreate(const char* api, bool isFloating) noexcept override
    {
        if (!guiIsApiSupported(api, isFloating))
            return false;
        editor_ = std::make_unique<Editor>(static_cast<EditorHost&>(*this));
        editor_->onResizeRequest = [this] { _host.guiRequestResize(editor_->width(), editor_->height()); };
        return true;
    }
    void guiDestroy() noexcept override
    {
#ifdef __linux__
        if (fd_ >= 0)
            _host.posixFdSupportUnregister(fd_);
        if (timer_ != CLAP_INVALID_ID)
            _host.timerSupportUnregister(timer_);
        fd_ = -1;
        timer_ = CLAP_INVALID_ID;
#endif
        editor_.reset();
    }
    bool guiSetParent(const clap_window* window) noexcept override
    {
        if (!editor_ || !editor_->attach(window->ptr))
            return false;
#ifdef __linux__
        const int fd = editor_->fileDescriptor();
        if (_host.canUsePosixFdSupport() && _host.posixFdSupportRegister(fd, CLAP_POSIX_FD_READ | CLAP_POSIX_FD_ERROR))
            fd_ = fd;
        else if (!_host.canUseTimerSupport() || !_host.timerSupportRegister(16, &timer_))
            return false;
#endif
        return true;
    }
    bool guiShow() noexcept override { return true; }
    bool guiHide() noexcept override { return true; }
    bool guiSetScale(double) noexcept override { return false; }
    bool guiCanResize() const noexcept override { return true; }
    bool guiGetResizeHints(clap_gui_resize_hints_t* hints) noexcept override
    {
        *hints = {};
        hints->can_resize_horizontally = true;
        hints->can_resize_vertically = true;
        return true;
    }
    bool guiAdjustSize(uint32_t* width, uint32_t* height) noexcept override
    {
        if (!editor_)
            return false;
        editor_->adjustSize(*width, *height);
        return true;
    }
    bool guiSetSize(uint32_t width, uint32_t height) noexcept override
    {
        if (!editor_)
            return false;
        editor_->setSize(width, height);
        return true;
    }
    bool guiGetSize(uint32_t* width, uint32_t* height) noexcept override
    {
        if (!editor_)
            return false;
        *width = editor_->width();
        *height = editor_->height();
        return true;
    }

#ifdef __linux__
    bool implementsPosixFdSupport() const noexcept override { return true; }
    void onPosixFd(int, clap_posix_fd_flags_t) noexcept override
    {
        if (editor_)
            editor_->processEvents();
    }
    bool implementsTimerSupport() const noexcept override { return true; }
    void onTimer(clap_id) noexcept override
    {
        if (editor_)
            editor_->processEvents();
    }
    int fd_ = -1;
    clap_id timer_ = CLAP_INVALID_ID;
#endif

    // EditorHost
    float param(int index) override { return values_[index]; }
    void beginEdit(int index) override { queue_.push({ UiEvent::Begin, index, 0.0f }); }
    void setParam(int index, float value) override
    {
        values_[index] = value;
        send({ UiEvent::Value, index, value });
    }
    void endEdit(int index) override { send({ UiEvent::End, index, 0.0f }); }
    void note(int key, float velocity) override { send({ UiEvent::Note, key, velocity }); }
    int voices() override { return voices_; }
    float level(int channel) override { return levels_[channel]; }

    void send(UiEvent event)
    {
        queue_.push(event);
        if (_host.canUseParams())
            _host.paramsRequestFlush();
        else
            _host.requestProcess();
    }

    TrialSynth synth_;
    double sampleRate_ = 48000.0;
    UiQueue queue_;
    std::atomic<float> values_[kNumParams];
    std::atomic<bool> reload_ { false };
    std::atomic<int> voices_ { 0 };
    std::atomic<float> levels_[2] { 0.0f, 0.0f };
    std::unique_ptr<Editor> editor_;
};

const clap_plugin_factory kFactory = {
    [](const clap_plugin_factory*) -> uint32_t { return 1; },
    [](const clap_plugin_factory*, uint32_t index) -> const clap_plugin_descriptor* {
        return index == 0 ? &kDescriptor : nullptr;
    },
    [](const clap_plugin_factory*, const clap_host* host, const char* id) -> const clap_plugin* {
        return std::strcmp(id, kDescriptor.id) ? nullptr : (new ClapPlugin(host))->clapPlugin();
    },
};

} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry = {
    CLAP_VERSION,
    [](const char*) { return true; },
    [] {},
    [](const char* id) -> const void* { return std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &kFactory; },
};
