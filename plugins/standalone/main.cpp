// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "../core/PluginVersion.h"
#include "../platform/Filesystem.h"
#include "../platform/SfizzSettings.h"
#include "../ui/Editor.h"
#include "App.h"
#include "Platform.h"
#include <cstdio>
#include <cstdlib>

using namespace sfizz2;

namespace {

constexpr const char* kSystemKey = "standalone_audio_system";
constexpr const char* kDeviceKey = "standalone_audio_device";
constexpr const char* kBufferSizeKey = "standalone_buffer_size";
constexpr const char* kMidiInputKey = "standalone_midi_input";

App::Settings loadSettings()
{
    SfizzSettings store;
    App::Settings settings;
    settings.audio.system = store.load_or(kSystemKey, "");
    settings.audio.device = store.load_or(kDeviceKey, "");
    settings.audio.bufferSize = static_cast<uint32_t>(std::strtoul(store.load_or(kBufferSizeKey, "0").c_str(), nullptr, 10));
    settings.midiInput = store.load_or(kMidiInputKey, MidiInputs::kAll);
    return settings;
}

void saveSettings(const App::Settings& settings)
{
    SfizzSettings store;
    store.store(kSystemKey, settings.audio.system);
    store.store(kDeviceKey, settings.audio.device);
    store.store(kBufferSizeKey, std::to_string(settings.audio.bufferSize));
    store.store(kMidiInputKey, settings.midiInput);
}

} // namespace

int main(int argc, char* argv[])
{
    std::string instrument;
    for (const std::string& argument : commandLine(argc, argv)) {
        if (argument == "--version") {
            std::printf("sfizz %s\n", PluginVersion);
            return 0;
        }
        if (argument == "--help") {
            std::printf("Usage: sfizz [file.sfz]\n\n"
                        "Play an SFZ instrument, or the last one used. The settings of the last\n"
                        "session are kept.\n");
            return 0;
        }
        std::error_code ec;
        const fs::path path = fs::absolute(utf8ToPath(argument), ec);
        if (ec || !fs::is_regular_file(path, ec)) {
            showError("Cannot open " + argument);
            return 1;
        }
        instrument = pathToUtf8(path);
    }

    if (!Editor::supported()) {
        showError("The window can't be drawn, because Vulkan is not available. Install the Vulkan driver of your graphics card.");
        return 1;
    }

    App app(loadSettings(), sessionPath());
    app.onSettingsChanged = saveSettings;
    app.start(instrument);

    EditorState state;
    if (!app.audioRunning())
        state.page = Page::Devices; // which tells what is wrong
    Editor editor(app.editorHost(), state, &app);
    editor.onTimer = [&app] { app.update(); };
#if !defined(_WIN32) && !defined(__APPLE__)
    editor.usLetter = usLetter;
#endif
    if (!editor.open("sfizz")) {
        showError("Cannot open the window");
        return 1;
    }
    setUpWindow(editor.nativeWindow());
    app.setEditorOpen(true);
    editor.run();
    app.setEditorOpen(false);
    return 0;
}
