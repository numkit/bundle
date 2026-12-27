// apps/numkit/nk_ui_native.cpp
// Native GuiKit implementation of numkit::nk_lang::UiHost with 0-lag immediate settle pass (§13.1).
#include "nk_ui_native.hpp"

#include <guikit/actions/button.hpp>
#include <guikit/actions/tab_bar.hpp>
#include <guikit/app/main_window.hpp>
#include <guikit/backend/null_canvas.hpp>
#include <guikit/controls/checkbox.hpp>
#include <guikit/controls/slider.hpp>
#include <guikit/controls/switch.hpp>
#include <guikit/display/canvas_widget.hpp>
#include <guikit/display/heading.hpp>
#include <guikit/display/text.hpp>
#include <guikit/fields/input_field.hpp>
#include <guikit/fields/select.hpp>
#include <guikit/layout/column.hpp>
#include <guikit/layout/row.hpp>
#include <guikit/layout/scroll_area.hpp>
#include <guikit/layout/split_view.hpp>
#include <guikit/overlays/modal.hpp>
#include <guikit/overlays/toast.hpp>
#include <guikit/surfaces/card.hpp>
#ifdef NUMKIT_GUIKIT_WITH_NATIVE
#include <guikit/native.hpp>
#endif

namespace numkit::cli {

namespace {

guikit::UiVariant mapVariant(keel::StringRef name) noexcept
{
    if (name == "Primary") return guikit::UiVariant::Primary;
    if (name == "Success") return guikit::UiVariant::Success;
    if (name == "Warning") return guikit::UiVariant::Warning;
    if (name == "Danger") return guikit::UiVariant::Danger;
    if (name == "Info") return guikit::UiVariant::Info;
    return guikit::UiVariant::Default;
}

guikit::Icon mapIcon(keel::StringRef name) noexcept
{
    if (name == "Flash") return guikit::Icon::Flash();
    if (name == "Play") return guikit::Icon::Play();
    if (name == "Pause") return guikit::Icon::Pause();
    if (name == "Stop") return guikit::Icon::Stop();
    if (name == "Check") return guikit::Icon::Check();
    if (name == "Close") return guikit::Icon::Close();
    if (name == "Plus") return guikit::Icon::Plus();
    if (name == "Minus") return guikit::Icon::Minus();
    if (name == "Refresh") return guikit::Icon::Refresh();
    if (name == "Settings") return guikit::Icon::Settings();
    if (name == "Search") return guikit::Icon::Search();
    if (name == "Save") return guikit::Icon::Save();
    if (name == "Copy") return guikit::Icon::Copy();
    if (name == "Edit") return guikit::Icon::Edit();
    if (name == "Trash") return guikit::Icon::Trash();
    if (name == "Info") return guikit::Icon::Info();
    if (name == "Warning") return guikit::Icon::Warning();
    if (name == "Error") return guikit::Icon::Error();
    if (name == "LineChart") return guikit::Icon::LineChart();
    return guikit::Icon{};
}

guikit::HeadingLevel mapHeadingLevel(keel::i64 lvl) noexcept
{
    if (lvl <= 1) return guikit::HeadingLevel::H1;
    if (lvl == 2) return guikit::HeadingLevel::H2;
    if (lvl == 3) return guikit::HeadingLevel::H3;
    if (lvl == 4) return guikit::HeadingLevel::H4;
    if (lvl == 5) return guikit::HeadingLevel::H5;
    return guikit::HeadingLevel::H6;
}

guikit::Color colorFromRgba(keel::u32 rgba) noexcept
{
    return guikit::Color::Hex(rgba, true);
}

class GuiKitCanvasAdapter final : public numkit::nk_lang::UiCanvas
{
public:
    explicit GuiKitCanvasAdapter(guikit::ICanvas &canvas) noexcept : c_(canvas) {}

    void fillRect(const nk_lang::UiRect &rect, keel::u32 rgba) override
    {
        c_.DrawRect({keel::as<keel::f32>(rect.x), keel::as<keel::f32>(rect.y),
                     keel::as<keel::f32>(rect.w), keel::as<keel::f32>(rect.h)},
                    colorFromRgba(rgba));
    }

