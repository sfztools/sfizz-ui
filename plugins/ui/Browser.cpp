// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Browser.h"
#include "Files.h"
#include "Problems.h"
#include <algorithm>
#include <cmath>

namespace sfizz2 {

namespace {
    constexpr float kEntryHeight = 26.0f;
    constexpr float kListPadding = 4.0f;
    constexpr float kHeadingSize = 12.0f;
}

/// The arrows and Enter are for the list
class Browser::SearchField final : public TextField {
public:
    SearchField(Context& context, Browser& browser)
        : TextField(context)
        , browser_(browser)
    {
        setDefaultText("Search instruments");
    }

    bool keyPress(const visage::KeyEvent& event) override
    {
        return browser_.keyPress(event) || TextField::keyPress(event);
    }

private:
    Browser& browser_;
};

Browser::Browser(Context& context)
    : Popup(context)
    , field_(std::make_unique<SearchField>(context, *this))
    , open_(context, "Open a file\u2026", 12, [this] {
        context_.overlay->close();
        context_.chooseFile(FileKind::Sfz);
    })
{
    addChild(field_.get());
    addChild(open_);
    field_->onTextChange() += [this] {
        const std::string text = field_->text().toUtf8();
        const size_t first = text.find_first_not_of(" \t\n\v\f\r");
        searched_ = first != std::string::npos ? text.substr(first) : std::string();
        scroller_ = {};
        chosen_ = false;
        updateEntries();
    };
    field_->onEscapeKey() += [this] { context_.overlay->close(true); };

    InstrumentLibrary& library = *context_.library;
    context_.preferences.load();
    library.update(context_.preferences.folder);
    library.refresh();
    file_ = context_.host.file(FileKind::Sfz);
    folder_ = file_.empty() ? library.root() : folderOf(file_);
}

Browser::~Browser() = default;

void Browser::opened()
{
    field_->begin("");
    updateEntries();
    showCurrent();
}

void Browser::refresh()
{
    const std::string file = context_.host.file(FileKind::Sfz);
    if (context_.library->refresh()) {
        updateEntries();
        showCurrent();
    }
    if (file != file_) {
        file_ = file;
        redraw();
    }
}

bool Browser::inLibrary() const
{
    return isInFolder(folder_, context_.library->root());
}

bool Browser::atRoot() const
{
    return samePath(folder_, context_.library->root());
}

std::string Browser::heading(float width) const
{
    const std::string root = folderName(context_.library->root());
    if (!searched_.empty())
        return count(static_cast<unsigned>(entries_.size()), "result") + " in " + root;
    const std::vector<std::string> names = folderNamesBelow(context_.library->root(), folder_);
    if (names.empty())
        return atRoot() ? root : folderName(folder_);
    // The end matters most, so the first ones are left out if there is not enough room
    std::string text = names.back();
    for (size_t i = names.size() - 1; i > 0; --i) {
        const std::string longer = names[i - 1] + " / " + text;
        if (textWidth((i > 1 ? "\u2026 / " : "") + longer, font(Weight::Regular, kHeadingSize, 2.0f)) > width)
            return "\u2026 / " + text;
        text = longer;
    }
    return text;
}

void Browser::goUp()
{
    showFolder(inLibrary() ? folderOf(folder_) : context_.library->root());
}

void Browser::showFolder(const std::string& folder)
{
    folder_ = folder;
    scroller_ = {};
    updateEntries();
}

void Browser::updateEntries()
{
    const InstrumentLibrary& library = *context_.library;
    entries_.clear();
    InstrumentList files;
    if (!searched_.empty()) {
        files = searchInstruments(library.instruments(), library.root(), searched_);
    } else if (inLibrary()) {
        for (const std::string& folder : foldersOf(library.instruments(), folder_))
            entries_.push_back({ folder, folderName(folder), "", true });
        files = instrumentsOf(library.instruments(), folder_);
    } else {
        files = instrumentsIn(folder_); // the one of a file which was opened from elsewhere
    }
    for (const std::string& path : files) {
        const std::string folder = folderOf(path);
        const bool showsFolder = !searched_.empty() && !samePath(folder, library.root());
        entries_.push_back({ path, stemOf(path), showsFolder ? folderName(folder) : "", false });
    }
    hoveredEntry_ = -1;
    layout();
    redraw();
}

void Browser::layout()
{
    field_->place(8, 8, w() - 16, 28);
    open_.place(8, h() - kFooterHeight + 7, open_.preferredWidth(), 25);
    scroller_.setSizes(static_cast<float>(entries_.size()) * kEntryHeight + 2.0f * kListPadding, listBottom() - kListTop);
}

void Browser::showCurrent()
{
    for (size_t i = 0; i < entries_.size(); ++i) {
        const float top = static_cast<float>(i) * kEntryHeight;
        if (samePath(entries_[i].path, file_))
            scroller_.show(top - kEntryHeight, top + 2.0f * kEntryHeight + 2.0f * kListPadding);
    }
    redraw();
}

void Browser::choose(const Entry& entry)
{
    if (entry.folder) {
        showFolder(std::string(entry.path)); // which replaces the entries
        return;
    }
    file_ = entry.path;
    chosen_ = true;
    context_.host.setFile(FileKind::Sfz, file_);
    redraw();
}

void Browser::step(int offset)
{
    const auto count = static_cast<int>(entries_.size());
    const auto current = std::find_if(entries_.begin(), entries_.end(), [this](const Entry& e) { return samePath(e.path, file_); });
    int index = static_cast<int>(current - entries_.begin());
    index = current == entries_.end() && offset > 0 ? 0 : index + offset;
    while (index >= 0 && index < count && entries_[static_cast<size_t>(index)].folder)
        index += offset;
    if (index < 0 || index >= count)
        return;
    choose(entries_[static_cast<size_t>(index)]);
    showCurrent();
}

/// Keep what was tried, or else load the first result of the search
void Browser::accept()
{
    if (!searched_.empty() && !chosen_ && !entries_.empty())
        choose(entries_.front());
    context_.overlay->close();
}

void Browser::paint(Canvas& canvas)
{
    paintPopupBox(canvas);

    if (headerHovered_) {
        canvas.setColor(theme().itemHovered);
        canvas.fill(1, kHeaderTop, w() - 2, kListTop - kHeaderTop);
    }
    float left = 13;
    if (canGoUp()) {
        canvas.setColor(theme().icon);
        drawIcon(canvas, kIconPrevious, 17, (kHeaderTop + kListTop) * 0.5f);
        left = 31;
    }
    canvas.setColor(theme().popupLabel);
    const float headingWidth = w() - left - 13;
    drawElidedText(canvas, heading(headingWidth - 2), Weight::Regular, kHeadingSize, Align::kLeft, left, kHeaderTop, headingWidth, kListTop - kHeaderTop);

    const float height = listBottom() - kListTop;
    canvas.setColor(theme().popupBorder);
    canvas.fill(1, kListTop - 1, w() - 2, 1);
    canvas.fill(1, listBottom(), w() - 2, 1);
    canvas.setColor(theme().secondaryText);
    drawText(canvas, "Click or \u2191 \u2193 to try, the list stays open", Weight::Regular, 12, Align::kRight,
        w() - 253, listBottom(), 240, kFooterHeight);

    if (entries_.empty()) {
        // The folder of a file which was opened from elsewhere has nothing to do with the library
        const bool elsewhere = searched_.empty() && !atRoot() && !inLibrary();
        const bool searching = !elsewhere && context_.library->searching();
        const bool advised = !elsewhere && !searching && searched_.empty();
        drawText(canvas, searching ? "Looking for instruments\u2026" : searched_.empty() ? "There is no SFZ file in this folder."
                                                                                         : "No instrument or folder has this name.",
            Weight::Regular, 13, Align::kCenter, 0, kListTop, w(), height - (advised ? 22 : 0));
        if (advised)
            drawText(canvas, "You can choose your instrument folder in the settings.", Weight::Regular, 12, Align::kCenter, 0, kListTop + 11, w(), height);
        return;
    }

    canvas.saveState();
    canvas.trimClampBounds(1, kListTop, w() - 2, height);
    for (size_t i = 0; i < entries_.size(); ++i) {
        const Entry& entry = entries_[i];
        const float y = kListTop + kListPadding + static_cast<float>(i) * kEntryHeight - scroller_.position();
        if (y + kEntryHeight < kListTop || y > listBottom())
            continue;
        const float middle = y + kEntryHeight * 0.5f;
        const bool isHovered = static_cast<int>(i) == hoveredEntry_;
        const bool isCurrent = samePath(entry.path, file_);
        if (isHovered || isCurrent) {
            canvas.setColor(isHovered ? theme().itemHovered : theme().itemSelected);
            canvas.fill(1, y, w() - 2, kEntryHeight);
        }
        if (entry.folder) {
            canvas.setColor(theme().icon);
            drawIcon(canvas, kIconFolder, 17, middle, 1.3f);
            drawIcon(canvas, kIconNext, w() - 20, middle);
        } else if (isCurrent) {
            canvas.setColor(theme().accent);
            drawIcon(canvas, kIconCheck, 17, middle, 1.5f);
        }
        const float detail = entry.detail.empty() ? 0.0f : std::min(120.0f, std::ceil(textWidth(entry.detail, font(Weight::Regular, 12, 2.0f))) + 1);
        const float right = w() - (entry.folder ? 32 : 13);
        canvas.setColor(theme().secondaryText);
        if (detail > 0.0f)
            drawElidedText(canvas, entry.detail, Weight::Regular, 12, Align::kRight, right - detail, y, detail, kEntryHeight);
        canvas.setColor(theme().text);
        drawElidedText(canvas, entry.text, Weight::Regular, 13, Align::kLeft, 31, y, right - detail - (detail > 0.0f ? 10 : 0) - 31, kEntryHeight);
    }
    canvas.setPosition(0, kListTop);
    scroller_.paint(canvas, theme(), w());
    canvas.restoreState();
}

int Browser::entryAt(Point point) const
{
    if (point.x < 0.0f || point.x >= w() || point.y < kListTop || point.y >= listBottom())
        return -1;
    const int index = static_cast<int>(std::floor((point.y - kListTop - kListPadding + scroller_.position()) / kEntryHeight));
    return index >= 0 && index < static_cast<int>(entries_.size()) ? index : -1;
}

void Browser::hoverMoved(Point point)
{
    const int entry = entryAt(point);
    const bool header = overHeader(point);
    if (entry != hoveredEntry_ || header != headerHovered_)
        redraw();
    hoveredEntry_ = entry;
    headerHovered_ = header;
}

void Browser::hoverChanged()
{
    if (!hovered()) {
        hoveredEntry_ = -1;
        headerHovered_ = false;
    }
}

void Browser::mouseDown(const MouseEvent& event)
{
    if (!event.isLeftButton())
        return;
    const Point point = at(event);
    if (overHeader(point)) {
        goUp();
        hoverMoved(point);
    } else if (point.y >= kListTop && point.y < listBottom() && scroller_.press({ point.x, point.y - kListTop }, w())) {
        redraw();
    } else if (const int entry = entryAt(point); entry >= 0) {
        choose(entries_[static_cast<size_t>(entry)]);
        hoverMoved(point);
    }
    field_->requestKeyboardFocus(); // to go on typing
}

void Browser::mouseDrag(const MouseEvent& event)
{
    const Point point = at(event);
    if (scroller_.drag({ point.x, point.y - kListTop }))
        redraw();
}

bool Browser::mouseWheel(const MouseEvent& event)
{
    if (scroller_.wheel(event)) {
        hoverMoved(at(event));
        redraw();
    }
    return true;
}

bool Browser::keyPress(const visage::KeyEvent& event)
{
    switch (event.keyCode()) {
    case visage::KeyCode::Down:
        step(1);
        return true;
    case visage::KeyCode::Up:
        step(-1);
        return true;
    case visage::KeyCode::Return:
    case visage::KeyCode::KPEnter:
        accept();
        return true;
    case visage::KeyCode::Backspace:
        // Not when the key is held to erase the text
        if (!canGoUp() || event.isRepeat() || field_->text().length() > 0)
            return false;
        goUp();
        return true;
    default:
        return false;
    }
}

} // namespace sfizz2
