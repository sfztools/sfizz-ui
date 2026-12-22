// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ModHmi.h"

namespace sfizz2 {

static std::string noteName(int key)
{
    static constexpr const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[key % 12] + std::to_string(key / 12 - 1);
}

std::string fileStem(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    const std::string name = path.substr(slash == std::string::npos ? 0 : slash + 1);
    const size_t dot = name.rfind('.');
    return (dot == std::string::npos || dot == 0) ? name : name.substr(0, dot);
}

ModHmi::ModHmi(const Variant& variant, MOD_HMI_WidgetControl* widget)
    : variant_(variant)
    , widget_(widget)
    , slots_(variant.ports.size())
{
}

void ModHmi::updateSlot(uint32_t port, const HmiStatus& status)
{
    Slot& slot = slots_[port];
    if (!slot.addressing)
        return;

    std::string value;
    float indicator = -1.0f;
    const Port& info = variant_.ports[port];
    if (info.role == Port::ControlIn && info.control == Control::ScalaRootKey) {
        value = noteName(status.rootKey);
    } else if (info.role == Port::ActiveVoices) {
        value = std::to_string(status.activeVoices) + "/" + std::to_string(status.maxVoices);
        indicator = std::clamp(static_cast<float>(status.activeVoices) / status.maxVoices, 0.0f, 1.0f);
    } else {
        return; // the host shows the value of the other ports
    }

    if ((slot.caps & MOD_HMI_AddressingCapability_Value) && widget_->set_value && value != slot.value) {
        widget_->set_value(widget_->handle, slot.addressing, value.c_str());
        slot.value = value;
    }
    if ((slot.caps & MOD_HMI_AddressingCapability_Indicator) && widget_->set_indicator && indicator >= 0.0f
        && indicator != slot.indicator) {
        widget_->set_indicator(widget_->handle, slot.addressing, indicator);
        slot.indicator = indicator;
    }
}

void ModHmi::update(const HmiStatus& status, uint32_t loadSerial, const std::array<Core::FileStatus, kNumFiles>& files)
{
    std::lock_guard<std::mutex> lock(mutex_);
    MOD_HMI_Addressing anyAddressing = nullptr;
    for (uint32_t port = 0; port < slots_.size(); ++port) {
        updateSlot(port, status);
        if (!anyAddressing)
            anyAddressing = slots_[port].addressing;
    }

    if (loadSerial == loadSerial_ || !anyAddressing)
        return;
    loadSerial_ = loadSerial;

    static constexpr const char* titles[kNumFiles] = { "SFZ file", "Scala file", "KBM file" };
    const bool canPopup = widget_->size >= MOD_HMI_WIDGETCONTROL_SIZE_POPUP_MESSAGE && widget_->popup_message;
    for (uint32_t k = 0; k < kNumFiles; ++k) {
        const std::string failedPath = files[k].failed ? files[k].path : std::string();
        if (canPopup && !failedPath.empty() && failedPath != failedPaths_[k]) {
            const std::string message = "Cannot load " + fileStem(failedPath);
            widget_->popup_message(widget_->handle, anyAddressing, MOD_HMI_Popup_Style_Normal, titles[k], message.c_str());
        }
        failedPaths_[k] = failedPath;
    }
}

void ModHmi::address(uint32_t port, MOD_HMI_Addressing addressing, const MOD_HMI_AddressingInfo* info,
    const HmiStatus& status, uint32_t loadSerial)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (port >= slots_.size())
        return;
    // A failure from before anything was assigned is not shown out of context.
    if (numAddressed_ == 0)
        loadSerial_ = loadSerial;
    if (!slots_[port].addressing)
        ++numAddressed_;
    slots_[port] = { addressing, info ? static_cast<uint32_t>(info->caps) : 0u, {}, -1.0f };
    updateSlot(port, status);
}

void ModHmi::unaddress(uint32_t port)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (port >= slots_.size() || !slots_[port].addressing)
        return;
    --numAddressed_;
    slots_[port] = {};
}

} // namespace sfizz2
