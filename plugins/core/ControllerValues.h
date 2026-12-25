// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "InstrumentDescription.h"
#include "Types.h"
#include "sfizz/SfzHelpers.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace sfizz2 {

/**
 * @brief The values of all the controllers, for the host and the UI, since the
 *        synth can't be asked at any time. Also which ones have to be notified.
 *
 * Any thread can use it. When the host sets a controller, its bit is written before
 * its value: whoever reads the new value also finds that the host has set it.
 */
class ControllerValues {
public:
    ControllerValues()
    {
        for (int cc = 0; cc < kNumCCs; ++cc)
            values_[cc] = defaults_[cc] = unusedControllerDefault(cc);
    }

    float get(int cc) const { return values_[cc].load(std::memory_order_relaxed); }
    /// As the synth when the host sends a controller
    void set(int cc, float value)
    {
        setByHost_[cc / 64].fetch_or(bitOf(cc), std::memory_order_relaxed);
        values_[cc].store(value, std::memory_order_release);
    }

    bool isSetByHost(int cc) const { return setByHost_[cc / 64].load(std::memory_order_relaxed) & bitOf(cc); }
    /// Call a function with each controller set by the host, and its value
    template <class F>
    void forEachSetByHost(F&& function) const
    {
        for (int cc = 0; cc < kNumCCs; ++cc) {
            if (isSetByHost(cc))
                function(cc, get(cc));
        }
    }
    /// The next instrument sets all of them
    void forgetHost()
    {
        for (std::atomic<uint64_t>& bits : setByHost_)
            bits.store(0, std::memory_order_relaxed);
    }

    /// As the synth does with the MIDI event which resets all the controllers
    void reset()
    {
        forgetHost();
        for (int cc = 0; cc < kNumCCs; ++cc)
            values_[cc].store(defaults_[cc].load(std::memory_order_relaxed), std::memory_order_relaxed);
    }

    /**
     * @brief Take the values of an instrument which was loaded, and notify them
     *
     * As in the synth, those which the host has set stay. The extended controllers, such as the velocity, don't have
     * a default value unless the instrument sets it.
     * @param setByFile Those which the instrument sets
     */
    void instrumentLoaded(const InstrumentDescription& instrument, const BitArray<sfz::config::numCCs>& setByFile)
    {
        for (int cc = 0; cc < kNumCCs; ++cc) {
            const bool used = instrument.ccUsed.test(cc);
            // The audio thread can set it meanwhile: its value must then win
            float value = values_[cc].load(std::memory_order_acquire);
            const float fallback = used ? instrument.ccDefault[cc] : unusedControllerDefault(cc);
            const bool hasDefault = setByFile.test(cc) || !sfz::isExtendedCC(cc);
            if (hasDefault && !isSetByHost(cc))
                values_[cc].compare_exchange_strong(value, fallback, std::memory_order_relaxed);
            defaults_[cc].store(fallback, std::memory_order_relaxed);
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
    std::atomic<uint64_t> setByHost_[(kNumCCs + 63) / 64] {};
    std::atomic<uint64_t> used_[(kNumCCs + 63) / 64] {};
    std::atomic<uint64_t> changed_[(kNumCCs + 63) / 64] {};
};

} // namespace sfizz2