    void fillRoundedRect(const nk_lang::UiRect &rect, keel::f64 radius, keel::u32 rgba) override
    {
        c_.DrawRoundRect({keel::as<keel::f32>(rect.x), keel::as<keel::f32>(rect.y),
                          keel::as<keel::f32>(rect.w), keel::as<keel::f32>(rect.h)},
                         keel::as<keel::f32>(radius), colorFromRgba(rgba));
    }

    void strokePolyline(const nk_lang::UiRect &rect, keel::ArrayRef<keel::f64> samples,
                        keel::i64 gridDivs, keel::f64 minY, keel::f64 maxY,
                        keel::u32 rgba, keel::f64 lineWidth) override
    {
        const guikit::Rect r{keel::as<keel::f32>(rect.x), keel::as<keel::f32>(rect.y),
                             keel::as<keel::f32>(rect.w), keel::as<keel::f32>(rect.h)};
        if (r.w <= 1.0f || r.h <= 1.0f) return;
        c_.PushClip(r);
        if (gridDivs > 0) {
            const guikit::Color gridCol = guikit::Color::Rgba(148u, 163u, 184u, 36u);
            const keel::i64 divs = keel::min<keel::i64>(gridDivs, 64);
            for (keel::i64 i = 1; i < divs; ++i) {
                const keel::f32 t = keel::as<keel::f32>(i) / keel::as<keel::f32>(divs);
                c_.DrawLine({r.x + t * r.w, r.y}, {r.x + t * r.w, r.y + r.h}, gridCol, 1.0f);
                c_.DrawLine({r.x, r.y + t * r.h}, {r.x + r.w, r.y + t * r.h}, gridCol, 1.0f);
            }
        }
        const keel::usize n = samples.size();
        const keel::f64 spanY = (maxY > minY) ? (maxY - minY) : 1.0;
        if (n >= 2u) {
            guikit::VectorPath path;
            path.Reserve(n, n);
            for (keel::usize i = 0u; i < n; ++i) {
                const keel::f32 fx = r.x + (keel::as<keel::f32>(i) / keel::as<keel::f32>(n - 1u)) * r.w;
                const keel::f64 ny = keel::clamp((samples[i] - minY) / spanY, 0.0, 1.0);
                const keel::f32 fy = r.y + keel::as<keel::f32>(1.0 - ny) * r.h;
                if (i == 0u) path.MoveTo({fx, fy});
                else path.LineTo({fx, fy});
            }
            guikit::PathPaint paint;
            paint.strokeColor = colorFromRgba(rgba);
            paint.strokeWidthPx = keel::max(0.5f, keel::as<keel::f32>(lineWidth));
            paint.renderStroke = true;
            c_.DrawPath(path, paint);
        }
        c_.PopClip();
    }

    void drawText(const nk_lang::UiRect &rect, keel::StringRef text, keel::u32 rgba,
                  keel::f64 fontSize, keel::StringRef align) override
    {
        keel::f32 ax = 0.0f;
        if (align == "center") ax = 0.5f;
        else if (align == "right") ax = 1.0f;
        c_.DrawDefaultTextBox(text, {keel::as<keel::f32>(rect.x), keel::as<keel::f32>(rect.y),
                                     keel::as<keel::f32>(rect.w), keel::as<keel::f32>(rect.h)},
                              keel::as<keel::f32>(fontSize), colorFromRgba(rgba), ax, 0.5f);
    }

private:
    guikit::ICanvas &c_;
};

// Trivially-destructible POD functor for guikit::CanvasWidget arena allocation.
struct CanvasWidgetThunk
{
    NativeGuiKitUiHost *host;
    keel::usize idx;

