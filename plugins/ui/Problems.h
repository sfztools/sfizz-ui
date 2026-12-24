// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz
#pragma once
#include "Widgets.h"

namespace sfizz2 {

/// What went wrong while loading the instrument. It stays open, and up to date,
/// when the user fixes the file and it is loaded again.
class ProblemsPopup final : public Popup {
public:
    static constexpr float kWidth = 420.0f;

    explicit ProblemsPopup(Context& context);
    float preferredHeight() const;
    void refresh() override;

private:
    struct Line {
        std::string text;
        bool heading;
        float top;
    };

    void update();
    void add(const std::string& text, bool heading = false);
    void paint(Canvas& canvas) override;
    void layout() override;
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent&) override { scroller_.release(); }
    bool mouseWheel(const MouseEvent& event) override;

    std::shared_ptr<const InstrumentDescription> instrument_;
    std::vector<Line> lines_;
    float bottom_ = 0.0f; // of the contents
    Scroller scroller_;
};

} // namespace sfizz2
