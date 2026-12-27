// apps/numkit/nk_ui_native.hpp
// Native GuiKit implementation of numkit::nk_lang::UiHost for `numkit app.nk` and headless TestDriver tests.
#pragma once

#include <guikit/context.hpp>
#include <guikit/testing/test_driver.hpp>
#include <keel/array.h>
#include <keel/core.h>
#include <keel/function.h>
#include <keel/function_ref.h>
#include <keel/hash_map.h>
#include <keel/string.h>
#include <numkit/nk_lang/ui_host.hpp>

namespace guikit {
class MainWindow;
class TabBarScope;
} // namespace guikit

namespace numkit::cli {

class NativeGuiKitUiHost final : public numkit::nk_lang::UiHost
{
public:
    NativeGuiKitUiHost() = default;
    ~NativeGuiKitUiHost() override = default;

    NativeGuiKitUiHost(const NativeGuiKitUiHost &) = delete;
    NativeGuiKitUiHost &operator=(const NativeGuiKitUiHost &) = delete;

    // Optional headless TestDriver hook for deterministic automated UI tests.
    void setHeadlessDriver(guikit::TestDriver *driver,
                           keel::Function<void(guikit::TestDriver &)> script = {}) noexcept;
    void clearHeadlessDriver() noexcept;

    void renderFrame(guikit::Context &ui, keel::FunctionRef<void()> viewPass);

    void run(const nk_lang::UiRunOpts &opts, keel::FunctionRef<void()> viewPass) override;
    void wake() noexcept override;
    void toast(keel::StringRef message, keel::StringRef variant) override;

    void card(keel::u64 siteId, const nk_lang::UiBoxOpts &opts, keel::FunctionRef<void()> body) override;
    void row(keel::u64 siteId, const nk_lang::UiBoxOpts &opts, keel::FunctionRef<void()> body) override;
    void column(keel::u64 siteId, const nk_lang::UiBoxOpts &opts, keel::FunctionRef<void()> body) override;
    void splitView(keel::u64 siteId, keel::f64 ratio, bool vertical, keel::FunctionRef<void()> body) override;
    void tabBar(keel::u64 siteId, keel::FunctionRef<void()> body) override;
    void tab(keel::u64 siteId, keel::StringRef title, keel::FunctionRef<void()> body) override;
    void modal(keel::u64 siteId, keel::StringRef title,
               keel::FunctionRef<void()> onClose, keel::FunctionRef<void()> body) override;
    void scrollArea(keel::u64 siteId, const nk_lang::UiBoxOpts &opts, keel::FunctionRef<void()> body) override;

    void heading(keel::u64 siteId, keel::StringRef text, keel::i64 level) override;
    void label(keel::u64 siteId, keel::StringRef text) override;
    [[nodiscard]] bool button(keel::u64 siteId, keel::StringRef label,
                              keel::StringRef icon, keel::StringRef variant) override;
    [[nodiscard]] bool slider(keel::u64 siteId, keel::f64 &ioVal,
                              keel::f64 minVal, keel::f64 maxVal, keel::StringRef format) override;
    [[nodiscard]] bool stepSlider(keel::u64 siteId, keel::f64 &ioVal,
                                  keel::f64 minVal, keel::f64 maxVal,
                                  keel::f64 step, keel::StringRef format) override;
    [[nodiscard]] bool toggleSwitch(keel::u64 siteId, bool &ioVal, keel::StringRef label) override;
    [[nodiscard]] bool checkbox(keel::u64 siteId, bool &ioVal, keel::StringRef label) override;
    [[nodiscard]] bool inputField(keel::u64 siteId, keel::String &ioVal,
                                  keel::StringRef placeholder) override;
    [[nodiscard]] bool select(keel::u64 siteId, keel::i64 &ioIndex1,
                              keel::ArrayRef<keel::String> items,
                              keel::StringRef placeholder) override;
    void canvasWidget(keel::u64 siteId, keel::f64 width, keel::f64 height,
                      keel::FunctionRef<void(nk_lang::UiCanvas &, const nk_lang::UiRect &)> draw) override;

    void invokeCanvasDraw(keel::usize idx, guikit::ICanvas &canvas, guikit::Rect bounds);

private:
    enum class RecCanvasCmdKind : keel::u8
    {
        FillRect,
        FillRoundRect,
        Polyline,
        Text
    };

    struct RecCanvasCmd
    {
        RecCanvasCmdKind kind = RecCanvasCmdKind::FillRect;
        nk_lang::UiRect rect{};
        keel::f64 radius = 0.0;
        keel::f64 minY = 0.0;
        keel::f64 maxY = 1.0;
        keel::f64 lineWidth = 1.5;
        keel::f64 fontSize = 13.0;
        keel::i64 gridDivs = 0;
        keel::u32 rgba = 0u;
        keel::String text;
        keel::String align;
        keel::Array<keel::f64> samples;
    };

    struct CanvasSlice
    {
        keel::u64 siteId = 0u;
        keel::f64 virtW = 640.0;
        keel::f64 virtH = 180.0;
        keel::usize begin = 0u;
        keel::usize end = 0u;
    };

    guikit::Context *ui_ = nullptr;
    guikit::MainWindow *activeWindow_ = nullptr;
    guikit::TestDriver *headlessDriver_ = nullptr;
    keel::Function<void(guikit::TestDriver &)> headlessScript_{};
    bool frameMutated_ = false;
    bool skipCanvasCallbacks_ = false;
    keel::Array<RecCanvasCmd> recordedCmds_;
    keel::Array<CanvasSlice> frameCanvases_;
    keel::HashMap<keel::u64, nk_lang::UiRect> canvasSizes_;
    keel::Array<guikit::TabBarScope *> tabBarStack_;
    keel::HashMap<keel::u64, keel::f32> splitRatios_;
    keel::HashMap<keel::u64, bool> modalOpen_;
};

} // namespace numkit::cli