    void operator()(guikit::ICanvas &canvas, guikit::Rect bounds,
                    const guikit::Response &, const guikit::UiTheme &) const
    {
        if (host) host->invokeCanvasDraw(idx, canvas, bounds);
    }
};

static_assert(keel::IsTriviallyDestructible<CanvasWidgetThunk>,
              "CanvasWidgetThunk must be trivially destructible");

} // namespace

void NativeGuiKitUiHost::setHeadlessDriver(guikit::TestDriver *driver,
                                           keel::Function<void(guikit::TestDriver &)> script) noexcept
{
    headlessDriver_ = driver;
    headlessScript_ = keel::move(script);
}

void NativeGuiKitUiHost::clearHeadlessDriver() noexcept
{
    headlessDriver_ = nullptr;
    headlessScript_ = {};
}

void NativeGuiKitUiHost::invokeCanvasDraw(keel::usize idx, guikit::ICanvas &canvas, guikit::Rect bounds)
{
    if (skipCanvasCallbacks_ || idx >= frameCanvases_.size()) return;
    const CanvasSlice &sl = frameCanvases_[idx];
    const keel::f64 bw = keel::as<keel::f64>(bounds.w);
    const keel::f64 bh = keel::as<keel::f64>(bounds.h);
    if (bw > 1.0 && bh > 1.0) {
        canvasSizes_.put(sl.siteId, nk_lang::UiRect{0.0, 0.0, bw, bh});
    }
    const keel::f64 sx = (sl.virtW > 0.0) ? (bw / sl.virtW) : 1.0;
    const keel::f64 sy = (sl.virtH > 0.0) ? (bh / sl.virtH) : 1.0;
    const keel::f64 bx = keel::as<keel::f64>(bounds.x);
    const keel::f64 by = keel::as<keel::f64>(bounds.y);
    GuiKitCanvasAdapter adapter(canvas);
    for (keel::usize i = sl.begin; i < sl.end && i < recordedCmds_.size(); ++i) {
        const RecCanvasCmd &cmd = recordedCmds_[i];
        const nk_lang::UiRect mapped{
            bx + cmd.rect.x * sx,
            by + cmd.rect.y * sy,
            cmd.rect.w * sx,
            cmd.rect.h * sy
        };
        switch (cmd.kind) {
        case RecCanvasCmdKind::FillRect:
            adapter.fillRect(mapped, cmd.rgba);
            break;
        case RecCanvasCmdKind::FillRoundRect:
            adapter.fillRoundedRect(mapped, cmd.radius, cmd.rgba);
            break;
        case RecCanvasCmdKind::Polyline:
            adapter.strokePolyline(mapped, cmd.samples.as_ref(), cmd.gridDivs,
                                   cmd.minY, cmd.maxY, cmd.rgba, cmd.lineWidth);
            break;
        case RecCanvasCmdKind::Text:
            adapter.drawText(mapped, cmd.text.as_ref(), cmd.rgba, cmd.fontSize, cmd.align.as_ref());
            break;
        }
    }
}

void NativeGuiKitUiHost::renderFrame(guikit::Context &ui, keel::FunctionRef<void()> viewPass)
{
    ui_ = &ui;
    frameMutated_ = false;
    skipCanvasCallbacks_ = false;
    recordedCmds_.clear();
    frameCanvases_.clear();
    tabBarStack_.clear();

    const guikit::Vec2 vpDp = ui.GetLogicalViewport();
    const keel::f32 ds = ui.GetDisplayScale();
    const keel::f32 rz = ui.GetRootZoom();
    const guikit::Vec2 vpPx = vpDp * ui.GetPixelsPerDp();

    {
        auto root = guikit::Column(ui, {.padding = guikit::Padding::All(12.0f)});
        viewPass();
    }
    guikit::ToastHost(ui);

    // Immediate settle pass (§13.1): zero 1-frame lag when an interactive control changed state.
    if (frameMutated_) {
        skipCanvasCallbacks_ = true;
        guikit::NullCanvas discard;
        ui.EndFrame(discard);
        recordedCmds_.clear();
        frameCanvases_.clear();
        tabBarStack_.clear();
        frameMutated_ = false;
        skipCanvasCallbacks_ = false;
        ui.BeginFrame(vpPx, ds, rz);
        ui.InvalidateAll();
        {
            auto root = guikit::Column(ui, {.padding = guikit::Padding::All(12.0f)});
            viewPass();
        }
        guikit::ToastHost(ui);
    }
    ui_ = nullptr;
}

void NativeGuiKitUiHost::run(const nk_lang::UiRunOpts &opts, keel::FunctionRef<void()> viewPass)
{
    if (headlessDriver_) {
        guikit::TestDriver &drv = *headlessDriver_;
        drv.SetViewport({keel::as<keel::f32>(opts.width), keel::as<keel::f32>(opts.height)});
        drv.Mount([this, viewPass](guikit::Context &ui) { renderFrame(ui, viewPass); }, 2u);
        if (headlessScript_) {
            headlessScript_(drv);
        } else if (opts.maxFrames > 2) {
            drv.Settle(keel::as<keel::u32>(opts.maxFrames - 2));
        }
        return;
    }

#ifdef NUMKIT_GUIKIT_WITH_NATIVE
    guikit::MainWindowConfig cfg{};
    cfg.title = opts.title.empty() ? keel::StringRef("NumKit App") : opts.title.as_ref();
    cfg.width = opts.width > 0 ? opts.width : 960;
    cfg.height = opts.height > 0 ? opts.height : 640;
    cfg.autoShellScope = false;
    cfg.reactiveMode = true;
    cfg.idleHeartbeatMs = -1;
    cfg.iconAsset = "";
    guikit::MainWindow win(cfg);
    activeWindow_ = &win;
    struct WinReset {
        guikit::MainWindow *&slot;
        ~WinReset() noexcept { slot = nullptr; }
    } reset{activeWindow_};
    if (opts.maxFrames > 0) {
        if (win.Initialize()) {
            for (keel::i32 f = 0; f < opts.maxFrames && win.IsRunning(); ++f) {
                win.SetRenderCallback([this, viewPass](guikit::Context &ui) { renderFrame(ui, viewPass); });
                if (!win.StepFrame()) break;
            }
            win.Shutdown();
        }
    } else {
        keel::discard(win.Run([this, viewPass](guikit::Context &ui) { renderFrame(ui, viewPass); }));
    }
#else
    keel::discard(opts);
    keel::discard(viewPass);
#endif
}

void NativeGuiKitUiHost::wake() noexcept
{
#ifdef NUMKIT_GUIKIT_WITH_NATIVE
    if (activeWindow_) activeWindow_->WakeUp();
#endif
}

void NativeGuiKitUiHost::toast(keel::StringRef message, keel::StringRef variant)
{
    if (!ui_) return;
    guikit::ShowToast(*ui_, {.message = ui_->AllocText(message), .variant = mapVariant(variant)});
}

void NativeGuiKitUiHost::card(keel::u64 siteId, const nk_lang::UiBoxOpts &opts, keel::FunctionRef<void()> body)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    guikit::CardOptions co{};
    if (opts.gap >= 0.0) co.gap = keel::as<keel::f32>(opts.gap);
    if (opts.padding >= 0.0) co.padding = guikit::Padding::All(keel::as<keel::f32>(opts.padding));
    if (opts.width >= 0.0) co.width = keel::as<keel::f32>(opts.width);
    if (opts.height >= 0.0) co.height = keel::as<keel::f32>(opts.height);
    if (opts.maxHeight >= 0.0) co.maxHeight = keel::as<keel::f32>(opts.maxHeight);
    if (opts.border.set) {
        co.border.width = keel::as<keel::f32>(opts.border.width);
        co.border.radius = keel::as<keel::f32>(opts.border.radius);
    }
    if (auto scope = guikit::Card(*ui_, co)) body();
}

