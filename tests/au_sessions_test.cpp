// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Loads a session saved by released AU plugins into the installed plugin, and
// checks what it saves again, which is the same as in the VST3 plugin. See
// tests/README.md.

#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

static constexpr int kSkipped = 77;

static CFDataRef readData(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    const std::string text { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    return CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(text.data()), CFIndex(text.size()));
}

static CFPropertyListRef readPropertyList(const char* path)
{
    CFDataRef data = readData(path);
    CFPropertyListRef list = CFPropertyListCreateWithData(nullptr, data, kCFPropertyListImmutable, nullptr, nullptr);
    CFRelease(data);
    return list;
}

int main(int argc, char* argv[])
{
    if (argc != 2 || chdir(argv[1]) != 0) {
        std::fprintf(stderr, "Usage: %s <sessions directory>\n", argv[0]);
        return 1;
    }

    // Hosts find the plugin of a saved session by these codes, they must never change.
    AudioComponentDescription description {};
    description.componentType = 'aumu';
    description.componentSubType = 'samp';
    description.componentManufacturer = 'Sfzt';

    AudioComponent component = AudioComponentFindNext(nullptr, &description);
    if (!component) {
        std::printf("The plugin is not installed, skipping\n");
        return kSkipped;
    }

    AudioUnit unit = nullptr;
    if (AudioComponentInstanceNew(component, &unit) != noErr) {
        std::printf("FAIL: cannot create the plugin\n");
        return 1;
    }

    CFPropertyListRef session = readPropertyList("au/session.aupreset");
    if (!session) {
        std::printf("FAIL: cannot read the session\n");
        return 1;
    }

    OSStatus status = AudioUnitSetProperty(unit, kAudioUnitProperty_ClassInfo,
        kAudioUnitScope_Global, 0, &session, sizeof(session));
    if (status != noErr) {
        std::printf("FAIL: the session was rejected (%d)\n", int(status));
        return 1;
    }

    // The values are normalized, the volume of the session is -6 dB
    AudioUnitParameterValue volume = -1;
    status = AudioUnitGetParameter(unit, 0, kAudioUnitScope_Global, 0, &volume);
    if (status != noErr || std::fabs(volume - 54.0 / 66.0) > 1e-4) {
        std::printf("FAIL: the volume is %f\n", double(volume));
        return 1;
    }

    // The plugin loads the files in the background
    const void* expected = readData("vst3/version5.resaved");
    CFPropertyListRef saved = nullptr;
    bool same = false;
    for (int i = 0; i < 1000 && !same; ++i) {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false);
        if (saved)
            CFRelease(saved);
        saved = nullptr;
        UInt32 size = sizeof(saved);
        status = AudioUnitGetProperty(unit, kAudioUnitProperty_ClassInfo,
            kAudioUnitScope_Global, 0, &saved, &size);
        if (status != noErr || !saved) {
            std::printf("FAIL: cannot save the session (%d)\n", int(status));
            return 1;
        }
        const void* actual = CFDictionaryGetValue(static_cast<CFDictionaryRef>(saved), CFSTR("data"));
        same = expected && actual && CFEqual(expected, actual);
    }
    std::printf("%s: session.aupreset\n", same ? "ok" : "FAIL");
    if (!same) {
        std::printf("  the session saved again is different, got:\n");
        CFShow(saved);
    }

    CFRelease(saved);
    CFRelease(session);
    AudioComponentInstanceDispose(unit);
    return same ? 0 : 1;
}
