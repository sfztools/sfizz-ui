// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Desktop.h"
#include "Files.h"
#include "Panels.h"
#include "PluginGitBuildId.h"
#include "embedded/sfizz2_resources.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sfizz2 {

// --- Parts of the title bar

class TitleBar::Logo final : public Widget {
public:
    Logo(Context& context, std::function<void()> action)
        : Widget(context)
        , action_(std::move(action))
    {
    }
    std::string tooltip() override { return "About sfizz"; }

private:
    void paint(Canvas& canvas) override
    {
        canvas.setColor(0xffffffff);
        canvas.image(resources::logo_png, 0, 0, w(), h());
    }
    void mouseDown(const MouseEvent&) override { action_(); }

    const std::function<void()> action_;
};

class TitleBar::NameButton final : public Widget {
public:
    static constexpr float kPadding = 8.0f;
    static constexpr float kMaxName = 200.0f;

    NameButton(Context& context, std::function<void()> action)
        : Widget(context)
        , action_(std::move(action))
    {
    }

    void setName(const std::string& name)
    {
        const visage::Font nameFont = font(Weight::SemiBold, 15, 2.0f);
        full_ = name;
        shown_ = elide(name, nameFont, kMaxName);
        width_ = textWidth(shown_, nameFont);
        redraw();
    }
    float preferredWidth() const { return width_ + 2 * kPadding + 16; }
    std::string tooltip() override { return shown_ != full_ ? full_ : "Choose an instrument"; }

private:
    void paint(Canvas& canvas) override
    {
        if (hovered()) {
            canvas.setColor(theme().iconHovered);
            canvas.fill(0, 0, w(), h());
        }
        canvas.setColor(theme().text);
        drawText(canvas, shown_, Weight::SemiBold, 15, Align::kLeft, kPadding, 0, width_ + 8, h());
        canvas.setColor(theme().icon);
        drawIcon(canvas, kIconDown, kPadding + width_ + 12, h() * 0.5f + 1);
    }
    void mouseDown(const MouseEvent& event) override
    {
        if (event.isLeftButton())
            action_();
    }

    const std::function<void()> action_;
    std::string full_;
    std::string shown_;
    float width_ = 0.0f;
};

class TitleBar::InfoButton final : public Widget {
public:
    using Widget::Widget;

private:
    void paint(Canvas& canvas) override
    {
        canvas.setColor(hovered() ? theme().text : theme().icon);
        drawIcon(canvas, kIconInfo, w() * 0.5f, h() * 0.5f);
    }
    void hoverChanged() override { context_.showInfo(hovered()); }
};

class TitleBar::Tab final : public Widget {
public:
    Tab(Context& context, const Icon& icon, const char* name, Page page)
        : Widget(context)
        , icon_(icon)
        , name_(name)
        , page_(page)
    {
    }
    std::string tooltip() override { return name_; }

private:
    void paint(Canvas& canvas) override
    {
        const bool current = context_.state.page == page_;
        canvas.setColor(current || hovered() ? theme().text : theme().secondaryText);
        drawIcon(canvas, icon_, w() * 0.5f, h() * 0.5f, 1.4f);
        if (current) {
            canvas.setColor(theme().accent);
            canvas.fill(0, h() - 2, w(), 2);
        }
    }
    void mouseDown(const MouseEvent& event) override
    {
        if (event.isLeftButton())
            context_.showPage(page_);
    }

    const Icon icon_;
    const char* const name_;
    const Page page_;
};

namespace {

    std::string count(unsigned number, const char* noun)
    {
        return grouped(number) + " " + noun + (number == 1 ? "" : "s");
    }

    class About final : public Popup {
    public:
        static constexpr float kWidth = 312.0f;
        static constexpr float kHeight = 206.0f;
        using Popup::Popup;

    private:
        static constexpr const char* kLinks[][2] = {
            { "sfztools.github.io/sfizz", "https://sfztools.github.io/sfizz/" },
            { "github.com/sfztools/sfizz-ui", "https://github.com/sfztools/sfizz-ui" },
        };
        static constexpr float kLinksTop = 134.0f;

