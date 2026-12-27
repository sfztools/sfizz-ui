// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "DeviceSettings.h"
#include "EditorHost.h"
#include "Theme.h"
#include <visage/graphics.h>
#include <visage/ui.h>
#include <visage/widgets.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace sfizz2 {

using visage::Canvas;
using visage::MouseEvent;
using visage::Point;
using Align = visage::Font::Justification;

class ComputerKeyboard;
class InstrumentLibrary;
class Overlay;
class Widget;

/// Settings of the user, which all the plugins share
struct Preferences {
    std::string theme;
    std::string folder; // of the SFZ files
    int zoom = 100; // of a new window, in percent

    void load();
};

/// What the window can show of the instrument
enum class InstrumentStatus {
    Unknown, // the window opened while one was loading
    None, // no file is chosen
    Failed,
    Loaded,
};

/// What all the widgets share
struct Context {
    Context(EditorHost& host, EditorState& state, DeviceSettings* devices)
        : host(host)
        , state(state)
        , devices(devices)
    {
    }

    EditorHost& host;
    EditorState& state;
    DeviceSettings* const devices; // or null
    Preferences preferences; // as last read
    Theme theme;
    std::shared_ptr<const InstrumentDescription> instrument;
    InstrumentStatus status = InstrumentStatus::Unknown; // the previous one while another loads
    bool loading = false; // for long enough to tell it
    float zoom = 1.0f;
    Overlay* overlay = nullptr;
    InstrumentLibrary* library = nullptr;
    ComputerKeyboard* computerKeyboard = nullptr; // only in the standalone application
    // Under the mouse, or -1. Each of them shows it when it is in the other.
    int keyboardKey = -1;
    int keyswitchButton = -1; // its key

    // For the tooltips
    Widget* hovered = nullptr;
    long long hoveredSince = 0;

    // Actions of the window
    std::function<void(FileKind)> chooseFile;
    std::function<void()> createInstrument;
    std::function<void()> chooseUserFolder;
    std::function<void(Page)> showPage;
    std::function<void()> showBrowser; // of the instruments
    std::function<void(int)> setZoom; // also for the next windows
    std::function<void(const std::string&)> setTheme;
};

enum class Weight {
    Regular,
    Medium,
    SemiBold,
};
visage::Font font(Weight weight, float size, float scale = 1.0f);
float textWidth(const std::string& text, const visage::Font& font);
/// The text itself, or its beginning with an ellipsis
std::string elide(const std::string& text, const visage::Font& font, float width);

/// Lines not wider than this. A word which is too long, such as a path, is cut.
std::vector<std::string> wrap(const std::string& text, const visage::Font& font, float width);

const char* pitchClassName(int key); // such as C#
std::string noteName(int key); // such as C#4
/// Number as text, always with a point, whatever the language of the host
std::string decimal(double number, int decimals);
std::string grouped(unsigned number); // such as 1,760

/// Icon made of lines, in a square of the given size
struct Icon {
    const char* path;
    float size;
    float thickness = 1.4f;
};
extern const Icon kIconPrevious, kIconNext, kIconMore, kIconFolder, kIconInfo, kIconWarning, kIconControls, kIconSettings,
    kIconDevices, kIconStop, kIconCheck, kIconDown, kIconUp, kIconLess, kIconReset, kIconCross;

/**
 * @brief Base of all the elements of the UI
 *
 * Unlike those of Visage, its coordinates don't depend on the zoom.
 */
class Widget : public visage::Frame {
public:
    explicit Widget(Context& context)
        : context_(context)
    {
    }
    ~Widget() override;

    void place(float x, float y, float width, float height);
    float w() const { return width() / context_.zoom; }
    float h() const { return height() / context_.zoom; }
    /// Position in the window, or of a mouse event in this widget
    Point origin() const;
    Point at(const MouseEvent& event) const;

    bool hovered() const { return hovered_; }
    virtual std::string tooltip() { return {}; }
    /// What the tooltip is about, in this widget
    virtual visage::Bounds tooltipArea() const { return { 0, 0, w(), h() }; }
    /// Read what the plugin changed
    virtual void refresh() { }

