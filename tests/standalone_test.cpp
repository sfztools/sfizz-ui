// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of the standalone application without its window, on the audio device of
// miniaudio which makes no sound.

#include "platform/Filesystem.h"
#include "standalone/App.h"
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

using namespace sfizz2;

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return false;                                               \
        }                                                               \
    } while (0)

namespace {

const fs::path folder = fs::temp_directory_path() / "sfizz-standalone-test";

std::string writeFile(const char* name, const std::string& text)
{
    fs::create_directories(folder);
    std::ofstream(folder / name, std::ios::binary) << text;
    return pathToUtf8(folder / name);
}

App::Settings silentDevice()
{
    App::Settings settings;
    settings.audio.system = "Null";
    settings.midiInput = MidiInputs::kNone;
    return settings;
}

/// Run the application until a condition is true, or for too long
template <class F>
bool waitFor(App& app, F&& condition)
{
    for (int i = 0; i < 500; ++i) {
        app.update();
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

bool isPlaying(App& app)
{
    float levels[2] = {};
    app.editorHost().levels(levels);
    return levels[0] > 0.01f;
}

void sendMidi(App& app, uint8_t a, uint8_t b, uint8_t c)
{
    app.midiQueue().push({ { a, b, c }, MidiMessage::Clock::now() });
}

bool testQueue()
{
    MidiQueue queue;
    MidiMessage message;
    CHECK(!queue.pop(message));
    std::thread writers[2];
    for (uint8_t port = 0; port < 2; ++port) {
        writers[port] = std::thread([&queue, port] {
            for (int i = 0; i < 1000; ++i)
                queue.push({ { port, uint8_t(i >> 7), uint8_t(i & 0x7f) }, {} });
        });
    }
    int next[2] = {};
    bool inOrder = true;
    for (int count = 0; count < 2000;) {
        if (!queue.pop(message))
            continue;
        ++count;
        inOrder = inOrder && message.data[0] < 2 && (message.data[1] << 7 | message.data[2]) == next[message.data[0]]++;
    }
    for (std::thread& writer : writers)
        writer.join();
    CHECK(inOrder);
    CHECK(!queue.pop(message));

    // Full: the new ones are lost
    for (int i = 0; i < 5000; ++i)
        queue.push({ { 0, uint8_t(i >> 7), uint8_t(i & 0x7f) }, {} });
    int count = 0;
    for (; queue.pop(message); ++count)
        CHECK((message.data[1] << 7 | message.data[2]) == count);
    CHECK(count == 2048);
    return true;
}

bool testPlaying(const std::string& sine)
{
    App app(silentDevice(), "");
    app.setEditorOpen(true);
    app.start(sine);
    CHECK(app.audioRunning());
    CHECK(app.audioStatus().find("Working") == 0 && app.audioDetails().find("Null") == 0);
    CHECK(waitFor(app, [&] { return app.editorHost().file(FileKind::Sfz) == sine; }));

    // There is no sound until the instrument is loaded
    CHECK(waitFor(app, [&] {
        sendMidi(app, 0x90, 69, 127);
        return isPlaying(app) && app.editorHost().keyDown(69);
    }));
    sendMidi(app, 0x80, 69, 0);
    CHECK(waitFor(app, [&] { return !isPlaying(app) && !app.editorHost().keyDown(69); }));

    // Without the note off
    sendMidi(app, 0x90, 69, 127);
    CHECK(waitFor(app, [&] { return isPlaying(app); }));
    app.stopNotes();
    CHECK(waitFor(app, [&] { return !isPlaying(app) && !app.editorHost().keyDown(69) && app.editorHost().voices() == 0; }));

    // The keyboard of the window, while the device changes
    app.editorHost().note(60, 0.8f);
    CHECK(waitFor(app, [&] { return isPlaying(app); }));
    for (const char* size : { "64", "4096", "0" }) {
        app.choose(DeviceSettings::Setting::BufferSize, size);
        CHECK(app.audioRunning());
    }
    app.editorHost().note(60, 0.0f);
    CHECK(waitFor(app, [&] { return !isPlaying(app); }));
    app.setEditorOpen(false);
    return true;
}

bool testWithoutDevice(const std::string& sine)
{
    App::Settings settings = silentDevice();
    settings.audio.system = "Missing";
    App app(settings, "");
    app.start("");
    CHECK(!app.audioRunning());
    CHECK(app.audioStatus() == "Not working, trying again" && app.audioDetails() == "Missing is not available");

    // The window still works
    EditorHost& host = app.editorHost();
    host.setFile(FileKind::Sfz, sine);
    host.setValue(paramOf(Control::Polyphony), 32.0f);
    CHECK(waitFor(app, [&] { return host.description()->numRegions == 2; }));
    CHECK(host.value(paramOf(Control::Polyphony)) == 32.0f);

    // Until there is a device
    int changes = 0;
    app.onSettingsChanged = [&](const App::Settings& changed) { changes += changed.audio.system == "Null"; };
    app.choose(DeviceSettings::Setting::System, "Null");
    CHECK(app.audioRunning() && changes == 1);
    app.setEditorOpen(true);
    sendMidi(app, 0x90, 69, 127);
    CHECK(waitFor(app, [&] { return isPlaying(app); }));
    return true;
}

bool testSettings()
{
    App app(silentDevice(), "");
    app.start("");
    using Setting = DeviceSettings::Setting;
    for (Setting setting : { Setting::System, Setting::Output, Setting::BufferSize, Setting::MidiInput }) {
        CHECK(!app.currentName(setting).empty());
        int current = 0;
        for (const DeviceSettings::Choice& choice : app.choices(setting)) {
            CHECK(!choice.name.empty());
            current += choice.current;
            CHECK(!choice.current || choice.name == app.currentName(setting));
        }
        CHECK(current == (setting == Setting::System ? 0 : 1)); // the silent one is not listed
    }

    // Devices which are not there anymore: the default one is used
    app.choose(Setting::Output, "Unplugged");
    CHECK(app.audioRunning() && app.audioStatus().find("Not connected") == 0);
    CHECK(app.currentName(Setting::Output) == "Unplugged");
    app.choose(Setting::MidiInput, MidiInputs::idOf("Unplugged"));
    CHECK(app.currentName(Setting::MidiInput) == "Unplugged");
    std::printf("MIDI: %s\n", app.midiStatus().c_str());

    // Settings which are not valid
    for (const char* id : { "", "all ", "port", "port:" }) {
        App::Settings settings = silentDevice();
        settings.midiInput = id;
        App other(settings, "");
        CHECK(other.currentName(Setting::MidiInput) == "All MIDI keyboards");
    }
    return true;
}

bool testSession(const std::string& sine, const std::string& other)
{
    const std::string session = pathToUtf8(folder / "new" / "standalone.session");
    fs::remove_all(folder / "new");
    {
        App app(silentDevice(), session);
        app.start(sine);
        app.editorHost().setValue(paramOf(Control::Polyphony), 32.0f);
        app.editorHost().setValue(paramOfController(20), 0.25f);
        CHECK(waitFor(app, [&] { return app.editorHost().value(paramOfController(20)) == 0.25f; }));
    }
    CHECK(fs::exists(utf8ToPath(session)));
    {
        App app(silentDevice(), session);
        app.start("");
        CHECK(waitFor(app, [&] { return app.editorHost().file(FileKind::Sfz) == sine; }));
        CHECK(app.editorHost().value(paramOf(Control::Polyphony)) == 32.0f);
        CHECK(app.editorHost().value(paramOfController(20)) == 0.25f);
        // Just before it quits, with a device then without
        app.editorHost().setValue(paramOfController(20), 0.75f);
    }
    for (float value : { 0.75f, 1.0f }) {
        App::Settings settings = silentDevice();
        settings.audio.system = "Missing";
        App app(settings, session);
        app.start("");
        CHECK(app.editorHost().value(paramOfController(20)) == value);
        app.editorHost().setValue(paramOfController(20), 1.0f);
    }
    {
        // Another instrument has its own controllers, but keeps the settings
        App app(silentDevice(), session);
        app.start(other);
        CHECK(waitFor(app, [&] { return app.editorHost().file(FileKind::Sfz) == other; }));
        CHECK(app.editorHost().value(paramOf(Control::Polyphony)) == 32.0f);
        CHECK(waitFor(app, [&] { return app.editorHost().value(paramOfController(20)) == 0.5f; }));
        // Saved while it runs too
        CHECK(waitFor(app, [&] {
            std::ifstream stream(utf8ToPath(session), std::ios::binary);
            const std::string data { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
            return data.find("other.sfz") != std::string::npos;
        }));
    }
    {
        std::ofstream(utf8ToPath(session), std::ios::binary) << "not a session";
        App app(silentDevice(), session);
        app.start("");
        CHECK(app.audioRunning() && app.editorHost().file(FileKind::Sfz).empty());
    }
    return true;
}

} // namespace

int main()
{
    const std::string sine = writeFile("sine.sfz", "<control> label_cc20=Tone set_cc20=0\n"
                                                   "<region> hikey=60 sample=*sine ampeg_release=0.01\n"
                                                   "<region> lokey=61 sample=*sine ampeg_release=0.01\n");
    const std::string other = writeFile("other.sfz", "<control> label_cc20=Tone set_hdcc20=0.5\n<region> sample=*saw volume_oncc20=-6\n");
    const std::pair<const char*, bool> results[] = {
        { "queue", testQueue() },
        { "playing", testPlaying(sine) },
        { "without a device", testWithoutDevice(sine) },
        { "settings", testSettings() },
        { "session", testSession(sine, other) },
    };
    bool success = true;
    for (const auto& [name, passed] : results) {
        std::printf("%s: %s\n", passed ? "Passed" : "FAILED", name);
        success = success && passed;
    }
    return success ? 0 : 1;
}