void NativeGuiKitUiHost::row(keel::u64 siteId, const nk_lang::UiBoxOpts &opts, keel::FunctionRef<void()> body)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    guikit::RowOptions ro{};
    if (opts.gap >= 0.0) ro.gap = keel::as<keel::f32>(opts.gap);
    if (opts.padding >= 0.0) ro.padding = guikit::Padding::All(keel::as<keel::f32>(opts.padding));
    if (opts.width >= 0.0) ro.width = keel::as<keel::f32>(opts.width);
    if (opts.height >= 0.0) ro.height = keel::as<keel::f32>(opts.height);
    if (auto scope = guikit::Row(*ui_, ro)) body();
}

void NativeGuiKitUiHost::column(keel::u64 siteId, const nk_lang::UiBoxOpts &opts, keel::FunctionRef<void()> body)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    guikit::ColumnOptions co{};
    if (opts.gap >= 0.0) co.gap = keel::as<keel::f32>(opts.gap);
    if (opts.padding >= 0.0) co.padding = guikit::Padding::All(keel::as<keel::f32>(opts.padding));
    if (opts.width >= 0.0) co.width = keel::as<keel::f32>(opts.width);
    if (opts.height >= 0.0) co.height = keel::as<keel::f32>(opts.height);
    if (auto scope = guikit::Column(*ui_, co)) body();
}