    static void drawText(Canvas& canvas, const std::string& text, Weight weight, float size, Align align,
        float x, float y, float width, float height);
    /// Same, with an ellipsis if there is not enough room
    static void drawElidedText(Canvas& canvas, const std::string& text, Weight weight, float size, Align align,
        float x, float y, float width, float height);

protected:
    virtual void paint(Canvas& canvas) = 0;
    virtual void layout() { }
    virtual void hoverChanged() { }
    virtual void hoverMoved(Point) { }

    const Theme& theme() const { return context_.theme; }
    /// Background and border of what is over the window
    void paintPopupBox(Canvas& canvas) const;
    /// Centered on a point
    void drawIcon(Canvas& canvas, const Icon& icon, float x, float y, float thickness = 1.4f) const;

    Context& context_;

private:
    void draw(Canvas& canvas) final;
    void resized() final { layout(); }
    void mouseEnter(const MouseEvent& event) final;
    void mouseExit(const MouseEvent& event) final;
    void mouseMove(const MouseEvent& event) final;

    bool hovered_ = false;
};

/// Vertical position in contents which are higher than their view
class Scroller {
public:
    void setSizes(float content, float view);
    void show(float top, float bottom);
    float position() const { return position_; }
    bool needed() const { return content_ > view_; }

    // They return true if the position changed or the event was used
    bool scroll(float distance);
    bool wheel(const MouseEvent& event);
    bool press(Point point, float right);
    bool drag(Point point);
    void release() { dragged_ = false; }

    void paint(Canvas& canvas, const Theme& theme, float right) const;

private:
    void moveTo(float position);
    float barHeight() const;

    float position_ = 0.0f;
    float content_ = 0.0f;
    float view_ = 0.0f;
    bool dragged_ = false;
    float dragOffset_ = 0.0f;
};

/// Widget which scrolls. Its `layout` follows the position of the scroller.
class ScrolledWidget : public Widget {
public:
    using Widget::Widget;

protected:
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent&) override { scroller_.release(); }
    bool mouseWheel(const MouseEvent& event) override;

    Scroller scroller_;
};

class IconButton : public Widget {
public:
    IconButton(Context& context, const Icon& icon, std::string tooltip, std::function<void()> action)
        : Widget(context)
        , icon_(icon)
        , tooltip_(std::move(tooltip))
        , action_(std::move(action))
    {
    }
    std::string tooltip() override { return tooltip_; }
    void setTooltip(std::string tooltip) { tooltip_ = std::move(tooltip); }
    /// Whether it looks as if it had nothing to do
    void setDimmed(bool dimmed);

protected:
    void paint(Canvas& canvas) override;
    void mouseDown(const MouseEvent& event) override;

    const Icon icon_;
    std::string tooltip_;
    const std::function<void()> action_;
    bool dimmed_ = false;
};

/// Button with a text, as wide as it needs unless placed otherwise
class TextButton final : public Widget {
public:
    TextButton(Context& context, std::string text, float size, std::function<void()> action);
    /// @return whether it changed, and so the width
    bool setText(const std::string& text);
    float preferredWidth() const;

private:
    void paint(Canvas& canvas) override;
    void mouseDown(const MouseEvent& event) override;

    std::string text_;
    const float size_;
    const std::function<void()> action_;
};

/// Contents of the overlay
class Popup : public Widget {
public:
    using Widget::Widget;
    /// Called once, when it closes
    virtual void closing(bool /*cancelled*/) { }
    virtual void opened() { requestKeyboardFocus(); }
    /// Whether it has the look of a popup: border, background and shadow
    virtual bool framed() const { return true; }
};

/**
 * @brief Covers the window when a popup is open, but for the keyboard
 *
 * Clicking outside of the popup or pressing Escape closes it.
 */
class Overlay : public Widget {
public:
    explicit Overlay(Context& context);

    void open(std::unique_ptr<Popup> popup, float x, float y, float width, float height);
    /// Under the anchor, or above it if there is not enough room or if asked
    void openAt(std::unique_ptr<Popup> popup, const Widget& anchor, float width, float height,
        bool alignRight = false, bool above = false);
    /// Change the height of the open popup, as far as the window allows
    void resizePopup(float height);
    void close(bool cancelled = false);
    bool isOpen() const { return popup_ != nullptr; }
    void refresh() override;

protected:
    void paint(Canvas& canvas) override;
    void mouseDown(const MouseEvent&) override { close(); }
    bool mouseWheel(const MouseEvent&) override { return true; }
    bool keyPress(const visage::KeyEvent& event) override;

private:
    std::unique_ptr<Popup> popup_;
    std::vector<std::unique_ptr<Popup>> closed_; // which may still be handling an event
};

