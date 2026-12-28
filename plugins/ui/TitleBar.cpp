// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "../core/PluginVersion.h"
#include "../platform/Desktop.h"
#include "Browser.h"
#include "Files.h"
#include "Panels.h"
#include "Problems.h"
#include "embedded/sfizz2_resources.h"
#include <algorithm>
#include <cmath>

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
        canvas.setColor(theme().text);
        canvas.image(resources::logo_png, 0, 0, w(), h());
    }
    void mouseDown(const MouseEvent& event) override
    {
        if (event.isLeftButton())
            action_();
    }

    const std::function<void()> action_;
};

class TitleBar::NameButton final : public Widget {
public:
    NameButton(Context& context, std::function<void()> action)
        : Widget(context)
        , action_(std::move(action))
    {
    }

    void setFile(const std::string& path, bool failed)
    {
        full_ = path.empty() ? "Choose an instrument" : stemOf(path);
        path_ = path;
        failed_ = failed;
        redraw();
    }
    /// Shorten the name if the button would be wider than this
    /// @return the width of the button
    float fit(float available)
    {
        constexpr float aroundName = 2 * kPadding + 16; // with the arrow
        const visage::Font nameFont = font(Weight::SemiBold, 15, 2.0f);
        shown_ = elide(full_, nameFont, available - aroundName);
        width_ = textWidth(shown_, nameFont);
        return width_ + aroundName;
    }
    std::string tooltip() override
    {
        return failed_ ? "Can\u2019t open " + path_ : shown_ != full_ ? full_
                                                                      : "Choose an instrument";
    }

private:
    static constexpr float kPadding = 8.0f;

    void paint(Canvas& canvas) override
    {
        if (hovered()) {
            canvas.setColor(theme().iconHovered);
            canvas.fill(0, 0, w(), h());
        }
        canvas.setColor(failed_ ? theme().warning : theme().text);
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
    std::string path_;
    std::string full_;
    std::string shown_;
    bool failed_ = false;
    float width_ = 0.0f;
};

/// Only shown when the instrument has some
class TitleBar::ProblemsButton final : public Widget {
public:
    ProblemsButton(Context& context, std::function<void()> action)
        : Widget(context)
        , action_(std::move(action))
    {
    }

    void setNumber(unsigned number)
    {
        number_ = number;
        setShort(false);
    }
    unsigned number() const { return number_; }
    /// Whether there is no room for the word
    void setShort(bool isShort)
    {
        text_ = isShort ? grouped(number_) : count(number_, "problem");
        redraw();
    }
    float preferredWidth() const { return kTextLeft + textWidth(text_, font(Weight::Medium, 12, 2.0f)) + 7.0f; }
    std::string tooltip() override { return "Show what is wrong with this instrument"; }

private:
    static constexpr float kTextLeft = 27.0f;

    void paint(Canvas& canvas) override
    {
        if (hovered()) {
            canvas.setColor(theme().iconHovered);
            canvas.fill(0, 0, w(), h());
        }
        canvas.setColor(theme().warning);
        drawIcon(canvas, kIconWarning, 14, h() * 0.5f);
        drawText(canvas, text_, Weight::Medium, 12, Align::kLeft, kTextLeft, 0, w() - kTextLeft, h());
    }
    void mouseDown(const MouseEvent& event) override
    {
        if (event.isLeftButton())
            action_();
    }

    const std::function<void()> action_;
    unsigned number_ = 0;
    std::string text_;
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
    std::string tooltip() override { return failed_ ? "No sound: the audio output can\u2019t start" : name_; }

    void refresh() override
    {
        const bool failed = page_ == Page::Devices && !context_.devices->audioRunning();
        if (failed != failed_)
            redraw();
        failed_ = failed;
    }

private:
    void paint(Canvas& canvas) override
    {
        const bool current = context_.state.page == page_;
        canvas.setColor(failed_ ? theme().warning : current || hovered() ? theme().text
                                                                         : theme().secondaryText);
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
    bool failed_ = false;
};

namespace {