        int linkAt(Point point) const
        {
            const int index = static_cast<int>(std::floor((point.y - kLinksTop) / 24.0f));
            return index >= 0 && index < 2 ? index : -1;
        }

        void paint(Canvas& canvas) override
        {
            paintBackground(canvas);
            canvas.setColor(0xffffffff);
            canvas.image(resources::logo_png, 20, 20, 73, 36);
            canvas.setColor(theme().text);
            drawText(canvas, std::string("sfizz ") + PluginVersion, Weight::SemiBold, 15, Align::kLeft, 112, 18, 180, 20);
            canvas.setColor(theme().secondaryText);
            drawText(canvas, std::string("SFZ sampler, ") + context_.host.formatName(), Weight::Regular, 12,
                Align::kLeft, 112, 38, 170, 18);
            drawText(canvas, "By the SFZTools contributors.", Weight::Regular, 12, Align::kLeft, 20, 74, 260, 18);
            drawText(canvas, "Free software, under the BSD 2-Clause license.", Weight::Regular, 12, Align::kLeft, 20, 92, 270, 18);
            canvas.setColor(theme().popupBorder);
            canvas.fill(20, 122, w() - 40, 1);
            for (int i = 0; i < 2; ++i) {
                canvas.setColor(i == link_ ? theme().text : theme().accent);
                drawText(canvas, kLinks[i][0], Weight::Regular, 12, Align::kLeft, 20, kLinksTop + 24.0f * static_cast<float>(i), 260, 24);
            }
        }
        void hoverMoved(Point point) override
        {
            link_ = linkAt(point);
            redraw();
        }
        void hoverChanged() override
        {
            if (!hovered())
                link_ = -1;
        }
        void mouseDown(const MouseEvent& event) override
        {
            if (linkAt(at(event)) >= 0)
                openUrl(kLinks[linkAt(at(event))][1]);
        }

        int link_ = -1;
    };

} // namespace

// --- TitleBar

namespace {
    float tabsWidth(size_t count) { return 40.0f * static_cast<float>(count) - 8.0f; }
}

TitleBar::TitleBar(Context& context)
    : Widget(context)
    , file_("*") // so that it is seen as changed
    , previous_(context, kIconPrevious, "Previous instrument", [this] { step(-1); })
    , next_(context, kIconNext, "Next instrument", [this] { step(1); })
    , fileMenu_(context, kIconFolder, "Open or edit the file", [this] { openFileMenu(); })
    , logo_(new Logo(context, [this] { openAbout(); }))
    , name_(new NameButton(context, [this] { openFiles(); }))
    , info_(new InfoButton(context))
{
    tabs_.emplace_back(new Tab(context, kIconControls, "Controls", Page::Controls));
    tabs_.emplace_back(new Tab(context, kIconSettings, "Settings", Page::Settings));
    if (context.devices)
        tabs_.emplace_back(new Tab(context, kIconDevices, "Audio and MIDI", Page::Devices));
    addChild(previous_);
    addChild(next_);
    addChild(fileMenu_);
    addChild(logo_.get());
    addChild(name_.get());
    addChild(info_.get());
    for (auto& tab : tabs_)
        addChild(tab.get());
}

TitleBar::~TitleBar() = default;

void TitleBar::refresh()
{
    const std::string file = context_.host.file(FileKind::Sfz);
    if (file != file_) {
        file_ = file;
        name_->setName(file.empty() ? "Default sine" : stemOf(file));
        layout();
    }
    if (instrument_ != context_.instrument) {
        instrument_ = context_.instrument;
        redraw();
    }
}

void TitleBar::layout()
{
    logo_->place(20, 11, 53, 26);
    previous_.place(94, 10, 26, 28);
    next_.place(120, 10, 26, 28);
    name_->place(152, 10, name_->preferredWidth(), 28);
    fileMenu_.place(152 + name_->preferredWidth() + 4, 10, 28, 28);
    const float left = w() - 20 - tabsWidth(tabs_.size());
    info_->place(left - 14 - 28, 10, 28, 28);
    for (size_t i = 0; i < tabs_.size(); ++i)
        tabs_[i]->place(left + 40 * static_cast<float>(i), 0, 32, h() - 1);
}

