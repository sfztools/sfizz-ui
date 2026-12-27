// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The part of the CLAP plugin which concerns the UI: its window, and the values
// which the UI and the host exchange.

#include "ClapPlugin.h"
#include <clap/helpers/host-proxy.hh>
#include <clap/helpers/host-proxy.hxx>
#include <clap/helpers/plugin.hxx>
#include <algorithm>
#include <cstring>

namespace sfizz2 {

using Kind = Parameter::Kind;

// --- Window

namespace {
#if defined(_WIN32)
    constexpr const char* kWindowApi = CLAP_WINDOW_API_WIN32;
#elif defined(__APPLE__)
    constexpr const char* kWindowApi = CLAP_WINDOW_API_COCOA;
#else
    constexpr const char* kWindowApi = CLAP_WINDOW_API_X11;
#endif
} // namespace

bool ClapPlugin::guiIsApiSupported(const char* api, bool isFloating) noexcept
{
    return !isFloating && !std::strcmp(api, kWindowApi) && Editor::supported();
}

bool ClapPlugin::guiGetPreferredApi(const char** api, bool* isFloating) noexcept
{
    *api = kWindowApi;
    *isFloating = false;
    return Editor::supported();
}

bool ClapPlugin::guiCreate(const char* api, bool isFloating) noexcept
{
    if (!guiIsApiSupported(api, isFloating))
        return false;
    editor_ = std::make_unique<Editor>(static_cast<EditorHost&>(*this), editorState_);
    editor_->onResizeRequest = [this] {
        return !_host.canUseGui() || _host.guiRequestResize(editor_->width(), editor_->height());
    };
    uiActive_ = true;
    return true;
}

void ClapPlugin::guiDestroy() noexcept
{
    uiActive_ = false;
#ifdef __linux__
    if (editorFd_ >= 0)
        _host.posixFdSupportUnregister(editorFd_);
    if (editorTimer_ != CLAP_INVALID_ID)
        _host.timerSupportUnregister(editorTimer_);
    editorFd_ = -1;
    editorTimer_ = CLAP_INVALID_ID;
#endif
    editor_.reset();
}

bool ClapPlugin::guiSetParent(const clap_window* window) noexcept
{
    if (!editor_ || !editor_->attach(window->ptr))
        return false;
#ifdef __linux__
    const int fd = editor_->fileDescriptor();
    if (fd >= 0 && _host.canUsePosixFdSupport() && _host.posixFdSupportRegister(fd, CLAP_POSIX_FD_READ | CLAP_POSIX_FD_ERROR))
        editorFd_ = fd;
    else if (!_host.canUseTimerSupport() || !_host.timerSupportRegister(16, &editorTimer_))
        return false;
#endif
    return true;
}

bool ClapPlugin::guiGetResizeHints(clap_gui_resize_hints_t* hints) noexcept
{
    *hints = {};
    hints->can_resize_horizontally = true;
    hints->can_resize_vertically = true;
    return true;
}

bool ClapPlugin::guiAdjustSize(uint32_t* width, uint32_t* height) noexcept
{
    if (editor_)
        editor_->adjustSize(*width, *height);
    return editor_ != nullptr;
}

bool ClapPlugin::guiSetSize(uint32_t width, uint32_t height) noexcept
{
    if (editor_)
        editor_->setSize(width, height);
    return editor_ != nullptr;
}

bool ClapPlugin::guiGetSize(uint32_t* width, uint32_t* height) noexcept
{
    if (!editor_)
        return false;
    *width = editor_->width();
    *height = editor_->height();
    return true;
}

#ifdef __linux__
void ClapPlugin::onPosixFd(int, clap_posix_fd_flags_t) noexcept
{
    if (editor_)
        editor_->processEvents();
}

void ClapPlugin::onTimer(clap_id) noexcept
{
    if (editor_)
        editor_->processEvents();
}
#endif

// --- Host of the UI

bool ClapPlugin::hasControl(Control control) const
{
    const bool offline = control == Control::FreewheelingSampleQuality || control == Control::FreewheelingOscillatorQuality;
    return format_.offlineRendering || !offline;
}

float ClapPlugin::value(ParamId param)
{
    if (isController(param))
        return core_->controllerValue(controllerOf(param));
    const Parameter* parameter = parameterOf(param);
    return parameter ? values_[indexOf(*parameter)].load(std::memory_order_relaxed) : 0.0f;
}

void ClapPlugin::beginEdit(ParamId param)
{
    sendUiEvent({ UiEvent::BeginEdit, parameterOf(param), 0, 0.0f });
}

void ClapPlugin::setValue(ParamId param, float value)
{
    const Parameter* parameter = parameterOf(param);
    if (parameter)
        value = std::clamp(value, static_cast<float>(parameter->min), static_cast<float>(parameter->max));
    if (parameter && parameter->kind != Kind::Controller)
        values_[indexOf(*parameter)].store(value, std::memory_order_relaxed);
    sendUiEvent({ UiEvent::Value, parameter, 0, value });
}

void ClapPlugin::endEdit(ParamId param)
{
    sendUiEvent({ UiEvent::EndEdit, parameterOf(param), 0, 0.0f });
}

void ClapPlugin::note(int key, float velocity)
{
    sendUiEvent({ UiEvent::Note, nullptr, key, velocity });
}

std::string ClapPlugin::file(FileKind kind)
{
    const std::string* pending = uiQueue_.pendingFile(kind, core_->loadSerial());
    return pending ? *pending : core_->file(kind).path;
}

void ClapPlugin::setFile(FileKind kind, const std::string& path)
{
    uiQueue_.sendFile(kind, path, core_->loadSerial());
    requestUiFlush();
}

bool ClapPlugin::fileFailed(FileKind kind)
{
    const bool pending = uiQueue_.pendingFile(kind, core_->loadSerial()) != nullptr;
    return !pending && ((core_->failedFiles() >> enumIndex(kind)) & 1);
}

bool ClapPlugin::loading()
{
    return core_->loadingSession() || uiQueue_.pendingFile(FileKind::Sfz, core_->loadSerial());
}

void ClapPlugin::levels(float* levels)
{
    for (int c = 0; c < 2 * numOutputs_; ++c)
        levels[c] = levels_[c].load(std::memory_order_relaxed);
}

void ClapPlugin::sendUiEvent(const UiEvent& event)
{
    uiQueue_.send(event);
    requestUiFlush();
}

void ClapPlugin::requestUiFlush()
{
    if (_host.canUseParams())
        _host.paramsRequestFlush();
    else
        _host.requestProcess();
}

// In the same threads as `paramsFlush`
void ClapPlugin::handleUiEvents(const clap_output_events* out)
{
    const auto onFile = [this](FileKind kind, const std::string& path) {
        core_->requestFile(kind, path.c_str(), path.size());
    };
    const auto onEvent = [this, out](const UiEvent& event) {
        if (event.type == UiEvent::Note) {
            if (event.value > 0.0f)
                core_->noteOn(0, event.key, event.value);
            else
                core_->noteOff(0, event.key, 0.0f);
        } else if (event.parameter) {
            if (event.type == UiEvent::Value)
                setParameter(0, *event.parameter, event.value);
            tellHost(event, out);
        }
    };
    uiQueue_.receive(onFile, onEvent);
}

// So that the host records what the user does to a parameter
void ClapPlugin::tellHost(const UiEvent& event, const clap_output_events* out) const
{
    if (event.type == UiEvent::Value) {
        clap_event_param_value change {};
        change.header = { sizeof(change), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        change.param_id = event.parameter->id;
        change.note_id = change.port_index = change.channel = change.key = -1;
        change.value = hostValue(*event.parameter, event.value);
        out->try_push(out, &change.header);
        return;
    }
    clap_event_param_gesture gesture {};
    const auto type = static_cast<uint16_t>(event.type == UiEvent::BeginEdit ? CLAP_EVENT_PARAM_GESTURE_BEGIN : CLAP_EVENT_PARAM_GESTURE_END);
    gesture.header = { sizeof(gesture), 0, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
    gesture.param_id = event.parameter->id;
    out->try_push(out, &gesture.header);
}

} // namespace sfizz2