    float tabsWidth(size_t numTabs) { return 40.0f * static_cast<float>(numTabs) - 8.0f; }
    /// Of the counts, from the right side of the window
    float countsRight(size_t numTabs) { return tabsWidth(numTabs) + 72.0f; }
    constexpr float kLoadingWidth = 260.0f; // of the line which moves
    constexpr int kLoadingTime = 1400; // milliseconds from a side to the other
    constexpr int kClippingTime = 2000; // milliseconds shown after the last sample over 0 dB

    class About final : public Popup {
    public:
        static constexpr float kWidth = 312.0f;
        static constexpr float kHeight = 220.0f;
        using Popup::Popup;

    private:
        static constexpr const char* kLinks[][2] = {
            { "sfztools.github.io/sfizz", "https://sfztools.github.io/sfizz/" },
            { "github.com/sfztools/sfizz-plugins", "https://github.com/sfztools/sfizz-plugins" },
        };
        static constexpr float kLinksTop = 148.0f;

        int linkAt(Point point) const
        {
            const int index = static_cast<int>(std::floor((point.y - kLinksTop) / 24.0f));
            return point.x >= 12.0f && point.x < kWidth - 12.0f && index >= 0 && index < 2 ? index : -1;
        }

        void paint(Canvas& canvas) override
        {
            paintPopupBox(canvas);
            canvas.setColor(theme().text);
            canvas.image(resources::logo_png, 20, 20, 73, 36);
            canvas.setColor(theme().text);
            drawText(canvas, std::string("sfizz ") + PluginVersion, Weight::SemiBold, 15, Align::kLeft, 112, 18, 180, 20);
            canvas.setColor(theme().secondaryText);
            drawText(canvas, std::string("SFZ sampler, ") + context_.host.formatName(), Weight::Regular, 12,
                Align::kLeft, 112, 38, 190, 18);
            drawElidedText(canvas, std::string("Engine: sfizz ") + EngineVersion, Weight::Regular, 12, Align::kLeft, 112, 56, 190, 18);
            drawText(canvas, "By the SFZTools contributors.", Weight::Regular, 12, Align::kLeft, 20, 88, 260, 18);
            drawText(canvas, "Free software, under the BSD 2-Clause license.", Weight::Regular, 12, Align::kLeft, 20, 106, 270, 18);
            canvas.setColor(theme().popupBorder);
            canvas.fill(20, 136, w() - 40, 1);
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
            const int link = linkAt(at(event));
            if (event.isLeftButton() && link >= 0)
                openUrl(kLinks[link][1]);
        }

        int link_ = -1;
    };

    std::string sizeText(size_t bytes)
    {
        const double megabytes = static_cast<double>(bytes) / 1e6;
        return megabytes < 999.5 ? decimal(megabytes, 0) + " MB" : decimal(megabytes / 1000.0, 1) + " GB";
    }

    /// Counts of the instrument, and what is not supported
    class Details final : public Popup {
    public:
        static constexpr float kWidth = 230.0f;

        explicit Details(Context& context)
            : Popup(context)
        {
            update();
        }

        float preferredHeight() const
        {
            return 16.0f + kRows * kRowHeight + (opcodes_.empty() ? 0.0f : 34.0f + kLineHeight * static_cast<float>(opcodes_.size()));
        }

        void refresh() override
        {
            if (instrument_ != context_.instrument) {
                update();
                context_.overlay->resizePopup(preferredHeight());
                redraw();
            }
            if (memory_ != sizeText(context_.host.memory()))
                redraw();
        }

    private:
        static constexpr float kRowHeight = 26.0f;
        static constexpr float kLineHeight = 17.0f;
        static constexpr int kRows = 6;
        static constexpr size_t kMaxLines = 9; // of opcodes

        void update()
        {
            instrument_ = context_.instrument;
            std::string opcodes;
            for (const std::string& opcode : instrument_->unsupportedOpcodes)
                opcodes += (opcodes.empty() ? "" : ", ") + opcode;
            opcodes_ = wrap(opcodes, font(Weight::Regular, 12, 2.0f), kWidth - 28);
            if (opcodes_.size() > kMaxLines) {
                opcodes_.resize(kMaxLines);
                opcodes_.back() += " \u2026";
            }
        }

