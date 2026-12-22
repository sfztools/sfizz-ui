// SPDX-License-Identifier: BSD-2-Clause
#pragma once
#include <cstdint>
#include <functional>
#include <memory>

namespace trial {

// What the UI needs from a plugin format. Everything runs on the UI thread.
class EditorHost {
public:
    virtual ~EditorHost() = default;
    virtual float param(int index) = 0;
    virtual void beginEdit(int index) = 0;
    virtual void setParam(int index, float value) = 0;
    virtual void endEdit(int index) = 0;
    virtual void note(int key, float velocity) = 0; // velocity 0 is a note off
    virtual int voices() = 0;
    virtual float level(int channel) = 0;
};

// The plugin window. Sizes are in the units plugin formats use: pixels, or
// points on macOS.
class Editor {
public:
    // False when the UI can't be drawn, such as on Linux without Vulkan. A
    // plugin should then not offer any UI, so that the host shows its own.
    static bool supported();

    explicit Editor(EditorHost& host);
    ~Editor();

    bool attach(void* parent);
    void setSize(uint32_t width, uint32_t height);
    void adjustSize(uint32_t& width, uint32_t& height) const;
    uint32_t width() const;
    uint32_t height() const;

    // Handle of the window, for the formats that ask for it
    void* nativeWindow() const;

    // Linux only: the host must call processEvents when the file descriptor
    // is readable, or regularly.
    int fileDescriptor() const;
    void processEvents();

    std::function<void()> onResizeRequest;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace trial