void NativeGuiKitUiHost::splitView(keel::u64 siteId, keel::f64 ratio, bool vertical, keel::FunctionRef<void()> body)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    keel::f32 *rp = splitRatios_.get(siteId);
    if (!rp) {
        splitRatios_.put(siteId, keel::clamp(keel::as<keel::f32>(ratio), 0.1f, 0.9f));
        rp = splitRatios_.get(siteId);
    }
    guikit::SplitViewOptions so{};
    so.orientation = vertical ? guikit::Orientation::Vertical : guikit::Orientation::Horizontal;
    if (auto scope = guikit::SplitView(*ui_, *rp, so)) body();
}

void NativeGuiKitUiHost::tabBar(keel::u64 siteId, keel::FunctionRef<void()> body)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    auto scope = guikit::detail::TabBar::Open(*ui_, {});
    tabBarStack_.push_back(&scope);
    body();
    tabBarStack_.pop_back();
}

void NativeGuiKitUiHost::tab(keel::u64 siteId, keel::StringRef title, keel::FunctionRef<void()> body)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    if (!tabBarStack_.empty()) {
        if (auto pane = tabBarStack_.back()->Tab(ui_->AllocText(title))) body();
    } else {
        body();
    }
}

void NativeGuiKitUiHost::modal(keel::u64 siteId, keel::StringRef title,
                               keel::FunctionRef<void()> onClose, keel::FunctionRef<void()> body)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    bool *op = modalOpen_.get(siteId);
    if (!op) {
        modalOpen_.put(siteId, true);
        op = modalOpen_.get(siteId);
    }
    auto scope = guikit::detail::Modal::Open(*ui_, *op, {});
    if (scope.closedByUser) {
        frameMutated_ = true;
        if (onClose) onClose();
    }
    if (scope) {
        if (!title.empty()) guikit::Heading(*ui_, {.label = ui_->AllocText(title)});
        body();
    }
}

void NativeGuiKitUiHost::scrollArea(keel::u64 siteId, const nk_lang::UiBoxOpts &opts, keel::FunctionRef<void()> body)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    guikit::ScrollAreaOptions so{};
    if (opts.gap >= 0.0) so.gap = keel::as<keel::f32>(opts.gap);
    if (opts.padding >= 0.0) so.padding = guikit::Padding::All(keel::as<keel::f32>(opts.padding));
    if (opts.height >= 0.0) so.height = keel::as<keel::f32>(opts.height);
    if (opts.maxHeight >= 0.0) so.maxHeight = keel::as<keel::f32>(opts.maxHeight);
    if (auto scope = guikit::ScrollArea(*ui_, so)) body();
}

void NativeGuiKitUiHost::heading(keel::u64 siteId, keel::StringRef text, keel::i64 level)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    guikit::Heading(*ui_, {.label = ui_->AllocText(text), .level = mapHeadingLevel(level)});
}

void NativeGuiKitUiHost::label(keel::u64 siteId, keel::StringRef text)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    guikit::Text(*ui_, ui_->AllocText(text));
}

bool NativeGuiKitUiHost::button(keel::u64 siteId, keel::StringRef lbl,
                                keel::StringRef icon, keel::StringRef variant)
{
    if (!ui_) return false;
    auto id = ui_->IdScope(siteId);
    guikit::ButtonOptions bo{};
    bo.icon = mapIcon(icon);
    bo.variant = mapVariant(variant);
    const bool clicked = guikit::Button(*ui_, ui_->AllocText(lbl), bo).clicked;
    if (clicked) frameMutated_ = true;
    return clicked;
}