        void paint(Canvas& canvas) override
        {
            paintPopupBox(canvas);
            memory_ = sizeText(context_.host.memory());
            const std::pair<const char*, std::string> rows[kRows] = {
                { "Regions", grouped(instrument_->numRegions) },
                { "Groups", grouped(instrument_->numGroups) },
                { "Masters", grouped(instrument_->numMasters) },
                { "Curves", grouped(instrument_->numCurves) },
                { "Samples", grouped(instrument_->numSamples) },
                { "Memory", memory_ },
            };
            float y = 8;
            for (const auto& [name, value] : rows) {
                canvas.setColor(theme().popupLabel);
                drawText(canvas, name, Weight::Regular, 12, Align::kLeft, 14, y, 100, kRowHeight);
                canvas.setColor(theme().text);
                drawText(canvas, value, Weight::Medium, 12, Align::kRight, w() - 114, y, 100, kRowHeight);
                y += kRowHeight;
            }
            if (opcodes_.empty())
                return;
            canvas.setColor(theme().popupBorder);
            canvas.fill(14, y + 5, w() - 28, 1);
            y += 14;
            canvas.setColor(theme().text);
            drawText(canvas, count(static_cast<unsigned>(instrument_->unsupportedOpcodes.size()), "opcode") + " not supported, ignored",
                Weight::Regular, 12, Align::kLeft, 14, y, w() - 28, kLineHeight);
            canvas.setColor(theme().popupLabel);
            for (const std::string& line : opcodes_) {
                y += kLineHeight;
                drawText(canvas, line, Weight::Regular, 12, Align::kLeft, 14, y, w() - 28, kLineHeight);
            }
        }

