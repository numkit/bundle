// tests/nk_stage2_ui_test.cpp
// Headless GuiKit TestDriver test for §7 AnalyzerApp running on NativeGuiKitUiHost.
#include <gtest/gtest.h>

#ifdef NUMKIT_TEST_WITH_GUIKIT

#include <keel/fs.h>
#include <keel/string.h>
#include <guikit/testing/test_driver.hpp>
#include "test_engine.hpp"
#include <numkit/nk_lang/runtime.hpp>
#include <numkit/nk_ui/guikit_ui_host.hpp>
#include <numkit/nk_ui/ui_host.hpp>

namespace {

TEST(NkStage2UiTest, AnalyzerAppRunsInteractivelyWithZeroLagSettle)
{
    keel::String src;
    if (keel::fs_exists("examples/analyzer_app.nk")) {
        auto r = keel::fs_read_text("examples/analyzer_app.nk");
        ASSERT_TRUE(r.is_ok());
        src = keel::move(r.value());
    } else if (keel::fs_exists("../examples/analyzer_app.nk")) {
        auto r = keel::fs_read_text("../examples/analyzer_app.nk");
        ASSERT_TRUE(r.is_ok());
        src = keel::move(r.value());
    } else {
        auto r = keel::fs_read_text("../../examples/analyzer_app.nk");
        ASSERT_TRUE(r.is_ok());
        src = keel::move(r.value());
    }

    numkit::test_support::TestEngine eng;
    numkit::nk_ui::GuiKitUiHost host;
    numkit::nk_ui::install(eng, &host);

    bool sawTitle = false;
    bool sawPause = false;
    bool sawResume = false;
    bool sawInitSlider = false;
    bool sawBoostedSlider = false;

    guikit::TestDriver driver;
    host.setHeadlessDriver(&driver, [&](guikit::TestDriver& d) {
        sawTitle = d.ContainsText("Spectrum Monitor");
        sawPause = d.Exists("Pause");
        sawInitSlider = d.ContainsText("-40.0 dB");

        d.Click("Pause");
        sawResume = d.Exists("Resume");

        d.Click("Boost +3 dB");
        sawBoostedSlider = d.ContainsText("-37.0 dB");
    });

    auto res = numkit::nk_lang::evalSourceSafe(eng, src.as_ref());
    host.clearHeadlessDriver();
    numkit::nk_ui::setUiHost(eng, nullptr);

    ASSERT_TRUE(res.ok) << res.errorMessage.c_str();
    EXPECT_TRUE(sawTitle);
    EXPECT_TRUE(sawPause);
    EXPECT_TRUE(sawInitSlider);
    EXPECT_TRUE(sawResume);
    EXPECT_TRUE(sawBoostedSlider);
}

} // namespace

#endif // NUMKIT_TEST_WITH_GUIKIT
