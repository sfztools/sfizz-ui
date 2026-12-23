// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <atomic>
#include <chrono>
#include <thread>

namespace sfizz2 {

/**
 * @brief Mutex whose `try_lock` and `unlock` are wait-free, for the audio
 *        thread. The other threads yield until they get it, then sleep if it is
 *        held for long, such as while an instrument loads.
 */
class SpinMutex {
public:
    bool try_lock() noexcept { return !flag_.test_and_set(std::memory_order_acquire); }
    void lock() noexcept
    {
        for (int i = 0; !try_lock(); ++i) {
            if (i < 100)
                std::this_thread::yield();
            else
                std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }
    void unlock() noexcept { flag_.clear(std::memory_order_release); }

private:
    std::atomic_flag flag_ = ATOMIC_FLAG_INIT;
};

} // namespace sfizz2