        std::shared_ptr<const InstrumentDescription> instrument_;
        std::string memory_; // as shown
        std::vector<std::string> opcodes_; // lines
    };

} // namespace

// --- TitleBar

TitleBar::TitleBar(Context& context)
    : Widget(context)
    , file_("*") // so that it is seen as changed
    , fileMenu_(context, kIconMore, "Edit, reload or create", [this] { openFileMenu(); })
    , info_(context, kIconInfo, "Details of this instrument", [this] { openDetails(); })
    , logo_(new Logo(context, [this] { openAbout(); }))
    , name_(new NameButton(context, [this] { openBrowser(); }))
    , problems_(new ProblemsButton(context, [this] { openProblems(); }))
{
    tabs_.emplace_back(new Tab(context, kIconControls, "Controls", Page::Controls));
    tabs_.emplace_back(new Tab(context, kIconSettings, "Settings", Page::Settings));
    if (context.devices)
        tabs_.emplace_back(new Tab(context, kIconDevices, "Audio and MIDI", Page::Devices));
    addChild(fileMenu_);
    addChild(info_);
    addChild(logo_.get());
    addChild(name_.get());
    addChild(problems_.get(), false);
    for (auto& tab : tabs_)
        addChild(tab.get());
}

TitleBar::~TitleBar() = default;

void TitleBar::refresh()
{
    for (auto& tab : tabs_)
        tab->refresh();
    const std::string file = context_.host.file(FileKind::Sfz);
    const bool failed = context_.status == InstrumentStatus::Failed && !context_.host.loading();
    if (file != file_ || failed != failed_ || instrument_ != context_.instrument || loading_ != context_.loading || status_ != context_.status) {
        file_ = file;
        failed_ = failed;
        loading_ = context_.loading;
        status_ = context_.status;
        instrument_ = context_.instrument;
        const bool counted = !loading_ && status_ == InstrumentStatus::Loaded;
        counts_ = loading_ ? "Loading\u2026" : counted ? count(instrument_->numRegions, "region") + "   " + count(instrument_->numSamples, "sample")
                                                       : std::string();
        name_->setFile(file, failed);
        problems_->setNumber(instrument_->numProblems);
        problems_->setVisible(!loading_ && instrument_->numProblems > 0);
        const auto unsupported = static_cast<unsigned>(instrument_->unsupportedOpcodes.size());
        info_.setTooltip("Details of this instrument" + (unsupported > 0 ? " (" + count(unsupported, "opcode") + " not supported)" : ""));
        layout();
        redraw();
    }
    if (loading_)
        redraw(); // the line moves
}

void TitleBar::layout()
{
    constexpr float nameLeft = 94.0f;
    logo_->place(20, 11, 53, 26);
    const float tabs = w() - 20 - tabsWidth(tabs_.size());
    info_.place(tabs - 14 - 28, 10, 28, 28);
    for (size_t i = 0; i < tabs_.size(); ++i)
        tabs_[i]->place(tabs + 40 * static_cast<float>(i), 0, 32, h() - 1);
    // The name has the room which the counts and the problems leave
    constexpr float minName = 112.0f, maxName = 432.0f;
    const float counts = w() - countsRight(tabs_.size()) - textWidth(counts_, font(Weight::Regular, 12, 2.0f));
    const auto roomForName = [&] { return counts - nameLeft - 4 - 28 - 16 - (problems_->isVisible() ? problems_->preferredWidth() + 5 : 0); };
    problems_->setShort(false);
    if (problems_->isVisible() && name_->fit(maxName) > roomForName())
        problems_->setShort(true);
    const float name = name_->fit(std::clamp(roomForName(), minName, maxName));
    const float problems = problems_->preferredWidth();
    problems_->place(counts - problems - 5, 10, problems, 28);
    name_->place(nameLeft, 10, name, 28);
    fileMenu_.place(nameLeft + name + 4, 10, 28, 28);
}

void TitleBar::paint(Canvas& canvas)
{
    canvas.setColor(theme().secondaryText);
    drawText(canvas, counts_, Weight::Regular, 12, Align::kRight, w() - countsRight(tabs_.size()) - 300, 0, 300, h() - 1);
    canvas.setColor(theme().separator);
    canvas.fill(0, h() - 1, w(), 1);
    if (loading_) {
        const float time = static_cast<float>(visage::time::milliseconds() % kLoadingTime) / static_cast<float>(kLoadingTime);
        canvas.setColor(theme().accent);
        canvas.fill(-kLoadingWidth + time * (w() + kLoadingWidth), h() - 2, kLoadingWidth, 2);
    }
}

void TitleBar::openBrowser()
{
    context_.overlay->openAt(std::make_unique<Browser>(context_), *name_, Browser::kWidth, Browser::kHeight);
}

void TitleBar::openFileMenu()
{
    std::vector<Menu::Item> items;
    if (!file_.empty()) {
        if (fileExists(file_))
            items.push_back({ "Edit in text editor", false, [this] { openInEditor(file_); } });
        items.push_back({ "Reload", false, [this] { context_.host.setFile(FileKind::Sfz, file_); } });
        if (!changedControllers().empty())
            items.push_back({ "Reset controls", false, [this] { resetControllers(); } });
    }
    const std::string folder = file_.empty() ? userFolder() : folderOf(file_);
    items.push_back({ file_.empty() ? "Open the instrument folder" : "Show in folder", false, [folder] { openFolder(folder); } });
    items.push_back({ "New instrument\u2026", false, [this] { context_.createInstrument(); } });
    const float height = Menu::heightFor(items.size());
    context_.overlay->openAt(std::make_unique<Menu>(context_, std::move(items)), fileMenu_, 180, height);
}

/// Those which the window shows and which don't have their default value
std::vector<int> TitleBar::changedControllers() const
{
    std::vector<int> controllers;
    if (context_.status != InstrumentStatus::Loaded)
        return controllers;
    const InstrumentDescription& instrument = *context_.instrument;
    for (int cc = 0; cc < kNumCCs; ++cc) {
        const bool inOutputRow = (cc == 7 || cc == 10) && instrument.ccUsed.test(static_cast<size_t>(cc));
        if ((inOutputRow || isInstrumentControl(instrument, cc)) && std::abs(context_.host.value(paramOfController(cc)) - defaultOf(cc)) > 1e-4f)
            controllers.push_back(cc);
    }
    return controllers;
}

float TitleBar::defaultOf(int cc) const
{
    return std::clamp(context_.instrument->ccDefault[static_cast<size_t>(cc)], 0.0f, 1.0f);
}

void TitleBar::resetControllers()
{
    for (int cc : changedControllers()) {
        const ParamId param = paramOfController(cc);
        context_.host.beginEdit(param);
        context_.host.setValue(param, defaultOf(cc));
        context_.host.endEdit(param);
    }
}

void TitleBar::openDetails()
{
    auto popup = std::make_unique<Details>(context_);
    const float height = popup->preferredHeight();
    context_.overlay->openAt(std::move(popup), info_, Details::kWidth, height, true);
}

void TitleBar::openAbout()
{
    context_.overlay->openAt(std::make_unique<About>(context_), *logo_, About::kWidth, About::kHeight);
}

void TitleBar::openProblems()
{
    auto popup = std::make_unique<ProblemsPopup>(context_);
    const float height = popup->preferredHeight();
    context_.overlay->openAt(std::move(popup), *problems_, ProblemsPopup::kWidth, height, true);
}

// --- OutputRow

namespace {
    constexpr float kMetersWidth = 120.0f;
}

/// Range in which the controllers are shown
class OutputRow::RangeButton final : public Widget {
public:
    using Widget::Widget;
    std::string tooltip() override { return context_.state.highResolution ? "Show the values from 0 to 127" : "Show the values from 0 to 1"; }

private:
    void paint(Canvas& canvas) override
    {
        canvas.setColor(hovered() ? theme().fieldHovered : theme().field);
        canvas.fill(0, 0, w(), h());
        canvas.setColor(theme().text);
        drawText(canvas, context_.state.highResolution ? "0\u20131" : "0\u2013127", Weight::Medium, 12, Align::kCenter, 0, 0, w(), h());
    }
    void mouseDown(const MouseEvent& event) override
    {
        if (!event.isLeftButton())
            return;
        context_.state.highResolution = !context_.state.highResolution;
        topParentFrame()->redrawAll();
    }
};

OutputRow::OutputRow(Context& context)
    : Widget(context)
    , range_(new RangeButton(context))
    , stop_(context, kIconStop, "Stop all the notes", [&context] { context.devices->stopNotes(); })
    , volume_(context, { SliderSpec::Kind::Volume, paramOfController(7), "Volume", "MIDI volume of the instrument (CC 7)", 60, 64, 100.0f / 127.0f })
    , pan_(context, { SliderSpec::Kind::Pan, paramOfController(10), "Pan", "MIDI pan of the instrument (CC 10)", 38, 58, 0.5f })
    , levels_(static_cast<size_t>(context.host.channels()))
    , newLevels_(levels_.size())
    , clippingUntil_(levels_.size())
{
    addChild(range_.get(), false);
    addChild(stop_, context.devices != nullptr); // the hosts of the plugins have a button for it
    addChild(volume_);
    addChild(pan_);
}

OutputRow::~OutputRow() = default;

void OutputRow::refresh()
{
    if (instrument_ != context_.instrument || status_ != context_.status) {
        instrument_ = context_.instrument;
        status_ = context_.status;
        // Not for the test tone. Those with another role are with the other controls.
        const auto shown = [this](int cc) { return status_ == InstrumentStatus::Loaded && instrument_->ccUsed.test(static_cast<size_t>(cc)) && !isInstrumentControl(*instrument_, cc); };
        volume_.setVisible(shown(7));
        pan_.setVisible(shown(10));
        volume_.setFallback(instrument_->ccDefault[7]);
        pan_.setFallback(instrument_->ccDefault[10]);
        hasControls_ = false;
        for (int cc = 0; cc < kNumCCs; ++cc)
            hasControls_ = hasControls_ || isInstrumentControl(*instrument_, cc);
        layout();
    }
    const bool hasRange = context_.state.page == Page::Controls && hasControls_ && status_ == InstrumentStatus::Loaded;
    if (hasRange != range_->isVisible()) {
        range_->setVisible(hasRange);
        redraw();
    }
    volume_.refresh();
    pan_.refresh();

    const int voices = context_.host.voices();
    if (voices != voices_) {
        voices_ = voices;
        stop_.setDimmed(voices == 0);
        redraw();
    }
    bool changed = false;
    const long long now = visage::time::milliseconds();
    context_.host.takePeaks(newLevels_.data());
    for (size_t c = 0; c < clippingUntil_.size(); ++c) {
        const bool clipping = clippingUntil_[c] != 0;
        if (newLevels_[c] > 1.0f)
            clippingUntil_[c] = now + kClippingTime;
        else if (now >= clippingUntil_[c])
            clippingUntil_[c] = 0;
        changed = changed || clipping != (clippingUntil_[c] != 0);
    }
    context_.host.levels(newLevels_.data());
    if (changed || newLevels_ != levels_) {
        levels_.swap(newLevels_);
        redraw();
    }
}

std::string OutputRow::tooltip()
{
    if (!overMeters_)
        return {};
    const std::string channels = levels_.size() > 2 ? "Levels of the " + std::to_string(levels_.size()) + " output channels" : "Output level, left and right";
    return channels + ", from -60 to 0 dB";
}

visage::Bounds OutputRow::tooltipArea() const
{
    return { w() - kMetersWidth - 20, 0, kMetersWidth, h() };
}

void OutputRow::hoverMoved(Point point)
{
    overMeters_ = tooltipArea().contains(point);
}

void OutputRow::layout()
{
    range_->place(20, 7, 48, 24);
    volume_.place(91, 4, 213, 30);
    pan_.place(volume_.isVisible() ? 322 : 91, 4, 176, 30);
    stop_.place(w() - kMetersWidth - 20 - 6 - 24, 7, 24, 24);
}

void OutputRow::paint(Canvas& canvas)
{
    const float center = (h() - 1) * 0.5f;
    if (range_->isVisible()) {
        canvas.setColor(theme().popupBorder);
        canvas.fill(80, center - 9, 1, 18);
    }
    canvas.setColor(theme().separator);
    canvas.fill(0, h() - 1, w(), 1);

    canvas.setColor(theme().secondaryText);
    const float voicesRight = w() - kMetersWidth - 20 - 12 - (context_.devices ? 22 : 0);
    drawText(canvas, count(static_cast<unsigned>(std::max(0, voices_)), "voice"), Weight::Regular, 12, Align::kRight, voicesRight - 100, 0, 100, h() - 1);

    const float numLevels = static_cast<float>(levels_.size());
    const float pitch = std::min(7.0f, 32.0f / numLevels);
    const float height = pitch < 7.0f ? std::max(1.0f, pitch - 1.0f) : 4.0f;
    const float left = w() - kMetersWidth - 20;
    float y = center - 0.5f * (pitch * numLevels - (pitch - height));
    for (size_t c = 0; c < levels_.size(); ++c) {
        const float decibels = 20.0f * std::log10(std::max(levels_[c], 1e-5f));
        canvas.setColor(theme().meterTrack);
        canvas.roundedRectangle(left, y, kMetersWidth, height, 0.5f * height);
        const float level = kMetersWidth * std::clamp(1.0f + decibels / 60.0f, 0.0f, 1.0f);
        canvas.setColor(theme().accent);
        if (level > 0.0f)
            canvas.roundedRectangle(left, y, level, height, 0.5f * height);
        if (clippingUntil_[c] != 0) {
            canvas.setColor(theme().clipping);
            canvas.roundedRectangle(left + kMetersWidth - 8, y, 8, height, 0.5f * height);
        }
        y += pitch;
    }
}

} // namespace sfizz2
