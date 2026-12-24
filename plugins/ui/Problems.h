// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz
#pragma once
#include "Widgets.h"

namespace sfizz2 {

/// Such as "1 problem" or "1,760 problems"
std::string count(unsigned number, const char* noun);

/// What went wrong while loading the instrument. It stays open, and up to date,
/// when the user fixes the file and it is loaded again.
class ProblemsPopup final : public Popup {
public:
    static constexpr float kWidth = 420.0f;

    explicit ProblemsPopup(Context& context);
    float preferredHeight() const;
    void refresh() override;

private:
    enum class Style {
        Heading,
        Item, // with a mark
        Text,
    };
    struct Line {
        std::string text;
        Style style;
        float top;
        bool first; // of the item
    };
    enum class Action {
        None,
        Edit,
        Copy,
    };

    void update();
    void add(const std::string& text, Style style);
    float viewHeight() const;
    Action actionAt(Point point) const;
    void copy();
    void hoverMoved(Point point) override;
    void hoverChanged() override;
    void paint(Canvas& canvas) override;
    void layout() override;
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent&) override { scroller_.release(); }
    bool mouseWheel(const MouseEvent& event) override;
    bool keyPress(const visage::KeyEvent& event) override;

    std::shared_ptr<const InstrumentDescription> instrument_;
    std::vector<Line> lines_;
    std::string text_; // to copy
    float separator_ = 0.0f; // between the two parts, or 0
    float bottom_ = 0.0f; // of the contents
    Action hoveredAction_ = Action::None;
    long long copiedAt_ = 0; // milliseconds, or 0
    Scroller scroller_;
};

} // namespace sfizz2