/// List of choices
class Menu : public Popup {
public:
    struct Item {
        std::string text;
        bool selected = false;
        std::function<void()> action;
    };
    Menu(Context& context, std::vector<Item> items);

    static float heightFor(size_t numItems);
    void opened() override;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;
    void hoverChanged() override;
    void hoverMoved(Point point) override;
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent& event) override;
    bool mouseWheel(const MouseEvent& event) override;
    bool keyPress(const visage::KeyEvent& event) override;

    int itemAt(Point point) const;
    void choose(int index);

    std::vector<Item> items_;
    int current_ = -1; // under the mouse, or chosen with the keyboard
    Scroller scroller_;
};

/// Field to type text, which applies with Enter
class TextField : public visage::TextEditor {
public:
    explicit TextField(Context& context);
    void place(float x, float y, float width, float height, float margin = 8);
    void begin(const std::string& text);

protected:
    bool keyPress(const visage::KeyEvent& event) override;
    bool keyRelease(const visage::KeyEvent& event) override;

private:
    Context& context_;
};

/// How a parameter is shown by a slider
struct SliderSpec {
    enum class Kind {
        Controller,
        Volume, // MIDI controller 7, in dB
        Pan, // MIDI controller 10
        Percent,
        Decibels,
        VelocityCurve, // from soft (-1) to hard (1)
    } kind;
    ParamId param;
    std::string label;
    std::string tooltip;
    float labelWidth;
    float valueWidth;
    float fallback; // default value
    float min = 0.0f;
    float max = 1.0f;
    std::string detail = {}; // small text under the label
    std::string labelTooltip = {}; // or the label itself, if it is cut
};

class Slider : public Widget {
public:
    Slider(Context& context, SliderSpec spec);
    ~Slider() override;

    std::string tooltip() override;
    visage::Bounds tooltipArea() const override;
    void refresh() override;
    void setFallback(float value);

    /// Show a field in place of the value
    void editValue();

    bool wheelEnabled = true;
    /// Show what can be done with it, for a click on the right button
    void openMenu();
    /// Edit the next slider (1) or the previous one (-1)
    std::function<void(int)> onEditOther;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent& event) override;
    bool mouseWheel(const MouseEvent& event) override;
    void hoverMoved(Point point) override;
    void hoverChanged() override;

private:
    class ValueField;

    bool isController() const { return spec_.kind == SliderSpec::Kind::Controller; }
    /// Whether there is an arrow to reset it. The others have the menu and the double click.
    bool resettable() const;
    bool overReset(Point point) const { return resettable() && point.x >= w() - kResetWidth; }
    std::string valueText(float value, bool withUnit) const;
    /// Set the value from what the user typed
    void commit(const std::string& text);
    void stopEditing(bool cancelled);

    /// Whether the label has an ellipsis
    bool labelElided() const;
    float trackWidth() const { return std::max(10.0f, w() - spec_.labelWidth - spec_.valueWidth); }
    float valueLeft() const { return std::round(spec_.labelWidth + trackWidth() + 6.0f); }
    static constexpr float kResetWidth = 20.0f;
    /// Position on the track, from 0 to 1
    float position() const;
    void moveTo(float position) { change(spec_.min + position * (spec_.max - spec_.min)); }
    void drag(const MouseEvent& event);
    void change(float value);
    void commitValue(float value);

    SliderSpec spec_;
    std::unique_ptr<ValueField> field_; // created when needed
    bool editing_ = false;
    bool editedInHighResolution_ = false;
    std::string editedText_; // before the user changed it
    float value_ = 0.0f;
    bool valueHovered_ = false;
    bool labelHovered_ = false;
    bool resetHovered_ = false;
    bool dragging_ = false;
    float dragPosition_ = 0.0f; // of the mouse
    float dragOffset_ = 0.0f; // from the mouse to the handle
    long long keepUntil_ = 0; // until when the value of the plugin may be an old one
};

} // namespace sfizz2
