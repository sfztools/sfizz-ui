// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "App.h"
#include "../clap/ClapPlugin.h"
#include "../core/PluginVersion.h"
#include "../platform/Filesystem.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string_view>

namespace sfizz2 {

namespace {

    constexpr uint32_t kMaxFrames = 1024;
    constexpr size_t kMaxEvents = 1024;
    constexpr uint32_t kBufferSizes[] = { 0, 64, 128, 256, 512, 1024, 2048 };
    constexpr std::chrono::seconds kUpdatePeriod { 2 }; // of the devices
    constexpr std::chrono::seconds kSavePeriod { 5 };

    std::string readSession(const std::string& path)
    {
        fs::ifstream stream(utf8ToPath(path), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    /// The previous session stays if this one can't be written
    bool writeSession(const std::string& path, const std::string& data)
    {
        const fs::path file = utf8ToPath(path);
        fs::path temporary = file;
        temporary += ".new";
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        {
            fs::ofstream stream(temporary, std::ios::binary);
            stream.write(data.data(), static_cast<std::streamsize>(data.size()));
            stream.close();
            if (!stream)
                return false;
        }
        fs::rename(temporary, file, ec);
        return !ec;
    }

    /// The file of the settings can have anything
    App::Settings validSettings(App::Settings settings)
    {
        if (!MidiInputs::isChoice(settings.midiInput))
            settings.midiInput = MidiInputs::kAll;
        return settings;
    }

    /// Those received during a part of the buffer, whose times are then relative to it
    struct InputEvents {
        clap_event_midi* events;
        uint32_t count;
        const clap_input_events list {
            this,
            [](const clap_input_events* list) { return static_cast<const InputEvents*>(list->ctx)->count; },
            [](const clap_input_events* list, uint32_t index) -> const clap_event_header* {
                return &static_cast<const InputEvents*>(list->ctx)->events[index].header;
            }
        };
    };

} // namespace

void App::DestroyPlugin::operator()(ClapPlugin* plugin) const
{
    plugin->clapPlugin()->destroy(plugin->clapPlugin());
}

App::App(const Settings& settings, const std::string& sessionPath)
    : settings_(validSettings(settings))
    , sessionPath_(sessionPath)
    , nextUpdate_(Clock::now() + kUpdatePeriod)
    , host_ { CLAP_VERSION, this, "sfizz", "SFZTools", "https://sfztools.github.io/sfizz/", PluginVersion, hostExtension,
        [](const clap_host*) {}, [](const clap_host*) {},
        [](const clap_host* host) { self(host).callbackWanted_ = true; } }
    , outputEvents_ { this, [](const clap_output_events* list, const clap_event_header*) {
                         static_cast<App*>(list->ctx)->sessionChanged_ = true;
                         return true;
                     } }
    , pluginObject_(createStandalonePlugin(&host_))
    , plugin_(pluginObject_->clapPlugin())
{
    plugin_->init(plugin_);
    params_ = static_cast<const clap_plugin_params*>(plugin_->get_extension(plugin_, CLAP_EXT_PARAMS));
    state_ = static_cast<const clap_plugin_state*>(plugin_->get_extension(plugin_, CLAP_EXT_STATE));
    for (auto& channel : channels_)
        channel.resize(kMaxFrames);
    events_.reserve(kMaxEvents);
}

App::~App()
{
    audio_.close();
    flushUi();
    save();
}

const void* App::hostExtension(const clap_host*, const char* id)
{
    static const clap_host_params params = {
        [](const clap_host*, clap_param_rescan_flags) {},
        [](const clap_host*, clap_id, clap_param_clear_flags) {},
        [](const clap_host* host) { self(host).flushWanted_ = true; }
    };
    static const clap_host_state state = { [](const clap_host* host) { self(host).sessionChanged_ = true; } };
    static const clap_host_log log = {
        [](const clap_host*, clap_log_severity severity, const char* text) {
            if (severity >= CLAP_LOG_WARNING)
                std::fprintf(stderr, "sfizz: %s\n", text);
        }
    };
    if (!std::strcmp(id, CLAP_EXT_PARAMS))
        return &params;
    if (!std::strcmp(id, CLAP_EXT_STATE))
        return &state;
    if (!std::strcmp(id, CLAP_EXT_LOG))
        return &log;
    return nullptr;
}

EditorHost& App::editorHost()
{
    return pluginObject_->editorHost();
}

void App::setEditorOpen(bool open)
{
    pluginObject_->setEditorOpen(open);
}

// --- Session

void App::start(const std::string& instrument)
{
    std::string data = sessionPath_.empty() ? std::string() : readSession(sessionPath_);
    savedSession_ = data;
    if (!instrument.empty()) {
        // Replace it in the session, so that the previous one is not loaded first
        Session session;
        session.deserialize(data);
        session.state.files[enumIndex(FileKind::Sfz)] = instrument;
        session.state.controllers.clear();
        session.state.lastKeyswitch = -1;
        data = session.serialize();
        sessionChanged_ = true;
    }
    if (!data.empty()) {
        std::string_view unread = data;
        const clap_istream stream = { &unread, [](const clap_istream* s, void* buffer, uint64_t size) {
                                         auto& left = *static_cast<std::string_view*>(s->ctx);
                                         size = std::min<uint64_t>(size, left.size());
                                         std::memcpy(buffer, left.data(), static_cast<size_t>(size));
                                         left.remove_prefix(static_cast<size_t>(size));
                                         return static_cast<int64_t>(size);
                                     } };
        state_->load(plugin_, &stream);
    }
    openAudio();
}

void App::save()
{
    if (sessionPath_.empty())
        return;
    sessionChanged_ = false;
    std::string data;
    const clap_ostream stream = { &data, [](const clap_ostream* s, const void* buffer, uint64_t size) {
                                     static_cast<std::string*>(s->ctx)->append(static_cast<const char*>(buffer), static_cast<size_t>(size));
                                     return static_cast<int64_t>(size);
                                 } };
    if (!state_->save(plugin_, &stream) || data == savedSession_)
        return;
    if (writeSession(sessionPath_, data))
        savedSession_ = data;
}

void App::update()
{
    if (callbackWanted_.exchange(false))
        plugin_->on_main_thread(plugin_);

    const Clock::time_point now = Clock::now();
    if (now >= nextUpdate_) {
        nextUpdate_ = now + kUpdatePeriod;
        midi_.update();
    }
    if (!audio_.running() && now >= nextRetry_)
        openAudio();

    if (!audio_.running()) {
        // A device which stopped may still have its thread, and only one can take
        // the messages and the changes made in the UI.
        audio_.close();
        MidiMessage message;
        while (midiQueue_.pop(message)) { }
        flushUi();
    }

    if (now >= nextSave_) {
        nextSave_ = now + kSavePeriod;
        if (sessionChanged_)
            save();
    }
}

void App::flushUi()
{
    if (!flushWanted_.exchange(false))
        return;
    const InputEvents none { nullptr, 0 };
    params_->flush(plugin_, &none.list, &outputEvents_);
}

// --- Audio

void App::openAudio()
{
    const bool opened = audio_.open(settings_.audio);
    // Less and less often, because it can take some time
    retryDelay_ = opened ? kMinRetryDelay : std::min(2 * retryDelay_, kMaxRetryDelay);
    nextRetry_ = Clock::now() + retryDelay_;
}

void App::retryAudio()
{
    retryDelay_ = kMinRetryDelay;
    openAudio();
}

void App::prepareAudio(double sampleRate)
{
    sampleRate_ = sampleRate;
    // What was played before, which `activate` stops
    stopWanted_ = false;
    MidiMessage message;
    while (midiQueue_.pop(message)) { }
    plugin_->activate(plugin_, sampleRate, 1, kMaxFrames);
    plugin_->start_processing(plugin_);
}

void App::finishAudio()
{
    plugin_->stop_processing(plugin_);
    plugin_->deactivate(plugin_);
}

// The messages received during the last buffer are played at the same distance
// from each other in this one.
void App::takeMidi(uint32_t frames)
{
    const Clock::time_point now = Clock::now();
    events_.clear();
    uint32_t last = 0;
    MidiMessage message;
    while (events_.size() < kMaxEvents && midiQueue_.pop(message)) {
        const double age = std::chrono::duration<double>(now - message.time).count() * sampleRate_;
        const double time = std::clamp(frames - age, 0.0, frames - 1.0);
        last = std::max(last, static_cast<uint32_t>(time)); // from several ports
        clap_event_midi event {};
        event.header = { sizeof(event), last, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, CLAP_EVENT_IS_LIVE };
        std::copy(message.data.begin(), message.data.end(), event.data);
        events_.push_back(event);
    }
}

void App::renderAudio(float* output, uint32_t frames)
{
    if (stopWanted_.exchange(false))
        plugin_->reset(plugin_);
    if (frames > 0)
        takeMidi(frames);
    size_t next = 0; // of `events_`
    for (uint32_t start = 0; start < frames;) {
        const uint32_t size = std::min(frames - start, kMaxFrames);

        InputEvents in { events_.data() + next, 0 };
        for (; next < events_.size() && events_[next].header.time < start + size; ++next) {
            events_[next].header.time -= start;
            ++in.count;
        }

        float* data[2] = { channels_[0].data(), channels_[1].data() };
        clap_audio_buffer buffer {};
        buffer.data32 = data;
        buffer.channel_count = 2;
        clap_process process {};
        process.steady_time = steadyTime_;
        process.frames_count = size;
        process.audio_outputs = &buffer;
        process.audio_outputs_count = 1;
        process.in_events = &in.list;
        process.out_events = &outputEvents_;
        plugin_->process(plugin_, &process);

        for (uint32_t i = 0; i < size; ++i) {
            output[2 * (start + i)] = data[0][i];
            output[2 * (start + i) + 1] = data[1][i];
        }
        start += size;
        steadyTime_ += size;
    }
}

// --- Settings of the devices

std::string App::currentId(Setting setting) const
{
    switch (setting) {
    case Setting::System:
        return settings_.audio.system;
    case Setting::Output:
        return settings_.audio.device;
    case Setting::BufferSize:
        return std::to_string(settings_.audio.bufferSize);
    case Setting::MidiInput:
        return settings_.midiInput;
    }
    return {};
}

std::string App::nameOf(Setting setting, const std::string& id)
{
    switch (setting) {
    case Setting::System:
        return id.empty() ? "Automatic" : id;
    case Setting::Output:
        return id.empty() ? "System default" : id;
    case Setting::BufferSize:
        return id == "0" ? "Automatic" : id + (id == "64" ? " samples, fastest, may crackle" : id == "2048" ? " samples, slowest, safest"
                                                                                                            : " samples");
    case Setting::MidiInput:
        return id == MidiInputs::kAll ? "All MIDI keyboards" : id == MidiInputs::kNone ? "None"
                                                                                       : MidiInputs::portOf(id);
    }
    return {};
}

std::string App::currentName(Setting setting)
{
    return nameOf(setting, currentId(setting));
}

std::vector<DeviceSettings::Choice> App::choices(Setting setting)
{
    std::vector<Choice> choices;
    const auto add = [&](const std::string& id) {
        const bool known = std::any_of(choices.begin(), choices.end(), [&](const Choice& c) { return c.id == id; });
        if (!known)
            choices.push_back({ id, nameOf(setting, id), id == currentId(setting) });
    };

    switch (setting) {
    case Setting::System:
        add("");
        for (const std::string& name : AudioOutput::systems())
            add(name);
        break;
    case Setting::Output:
        add("");
        for (const std::string& name : audio_.devices())
            add(name);
        break;
    case Setting::BufferSize:
        for (uint32_t size : kBufferSizes)
            add(std::to_string(size));
        break;
    case Setting::MidiInput:
        add(MidiInputs::kAll);
        add(MidiInputs::kNone);
        for (const std::string& name : midi_.ports())
            add(MidiInputs::idOf(name));
        break;
    }
    return choices;
}

void App::choose(Setting setting, const std::string& id)
{
    switch (setting) {
    case Setting::System:
        settings_.audio.system = id;
        settings_.audio.device.clear(); // each system has its own names
        break;
    case Setting::Output:
        settings_.audio.device = id;
        break;
    case Setting::BufferSize:
        settings_.audio.bufferSize = static_cast<uint32_t>(std::strtoul(id.c_str(), nullptr, 10));
        break;
    case Setting::MidiInput:
        settings_.midiInput = id;
        break;
    }
    if (setting == Setting::MidiInput) {
        midi_.choose(id);
    } else {
        retryAudio();
    }
    if (onSettingsChanged)
        onSettingsChanged(settings_);
}

} // namespace sfizz2
