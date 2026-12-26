// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of the MIDI ports of the standalone application, with a virtual device.
// Skipped where the system has no MIDI, or no virtual devices as Windows.

#include "standalone/Midi.h"
#include <libremidi/libremidi.hpp>
#include <cstdio>
#include <thread>

using namespace sfizz2;

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                   \
        }                                                               \
    } while (0)

namespace {

constexpr int kSkipped = 77;

template <class F>
bool waitFor(F&& condition)
{
    for (int i = 0; i < 500; ++i) {
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

} // namespace

int main()
{
    MidiQueue queue;
    MidiInputs inputs(queue);
    std::printf("%s\n", inputs.status().c_str());
    if (inputs.status() == "MIDI is not available")
        return kSkipped;

    libremidi::midi_out device { {}, libremidi::midi1::out_default_configuration() };
    if (device.open_virtual_port("sfizz test") != stdx::error {}) {
        std::printf("No virtual devices\n");
        return kSkipped;
    }

    // It gets listed, but only used if chosen, since it is another program
    std::string name;
    CHECK(waitFor([&] {
        for (const std::string& port : inputs.ports()) {
            if (port.find("sfizz test") != std::string::npos)
                name = port;
        }
        return !name.empty();
    }));
    inputs.update();
    std::printf("%s: %s\n", name.c_str(), inputs.status().c_str());
    CHECK(inputs.status().find(name) == std::string::npos);
    inputs.choose(MidiInputs::idOf(name));
    CHECK(inputs.connected() && inputs.status() == name);

    MidiMessage message;
    while (queue.pop(message)) { } // from the devices closed by this choice
    const auto before = MidiMessage::Clock::now();
    device.send_message(0x92, 60, 100);
    device.send_message(0xc2, 5);
    CHECK(waitFor([&] { return queue.pop(message); }));
    CHECK((message.data == std::array<uint8_t, 3> { 0x92, 60, 100 }));
    CHECK(message.time >= before && message.time <= MidiMessage::Clock::now());
    CHECK(waitFor([&] { return queue.pop(message); }));
    CHECK((message.data == std::array<uint8_t, 3> { 0xc2, 5, 0 }));

    // Unplugged with a key held
    device.close_port();
    device = libremidi::midi_out {};
    CHECK(waitFor([&] {
        inputs.update();
        return inputs.status() == "This keyboard is not connected";
    }));
    bool released = false;
    while (queue.pop(message))
        released = released || message.data == std::array<uint8_t, 3> { 0xb0, 123, 0 };
    CHECK(released && !inputs.connected());

    inputs.choose(MidiInputs::kNone);
    CHECK(inputs.status() == "No keyboard chosen");
    return 0;
}
