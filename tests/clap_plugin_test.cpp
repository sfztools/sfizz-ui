// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of the CLAP plugin through a minimal host. The variants from which the
// VST3 and AU plugins are made are tested here too.

#include "clap/Format.h"
#include "platform/Filesystem.h"
#if defined(SFIZZ2_HAS_PORTAL)
#include "platform/Portal.h"
#include <sys/xattr.h>
#endif
#ifndef _WIN32
#include <sys/stat.h>
#endif
#include <clap/factory/preset-discovery.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return false;                                               \
        }                                                               \
    } while (0)

namespace {

constexpr const char* kStereo = "tools.sfz.sfizz";
constexpr const char* kMulti = "tools.sfz.sfizz.multi";
constexpr clap_id kVolume = 0, kPolyphony = 1, kUnused = 2, kAftertouch = 12, kPitchBend = 13, kCC0 = 14, kBypass = 1000, kLegacyLevels = 1001, kVelocityCurve = 1002;
constexpr uint32_t kFrames = 512;

/// Removed at the end. Several of these tests can run at the same time.
const fs::path& testFolder()
{
    struct Folder {
        fs::path path = fs::temp_directory_path() / ("sfizz-clap-test-" + std::to_string(std::random_device {}()));
        ~Folder()
        {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
    };
    static const Folder folder;
    return folder.path;
}

std::string writeFile(const char* name, const std::string& text)
{
    const fs::path path = testFolder() / name;
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
    return pathToUtf8(path);
}

template <class T>
const T* factory(const char* id) { return static_cast<const T*>(sfizz2::pluginFactory(id)); }

class Host {
public:
    Host(const sfizz2::Format& format, const char* id, bool active = true)
    {
        host_ = { CLAP_VERSION, this, "test", "", "", "", getExtension,
            [](const clap_host*) {}, [](const clap_host*) {},
            [](const clap_host* host) { self(host).callbackRequested = true; } };
        sfizz2::initPlugin(format);
        const auto* plugins = factory<clap_plugin_factory>(CLAP_PLUGIN_FACTORY_ID);
        plugin = plugins->create_plugin(plugins, &host_, id);
        plugin->init(plugin);
        extension(params, CLAP_EXT_PARAMS);
        extension(state, CLAP_EXT_STATE);
        extension(audioPorts, CLAP_EXT_AUDIO_PORTS);
        extension(noteName, CLAP_EXT_NOTE_NAME);
        extension(presetLoad, CLAP_EXT_PRESET_LOAD);
        extension(render, CLAP_EXT_RENDER);
        numChannels = 2 * audioPorts->count(plugin, false);
        for (uint32_t c = 0; c < numChannels; ++c)
            output.emplace_back(8192);
        if (active)
            activate();
    }
    ~Host()
    {
        if (active_) {
            plugin->stop_processing(plugin);
            plugin->deactivate(plugin);
        }
        plugin->destroy(plugin);
    }

    void activate(uint32_t maxFrames = 8192, double sampleRate = 48000.0)
    {
        plugin->activate(plugin, sampleRate, 1, maxFrames);
        plugin->start_processing(plugin);
        active_ = true;
    }

    // Events of the next call to `process` or `flush`
    void note(uint32_t time, int16_t key, double velocity)
    {
        Event event {};
        event.note = { { sizeof(event.note), time, 0, uint16_t(velocity > 0 ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0 }, -1, 0, 0, key, velocity };
        events_.push_back(event);
    }
    void midi(uint32_t time, uint8_t a, uint8_t b, uint8_t c)
    {
        Event event {};
        event.midi = { { sizeof(event.midi), time, 0, CLAP_EVENT_MIDI, 0 }, 0, { a, b, c } };
        events_.push_back(event);
    }
    void param(uint32_t time, clap_id id, double value)
    {
        Event event {};
        event.param = { { sizeof(event.param), time, 0, CLAP_EVENT_PARAM_VALUE, 0 }, id, nullptr, -1, -1, -1, -1, value };
        events_.push_back(event);
    }

    // Render, and return the RMS of the first port
    double process(uint32_t frames = kFrames)
    {
        std::vector<float*> pointers;
        for (auto& channel : output)
            pointers.push_back(channel.data());
        std::vector<clap_audio_buffer> buffers(numChannels / 2);
        for (size_t i = 0; i < buffers.size(); ++i) {
            buffers[i].data32 = &pointers[2 * i];
            buffers[i].channel_count = 2;
        }
        const clap_input_events in = inputEvents();
        clap_process process {};
        process.frames_count = frames;
        process.audio_outputs = buffers.data();
        process.audio_outputs_count = uint32_t(buffers.size());
        process.in_events = &in;
        process.transport = transport;
        process.out_events = &outputEvents_;
        plugin->process(plugin, &process);
        events_.clear();
        return rms(0, 0, frames);
    }
    void flush()
    {
        const clap_input_events in = inputEvents();
        params->flush(plugin, &in, &outputEvents_);
        events_.clear();
    }

    double rms(uint32_t channel, uint32_t begin, uint32_t end) const
    {
        double sum = 0.0;
        for (uint32_t i = begin; i < end; ++i)
            sum += double(output[channel][i]) * output[channel][i];
        return std::sqrt(sum / (end - begin));
    }

    // Until the worker of the plugin is done with its messages
    void settle()
    {
        for (int i = 0; i < 20; ++i) {
            process(64);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (callbackRequested.exchange(false))
            plugin->on_main_thread(plugin);
    }

    double value(clap_id id)
    {
        double value = -1e9;
        params->get_value(plugin, id, &value);
        return value;
    }
    std::string text(clap_id id, double value)
    {
        char text[256] = "";
        params->value_to_text(plugin, id, value, text, sizeof(text));
        return text;
    }
    bool info(clap_id id, clap_param_info& info)
    {
        for (uint32_t i = 0; i < params->count(plugin); ++i) {
            if (params->get_info(plugin, i, &info) && info.id == id)
                return true;
        }
        return false;
    }

    // `load` and `restore` wait until the files are loaded. The other two return
    // at once, as the plugin.
    bool load(const std::string& path)
    {
        callbackRequested = false;
        return beginLoad(path) && waitForCallback();
    }
    bool beginLoad(const std::string& path)
    {
        return presetLoad->from_location(plugin, CLAP_PRESET_DISCOVERY_LOCATION_FILE, path.c_str(), nullptr);
    }
    bool waitForCallback()
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!callbackRequested.exchange(false)) {
            if (std::chrono::steady_clock::now() > end)
                return false;
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        plugin->on_main_thread(plugin);
        return true;
    }
    std::string save()
    {
        std::string data;
        const clap_ostream stream = { &data, [](const clap_ostream* s, const void* buffer, uint64_t size) {
                                         static_cast<std::string*>(s->ctx)->append(static_cast<const char*>(buffer), size);
                                         return int64_t(size);
                                     } };
        return state->save(plugin, &stream) ? data : std::string();
    }
    bool restore(const std::string& data)
    {
        callbackRequested = false;
        return beginRestore(data) && waitForCallback();
    }
    bool beginRestore(const std::string& data)
    {
        std::string left = data;
        const clap_istream stream = { &left, [](const clap_istream* s, void* buffer, uint64_t size) {
                                         auto& source = *static_cast<std::string*>(s->ctx);
                                         size = std::min<uint64_t>(size, source.size());
                                         std::memcpy(buffer, source.data(), size);
                                         source.erase(0, size);
                                         return int64_t(size);
                                     } };
        return state->load(plugin, &stream);
    }

    const clap_plugin* plugin = nullptr;
    const clap_plugin_params* params = nullptr;
    const clap_plugin_state* state = nullptr;
    const clap_plugin_audio_ports* audioPorts = nullptr;
    const clap_plugin_note_name* noteName = nullptr;
    const clap_plugin_preset_load* presetLoad = nullptr;
    const clap_plugin_render* render = nullptr;
    const clap_event_transport* transport = nullptr; // for the next calls to `process`
    uint32_t numChannels = 0;
    std::vector<std::vector<float>> output;

    // What the plugin told
    std::atomic<bool> callbackRequested { false };
    std::atomic<int> loads { 0 };
    int dirty = 0, rescans = 0, remoteChanges = 0, presetsLoaded = 0, presetErrors = 0;

private:
    union Event {
        clap_event_header header;
        clap_event_note note;
        clap_event_midi midi;
        clap_event_param_value param;
    };

    static Host& self(const clap_host* host) { return *static_cast<Host*>(host->host_data); }
    static const void* getExtension(const clap_host*, const char* id)
    {
        static const clap_host_params params = {
            [](const clap_host* host, clap_param_rescan_flags) { ++self(host).rescans; },
            [](const clap_host*, clap_id, clap_param_clear_flags) {},
            [](const clap_host*) {}
        };
        static const clap_host_state state = { [](const clap_host* host) { ++self(host).dirty; } };
        static const clap_host_preset_load presetLoad = {
            [](const clap_host* host, uint32_t, const char*, const char*, int32_t, const char*) { ++self(host).presetErrors; },
            [](const clap_host* host, uint32_t, const char*, const char*) { ++self(host).presetsLoaded; }
        };
        static const clap_host_remote_controls remoteControls = {
            [](const clap_host* host) { ++self(host).remoteChanges; },
            [](const clap_host*, clap_id) {}
        };
        if (!std::strcmp(id, CLAP_EXT_REMOTE_CONTROLS))
            return &remoteControls;
        static const clap_host_log log = { [](const clap_host* host, clap_log_severity, const char* text) {
            if (std::strstr(text, " SFZ file: ")) // loaded, or failed to
                ++self(host).loads;
        } };
        if (!std::strcmp(id, CLAP_EXT_LOG))
            return &log;
        if (!std::strcmp(id, CLAP_EXT_PARAMS))
            return &params;
        if (!std::strcmp(id, CLAP_EXT_STATE))
            return &state;
        if (!std::strcmp(id, CLAP_EXT_PRESET_LOAD))
            return &presetLoad;
        return nullptr;
    }
    template <class T>
    void extension(const T*& pointer, const char* id) { pointer = static_cast<const T*>(plugin->get_extension(plugin, id)); }

    clap_input_events inputEvents()
    {
        return { this,
            [](const clap_input_events* list) { return uint32_t(static_cast<Host*>(list->ctx)->events_.size()); },
            [](const clap_input_events* list, uint32_t index) -> const clap_event_header* { return &static_cast<Host*>(list->ctx)->events_[index].header; } };
    }

    clap_host host_ {};
    std::vector<Event> events_;
    const clap_output_events outputEvents_ { nullptr, [](const clap_output_events*, const clap_event_header*) { return true; } };
    bool active_ = false;
};

// Without an attack or a release, so that the level is known right away
std::string sineSfz()
{
    return writeFile("sine.sfz", "<control> label_cc20=Tone set_cc20=0 label_key60=Middle\n"
                                 "<region> sample=*sine ampeg_attack=0 ampeg_release=0.01 volume_oncc20=-40\n");
}

bool testFactory()
{
    sfizz2::initPlugin(sfizz2::kClapFormat);
    const auto* plugins = factory<clap_plugin_factory>(CLAP_PLUGIN_FACTORY_ID);
    CHECK(plugins->get_plugin_count(plugins) == 2);
    CHECK(!std::strcmp(plugins->get_plugin_descriptor(plugins, 0)->id, kStereo));
    CHECK(!std::strcmp(plugins->get_plugin_descriptor(plugins, 1)->id, kMulti));
    CHECK(!plugins->get_plugin_descriptor(plugins, 2));
    CHECK(factory<void>(CLAP_PRESET_DISCOVERY_FACTORY_ID));
    sfizz2::initPlugin(sfizz2::kVst3Format);
    CHECK(!factory<void>(CLAP_PRESET_DISCOVERY_FACTORY_ID));
    return true;
}

bool testNotes()
{
    Host host(sfizz2::kClapFormat, kStereo);
    CHECK(host.load(sineSfz()));
    CHECK(host.process() == 0.0);

    // At the right time, also when the buffer is longer than the blocks of the synth
    host.note(5000, 69, 1.0);
    host.process(8192);
    CHECK(host.rms(0, 0, 5000) == 0.0);
    CHECK(host.rms(0, 5000, 5100) > 0.05);
    host.note(0, 69, 0.0);
    host.process(4096);
    CHECK(host.process() < 1e-4);

    // The same with MIDI events
    host.midi(0, 0x90, 69, 127);
    CHECK(host.process() > 0.05);
    host.midi(0, 0x80, 69, 0);
    host.process(4096);
    CHECK(host.process() < 1e-4);

    host.note(0, 69, 1.0);
    CHECK(host.process() > 0.05);
    host.plugin->reset(host.plugin);
    host.process();
    CHECK(host.process() < 1e-4);
    return true;
}

bool testParameters()
{
    Host host(sfizz2::kClapFormat, kStereo);
    CHECK(host.load(sineSfz()));
    CHECK(host.rescans > 0 && host.presetsLoaded == 1);
    host.note(0, 69, 1.0);
    host.process();
    const double level = host.process();

    host.param(0, kVolume, -20.0);
    host.process();
    CHECK(std::abs(host.process() / level - 0.1) < 0.01);
    CHECK(host.value(kVolume) == -20.0);
    CHECK(host.text(kVolume, -20.0) == "-20.0 dB");
    host.param(0, kVolume, 0.0);

    // Volume of the instrument
    host.param(0, kCC0 + 20, 0.5);
    host.process(2048);
    CHECK(std::abs(host.process() / level - 0.1) < 0.01);
    CHECK(host.value(kCC0 + 20) == 0.5);
    host.midi(0, 0xb0, 20, 127); // from a keyboard
    host.process(2048);
    CHECK(host.value(kCC0 + 20) == 1.0);

    clap_param_info info;
    CHECK(host.info(kCC0 + 20, info));
    CHECK(!std::strcmp(info.name, "Tone (CC 20)"));
    CHECK(host.info(kCC0 + 511, info));
    CHECK(!std::strcmp(info.name, "Controller 511"));
    CHECK(info.default_value == 0.0);
    CHECK(host.load(writeFile("default.sfz", "<control> set_hdcc20=0.25\n<region> sample=*sine volume_oncc20=-40\n")));
    CHECK(host.info(kCC0 + 20, info));
    CHECK(info.default_value == 0.25 && host.value(kCC0 + 20) == 0.25);
    CHECK(host.load(sineSfz()));
    CHECK(!host.info(kUnused, info));

    CHECK(host.noteName->count(host.plugin) == 1);
    clap_note_name name;
    CHECK(host.noteName->get(host.plugin, 0, &name));
    CHECK(name.key == 60 && !std::strcmp(name.name, "Middle"));
    return true;
}

bool testBypass()
{
    Host host(sfizz2::kClapFormat, kStereo);
    host.note(0, 69, 1.0);
    CHECK(host.process(2048) > 0.01);
    host.param(0, kBypass, 1.0);
    host.process();
    CHECK(host.process() == 0.0);
    host.param(0, kBypass, 0.0);
    host.process();
    host.note(0, 69, 1.0);
    CHECK(host.process(2048) > 0.01);
    return true;
}

bool testOutputs()
{
    Host host(sfizz2::kClapFormat, kMulti);
    CHECK(host.numChannels == 16);
    CHECK(host.load(writeFile("outputs.sfz", "<region> key=60 sample=*sine output=0\n<region> key=61 sample=*sine output=7\n")));
    host.note(0, 61, 1.0);
    host.process(2048);
    CHECK(host.rms(0, 0, 2048) == 0.0);
    CHECK(host.rms(14, 0, 2048) > 0.01);
    CHECK(host.rms(15, 0, 2048) > 0.01);
    return true;
}

bool testSession()
{
    const std::string sfz = sineSfz();
    std::string saved;
    {
        Host host(sfizz2::kClapFormat, kStereo);
        CHECK(host.load(sfz));
        CHECK(host.dirty > 0);
        host.param(0, kVolume, -12.0);
        host.param(0, kPolyphony, 17.0);
        host.param(0, kCC0 + 20, 0.25);
        host.param(0, kCC0 + 300, 0.75); // not used by the instrument
        host.param(0, kPitchBend, 0.5);
        host.param(0, kLegacyLevels, 1.0);
        host.settle(); // these load the instrument again
        saved = host.save();
        CHECK(!saved.empty());
    }
    for (const bool active : { false, true }) {
        Host host(sfizz2::kClapFormat, kStereo, active);
        CHECK(host.restore(saved));
        CHECK(host.value(kVolume) == -12.0);
        CHECK(host.value(kPolyphony) == 17.0);
        CHECK(host.value(kCC0 + 20) == 0.25);
        CHECK(host.value(kCC0 + 300) == 0.75);
        CHECK(host.value(kPitchBend) == 0.5);
        CHECK(host.value(kLegacyLevels) == 1.0);
        CHECK(host.save() == saved);
        if (active)
            host.settle();
        CHECK(host.save() == saved);

        // Invalid data changes nothing
        for (size_t size = 0; size < saved.size(); ++size)
            CHECK(!host.restore(saved.substr(0, size)));
        CHECK(!host.restore(std::string(100, '\xff')));
        CHECK(host.save() == saved);
    }
    return true;
}

bool testVelocityCurve()
{
    // The amplitude is the velocity
    const std::string sfz = writeFile("velocity.sfz", "<region> sample=*sine amp_velcurve_1=0.007874 amp_velcurve_127=1\n");
    Host host(sfizz2::kClapFormat, kStereo);
    CHECK(host.load(sfz));
    const std::string without = host.save();

    const auto level = [&host](double velocity) {
        host.note(0, 60, velocity);
        host.process(2048);
        const double result = host.process(2048);
        host.note(0, 60, 0.0);
        host.midi(0, 0xb0, 120, 0);
        host.process();
        return result;
    };
    const double full = level(1.0);
    CHECK(full > 0.01);
    CHECK(std::abs(level(0.5) / full - 0.5) < 0.02);
    const double lowest = level(1.0 / 127.0);
    CHECK(lowest > 0.0);
    host.param(0, kVelocityCurve, 1.0);
    CHECK(std::abs(level(0.5) / full - 0.125) < 0.02);
    CHECK(std::abs(level(1.0) / full - 1.0) < 0.001);
    CHECK(std::abs(level(1.0 / 127.0) / lowest - 1.0) < 0.001);
    const std::string hard = host.save();
    host.param(0, kVelocityCurve, -1.0);
    CHECK(std::abs(level(0.5) / full - std::cbrt(0.5)) < 0.02);
    // It starts from the lowest velocity, without a gap
    CHECK(std::abs(level(1.0 / 127.0) / lowest - 1.0) < 0.001);
    CHECK(level(1.00001 / 127.0) / full < 0.05);

    // As in the window
    CHECK(host.text(kVelocityCurve, 0.0) == "Linear");
    CHECK(host.text(kVelocityCurve, -0.5) == "Soft 50");
    CHECK(host.text(kVelocityCurve, 1.0) == "Hard 100");
    for (const double curve : { -1.0, -0.5, 0.0, 0.25, 1.0 }) {
        double parsed = 2.0;
        CHECK(host.params->text_to_value(host.plugin, kVelocityCurve, host.text(kVelocityCurve, curve).c_str(), &parsed));
        CHECK(std::abs(parsed - curve) < 1e-6);
    }
    double parsed = 2.0;
    CHECK(host.params->text_to_value(host.plugin, kVelocityCurve, "-30", &parsed) && std::abs(parsed + 0.3) < 1e-6);
    CHECK(!host.params->text_to_value(host.plugin, kVelocityCurve, "", &parsed));

    // Only the sessions which use it need this version of the plugin
    CHECK(without[0] == 6 && hard[0] == 7);
    CHECK(host.restore(hard));
    CHECK(host.value(kVelocityCurve) == 1.0);
    CHECK(host.save() == hard);
    for (size_t size = 0; size < hard.size(); ++size)
        CHECK(!host.restore(hard.substr(0, size)));
    CHECK(host.restore(without));
    CHECK(host.value(kVelocityCurve) == 0.0);
    CHECK(host.save() == without);
    return true;
}

bool testPedal()
{
    // Kept if the host automates it, not if someone plays while saving
    Host host(sfizz2::kClapFormat, kStereo);
    host.midi(0, 0xb0, 64, 127);
    host.process();
    CHECK(host.value(kCC0 + 64) == 1.0);
    const std::string played = host.save();
    host.param(0, kCC0 + 64, 1.0);
    host.process();
    const std::string automated = host.save();

    CHECK(host.restore(played));
    CHECK(host.value(kCC0 + 64) == 0.0);
    CHECK(host.restore(automated));
    CHECK(host.value(kCC0 + 64) == 1.0);
    return true;
}

bool testOtherSession()
{
    // What is not in a session must not come from the one which was open before
    const std::string a = writeFile("session-a.sfz", "<control> set_hdcc21=0.25\n<region> sample=*sine volume_oncc20=-40 volume_oncc21=-10\n");
    const std::string b = writeFile("session-b.sfz", "<region> sample=*sine volume_oncc20=-40 volume_oncc21=-10\n");
    std::string clean[2];
    double level[2];
    for (int i = 0; i < 2; ++i) {
        Host host(sfizz2::kClapFormat, kStereo);
        CHECK(host.load(i == 0 ? a : b));
        clean[i] = host.save();
        host.note(0, 60, 1.0);
        host.process(4096);
        level[i] = host.process(4096);
    }

    Host host(sfizz2::kClapFormat, kStereo);
    for (const int i : { 0, 1, 1, 0, 0 }) {
        CHECK(host.restore(clean[i]));
        CHECK(host.value(kCC0 + 20) == 0.0 && host.value(kCC0 + 21) == (i == 0 ? 0.25 : 0.0));
        CHECK(host.save() == clean[i]);
        host.note(0, 60, 1.0);
        host.process(4096);
        CHECK(std::abs(host.process(4096) / level[i] - 1.0) < 0.01);
        host.param(0, kCC0 + 20, 1.0); // for the next one
        host.param(0, kCC0 + 21, 1.0);
        host.process(4096);
        CHECK(host.process(4096) < 0.1 * level[i]);
    }
    return true;
}

bool testNamesChangeWhenTold()
{
    const std::string sfz = writeFile("told.sfz", "<control> label_cc20=Vibrato set_cc20=127 label_key60=Bell\n<region> sample=*sine volume_oncc20=-6\n");
    Host host(sfizz2::kClapFormat, kStereo);
    clap_param_info before;
    CHECK(host.info(kCC0 + 20, before));

    // The instrument is loaded, but the host was not told to read them again
    host.callbackRequested = false;
    CHECK(host.beginLoad(sfz));
    for (int i = 0; i < 2000 && !host.callbackRequested; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(host.callbackRequested);
    clap_param_info info;
    CHECK(host.info(kCC0 + 20, info));
    CHECK(!std::strcmp(info.name, before.name) && info.default_value == before.default_value && info.flags == before.flags);
    CHECK(host.noteName->count(host.plugin) == 0);

    CHECK(host.waitForCallback());
    CHECK(host.info(kCC0 + 20, info));
    CHECK(!std::strcmp(info.name, "Vibrato (CC 20)") && info.default_value == 1.0);
    CHECK(host.noteName->count(host.plugin) == 1);
    return true;
}

#ifndef _WIN32
bool testLoadInBackground()
{
    // The synth reads this file until the test writes it
    const std::string part = writeFile("slow-part.sfz", "");
    const std::string sfz = writeFile("slow.sfz", "<region> sample=*sine volume_oncc20=-40\n#include \"slow-part.sfz\"\n");
    Host host(sfizz2::kClapFormat, kStereo);
    CHECK(host.load(sfz));
    host.note(0, 60, 1.0);
    host.process(4096);
    const double level = host.process(4096);
    host.param(0, kCC0 + 20, 0.5);
    host.process();
    const std::string saved = host.save();
    CHECK(host.load(sineSfz()));

    fs::remove(utf8ToPath(part));
    CHECK(mkfifo(part.c_str(), 0600) == 0);
    CHECK(host.beginRestore(saved));

    // This doesn't wait for the file either, or the test would stop here
    host.plugin->stop_processing(host.plugin);
    host.plugin->deactivate(host.plugin);
    host.activate(16384, 44100.0);

    // The host already gets the session, but nothing plays
    CHECK(host.value(kCC0 + 20) == 0.5);
    CHECK(host.save() == saved);
    host.process(4096);
    host.note(0, 60, 1.0);
    CHECK(host.process(4096) < 1e-4);
    host.note(0, 60, 0.0);
    host.param(0, kCC0 + 20, 0.0);
    host.process();
    const std::string changed = host.save();
    CHECK(changed != saved);

    std::ofstream(part) << "\n";
    CHECK(host.waitForCallback());
    fs::remove(utf8ToPath(part));
    CHECK(host.value(kCC0 + 20) == 0.0);
    host.process(4096);
    host.note(0, 60, 1.0);
    host.process(4096);
    CHECK(std::abs(host.process(4096) / level - 1.0) < 0.01);

    // What was saved in the meantime has the change too
    CHECK(host.restore(changed));
    CHECK(host.value(kCC0 + 20) == 0.0);
    return true;
}
#endif

bool testMissingFile()
{
    Host host(sfizz2::kClapFormat, kStereo);
    const std::string sfz = writeFile("missing.sfz", "<region> sample=*sine volume_oncc20=-40\n");
    CHECK(host.load(sfz));
    host.param(0, kCC0 + 20, 0.5);
    host.process();
    const std::string saved = host.save();
    fs::remove(utf8ToPath(sfz));

    CHECK(!host.load(sfz));
    CHECK(host.presetErrors == 1);

    // Saving again must not lose what the session was
    CHECK(host.restore(saved));
    CHECK(host.save() == saved);
    return true;
}

bool testSessionWithLegacyLevels()
{
    // The instrument needs another load to get these levels: it must not lose the
    // key switch, nor what a missing instrument was set to.
    const std::string text = "<control> set_cc21=127\n"
                             "<global> sw_lokey=24 sw_hikey=25 sw_default=24 amplitude_oncc21=100\n"
                             "<region> sw_last=24 sample=*sine\n<region> sw_last=25 sample=*silence\n";
    const std::string sfz = writeFile("legacy-session.sfz", text);
    std::string saved;
    {
        Host host(sfizz2::kClapFormat, kStereo);
        CHECK(host.load(sfz));
        host.param(0, kLegacyLevels, 1.0);
        host.settle();
        host.param(0, kCC0 + 20, 0.5);
        host.param(0, kCC0 + 21, 0.0);
        host.note(0, 25, 1.0);
        host.process();
        host.note(0, 25, 0.0);
        host.process();
        saved = host.save();
    }
    for (const bool missing : { false, true }) {
        if (missing)
            fs::remove(utf8ToPath(sfz));
        for (const bool active : { false, true }) {
            Host host(sfizz2::kClapFormat, kStereo, active);
            host.loads = 0;
            CHECK(host.restore(saved));
            if (!active)
                host.activate();
            host.settle();
            CHECK(host.loads == 1);
            CHECK(host.save() == saved);

            // Changed by the user
            for (const double legacy : { 0.0, 1.0 }) {
                host.param(0, kLegacyLevels, legacy);
                host.settle();
            }
            CHECK(host.loads == 3);
            CHECK(host.save() == saved);

            if (missing) { // found again
                writeFile("legacy-session.sfz", text);
                CHECK(host.restore(saved));
                host.settle();
            }
            host.param(0, kCC0 + 21, 1.0);
            host.note(0, 60, 1.0);
            CHECK(host.process(2048) == 0.0);
            host.note(0, 24, 1.0);
            host.note(1, 60, 1.0);
            CHECK(host.process(2048) > 0.01);
            if (missing)
                fs::remove(utf8ToPath(sfz));
        }
    }
    return true;
}

bool testEmptyBuffer()
{
    // The events of a buffer without frames must not be lost
    Host host(sfizz2::kClapFormat, kStereo);
    CHECK(host.load(sineSfz()));
    host.param(0, kVolume, -12.0);
    host.param(0, kCC0 + 20, 0.5);
    host.note(0, 60, 1.0);
    host.process(0);
    CHECK(host.value(kVolume) == -12.0);
    CHECK(host.value(kCC0 + 20) == 0.5);
    CHECK(host.process() > 0.001);
    host.note(0, 60, 0.0);
    host.process(0);
    host.process(4096);
    CHECK(host.process() < 1e-4);
    return true;
}

bool testReset()
{
    Host host(sfizz2::kClapFormat, kStereo);
    CHECK(host.load(writeFile("reset.sfz", "<region> sample=*sine ampeg_release=5\n")));
    host.param(0, kCC0 + 20, 0.5);
    host.note(0, 60, 1.0);
    CHECK(host.process() > 0.01);
    host.plugin->reset(host.plugin);
    CHECK(host.process(2048) < 1e-3); // sfizz fades out quickly
    CHECK(host.process() == 0.0);
    CHECK(host.value(kCC0 + 20) == 0.5);
    host.note(0, 60, 1.0);
    CHECK(host.process() > 0.01);
    return true;
}

bool testIdle()
{
    // The plugin looks for modified files every second, but only calls the host if there is one
    Host host(sfizz2::kClapFormat, kStereo);
    const std::string sfz = sineSfz();
    CHECK(host.load(sfz));
    host.settle();
    host.callbackRequested = false;
    const auto run = [&host] {
        for (int i = 0; i < 24; ++i) // 4 seconds
            host.process(8192);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    };
    run();
    CHECK(!host.callbackRequested);

    std::ofstream(utf8ToPath(sfz), std::ios::app) << "// modified\n";
    fs::last_write_time(utf8ToPath(sfz), fs::last_write_time(utf8ToPath(sfz)) + std::chrono::seconds(2));
    run();
    CHECK(host.callbackRequested);
    return true;
}

bool testTransport()
{
    // The region waits for the beginning of a bar of 4 beats, here half a second each
    Host host(sfizz2::kClapFormat, kStereo);
    CHECK(host.load(writeFile("sync.sfz", "<region> sample=*sine sync_beats=4 ampeg_attack=0\n")));

    clap_event_transport transport {};
    transport.header = { sizeof(transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
    transport.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_TIME_SIGNATURE | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
    transport.tempo = 120.0;
    transport.tsig_num = 4;
    transport.tsig_denom = 4;
    transport.bar_number = 1;
    host.transport = &transport;

    // Two beats before the next bar. The second time, the song has a bar of 3 beats before.
    for (const int barStart : { 4, 3 }) {
        transport.song_pos_beats = CLAP_BEATTIME_FACTOR * (barStart + 2);
        transport.bar_start = CLAP_BEATTIME_FACTOR * barStart;
        const auto process = [&] {
            const double rms = host.process(8000); // a third of a beat
            transport.song_pos_beats += CLAP_BEATTIME_FACTOR / 3;
            return rms;
        };
        process(); // sfizz starts from the position of the previous buffer
        host.note(0, 69, 1.0);
        int count = 0;
        while (count < 10 && process() == 0.0)
            ++count;
        CHECK(count == 5);
        host.plugin->reset(host.plugin);
        host.process(8192);
    }

    // What the host sends must make sense
    transport.tempo = 0.0;
    host.process();
    transport.tempo = std::nan("");
    host.note(0, 69, 1.0);
    host.process();
    CHECK(std::isfinite(host.process()));
    return true;
}

bool testFlushWithoutProcessing()
{
    Host host(sfizz2::kClapFormat, kStereo, false);
    host.param(0, kVolume, -20.0);
    host.param(0, kCC0 + 20, 0.5);
    host.flush();
    CHECK(host.value(kVolume) == -20.0);
    CHECK(host.value(kCC0 + 20) == 0.5);
    host.activate();
    host.process();
    CHECK(host.value(kVolume) == -20.0);
    CHECK(host.value(kCC0 + 20) == 0.5);
    return true;
}

bool testOffline()
{
    // The instrument loads again when the levels change: offline, no note is lost
    Host host(sfizz2::kClapFormat, kStereo);
    CHECK(host.load(sineSfz()));
    CHECK(host.render->set(host.plugin, CLAP_RENDER_OFFLINE));
    for (int i = 0; i < 50; ++i) {
        host.param(0, kLegacyLevels, i % 2);
        host.process(16);
        host.note(0, 69, 1.0);
        CHECK(host.process(256) > 0.01);
        host.note(0, 69, 0.0);
        host.process(2048);
    }
    return true;
}

// The parameters of the VST3 plugin of sfizz 1 have the same index
bool testVst3Format()
{
    Host host(sfizz2::kVst3Format, kStereo);
    clap_param_info info;
    for (uint32_t i = 0; i < 14 + 512; ++i) {
        CHECK(host.params->get_info(host.plugin, i, &info));
        CHECK(info.id == i);
    }
    CHECK(host.info(kUnused, info));
    CHECK(host.info(kVolume, info));
    CHECK(info.min_value == -60.0 && info.max_value == 6.0);
    return true;
}

// The AU plugin of sfizz 1 had values from 0 to 1
bool testAuFormat()
{
    Host host(sfizz2::kAuFormat, kStereo);
    CHECK(host.load(sineSfz()));
    clap_param_info info;
    for (uint32_t i = 0; i < host.params->count(host.plugin); ++i) {
        CHECK(host.params->get_info(host.plugin, i, &info));
        CHECK(info.min_value == 0.0 && info.max_value == 1.0);
        CHECK(info.default_value >= 0.0 && info.default_value <= 1.0);
    }
    host.param(0, kVolume, 60.0 / 66.0);
    host.param(0, kPitchBend, 0.5);
    host.param(0, kPolyphony, 0.0);
    host.param(0, kAftertouch, 0.25);
    host.process();
    CHECK(host.text(kVolume, host.value(kVolume)) == "0.0 dB" || host.text(kVolume, host.value(kVolume)) == "-0.0 dB");
    CHECK(host.text(kPitchBend, host.value(kPitchBend)) == "0.000");
    CHECK(host.text(kPolyphony, host.value(kPolyphony)) == "1");
    CHECK(host.value(kAftertouch) == 0.25);

    // The sessions are the same in all the formats
    Host other(sfizz2::kClapFormat, kStereo);
    CHECK(other.restore(host.save()));
    CHECK(std::abs(other.value(kVolume)) < 1e-4);
    CHECK(other.value(kPolyphony) == 1.0);
    return true;
}

// The VST3 wrapper makes key switches of all the keys which have a name
bool testNoteNames()
{
    const std::string sfz = writeFile("switches.sfz", "<control> label_key60=Middle\n"
                                                      "<global> sw_lokey=24 sw_hikey=25\n<region> sw_last=24 sw_label=Sustain sample=*sine\n");
    for (const sfizz2::Format* format : { &sfizz2::kClapFormat, &sfizz2::kVst3Format }) {
        Host host(*format, kStereo);
        CHECK(host.load(sfz));
        CHECK(host.noteName->count(host.plugin) == (format == &sfizz2::kClapFormat ? 2 : 1));
        clap_note_name name;
        CHECK(host.noteName->get(host.plugin, 0, &name));
        CHECK(name.key == 24 && !std::strcmp(name.name, "Sustain"));
    }
    return true;
}

bool testHiddenParameters()
{
    const std::string sfz = sineSfz(); // uses CC 20
    const auto count = [](Host& host) {
        uint32_t shown = 0;
        clap_param_info info;
        for (uint32_t i = 0; i < host.params->count(host.plugin); ++i)
            shown += host.params->get_info(host.plugin, i, &info) && !(info.flags & CLAP_PARAM_IS_HIDDEN);
        return shown;
    };
    const auto shown = [](Host& host, clap_id id) {
        clap_param_info info;
        return host.info(id, info) && !(info.flags & CLAP_PARAM_IS_HIDDEN);
    };
    for (const sfizz2::Format* format : { &sfizz2::kClapFormat, &sfizz2::kVst3Format }) {
        const bool clap = format == &sfizz2::kClapFormat;
        Host host(*format, kStereo);
        CHECK(shown(host, kVolume) && shown(host, kPitchBend) && shown(host, kBypass));
        CHECK(shown(host, kCC0 + 20) == !clap);
        CHECK(clap || !shown(host, kUnused));

        const int rescans = host.rescans;
        CHECK(host.load(sfz));
        CHECK(host.rescans > rescans);
        CHECK(shown(host, kCC0 + 20));
        CHECK(!shown(host, kCC0 + 21) && !shown(host, kCC0 + 300));
        CHECK(shown(host, kCC0 + 64)); // the sustain pedal
        CHECK(count(host) < 30);

        // They still work: the session keeps them
        host.param(0, kCC0 + 21, 0.5);
        host.process();
        CHECK(host.value(kCC0 + 21) == 0.5);

        // and once set, they stay shown: they may be automated
        const std::string session = host.save();
        CHECK(host.load(writeFile("other.sfz", "<region> sample=*sine volume_oncc22=-10\n")));
        CHECK(shown(host, kCC0 + 21) && shown(host, kCC0 + 22) && !shown(host, kCC0 + 23));
        CHECK(host.load(sfz));
        CHECK(shown(host, kCC0 + 21) && !shown(host, kCC0 + 22));
        {
            Host next(*format, kStereo);
            CHECK(next.restore(session));
            CHECK(shown(next, kCC0 + 21) && !shown(next, kCC0 + 22));
        }

        // The legacy levels use the expression, which keeps its value
        clap_param_info info;
        CHECK(!shown(host, kCC0 + 11));
        CHECK(host.info(kCC0 + 11, info) && info.default_value == 1.0 && host.value(kCC0 + 11) == 1.0);
        host.callbackRequested = false;
        host.param(0, kLegacyLevels, 1.0);
        host.process();
        CHECK(host.waitForCallback());
        CHECK(shown(host, kCC0 + 11));
        CHECK(host.info(kCC0 + 11, info) && info.default_value == 1.0 && host.value(kCC0 + 11) == 1.0);

        // Those of a missing instrument are not known
        CHECK(!host.load(sfz + ".missing"));
        CHECK(shown(host, kCC0 + 21));
    }
    return true;
}

bool testRemoteControls()
{
    Host host(sfizz2::kClapFormat, kStereo);
    const auto* remote = static_cast<const clap_plugin_remote_controls*>(host.plugin->get_extension(host.plugin, CLAP_EXT_REMOTE_CONTROLS));
    CHECK(remote && remote->count(host.plugin) == 1); // the general one

    std::string text = "<region> sample=*sine";
    for (int cc = 20; cc < 30; ++cc)
        text += " amplitude_oncc" + std::to_string(cc) + "=10";
    const int changes = host.remoteChanges;
    CHECK(host.load(writeFile("remote.sfz", text + "\n")));
    CHECK(host.remoteChanges > changes);
    CHECK(remote->count(host.plugin) == 3);
    clap_remote_controls_page pages[3];
    for (uint32_t i = 0; i < 3; ++i) {
        CHECK(remote->get(host.plugin, i, &pages[i]));
        CHECK(pages[i].is_for_preset == (i < 2));
        for (const clap_id id : pages[i].param_ids) {
            clap_param_info info;
            CHECK(id == CLAP_INVALID_ID || (host.info(id, info) && !(info.flags & CLAP_PARAM_IS_HIDDEN)));
        }
    }
    CHECK(!remote->get(host.plugin, 3, &pages[0]));
    CHECK(pages[0].param_ids[0] == kCC0 + 20 && pages[0].param_ids[7] == kCC0 + 27);
    CHECK(pages[1].param_ids[1] == kCC0 + 29 && pages[1].param_ids[2] == CLAP_INVALID_ID);
    CHECK(pages[2].param_ids[0] == kCC0 + 7 && pages[2].param_ids[2] == kVolume);
    CHECK(pages[0].page_id != pages[1].page_id && pages[1].page_id != pages[2].page_id);
    return true;
}

bool testPresetDiscovery()
{
    // Two libraries, and a folder without any instrument
    const fs::path root = testFolder() / "library folders";
    writeFile("library folders/Pianos/Upright/soft.sfz", "<region> sample=*sine\n");
    writeFile("library folders/Drums/kit.Sfz", "<region> sample=*sine\n");
    writeFile("library folders/Pictures/cover.txt", "");
    writeFile("library folders/alone.sfz", "<region> sample=*sine\n");
#ifdef _WIN32
    _wputenv_s(L"SFZ_PATH", root.wstring().c_str());
#else
    setenv("SFZ_PATH", root.c_str(), 1);
#endif

    sfizz2::initPlugin(sfizz2::kClapFormat);
    const auto* discovery = factory<clap_preset_discovery_factory>(CLAP_PRESET_DISCOVERY_FACTORY_ID);
    CHECK(discovery->count(discovery) == 1);

    struct Found {
        std::vector<std::string> extensions, locations, names, plugins;
        std::vector<std::string> libraries; // names
        std::string library, folder; // of the preset
    } found;
    clap_preset_discovery_indexer indexer {};
    indexer.clap_version = CLAP_VERSION;
    indexer.indexer_data = &found;
    indexer.declare_filetype = [](const clap_preset_discovery_indexer* self, const clap_preset_discovery_filetype* type) {
        static_cast<Found*>(self->indexer_data)->extensions.push_back(type->file_extension);
        return true;
    };
    indexer.declare_location = [](const clap_preset_discovery_indexer* self, const clap_preset_discovery_location* location) {
        static_cast<Found*>(self->indexer_data)->locations.push_back(location->location);
        return true;
    };
    indexer.declare_soundpack = [](const clap_preset_discovery_indexer* self, const clap_preset_discovery_soundpack* soundpack) {
        static_cast<Found*>(self->indexer_data)->libraries.push_back(soundpack->name);
        return true;
    };
    clap_preset_discovery_metadata_receiver receiver {};
    receiver.receiver_data = &found;
    receiver.begin_preset = [](const clap_preset_discovery_metadata_receiver* self, const char* name, const char*) {
        static_cast<Found*>(self->receiver_data)->names.push_back(name);
        return true;
    };
    receiver.set_soundpack_id = [](const clap_preset_discovery_metadata_receiver* self, const char* id) {
        static_cast<Found*>(self->receiver_data)->library = id;
    };
    receiver.add_extra_info = [](const clap_preset_discovery_metadata_receiver* self, const char*, const char* value) {
        static_cast<Found*>(self->receiver_data)->folder = value;
    };
    receiver.add_plugin_id = [](const clap_preset_discovery_metadata_receiver* self, const clap_universal_plugin_id* id) {
        static_cast<Found*>(self->receiver_data)->plugins.push_back(id->id);
    };

    const auto* provider = discovery->create(discovery, &indexer, discovery->get_descriptor(discovery, 0)->id);
    CHECK(provider && provider->init(provider));
    CHECK(provider->get_metadata(provider, CLAP_PRESET_DISCOVERY_LOCATION_FILE, sineSfz().c_str(), &receiver));
    CHECK(found.library.empty());
    const auto has = [&](const char* name) { return std::count(found.libraries.begin(), found.libraries.end(), name) == 1; };
    CHECK(has("Pianos") && has("Drums") && !has("Pictures"));
    Found all = found;
    const auto check = [&](const char* file, const fs::path& library, const char* folder) {
        found = {};
        const std::string path = pathToUtf8((root / utf8ToPath(file)).make_preferred());
        return provider->get_metadata(provider, CLAP_PRESET_DISCOVERY_LOCATION_FILE, path.c_str(), &receiver)
            && (library.empty() ? found.library.empty() : utf8ToPath(found.library) == root / library) && found.folder == folder;
    };
    CHECK(check("Pianos/Upright/soft.sfz", "Pianos", "Upright"));
    CHECK(check("Drums/kit.Sfz", "Drums", ""));
    CHECK(check("alone.sfz", "", ""));
    found = all;
    provider->destroy(provider);
    CHECK(found.extensions == std::vector<std::string>({ "sfz" }));
    CHECK(found.names == std::vector<std::string>({ "sine" }));
    CHECK(found.plugins == std::vector<std::string>({ kStereo, kMulti }));
    return true;
}

// An audio thread, while the main one does everything it may do meanwhile
bool testThreads()
{
    Host host(sfizz2::kClapFormat, kStereo);
    const std::string sfz = sineSfz();
    const std::string initial = host.save();
    std::atomic<bool> stop { false };
    std::atomic<bool> bounded { true };

    std::thread audio([&] {
        std::minstd_rand random(1);
        while (!stop) {
            for (uint32_t time = 0; time < kFrames; time += 64) {
                const auto key = int16_t(40 + random() % 40);
                host.note(time, key, (random() % 2) ? 0.8 : 0.0);
                host.param(time, random() % (kCC0 + 128), double(random() % 100) / 100.0);
            }
            host.param(kFrames - 1, kLegacyLevels, double(random() % 2));
            if (!(host.process() < 100.0))
                bounded = false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    bool ok = true;
    for (int i = 0; std::chrono::steady_clock::now() < end; ++i) {
        const std::string saved = host.save();
        ok = ok && !saved.empty();
        if (i % 3 == 0)
            ok = ok && host.beginLoad(sfz);
        else if (i % 3 == 1)
            ok = ok && host.beginRestore(saved);
        else
            ok = ok && host.beginRestore(initial);
        for (uint32_t id = kCC0; id < kCC0 + 128; ++id)
            host.value(id);
        host.noteName->count(host.plugin);
        host.render->set(host.plugin, i % 5 == 0 ? CLAP_RENDER_OFFLINE : CLAP_RENDER_REALTIME);
        // Some of the loads overlap
        if (i % 4 != 0)
            ok = ok && host.waitForCallback();
    }
    stop = true;
    audio.join();
    CHECK(ok && bounded);
    return true;
}

#if defined(SFIZZ2_HAS_PORTAL)
bool testPortalPaths()
{
    const std::string original = writeFile("portal original.sfz", "<region> sample=*sine");
    const std::string shared = writeFile("portal shared.sfz", "<region> sample=*sine");
    const auto setOriginal = [&](const std::string& path) {
        return setxattr(shared.c_str(), "user.document-portal.host-path", path.data(), path.size(), 0) == 0;
    };
    CHECK(sfizz2::readablePath(shared) == shared);
    CHECK(sfizz2::readablePath("").empty()); // cancelled
    if (!setOriginal(original)) {
        std::printf("No extended attributes in the temporary folder\n");
        return true;
    }
    CHECK(sfizz2::readablePath(shared) == original);
    CHECK(setOriginal(original + '\0') && sfizz2::readablePath(shared) == original);
    CHECK(setOriginal(original + ".missing") && sfizz2::readablePath(shared) == shared);
    return true;
}
#endif

} // namespace

int main()
{
    const struct {
        const char* name;
        bool (*run)();
    } tests[] = {
        { "factory", testFactory },
        { "notes", testNotes },
        { "parameters", testParameters },
        { "bypass", testBypass },
        { "outputs", testOutputs },
        { "session", testSession },
        { "velocity curve", testVelocityCurve },
        { "pedal in a session", testPedal },
        { "session with legacy levels", testSessionWithLegacyLevels },
        { "empty buffer", testEmptyBuffer },
        { "reset", testReset },
        { "idle", testIdle },
        { "transport", testTransport },
        { "session after another", testOtherSession },
#ifndef _WIN32
        { "load in the background", testLoadInBackground },
#endif
        { "missing file", testMissingFile },
        { "names change when the host is told", testNamesChangeWhenTold },
        { "parameters without processing", testFlushWithoutProcessing },
        { "offline rendering", testOffline },
        { "VST3 format", testVst3Format },
        { "AU format", testAuFormat },
        { "note names", testNoteNames },
        { "hidden parameters", testHiddenParameters },
        { "remote controls", testRemoteControls },
        { "preset discovery", testPresetDiscovery },
#if defined(SFIZZ2_HAS_PORTAL)
        { "paths of the file dialog", testPortalPaths },
#endif
        { "threads", testThreads },
    };
    int failures = 0;
    for (const auto& test : tests) {
        const bool ok = test.run();
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", test.name);
        std::fflush(stdout);
        failures += !ok;
    }
    return failures ? 1 : 0;
}
