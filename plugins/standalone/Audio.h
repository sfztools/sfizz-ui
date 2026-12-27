// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sfizz2 {

/**
 * @brief The audio device of the standalone application
 *
 * It is always used at its own sample rate, and in stereo.
 */
class AudioOutput {
public:
    /// Empty or null for the automatic choice
    struct Settings {
        std::string system;
        std::string device;
        uint32_t bufferSize = 0; // frames
    };

    struct Client {
        virtual ~Client() = default;
        /// Called by `open`, before the first call of `renderAudio`
        virtual void prepareAudio(double sampleRate) = 0;
        /// Called by the audio thread, to write interleaved frames
        virtual void renderAudio(float* output, uint32_t frames) = 0;
        /// Called when `renderAudio` will not be called anymore
        virtual void finishAudio() = 0;
    };

    explicit AudioOutput(Client& client);
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    /// Open a device, after closing the previous one
    /// @return false if there is none, see `details`
    bool open(const Settings& settings);
    void close();
    /// False if it could not be opened, or if it stopped since then
    bool running() const;

    static std::vector<std::string> systems();
    /// The devices of the current system
    std::vector<std::string> devices() const;
    /// For the user, while it runs
    const std::string& status() const { return status_; }
    /// More about it, or why it could not be opened
    const std::string& details() const { return details_; }

private:
    struct Impl;
    bool openDevice(const Settings& settings);

    Client& client_;
    std::unique_ptr<Impl> impl_; // null if no system is available
    std::atomic<bool> running_ { false };
    // When the device last asked for something to play
    std::atomic<std::chrono::steady_clock::duration> lastRender_ {};
    std::string status_;
    std::string details_;
};

} // namespace sfizz2
