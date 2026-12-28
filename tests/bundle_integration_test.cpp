// tests/bundle_integration_test.cpp
// Bundle integration tests verifying cross-module composition:
// crypto.*, save + who/whos -file, format integration, decentralized help, pkg.

#include <gtest/gtest.h>
#include <keel/core.h>
#include <keel/fs.h>
#include "test_engine.hpp"

using namespace numkit;

TEST(BundleIntegrationTest, CryptoModuleHashMacKdf)
{
    numkit::test_support::TestEngine engine;
    Value sha = engine.eval("s_ = crypto.sha256('abc'); s_");
    EXPECT_EQ(sha.toString(),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    Value mac = engine.eval("m_ = crypto.hmac('key', 'The quick brown fox jumps over the lazy dog', 'SHA-256'); m_");
    EXPECT_EQ(mac.toString(),
              "f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8");

    Value h = engine.eval(
        "h1 = crypto.Digest('SHA-256'); "
        "h1.update('ab'); h1.update('c'); "
        "d_ = h1.hexdigest(); d_");
    EXPECT_EQ(h.toString(), sha.toString());
}

TEST(BundleIntegrationTest, WhoAndWhosFileInspectsSavedMatFile)
{
    numkit::test_support::TestEngine engine;
    auto tmpDirRes = keel::fs_create_temp_dir("numkit_who_file_");
    ASSERT_TRUE(tmpDirRes.is_ok());
    keel::String path = keel::path_join(tmpDirRes->as_ref(), "test.mat");
    for (char &c : path) {
        if (c == '\\') c = '/';
    }

    engine.setVariable("alpha", Value::matrix(2, 3, ValueType::DOUBLE, engine.allocator()));
    engine.setVariable("beta", Value::fromString("hello", engine.allocator()));
    engine.eval(keel::format("save('{}', 'alpha', 'beta');", path));

    Value whoNames = engine.eval(keel::format("w_ = who('-file', '{}'); w_", path));
    ASSERT_TRUE(whoNames.isCell());
    EXPECT_EQ(whoNames.numel(), 2u);

    Value whosInfo = engine.eval(keel::format("s_ = whos('-file', '{}'); s_", path));
    ASSERT_TRUE(whosInfo.isStruct());
    EXPECT_EQ(whosInfo.numel(), 2u);

    keel::String captured;
    engine.setOutputFunc([&captured](keel::StringRef s) { captured.append(s); });
    engine.eval(keel::format("whos('-file', '{}');", path));
    EXPECT_NE(captured.find("alpha"), keel::kInvalidIndex);
    EXPECT_NE(captured.find("beta"), keel::kInvalidIndex);
    EXPECT_NE(captured.find("2x3"), keel::kInvalidIndex);

    (void)keel::fs_remove_all(tmpDirRes->as_ref());
}

TEST(BundleIntegrationTest, DecentralizedHelpListsToolboxTopics)
{
    numkit::test_support::TestEngine engine;
    Value cats = engine.eval("c_ = categories(); c_");
    ASSERT_TRUE(cats.isCell());
    EXPECT_GE(cats.numel(), 8u);

    Value hMath = engine.eval("hm_ = help('elfun'); hm_");
    EXPECT_NE(hMath.toString().find("sin"), keel::kInvalidIndex);

    Value hPkg = engine.eval("hp_ = help('pkg'); hp_");
    EXPECT_NE(hPkg.toString().find("pkg"), keel::kInvalidIndex);
}
