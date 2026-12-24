// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <cstdint>

namespace sfizz2 {

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error,
};

/**
 * @brief What the core needs from a plugin format
 */
class Host {
public:
    virtual ~Host() = default;

    /**
     * @brief Have `Core::work` called with a copy of the data in a non real-time
     *        thread. Some hosts do it from this function itself.
     * @return false if it can't be done now, in which case the core tries later
     */
    virtual bool scheduleWork(const void* data, uint32_t size) = 0;

    /// Called by non real-time threads, if `Core::Options::log` is set
    virtual void log(LogLevel level, const char* text) = 0;

    /**
     * @brief Message of the synth to the UI, in OSC format. Only called by the
     *        audio thread between `beginCycle` and `endCycle`.
     */
    virtual void sendMessage(const void* data, uint32_t size) = 0;
};

} // namespace sfizz2