void TitleBar::paint(Canvas& canvas)
{
    canvas.setColor(theme().secondaryText);
    drawText(canvas, count(context_.instrument->numRegions, "region") + "   " + count(context_.instrument->numSamples, "sample"),
        Weight::Regular, 12, Align::kRight, w() - 72 - tabsWidth(tabs_.size()) - 220, 0, 220, h() - 1);
    canvas.setColor(theme().separator);
    canvas.fill(0, h() - 1, w(), 1);
}

std::string TitleBar::folder() const
{
    return file_.empty() ? userFolder() : folderOf(file_);
}

void TitleBar::step(int offset)
{
    const std::vector<std::string> files = instrumentsIn(folder());
    if (files.empty())
        return;
    const int count = static_cast<int>(files.size());
    const auto it = std::lower_bound(files.begin(), files.end(), file_);
    int index = static_cast<int>(it - files.begin());
    const bool found = it != files.end() && *it == file_;
    if (offset < 0 || found)
        index += offset;
    context_.host.setFile(FileKind::Sfz, files[static_cast<size_t>((index + count) % count)]);
}

void TitleBar::openFiles()
{
    std::vector<Menu::Item> items;
    for (const std::string& path : instrumentsIn(folder()))
        items.push_back({ stemOf(path), path == file_, [this, path] { context_.host.setFile(FileKind::Sfz, path); } });
    if (items.empty()) {
        context_.chooseFile(FileKind::Sfz);
        return;
    }
    const float height = Menu::heightFor(items.size());
    context_.overlay->openAt(std::make_unique<Menu>(context_, std::move(items)), *name_, 210, height);
}

void TitleBar::openFileMenu()
{
    std::vector<Menu::Item> items;
    items.push_back({ "Load file\u2026", false, [this] { context_.chooseFile(FileKind::Sfz); } });
    if (!file_.empty())
        items.push_back({ "Edit file", false, [this] { openInEditor(file_); } });
    items.push_back({ "Create new file\u2026", false, [this] { context_.createInstrument(); } });
    items.push_back({ "Open SFZ folder", false, [this] { openFolder(folder()); } });
    const float height = Menu::heightFor(items.size());
    context_.overlay->openAt(std::make_unique<Menu>(context_, std::move(items)), fileMenu_, 170, height);
}

void TitleBar::openAbout()
{
    context_.overlay->openAt(std::make_unique<About>(context_), *logo_, About::kWidth, About::kHeight);
}

// --- InfoPanel

InfoPanel::InfoPanel(Context& context)
    : Widget(context)
{
    setIgnoresMouseEvents(true, false);
    setOnTop(true);
}

void InfoPanel::paint(Canvas& canvas)
{
    canvas.setColor(theme().popupBorder);
    canvas.fill(0, 0, w(), h());
    canvas.setColor(theme().popup);
    canvas.fill(1, 1, w() - 2, h() - 2);

    const InstrumentDescription& instrument = *context_.instrument;
    const std::pair<const char*, unsigned> lines[] = {
        { "Regions", instrument.numRegions },
        { "Groups", instrument.numGroups },
        { "Masters", instrument.numMasters },
        { "Curves", instrument.numCurves },
        { "Samples", instrument.numSamples },
    };
    float y = 8;
    for (const auto& [name, count] : lines) {
        canvas.setColor(theme().popupLabel);
        drawText(canvas, name, Weight::Regular, 12, Align::kLeft, 14, y, 100, 26);
        canvas.setColor(theme().text);
        drawText(canvas, grouped(count), Weight::Medium, 12, Align::kRight, w() - 114, y, 100, 26);
        y += 26;
    }
}

// --- OutputRow

class OutputRow::HdButton final : public Widget {
public:
    using Widget::Widget;
    std::string tooltip() override { return "Show all the controls from 0 to 1 instead of 0 to 127"; }

