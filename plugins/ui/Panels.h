// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "KeyboardLayout.h"
#include "Widgets.h"
#include <bitset>

namespace sfizz2 {

/// Logo, instrument, file buttons, counts and tabs
class TitleBar : public Widget {
public:
    explicit TitleBar(Context& context);
    ~TitleBar() override;
    void refresh() override;
    void openBrowser();

protected:
    void paint(Canvas& canvas) override;
    void layout() override;

private:
    class NameButton;
    class Tab;
    class ProblemsButton;
    class Logo;

    void openFileMenu();
    void openDetails();
    void openAbout();
    void openProblems();
    std::vector<int> changedControllers() const;
    float defaultOf(int cc) const;
    void resetControllers();

    std::string file_;
    bool failed_ = false;
    bool loading_ = false;
    InstrumentStatus status_ = InstrumentStatus::Loaded;
    std::string counts_;
    std::shared_ptr<const InstrumentDescription> instrument_;
    IconButton fileMenu_;
    IconButton info_;
    std::unique_ptr<Logo> logo_;
    std::unique_ptr<NameButton> name_;
    std::unique_ptr<ProblemsButton> problems_;
    std::vector<std::unique_ptr<Tab>> tabs_;
};

/// Range of the controls, volume, pan, voices and levels
class OutputRow : public Widget {
public:
    explicit OutputRow(Context& context);
    ~OutputRow() override;
    void refresh() override;
    std::string tooltip() override;
    visage::Bounds tooltipArea() const override;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;
    void hoverMoved(Point point) override;

private:
    class RangeButton;

    std::unique_ptr<RangeButton> range_;
    IconButton stop_; // only in the standalone application
    Slider volume_;
    Slider pan_;
    std::shared_ptr<const InstrumentDescription> instrument_;
    InstrumentStatus status_ = InstrumentStatus::Loaded;
    bool hasControls_ = false;
    int voices_ = -1;
    std::vector<float> levels_;
    std::vector<float> newLevels_;
    std::vector<long long> clippingUntil_; // time of each channel, or 0
    bool overMeters_ = false; // the mouse
};

/// Tells what to do when no instrument is loaded
class StatusPanel : public Widget {
public:
    explicit StatusPanel(Context& context);
    void refresh() override;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;

private:
    void update();
    float top() const; // of the text

    InstrumentStatus status_ = InstrumentStatus::Loaded;
    std::string file_;
    std::shared_ptr<const InstrumentDescription> instrument_; // another one after each load
    bool exists_ = false;
    std::vector<std::unique_ptr<TextButton>> buttons_;
};

/// The controllers of the instrument, over its image
class ControlsPanel : public ScrolledWidget {
public:
    explicit ControlsPanel(Context& context);
    ~ControlsPanel() override;
    void refresh() override;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;

private:
    struct Background;
    void instrumentChanged();
    void editValue(int index);
    float labelWidth() const;

    std::shared_ptr<const InstrumentDescription> instrument_;
    std::vector<std::unique_ptr<Slider>> sliders_;
    int columns_ = 1;
    float longestLabel_ = 0.0f; // in the first column
    std::unique_ptr<Background> background_;
    StatusPanel status_;
    std::unique_ptr<Widget> veil_; // while another instrument loads
};

/// The settings of the plugin, or the devices of the standalone application
class SettingsPanel : public ScrolledWidget {
public:
    SettingsPanel(Context& context, Page page);
    ~SettingsPanel() override;
    void refresh() override;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;

private:
    struct Row;
    struct Group;
    void addSettings();
    void addDevices();
    bool isShown(const Group& group) const;
    /// Settings which are not shown and have another value than the default one
    int numHiddenChanges() const;

    float fieldWidth_;
    std::vector<Group> groups_;
    TextButton more_; // or less
    TextButton retry_;
    const bool hasMore_;
    bool noSound_ = false; // only for the devices
};

/// Key switches of the instrument: all of them, or the first ones and a button
/// which shows the others in a grid
class KeyswitchStrip : public Widget {
public:
    explicit KeyswitchStrip(Context& context);
    ~KeyswitchStrip() override;
    void refresh() override;
    std::string tooltip() override;
    visage::Bounds tooltipArea() const override;
    float preferredHeight() const;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent& event) override;
    bool mouseWheel(const MouseEvent& event) override;
    void hoverChanged() override;
    void hoverMoved(Point point) override;

private:
    // Buttons which are not the index of a key switch
    static constexpr int kNone = -1;
    static constexpr int kMore = -2; // or less

    bool paged() const;
    bool expanded() const;
    /// Position of the button of a key switch. It can be out of the grid.
    visage::Bounds bounds(int button) const;
    int buttonAt(Point point) const;
    void setHoveredButton(int button);
    void paintButton(Canvas& canvas, int button) const;
    void release();

    std::shared_ptr<const InstrumentDescription> instrument_;
    std::vector<int> keys_;
    int current_ = -1; // key
    int first_ = 0; // shown in the strip
    bool expanded_ = false;
    Scroller scroller_; // of the grid
    float wheel_ = 0.0f; // turned since the last page of the strip
    int hoveredButton_ = kNone;
    int hoveredKey_ = -1; // in the keyboard
    int pressedKey_ = -1;
};

class Keyboard : public Widget {
public:
    explicit Keyboard(Context& context);
    ~Keyboard() override;
    void refresh() override;
    std::string tooltip() override;
    visage::Bounds tooltipArea() const override;

protected:
    void paint(Canvas& canvas) override;
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent& event) override;
    void hoverMoved(Point point) override;
    void hoverChanged() override;

private:
    KeyboardLayout keyLayout() const;
    int keyAt(Point point) const;
    float keysTop() const;
    void updateRanges();
    void paintRanges(Canvas& canvas);
    int highlightedKey() const;
    void updateHoveredKey();
    /// Whether nothing plays until a key switch is chosen
    bool waiting() const;
    void press(Point point);
    void release();

    std::shared_ptr<const InstrumentDescription> instrument_;
    int firstKey_ = 12;
    int endKey_ = 120;
    int current_ = -1; // key switch
    int hoveredButton_ = -1; // key of the one of the strip
    InstrumentStatus status_ = InstrumentStatus::Loaded;
    /// Of the samples which play with the current key switch
    struct Range {
        KeySpan span;
        size_t row;
    };
    std::vector<Range> ranges_;
    std::bitset<128> playable_; // with the current key switch
    std::bitset<128> down_;
    int pressed_ = -1; // by the mouse
    Point pointer_;
};

} // namespace sfizz2
