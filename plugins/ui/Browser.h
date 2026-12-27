// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "InstrumentLibrary.h"
#include "Widgets.h"

namespace sfizz2 {

/**
 * @brief The instruments of the user, by folder or by name
 *
 * It stays open when one is chosen, to try others.
 */
class Browser final : public Popup {
public:
    static constexpr float kWidth = 360.0f;
    static constexpr float kHeight = 330.0f;

    explicit Browser(Context& context);
    ~Browser() override;

    void opened() override;
    void refresh() override;

private:
    class SearchField;
    struct Entry {
        std::string path;
        std::string text;
        std::string detail; // on the right
        bool folder;
    };

    /// Whether the folder is the one of the user, or in it
    bool inLibrary() const;
    bool atRoot() const;
    bool canGoUp() const { return searched_.empty() && !atRoot(); }
    void showFolder(const std::string& folder);
    void updateEntries();
    void showCurrent();
    /// Load the next instrument of the list (1) or the previous one (-1)
    void step(int offset);
    void accept();
    void choose(const Entry& entry);
    /// @param width that it can take, for the folders which contain the current one
    std::string heading(float width) const;
    void goUp();

    float listBottom() const { return h() - kFooterHeight; }
    int entryAt(Point point) const;
    bool overHeader(Point point) const { return canGoUp() && point.y >= kHeaderTop && point.y < kListTop; }

    void paint(Canvas& canvas) override;
    void layout() override;
    void hoverMoved(Point point) override;
    void hoverChanged() override;
    void mouseDown(const MouseEvent& event) override;
    void mouseDrag(const MouseEvent& event) override;
    void mouseUp(const MouseEvent&) override { scroller_.release(); }
    bool mouseWheel(const MouseEvent& event) override;
    bool keyPress(const visage::KeyEvent& event) override;

    static constexpr float kHeaderTop = 42.0f;
    static constexpr float kListTop = 70.0f;
    static constexpr float kFooterHeight = 39.0f;

    std::unique_ptr<SearchField> field_;
    TextButton open_;
    std::string folder_; // shown when nothing is searched
    std::string searched_;
    std::string file_; // the current one
    std::vector<Entry> entries_;
    bool chosen_ = false; // in the list, since the last change of the search
    int hoveredEntry_ = -1;
    bool headerHovered_ = false;
    Scroller scroller_;
};

} // namespace sfizz2