    void refresh() override
    {
        size_t shown = 0, high = 0;
        for (int cc = 0; cc < kNumCCs; ++cc) {
            if (!ControlsPanel::shows(*context_.instrument, cc))
                continue;
            ++shown;
            high += context_.state.highResolution.test(static_cast<size_t>(cc));
        }
        const int state = high == 0 ? 0 : (high < shown ? 1 : 2);
        if (state != state_) {
            state_ = state;
            redraw();
        }
    }

private:
    void paint(Canvas& canvas) override
    {
        const bool all = state_ == 2;
        canvas.setColor(all ? theme().accent : theme().fieldHovered);
        canvas.fill(0, 0, w(), h());
        canvas.setColor(all ? theme().background : state_ == 1 ? theme().valueHovered
                                                               : theme().label);
        drawText(canvas, "HD", Weight::Medium, 12, Align::kCenter, 0, 0, w(), h());
    }
    void mouseDown(const MouseEvent& event) override
    {
        if (!event.isLeftButton())
            return;
        if (state_ == 2)
            context_.state.highResolution.reset();
        else
            context_.state.highResolution.set();
        refresh();
        topParentFrame()->redrawAll();
    }

    int state_ = 0; // none of them, some, all
};

OutputRow::OutputRow(Context& context)
    : Widget(context)
    , hd_(new HdButton(context))
    , volume_(context, { SliderSpec::Kind::Volume, paramOfController(7), "Volume", "", 60, 64, 100.0f / 127.0f })
    , pan_(context, { SliderSpec::Kind::Pan, paramOfController(10), "Pan", "", 38, 58, 0.5f })
    , levels_(static_cast<size_t>(context.host.channels()))
{
    addChild(hd_.get());
    addChild(volume_);
    addChild(pan_);
}

OutputRow::~OutputRow() = default;

void OutputRow::refresh()
{
    hd_->refresh();
    volume_.refresh();
    pan_.refresh();

    const double megabytes = static_cast<double>(context_.host.memory()) / 1e6;
    char status[64];
    std::snprintf(status, sizeof(status), "%d / %d voices   %.*f %s", context_.host.voices(),
        static_cast<int>(context_.host.value(paramOf(Control::Polyphony))),
        megabytes >= 1000.0 ? 1 : 0, megabytes >= 1000.0 ? megabytes / 1000.0 : megabytes, megabytes >= 1000.0 ? "GB" : "MB");
    std::vector<float> levels(levels_.size());
    context_.host.levels(levels.data());
    if (status != status_ || levels != levels_) {
        status_ = status;
        levels_ = std::move(levels);
        redraw();
    }
}

void OutputRow::layout()
{
    hd_->place(20, 7, 34, 24);
    volume_.place(79, 4, 213, 30);
    pan_.place(310, 4, 176, 30);
}

void OutputRow::paint(Canvas& canvas)
{
    const float center = (h() - 1) * 0.5f;
    canvas.setColor(theme().popupBorder);
    canvas.fill(68, center - 9, 1, 18);
    canvas.setColor(theme().separator);
    canvas.fill(0, h() - 1, w(), 1);

    canvas.setColor(theme().secondaryText);
    drawText(canvas, status_, Weight::Regular, 12, Align::kRight, 486, 0, w() - 20 - 90 - 22 - 486, h() - 1);

    const float count = static_cast<float>(levels_.size());
    const float pitch = std::min(7.0f, 32.0f / count);
    const float height = pitch < 7.0f ? std::max(1.0f, pitch - 1.0f) : 4.0f;
    const float left = w() - 110;
    float y = center - 0.5f * (pitch * count - (pitch - height));
    for (float level : levels_) {
        const float decibels = 20.0f * std::log10(std::max(level, 1e-5f));
        canvas.setColor(theme().meterTrack);
        canvas.fill(left, y, 90, height);
        canvas.setColor(theme().accent);
        canvas.fill(left, y, 90 * std::clamp(1.0f + decibels / 60.0f, 0.0f, 1.0f), height);
        y += pitch;
    }
}

} // namespace sfizz2
