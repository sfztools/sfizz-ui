// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "DeviceSettings.h"
#include "EditorHost.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace sfizz2 {

/**
 * @brief The window of the plugin, or of the standalone application
 *
 * Sizes are in the units plugin formats use: pixels, or points on macOS.
 */
class Editor {
public:
    /// False when the UI can't be drawn, such as on Linux without Vulkan. The
    /// plugin should then not offer any UI, so that the host shows its own.
    static bool supported();

    /// @param devices settings of the standalone application, or null
    Editor(EditorHost& host, EditorState& state, DeviceSettings* devices = nullptr);
    ~Editor();

    bool attach(void* parent);
    void setSize(uint32_t width, uint32_t height);
    void adjustSize(uint32_t& width, uint32_t& height) const;
    uint32_t width() const;
    uint32_t height() const;

    /// Handle of the window, for the formats which ask for it
    void* nativeWindow() const;

    /// Linux only: the host must call `processEvents` when the file descriptor
    /// is readable, or regularly.
    int fileDescriptor() const;
    void processEvents();

    // --- Standalone application, instead of `attach`

    /// Open a window of its own
    bool open(const std::string& title);
    /// Handle the events until the window is closed
    void run();
    /// Called regularly while the window is open
    std::function<void()> onTimer;
    /// The letter at the same place on a US keyboard, or 0 for another key. To set if
    /// Visage doesn't already give those.
    std::function<char(char)> usLetter;

    // --- Plugins

    /// Called when the UI wants the size which `width` and `height` return.
    /// Returns false if the host refuses it.
    std::function<bool()> onResizeRequest;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sfizz2
