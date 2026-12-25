// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of what the core tells about the layout of the samples on the keyboard

#include "core/Core.h"
#include "platform/Filesystem.h"
#include <cstdio>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return false;                                               \
        }                                                               \
    } while (0)

namespace {

using sfizz2::Core;
using sfizz2::FileKind;
using sfizz2::InstrumentDescription;
using sfizz2::KeyLayers;
using sfizz2::KeySpan;

struct Host : sfizz2::Host {
    bool scheduleWork(const void*, uint32_t) override { return true; }
    void log(sfizz2::LogLevel, const char*) override { }
    void sendMessage(const void*, uint32_t) override { }
};

/// Removed at the end
struct Folder {
    fs::path path = fs::temp_directory_path() / ("sfizz-key-map-test-" + std::to_string(std::random_device {}()));
    Folder() { fs::create_directories(path); }
    ~Folder()
    {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

/// A short click, as the engine leaves out the regions without a sample
void writeSample(const fs::path& path)
{
    std::string data("RIFF\x2c\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x44\xac\0\0\x88\x58\1\0\2\0\x10\0data\x08\0\0\0", 44);
    data.append(8, '\x20');
    std::ofstream(path, std::ios::binary) << data;
}

std::shared_ptr<const InstrumentDescription> describe(const std::string& sfz)
{
    const Folder folder;
    writeSample(folder.path / "a.wav");
    std::ofstream(folder.path / "test.sfz", std::ios::binary) << "<global> sample=a.wav\n"
                                                              << sfz;
    Host host;
    Core core(host, Core::Options());
    core.setFile(FileKind::Sfz, pathToUtf8(folder.path / "test.sfz"));
    return core.description();
}

bool isSpan(const KeySpan& span, int low, int high, int root, int keyswitchLow = -1, int keyswitchHigh = -1)
{
    return span.low == low && span.high == high && span.root == root
        && span.keyswitchLow == keyswitchLow && span.keyswitchHigh == keyswitchHigh;
}

bool isLayers(const KeyLayers& layers, int keyswitch, int low, int high, int velocityLayers, int roundRobins)
{
    return layers.keyswitch == keyswitch && layers.low == low && layers.high == high
        && layers.velocityLayers == velocityLayers && layers.roundRobins == roundRobins;
}

bool testSpans()
{
    const auto description = describe(
        "<region> lokey=48 hikey=52 pitch_keycenter=50\n"
        "<region> lokey=48 hikey=52 pitch_keycenter=50 volume=-3\n"
        "<region> lokey=53 hikey=59 pitch_keycenter=70\n"
        "<region> key=36\n"
        // Not heard when a key is pressed
        "<region> key=72 trigger=release\n"
        "<region> key=73 trigger=release_key\n"
        "<region> key=74 sample=*sine\n"
        "<region> hikey=-1 on_locc64=127 on_hicc64=127\n");
    const auto& spans = description->keySpans;
    CHECK(spans.size() == 3);
    CHECK(isSpan(spans[0], 36, 36, 36));
    CHECK(isSpan(spans[1], 48, 52, 50));
    CHECK(isSpan(spans[2], 53, 59, -1));
    CHECK(description->playedKeys.empty()); // no key switches
    CHECK(description->keyLayers.empty());
    return true;
}

bool testLayers()
{
    const auto description = describe(
        // Two microphones, and a noise at all the velocities
        "<region> key=40 hivel=63\n<region> key=40 lovel=64\n"
        "<region> key=40 hivel=63 pan=10\n<region> key=40 lovel=64 pan=10\n"
        "<region> key=40\n"
        // Crossfade
        "<region> key=42 xfout_lovel=40 xfout_hivel=60\n<region> key=42 xfin_lovel=40 xfin_hivel=60\n"
        // Round robins in a layer only
        "<region> lokey=44 hikey=45 hivel=99\n"
        "<region> lokey=44 hikey=45 lovel=100 seq_length=3 seq_position=1\n"
        "<region> lokey=44 hikey=45 lovel=100 seq_length=3 seq_position=2\n"
        "<region> lokey=44 hikey=45 lovel=100 seq_length=3 seq_position=3\n"
        // Random
        "<region> key=47 hirand=0.5\n<region> key=47 lorand=0.5\n");
    const auto& layers = description->keyLayers;
    CHECK(layers.size() == 4);
    CHECK(isLayers(layers[0], -1, 40, 40, 2, 1));
    CHECK(isLayers(layers[1], -1, 42, 42, 2, 1));
    CHECK(isLayers(layers[2], -1, 44, 45, 2, 3));
    CHECK(isLayers(layers[3], -1, 47, 47, 1, 2));
    return true;
}

// The ends of the range of velocities
bool testVelocityBounds()
{
    const auto description = describe(
        // From 1 or from 0 is the same
        "<region> key=40 lovel=1 hivel=63\n<region> key=40 lovel=64\n<region> key=40\n"
        "<region> key=42 lovel=1\n<region> key=42\n"
        // Only the highest one
        "<region> key=44 hivel=126\n<region> key=44 lovel=127 hivel=127\n"
        "<region> key=46 lovel=127 hivel=127 seq_length=2 seq_position=1\n"
        "<region> key=46 lovel=127 hivel=127 seq_length=2 seq_position=2\n");
    const auto& layers = description->keyLayers;
    CHECK(layers.size() == 3);
    CHECK(isLayers(layers[0], -1, 40, 40, 2, 1));
    CHECK(isLayers(layers[1], -1, 44, 44, 2, 1));
    CHECK(isLayers(layers[2], -1, 46, 46, 1, 2));
    return true;
}

bool testKeyswitches()
{
    const auto description = describe(
        "<master> sw_lokey=24 sw_hikey=26\n"
        "<region> sw_last=24 lokey=60 hikey=64 pitch_keycenter=62\n"
        "<region> sw_last=25 lokey=60 hikey=72 pitch_keycenter=62 hivel=63\n"
        "<region> sw_last=25 lokey=60 hikey=72 pitch_keycenter=62 lovel=64\n"
        "<region> sw_lolast=24 sw_hilast=25 key=80\n"
        "<region> sw_lolast=26 sw_hilast=25 key=81\n" // never plays
        "<region> sw_last=26 lokey=70 hikey=71 sample=*sine\n"
        "<region> lokey=90 hikey=91 trigger=release\n");
    const auto& spans = description->keySpans;
    CHECK(spans.size() == 3);
    CHECK(isSpan(spans[0], 60, 64, 62, 24, 24));
    CHECK(isSpan(spans[1], 80, 80, 80, 24, 25));
    CHECK(isSpan(spans[2], 60, 72, 62, 25, 25));
    CHECK(spans[1].selectedBy(25) && !spans[1].selectedBy(26) && !spans[1].selectedBy(-1));
    // With what isn't a sample, but not what never plays
    const auto& played = description->playedKeys;
    CHECK(played.size() == 5);
    CHECK(isSpan(played[0], 90, 91, -1));
    CHECK(isSpan(played[1], 60, 64, -1, 24, 24));
    CHECK(isSpan(played[2], 80, 80, -1, 24, 25));
    CHECK(isSpan(played[3], 60, 72, -1, 25, 25));
    CHECK(isSpan(played[4], 70, 71, -1, 26, 26));
    CHECK(description->keyLayers.size() == 1);
    CHECK(isLayers(description->keyLayers[0], 25, 60, 72, 2, 1));
    return true;
}

} // namespace

int main()
{
    const struct {
        const char* name;
        bool (*run)();
    } tests[] = {
        { "spans", testSpans },
        { "layers", testLayers },
        { "velocity bounds", testVelocityBounds },
        { "key switches", testKeyswitches },
    };
    bool success = true;
    for (const auto& test : tests) {
        const bool passed = test.run();
        std::printf("[%s] %s\n", passed ? "PASS" : "FAIL", test.name);
        success = success && passed;
    }
    return success ? 0 : 1;
}
