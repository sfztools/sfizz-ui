// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace sfizz2 {

/// A MIDI message without the system exclusive ones, and when it was received
struct MidiMessage {
    using Clock = std::chrono::steady_clock;
    std::array<uint8_t, 3> data;
    Clock::time_point time;
};

/**
 * @brief The messages from the threads of the MIDI ports to the audio thread
 */
class MidiQueue {
public:
    /// Any thread but the audio one. The message is lost if the queue is full.
    void push(const MidiMessage& message)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const size_t write = write_.load(std::memory_order_relaxed);
        if (write - read_.load(std::memory_order_acquire) == messages_.size())
            return;
        messages_[write % messages_.size()] = message;
        write_.store(write + 1, std::memory_order_release);
    }

    /// Audio thread, or another one while there is none
    bool pop(MidiMessage& message)
    {
        const size_t read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire))
            return false;
        message = messages_[read % messages_.size()];
        read_.store(read + 1, std::memory_order_release);
        return true;
    }

    /// Number of messages since the beginning
    size_t received() const { return write_.load(std::memory_order_relaxed); }

private:
    std::array<MidiMessage, 2048> messages_; // a power of 2, since positions wrap around
    std::mutex mutex_; // of the writers
    std::atomic<size_t> write_ { 0 };
    std::atomic<size_t> read_ { 0 };
};

/**
 * @brief The MIDI ports from which the standalone application receives
 *
 * Where the system allows it, other programs can also connect themselves to a
 * port named "sfizz".
 */
class MidiInputs {
public:
    /// @param choice see `choose`
    explicit MidiInputs(MidiQueue& queue, const std::string& choice = kAll);
    ~MidiInputs();
    MidiInputs(const MidiInputs&) = delete;
    MidiInputs& operator=(const MidiInputs&) = delete;

    static constexpr const char* kAll = "all"; // all the devices, but not the other programs
    static constexpr const char* kNone = "none";
    /// The choice of a single port, by its name
    static std::string idOf(const std::string& name) { return kPortPrefix + name; }
    /// The opposite, or empty if it is not the choice of a port
    static std::string portOf(const std::string& id);
    static bool isChoice(const std::string& id) { return id == kAll || id == kNone || !portOf(id).empty(); }

    /// @param id `kAll`, `kNone` or that of a port
    void choose(const std::string& id);
    /// To be called regularly, since devices come and go
    void update();

    /// The names of the ports, connected or not
    std::vector<std::string> ports() const;
    /// For the user: the connected ports, or why there is none
    const std::string& status() const { return status_; }
    bool connected() const;

private:
    static constexpr const char* kPortPrefix = "port:";

    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string status_;
};

} // namespace sfizz2
