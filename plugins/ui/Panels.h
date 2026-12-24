// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Widgets.h"

namespace sfizz2 {

/// Logo, instrument, file buttons, counts and tabs
class TitleBar : public Widget {
public:
    explicit TitleBar(Context& context);
    ~TitleBar() override;
    void refresh() override;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;

private:
    class NameButton;
    class Tab;
    class InfoButton;
    class ProblemsButton;
    class Logo;

    std::string folder() const;
    void step(int offset);
    void openFiles();
    void openFileMenu();
    void openAbout();
    void openProblems();

    std::string file_;
    bool failed_ = false;
    std::string counts_;
    std::shared_ptr<const InstrumentDescription> instrument_;
    IconButton previous_;
    IconButton next_;
    IconButton fileMenu_;
    std::unique_ptr<Logo> logo_;
    std::unique_ptr<NameButton> name_;
    std::unique_ptr<InfoButton> info_;
    std::unique_ptr<ProblemsButton> problems_;
    std::vector<std::unique_ptr<Tab>> tabs_;
};

/// Counts of the instrument, shown while hovering the info icon
class InfoPanel : public Widget {
public:
    explicit InfoPanel(Context& context);
    static constexpr float kWidth = 190.0f;
    static constexpr float kHeight = 146.0f;

protected:
    void paint(Canvas& canvas) override;
};

/// High resolution toggle, volume, pan, voices, memory and levels
class OutputRow : public Widget {
public:
    explicit OutputRow(Context& context);
    ~OutputRow() override;
    void refresh() override;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;

private:
    class HdButton;
    class VoiceCounter;

    std::unique_ptr<HdButton> hd_;
    std::unique_ptr<VoiceCounter> voices_;
    Slider volume_;
    Slider pan_;
    std::shared_ptr<const InstrumentDescription> instrument_;
    std::string memory_;
    std::vector<float> levels_;
    std::vector<float> newLevels_;
    std::vector<long long> clippingUntil_; // time of each channel, or 0
};

/// The controllers of the instrument, over its image
class ControlsPanel : public Widget {
public:
    explicit ControlsPanel(Context& context);
    ~ControlsPanel() override;
    void refresh() override;

protected:
    void paint(Canvas& canvas) override;
    void layout() override;
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent& event) override;
    bool mouseWheel(const MouseEvent& event) override;

private:
    struct Background;
    void instrumentChanged();
    void editValue(int index);

    std::shared_ptr<const InstrumentDescription> instrument_;
    std::vector<std::unique_ptr<Slider>> sliders_;
    int columns_ = 1;
    std::unique_ptr<Background> background_;
    Scroller scroller_;
};

/// The settings of the plugin, or the devices of the standalone application
class SettingsPanel : public Widget {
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

    float fieldWidth_;
    std::vector<Group> groups_;
    float rowHeight_ = 0.0f;
};

/// Key switches of the instrument
class KeyswitchStrip : public Widget {
public:
    explicit KeyswitchStrip(Context& context);
    ~KeyswitchStrip() override;
    void refresh() override;
    std::string tooltip() override;
    visage::Bounds tooltipArea() const override;
    bool empty() const { return keys_.empty(); }

protected:
    void paint(Canvas& canvas) override;
    void mouseDown(const MouseEvent& event) override;
    void mouseUp(const MouseEvent& event) override;
    void hoverChanged() override;
    void hoverMoved(Point point) override;

private:
    class Grid;
    static constexpr int kPageSize = 5;
    static constexpr int kNone = -1;
    static constexpr int kPrevious = -2;
    static constexpr int kNext = -3;
    static constexpr int kAll = -4;

    bool paged() const { return keys_.size() > 6; }
    int pages() const;
    /// Position and width of a button, by its index or from the constants above
    std::pair<float, float> bounds(int button) const;
    int buttonAt(Point point) const;
    int keyOf(int button) const { return keys_[static_cast<size_t>(button + (paged() ? page_ * kPageSize : 0))]; }
    void release();

    std::shared_ptr<const InstrumentDescription> instrument_;
    std::vector<int> keys_;
    int current_ = -1; // key
    int page_ = 0;
    int hoveredButton_ = kNone;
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

private:
    float whiteWidth() const;
    float keyLeft(int key) const;
    float slotLeft(int key) const;
    int keyAt(Point point) const;
    float keysTop() const;
    void updateRanges();
    void paintRanges(Canvas& canvas);
    int highlightedKey() const;
    void press(Point point);
    void release();

    std::shared_ptr<const InstrumentDescription> instrument_;
    int firstKey_ = 12;
    int endKey_ = 120;
    int current_ = -1; // key switch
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
