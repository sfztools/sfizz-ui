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
 * Any thread can use it. A value and whether the host has set it change together.
 */
class ControllerValues {
public:
    ControllerValues()
    {
        for (int cc = 0; cc < kNumCCs; ++cc)
            reset(cc, defaults_[cc] = unusedControllerDefault(cc));
    }

    float get(int cc) const { return values_[cc].load(std::memory_order_relaxed).value; }
    /// As the synth when the host sends a controller
    void set(int cc, float value) { values_[cc].store({ value, 1 }, std::memory_order_relaxed); }

    bool isSetByHost(int cc) const { return values_[cc].load(std::memory_order_relaxed).setByHost != 0; }
    /// Call a function with each controller set by the host, and its value
    template <class F>
    void forEachSetByHost(F&& function) const
    {
        for (int cc = 0; cc < kNumCCs; ++cc) {
            const Value current = values_[cc].load(std::memory_order_relaxed);
            if (current.setByHost)
                function(cc, current.value);
        }
    }
    /// The next instrument sets all of them
    void forgetHost()
    {
        for (std::atomic<Value>& value : values_) {
            Value current = value.load(std::memory_order_relaxed);
            while (current.setByHost && !value.compare_exchange_weak(current, { current.value, 0 }, std::memory_order_relaxed)) { }
        }
    }

    /// As the synth does with the MIDI event which resets all the controllers
    void reset()
    {
        for (int cc = 0; cc < kNumCCs; ++cc)
            reset(cc, defaults_[cc].load(std::memory_order_relaxed));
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
            // The audio thread can set it meanwhile, even to the same value: it must then win
            Value current = values_[cc].load(std::memory_order_relaxed);
            const float fallback = used ? instrument.ccDefault[cc] : unusedControllerDefault(cc);
            const bool hasDefault = setByFile.test(cc) || !sfz::isExtendedCC(cc);
            if (hasDefault && !current.setByHost)
                values_[cc].compare_exchange_strong(current, { fallback, 0 }, std::memory_order_relaxed);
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
    /// Without padding, since the atomic operations compare all the bytes
    struct Value {
        float value;
        uint32_t setByHost; // 0 or 1
    };

    void reset(int cc, float value) { values_[cc].store({ value, 0 }, std::memory_order_relaxed); }

    static constexpr uint64_t bitOf(int cc) { return uint64_t(1) << (cc % 64); }

    std::atomic<Value> values_[kNumCCs];
    std::atomic<float> defaults_[kNumCCs];
    // One bit for each controller
    std::atomic<uint64_t> used_[(kNumCCs + 63) / 64] {};
    std::atomic<uint64_t> changed_[(kNumCCs + 63) / 64] {};
};

} // namespace sfizz2