bool NativeGuiKitUiHost::slider(keel::u64 siteId, keel::f64 &ioVal,
                                keel::f64 minVal, keel::f64 maxVal, keel::StringRef format)
{
    if (!ui_) return false;
    auto id = ui_->IdScope(siteId);
    guikit::SliderOptions so{};
    if (!format.empty()) so.valueFormat = ui_->AllocText(format);
    const bool ch = guikit::detail::Slider::Run(*ui_, &ioVal, nullptr, nullptr, minVal, maxVal, so).changed;
    if (ch) frameMutated_ = true;
    return ch;
}

bool NativeGuiKitUiHost::stepSlider(keel::u64 siteId, keel::f64 &ioVal,
                                    keel::f64 minVal, keel::f64 maxVal,
                                    keel::f64 step, keel::StringRef format)
{
    if (!ui_) return false;
    auto id = ui_->IdScope(siteId);
    guikit::SliderOptions so{};
    so.step = step;
    if (!format.empty()) so.valueFormat = ui_->AllocText(format);
    const bool ch = guikit::detail::Slider::Run(*ui_, &ioVal, nullptr, nullptr, minVal, maxVal, so).changed;
    if (ch) frameMutated_ = true;
    return ch;
}

bool NativeGuiKitUiHost::toggleSwitch(keel::u64 siteId, bool &ioVal, keel::StringRef lbl)
{
    if (!ui_) return false;
    auto id = ui_->IdScope(siteId);
    const bool ch = lbl.empty()
        ? guikit::Switch(*ui_, ioVal).changed
        : guikit::Switch(*ui_, ui_->AllocText(lbl), ioVal).changed;
    if (ch) frameMutated_ = true;
    return ch;
}

bool NativeGuiKitUiHost::checkbox(keel::u64 siteId, bool &ioVal, keel::StringRef lbl)
{
    if (!ui_) return false;
    auto id = ui_->IdScope(siteId);
    const bool ch = lbl.empty()
        ? guikit::Checkbox(*ui_, ioVal).changed
        : guikit::Checkbox(*ui_, ui_->AllocText(lbl), ioVal).changed;
    if (ch) frameMutated_ = true;
    return ch;
}

bool NativeGuiKitUiHost::inputField(keel::u64 siteId, keel::String &ioVal, keel::StringRef placeholder)
{
    if (!ui_) return false;
    auto id = ui_->IdScope(siteId);
    guikit::InputFieldOptions io{};
    if (!placeholder.empty()) io.placeholder = ui_->AllocText(placeholder);
    const bool ch = guikit::InputField(*ui_, ioVal, io).changed;
    if (ch) frameMutated_ = true;
    return ch;
}

bool NativeGuiKitUiHost::select(keel::u64 siteId, keel::i64 &ioIndex1,
                                keel::ArrayRef<keel::String> items, keel::StringRef placeholder)
{
    if (!ui_) return false;
    auto id = ui_->IdScope(siteId);
    keel::Array<keel::StringRef> refs;
    refs.reserve(items.size());
    for (const auto &it : items) refs.push_back(ui_->AllocString(it.as_ref()));
    guikit::SelectOptions so{};
    if (!placeholder.empty()) so.placeholder = ui_->AllocText(placeholder);
    keel::i32 idx0 = ioIndex1 >= 1 ? keel::as<keel::i32>(ioIndex1 - 1) : 0;
    const bool ch = guikit::detail::Select::Run(*ui_, nullptr, &idx0, keel::StringSink{}, nullptr,
                                                refs.as_ref(), so).changed;
    if (ch) {
        ioIndex1 = keel::as<keel::i64>(idx0 + 1);
        frameMutated_ = true;
    }
    return ch;
}

