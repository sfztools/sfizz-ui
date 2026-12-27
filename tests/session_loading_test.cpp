// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of what the audio thread does while another one loads a session

#include "core/Core.h"
#include "platform/Filesystem.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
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

using namespace sfizz2;

struct Host : sfizz2::Host {
    bool scheduleWork(const void*, uint32_t) override { return true; }
    void log(LogLevel, const char*) override { }
    void sendMessage(const void*, uint32_t) override { }
};

/// Removed at the end
struct File {
    const fs::path path = fs::temp_directory_path() / ("sfizz-loading-test-" + std::to_string(std::random_device {}()) + ".sfz");
    explicit File(const char* text) { std::ofstream(path, std::ios::binary) << text; }
    ~File()
    {
        std::error_code ignored;
        fs::remove(path, ignored);
    }
};

/// Run a cycle, and return the RMS of its last half
double cycle(Core& core, const std::function<void()>& sendEvents, bool offline = false)
{
    constexpr uint32_t frames = 1024;
    std::vector<float> left(frames), right(frames);
    float* outputs[] = { left.data(), right.data() };
    core.beginCycle(offline);
    sendEvents();
    core.render(outputs, frames);
    core.endCycle(frames);
    double sum = 0.0;
    for (uint32_t i = frames / 2; i < frames; ++i)
        sum += double(left[i]) * left[i];
    return std::sqrt(2.0 * sum / frames);
}

// The thread which loads the session has not begun when the export does
bool testOffline()
{
    const File file("<region> sample=*sine ampeg_attack=0\n");
    Host host;
    Core core(host, {});
    State state;
    state.files[enumIndex(FileKind::Sfz)] = pathToUtf8(file.path);
    core.beginState(state);
    CHECK(cycle(core, [&core] { core.noteOn(0, 60, 1.0f); }) == 0.0);
    CHECK(core.loadingSession());

    CHECK(cycle(core, [&core] { core.noteOn(0, 60, 1.0f); }, true) > 0.05);
    CHECK(!core.loadingSession());
    CHECK(core.file(FileKind::Sfz).path == state.files[enumIndex(FileKind::Sfz)]);

    // It then has nothing to do
    const uint32_t serial = core.loadSerial();
    core.finishState();
    CHECK(core.loadSerial() == serial);
    CHECK(cycle(core, [] {}, true) > 0.05);
    return true;
}

// Those of MIDI replace the values of the session, as those of the parameters do
bool testMidi()
{
    const File file("<region> sample=*sine ampeg_attack=0 volume_oncc128=-20 volume_oncc129=-40\n");
    State state;
    state.files[enumIndex(FileKind::Sfz)] = pathToUtf8(file.path);
    Settings settings;
    settings.aftertouch = 0.0f;
    settings.pitchBend = 0.0f;

    const auto send = [](Core& core, uint8_t a, uint8_t b, uint8_t c) {
        const uint8_t data[] = { a, b, c };
        core.midi(0, data, sizeof(data));
    };
    // The level of a note, with events while the session loads and others once it is loaded
    const auto level = [&](const std::function<void(Core&)>& during, const std::function<void(Core&)>& after) {
        Host host;
        Core core(host, {});
        core.beginState(state, &settings);
        cycle(core, [&] { during(core); });
        core.finishState();
        cycle(core, [&] { after(core); });
        return cycle(core, [&] { core.noteOn(0, 60, 1.0f); });
    };
    const auto none = [](Core&) {};
    const auto aftertouch = [&send](Core& core) { send(core, 0xd0, 127, 0); };
    const auto bend = [&send](Core& core) { send(core, 0xe0, 127, 127); };
    const auto reset = [&send](Core& core) { send(core, 0xb0, 121, 0); };

    const double plain = level(none, none);
    CHECK(plain > 0.05);
    CHECK(level(none, aftertouch) < 0.1 * plain);
    CHECK(std::abs(level(aftertouch, none) / level(none, aftertouch) - 1.0) < 0.01);
    CHECK(std::abs(level(none, bend) / plain - 1.0) > 0.1);
    CHECK(std::abs(level(bend, none) / level(none, bend) - 1.0) < 0.01);

    settings.aftertouch = 1.0f;
    CHECK(level(none, none) < 0.1 * plain);
    CHECK(std::abs(level(reset, none) / plain - 1.0) < 0.01);
    return true;
}

// The host sets the controllers while an instrument is loaded, to the values that
// they already have
bool testControllers()
{
    InstrumentDescription instrument;
    instrument.ccDefault.fill(0.75f);
    BitArray<sfz::config::numCCs> setByFile;
    for (int cc = 0; cc < kNumCCs; ++cc) {
        instrument.ccUsed.set(cc);
        setByFile.set(cc);
    }

    for (int i = 0; i < 2000; ++i) {
        ControllerValues values;
        std::vector<float> sent;
        for (int cc = 0; cc < kNumCCs; ++cc)
            sent.push_back(values.get(cc));
        std::atomic<bool> ready { false };
        std::thread audio([&] {
            ready = true;
            for (int cc = 0; cc < kNumCCs; ++cc)
                values.set(cc, sent[static_cast<size_t>(cc)]);
        });
        while (!ready) { }
        values.instrumentLoaded(instrument, setByFile);
        audio.join();
        for (int cc = 0; cc < kNumCCs; ++cc)
            CHECK(values.isSetByHost(cc) && values.get(cc) == sent[static_cast<size_t>(cc)]);
    }
    return true;
}

} // namespace

int main()
{
    const struct {
        const char* name;
        bool (*run)();
    } tests[] = {
        { "offline cycle", testOffline },
        { "MIDI while loading", testMidi },
        { "controllers while loading", testControllers },
    };
    int failures = 0;
    for (const auto& test : tests) {
        const bool ok = test.run();
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", test.name);
        failures += !ok;
    }
    return failures ? 1 : 0;
}
