// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace sfizz2 {

/**
 * @brief What only the standalone application has, for the UI: its audio and MIDI
 *        devices. Everything runs on the thread of the UI.
 */
class DeviceSettings {
public:
    virtual ~DeviceSettings() = default;

    enum class Setting {
        System, // the way to reach the audio devices, such as ALSA or JACK
        Output,
        BufferSize,
        MidiInput,
    };
    struct Choice {
        std::string id;
        std::string name;
        bool current;
    };

    /// This looks for the devices, so it can take some time
    virtual std::vector<Choice> choices(Setting setting) = 0;
    virtual std::string currentName(Setting setting) = 0;
    virtual void choose(Setting setting, const std::string& id) = 0;

    virtual bool audioRunning() = 0;
    /// What is running, or what went wrong. The details are more technical.
    virtual std::string audioStatus() = 0;
    virtual std::string audioDetails() = 0;
    /// Without waiting for the next time the application tries it
    virtual void retryAudio() = 0;

    virtual std::string midiStatus() = 0;
    virtual bool midiConnected() = 0;
    /// Number of messages received, to show that there are new ones
    virtual size_t midiMessages() = 0;

    /// Cut the sound, such as when a note off was lost
    virtual void stopNotes() = 0;
};

} // namespace sfizz2
