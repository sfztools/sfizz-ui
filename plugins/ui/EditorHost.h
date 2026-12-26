// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../core/InstrumentDescription.h"
#include "../core/Types.h"
#include <memory>
#include <string>

namespace sfizz2 {

/// A `Control`, or a MIDI controller
using ParamId = int;
constexpr ParamId kFirstControllerParam = 1000;
constexpr ParamId paramOf(Control control) { return static_cast<ParamId>(control); }
constexpr ParamId paramOfController(int cc) { return kFirstControllerParam + cc; }
constexpr bool isController(ParamId param) { return param >= kFirstControllerParam; }
constexpr int controllerOf(ParamId param) { return param - kFirstControllerParam; }

/// The tabs of the window
enum class Page {
    Controls,
    Settings,
    Devices, // only for the standalone application
};

/// What is kept while the window is closed
struct EditorState {
    Page page = Page::Controls;
    int zoom = 0; // in percent, or 0 for the default of the user
    bool highResolution = false; // whether the controllers are shown from 0 to 1
    bool allSettings = false; // or only the basic ones
};

/**
 * @brief What the UI needs from a plugin format. Everything runs on the thread
 *        of the UI.
 *
 * The UI regularly asks for all the values, and draws what changed.
 */
class EditorHost {
public:
    virtual ~EditorHost() = default;

    virtual const char* formatName() const = 0; // such as "CLAP plugin"

    // Parameters. Those which the plugin lacks are not shown.
    virtual bool hasControl(Control) const { return true; }
    virtual bool acceptsValue(Control, float) const { return true; }
    virtual float value(ParamId param) = 0;
    virtual void beginEdit(ParamId param) = 0;
    virtual void setValue(ParamId param, float value) = 0;
    virtual void endEdit(ParamId param) = 0;

    // Files, empty for the default
    virtual bool hasFile(FileKind) const { return true; }
    virtual std::string file(FileKind kind) = 0;
    virtual void setFile(FileKind kind, const std::string& path) = 0;
    virtual bool fileFailed(FileKind) { return false; } // whether it could not be loaded
    virtual bool loading() { return false; } // whether the instrument is the previous one

    // Instrument, never null. It is another object when something changed.
    virtual std::shared_ptr<const InstrumentDescription> description() = 0;

    // Notes. A velocity of 0 is a note off.
    virtual void note(int key, float velocity) = 0;
    virtual bool keyDown(int key) = 0;
    virtual int keyswitch() = 0; // the current one, or -1

    // Status
    virtual int voices() = 0;
    virtual size_t memory() = 0; // bytes
    virtual int channels() const = 0;
    virtual void levels(float* levels) = 0; // RMS of all the channels
    virtual void takePeaks(float* peaks) = 0; // the highest samples since the last call
};

} // namespace sfizz2
