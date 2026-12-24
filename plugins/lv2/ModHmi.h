// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Ports.h"
#include <mod-hmi.h>
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace sfizz2 {

struct HmiStatus {
    int activeVoices = 0;
    int maxVoices = 1;
    int rootKey = 60;
};

/// Feedback on the controls of a MOD device: the note name of the Scala root
/// key, the playing voices, and a popup when a file can't be loaded.
class ModHmi {
public:
    ModHmi(const Variant& variant, MOD_HMI_WidgetControl* widget);

    /// Whether a control of the device is assigned to a port. Any thread.
    bool addressed() const { return numAddressed_.load(std::memory_order_acquire) > 0; }

    // Non real-time threads
    void address(uint32_t port, MOD_HMI_Addressing addressing, const MOD_HMI_AddressingInfo* info,
        const HmiStatus& status, uint32_t loadSerial);
    void unaddress(uint32_t port);
    void update(const HmiStatus& status, uint32_t loadSerial, const std::array<FileStatus, kNumFiles>& files);

private:
    // What was last sent to a control
    struct Slot {
        MOD_HMI_Addressing addressing = nullptr;
        uint32_t caps = 0;
        std::string value;
        float indicator = -1.0f;
    };
    void updateSlot(uint32_t port, const HmiStatus& status);

    const Variant& variant_;
    MOD_HMI_WidgetControl* const widget_;
    std::mutex mutex_;
    std::vector<Slot> slots_;
    std::atomic<int> numAddressed_ { 0 };
    uint32_t loadSerial_ = 0;
    std::string failedPaths_[kNumFiles]; // whose popup was shown
};

/// File name without its directory and extension
std::string fileStem(const std::string& path);

} // namespace sfizz2