void NativeGuiKitUiHost::canvasWidget(keel::u64 siteId, keel::f64 width, keel::f64 height,
                                      keel::FunctionRef<void(nk_lang::UiCanvas &, const nk_lang::UiRect &)> draw)
{
    if (!ui_) return;
    auto id = ui_->IdScope(siteId);
    guikit::CanvasWidgetOptions cwo{};
    if (width >= 0.0) cwo.width = keel::as<keel::f32>(width);
    if (height >= 0.0) cwo.height = keel::as<keel::f32>(height);
    cwo.intrinsicSize = {width >= 0.0 ? keel::as<keel::f32>(width) : 320.0f,
                         height >= 0.0 ? keel::as<keel::f32>(height) : 180.0f};
    keel::f64 virtW = (width > 0.0) ? width : 640.0;
    keel::f64 virtH = (height > 0.0) ? height : 180.0;
    if (const nk_lang::UiRect *cached = canvasSizes_.get(siteId)) {
        if (cached->w > 1.0 && cached->h > 1.0) {
            virtW = cached->w;
            virtH = cached->h;
        }
    }
    struct NativeCanvasRecorder final : public nk_lang::UiCanvas
    {
        keel::Array<RecCanvasCmd> &out;
        explicit NativeCanvasRecorder(keel::Array<RecCanvasCmd> &cmds) noexcept : out(cmds) {}

        void fillRect(const nk_lang::UiRect &rect, keel::u32 rgba) override
        {
            RecCanvasCmd cmd{};
            cmd.kind = RecCanvasCmdKind::FillRect;
            cmd.rect = rect;
            cmd.rgba = rgba;
            out.push_back(keel::move(cmd));
        }

        void fillRoundedRect(const nk_lang::UiRect &rect, keel::f64 radius, keel::u32 rgba) override
        {
            RecCanvasCmd cmd{};
            cmd.kind = RecCanvasCmdKind::FillRoundRect;
            cmd.rect = rect;
            cmd.radius = radius;
            cmd.rgba = rgba;
            out.push_back(keel::move(cmd));
        }

        void strokePolyline(const nk_lang::UiRect &rect, keel::ArrayRef<keel::f64> samples,
                            keel::i64 gridDivs, keel::f64 minY, keel::f64 maxY,
                            keel::u32 rgba, keel::f64 lineWidth) override
        {
            RecCanvasCmd cmd{};
            cmd.kind = RecCanvasCmdKind::Polyline;
            cmd.rect = rect;
            cmd.gridDivs = gridDivs;
            cmd.minY = minY;
            cmd.maxY = maxY;
            cmd.rgba = rgba;
            cmd.lineWidth = lineWidth;
            if (!samples.empty()) {
                cmd.samples.resize(samples.size(), 0.0);
                keel::mem_copy(cmd.samples.data(), samples.data(), samples.size() * sizeof(keel::f64));
            }
            out.push_back(keel::move(cmd));
        }

        void drawText(const nk_lang::UiRect &rect, keel::StringRef text, keel::u32 rgba,
                      keel::f64 fontSize, keel::StringRef align) override
        {
            RecCanvasCmd cmd{};
            cmd.kind = RecCanvasCmdKind::Text;
            cmd.rect = rect;
            cmd.rgba = rgba;
            cmd.fontSize = fontSize;
            cmd.text = keel::String::from(text);
            cmd.align = keel::String::from(align);
            out.push_back(keel::move(cmd));
        }
    };
    const keel::usize begin = recordedCmds_.size();
    if (!skipCanvasCallbacks_ && draw) {
        NativeCanvasRecorder rec(recordedCmds_);
        draw(rec, nk_lang::UiRect{0.0, 0.0, virtW, virtH});
    }
    const keel::usize end = recordedCmds_.size();
    const keel::usize idx = frameCanvases_.size();
    frameCanvases_.push_back(CanvasSlice{siteId, virtW, virtH, begin, end});
    keel::discard(guikit::CanvasWidget(*ui_, cwo, CanvasWidgetThunk{this, idx}));
}

} // namespace numkit::cli

namespace numkit {

void runWithNativeGuiKitUiHost(keel::FunctionRef<void(nk_lang::UiHost &)> fn)
{
    cli::NativeGuiKitUiHost host;
    fn(host);
}

} // namespace numkit
