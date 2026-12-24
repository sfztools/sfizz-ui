// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "InstrumentDescription.h"
#include "Types.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace sfizz2 {

/**
 * @brief The values of all the controllers, for the host and the UI, since the
 *        synth can't be asked at any time. Also which ones have to be notified.
 *
 * Any thread can use it.
 */
class ControllerValues {
public:
    ControllerValues()
    {
        for (int cc = 0; cc < kNumCCs; ++cc)
            values_[cc] = defaults_[cc] = unusedControllerDefault(cc);
    }

    float get(int cc) const { return values_[cc].load(std::memory_order_relaxed); }
    void set(int cc, float value) { values_[cc].store(value, std::memory_order_relaxed); }

    /// As the synth does with the MIDI event which resets all the controllers
    void reset()
    {
        for (int cc = 0; cc < kNumCCs; ++cc)
            set(cc, defaults_[cc].load(std::memory_order_relaxed));
    }

    /// Forget the instrument and what was set
    void clear()
    {
        for (int cc = 0; cc < kNumCCs; ++cc)
            set(cc, unusedControllerDefault(cc));
    }

    /**
     * @brief Take the values of an instrument which was loaded, and notify them
     * @param sameFile whether it is the same file as before. The synth then
     *        keeps what the host set.
     */
    void instrumentLoaded(const InstrumentDescription& instrument, bool sameFile)
    {
        for (int cc = 0; cc < kNumCCs; ++cc) {
            const bool used = instrument.ccUsed.test(cc);
            if (used || !sameFile)
                set(cc, used ? instrument.ccValue[cc] : unusedControllerDefault(cc));
            defaults_[cc].store(used ? instrument.ccDefault[cc] : unusedControllerDefault(cc), std::memory_order_relaxed);
            if (used)
                used_[cc / 64].fetch_or(bitOf(cc), std::memory_order_acq_rel);
            else
                used_[cc / 64].fetch_and(~bitOf(cc), std::memory_order_acq_rel);
        }
        notifyUsed();
    }

    void notify(int cc) { changed_[cc / 64].fetch_or(bitOf(cc), std::memory_order_acq_rel); }
    /// Notify all those which the instrument uses
    void notifyUsed()
    {
        for (size_t i = 0; i < std::size(used_); ++i)
            changed_[i].fetch_or(used_[i].load(std::memory_order_acquire), std::memory_order_acq_rel);
    }

    /// Next controller to notify, which is then forgotten, or -1
    int takeChanged()
    {
        for (int cc = 0; cc < kNumCCs; ++cc) {
            const uint64_t bits = changed_[cc / 64].load(std::memory_order_acquire);
            if (bits == 0) {
                cc |= 63; // go to the next group
            } else if (bits & bitOf(cc)) {
                changed_[cc / 64].fetch_and(~bitOf(cc), std::memory_order_acq_rel);
                return cc;
            }
        }
        return -1;
    }

private:
    static constexpr uint64_t bitOf(int cc) { return uint64_t(1) << (cc % 64); }

    std::atomic<float> values_[kNumCCs];
    std::atomic<float> defaults_[kNumCCs];
    // One bit for each controller
    std::atomic<uint64_t> used_[(kNumCCs + 63) / 64] {};
    std::atomic<uint64_t> changed_[(kNumCCs + 63) / 64] {};
};

} // namespace sfizz2
