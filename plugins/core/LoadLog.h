// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Host.h"
#include <sfizz.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace sfizz2 {

/**
 * @brief Errors and warnings of the synth while it loads an instrument
 *
 * They are received directly, because the log buffer of the synth is too small
 * for an instrument with many files.
 */
class LoadLog {
public:
    /// An instrument whose samples are all missing has as many problems, and the
    /// first ones are enough to understand.
    static constexpr size_t kMaxProblems = 200;

    struct Problem {
        LogLevel level;
        std::string text;
    };

    LoadLog();

    // The synth waits for the threads which read samples when it loads an
    // instrument, so none is left at the end.
    void begin(sfizz_synth_t* synth);
    void end(sfizz_synth_t* synth);

    /// The one which renders meanwhile, whose messages are not about the load. It
    /// must not wait nor allocate.
    void setAudioThread(std::thread::id id) { audioThread_.store(id, std::memory_order_relaxed); }

    // From the last load, without duplicates
    const std::vector<Problem>& problems() const { return problems_; }
    uint32_t count() const { return count_; } // including those over the maximum

private:
    void add(LogLevel level, std::string text);

    struct Deleter {
        void operator()(sfizz_client_t* client) const { sfizz_delete_client(client); }
    };
    std::unique_ptr<sfizz_client_t, Deleter> client_;
    std::atomic<std::thread::id> audioThread_ {};
    std::mutex mutex_; // the threads which read the samples can log too
    std::vector<Problem> problems_;
    std::unordered_set<std::string> known_; // only while loading
    uint32_t count_ = 0;
};

} // namespace sfizz2
