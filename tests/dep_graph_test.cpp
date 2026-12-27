// Statement dependency facts + DAG + dirty propagation (portion A & B1).
// Integration test exercising both m_lang's computeStatementFacts / toReactiveFacts
// and engine's language-agnostic DependencyGraph.

#include <keel/core.h>
#include <keel/math.h>
#include <keel/array.h>
#include "reactive/dependency_graph.hpp"
#include "runtime/dep_facts.hpp"
#include <numkit/m_lang/lexer.hpp>
#include <numkit/m_lang/parser.hpp>

#include <gtest/gtest.h>
#include <sstream>

using namespace numkit;

namespace {

keel::Array<m_lang::StatementFacts> factsOf(const std::string &src)
{
    m_lang::Lexer lexer(src);
    m_lang::Parser p(lexer.tokenize());
    auto prog = p.parse();
    return m_lang::computeStatementFacts(prog.get());
}

keel::Array<StatementFacts> toEngineFacts(keel::ArrayRef<m_lang::StatementFacts> mf)
{
    auto rf = m_lang::toReactiveFacts(mf);
    keel::Array<StatementFacts> out;
    out.reserve(rf.size());
    for (const auto &r : rf) {
        StatementFacts sf;
        sf.wildcardReads = r.wildcardReads;
        sf.isDefinition = r.isDefinition;
        sf.reads = r.reads.clone();
        sf.writes = r.writes.clone();
        sf.lhsMergeBases = r.lhsMergeBases.clone();
        for (const auto &[k, v] : r.elemReads) {
            VarRegions vr;
            vr.all = v.isAll;
            for (const auto &rc : v.rects) vr.rects.push_back(ElemRegion{rc.r0, rc.r1, rc.c0, rc.c1});
            sf.elemReads.put(k.clone(), keel::move(vr));
        }
        for (const auto &[k, v] : r.elemWrites) {
            VarRegions vr;
            vr.all = v.isAll;
            for (const auto &rc : v.rects) vr.rects.push_back(ElemRegion{rc.r0, rc.r1, rc.c0, rc.c1});
            sf.elemWrites.put(k.clone(), keel::move(vr));
        }
        out.push_back(keel::move(sf));
    }
    return out;
}

}  // namespace

TEST(DepGraph, AssignmentFacts)
{
    auto f = factsOf("y = a + b * sin(t);\n");
    ASSERT_EQ(f.size(), 1u);
    EXPECT_TRUE(f[0].writes.contains("y"));
    EXPECT_TRUE(f[0].reads.contains("a"));
    EXPECT_TRUE(f[0].reads.contains("b"));
    EXPECT_TRUE(f[0].reads.contains("t"));
    EXPECT_TRUE(f[0].reads.contains("sin"));
    EXPECT_FALSE(f[0].wildcardReads);
}

TEST(DepGraph, MergeWriteIndexAssign)
{
    auto f = factsOf("A(2) = 5;\n");
    ASSERT_EQ(f.size(), 1u);
    EXPECT_TRUE(f[0].writes.contains("A"));
    EXPECT_TRUE(f[0].reads.contains("A"));
}

TEST(DepGraph, MultiOutputAssign)
{
    auto f = factsOf("[u, s, v] = svd(A, 0);\n");
    ASSERT_EQ(f.size(), 1u);
    EXPECT_TRUE(f[0].writes.contains("u"));
    EXPECT_TRUE(f[0].writes.contains("s"));
    EXPECT_TRUE(f[0].writes.contains("v"));
    EXPECT_TRUE(f[0].reads.contains("A"));
}

TEST(DepGraph, LocalFunctionDefinition)
{
    auto f = factsOf("function y = af(n, d)\n  y = n + d;\nend\n");
    ASSERT_EQ(f.size(), 1u);
    EXPECT_TRUE(f[0].writes.contains("af"));
    EXPECT_TRUE(f[0].reads.empty());
    EXPECT_FALSE(f[0].wildcardReads);
}

TEST(DepGraph, TopLevelIfIsWildcard)
{
    auto f = factsOf("if x > 1\n  y = 2;\nelse\n  y = 3;\nend\n");
    ASSERT_EQ(f.size(), 1u);
    EXPECT_TRUE(f[0].wildcardReads);
    EXPECT_TRUE(f[0].reads.empty());
}

TEST(DepGraph, EvalCallIsWildcard)
{
    auto f = factsOf("z = eval('x + 1');\n");
    ASSERT_EQ(f.size(), 1u);
    EXPECT_TRUE(f[0].wildcardReads);
}

TEST(DepGraph, DirtySetLinearChain)
{
    auto f = factsOf(
        "N = 16;\n"
        "theta0 = 25;\n"
        "d = 0.5;\n"
        "theta = -90:0.2:90;\n"
        "AF = theta0 + N + d + theta;\n"
        "plot(theta, AF);\n");
    DependencyGraph g(toEngineFacts(f.as_ref()));
    auto dirty = g.dirtySetFor("theta0");
    ASSERT_EQ(dirty.size(), 2u);
    EXPECT_EQ(dirty[0], 4u);
    EXPECT_EQ(dirty[1], 5u);
}

TEST(DepGraph, DirtySetThroughWildcardTail)
{
    auto f = factsOf(
        "N = 16;\n"
        "win = 'hamming';\n"
        "theta = -90:0.2:90;\n"
        "if strcmp(win, 'chebwin')\n"
        "  w = ones(N, 1);\n"
        "else\n"
        "  w = hamming(N);\n"
        "end\n"
        "AF = w + theta;\n"
        "polarplot(theta, AF);\n");
    DependencyGraph g(toEngineFacts(f.as_ref()));
    auto dirty = g.dirtySetFor("win");
    ASSERT_EQ(dirty.size(), 5u);
    EXPECT_EQ(dirty[0], 0u);
    EXPECT_EQ(dirty[1], 2u);
    EXPECT_EQ(dirty[2], 3u);
    EXPECT_EQ(dirty[3], 4u);
    EXPECT_EQ(dirty[4], 5u);
}

TEST(DepGraph, PureDefsReplacedByParamWrite)
{
    auto f = factsOf(
        "x = 1;\n"
        "x = 2;\n"
        "y = x;\n");
    DependencyGraph g(toEngineFacts(f.as_ref()));
    auto dirty = g.dirtySetFor("x");
    ASSERT_EQ(dirty.size(), 1u);
    EXPECT_EQ(dirty[0], 2u);
}

TEST(DepGraph, ClearIsWildcard)
{
    auto f = factsOf("clear x;\n");
    ASSERT_EQ(f.size(), 1u);
    EXPECT_TRUE(f[0].wildcardReads);
}

TEST(DepGraph, AnonymousFunctionCaptures)
{
    auto f = factsOf("f = @(t) A * sin(w * t);\n");
    ASSERT_EQ(f.size(), 1u);
    EXPECT_TRUE(f[0].writes.contains("f"));
    EXPECT_TRUE(f[0].reads.contains("A"));
    EXPECT_TRUE(f[0].reads.contains("w"));
    EXPECT_FALSE(f[0].reads.contains("t"));
}

TEST(ElemRegions, LiteralExtractionForms)
{
    auto f = factsOf(
        "a = C{5,2};\n"
        "b = C(1:5, 3);\n"
        "d = C(1:2:9, 3);\n"
        "e = C(:, 2);\n"
        "g = C(i, 1);\n"
        "h = C(7);\n"
        "k = size(C);\n");
    ASSERT_EQ(f.size(), 7u);
    ASSERT_NE(f[0].elemReads.get("C"), nullptr);
    EXPECT_TRUE(f[0].elemReads.get("C")->rects.size() == 1u);
    m_lang::ElemRegion r0 = f[0].elemReads.get("C")->rects[0];
    EXPECT_FALSE(f[0].elemReads.get("C")->all);
    EXPECT_EQ(r0.r0, 5u); EXPECT_EQ(r0.r1, 5u);
    EXPECT_EQ(r0.c0, 2u); EXPECT_EQ(r0.c1, 2u);
    ASSERT_NE(f[1].elemReads.get("C"), nullptr);
    m_lang::ElemRegion r1 = f[1].elemReads.get("C")->rects[0];
    EXPECT_EQ(r1.r0, 1u); EXPECT_EQ(r1.r1, 5u);
    EXPECT_EQ(r1.c0, 3u); EXPECT_EQ(r1.c1, 3u);
    ASSERT_NE(f[2].elemReads.get("C"), nullptr);
    m_lang::ElemRegion r2 = f[2].elemReads.get("C")->rects[0];
    EXPECT_EQ(r2.r1, 9u);
    ASSERT_NE(f[3].elemReads.get("C"), nullptr);
    m_lang::ElemRegion r3 = f[3].elemReads.get("C")->rects[0];
    EXPECT_EQ(r3.r1, (keel::usize)-1);
    EXPECT_EQ(r3.c0, 2u);
    EXPECT_FALSE(f[4].elemReads.contains("C"));
    EXPECT_FALSE(f[5].elemReads.contains("C"));
    ASSERT_NE(f[6].elemReads.get("C"), nullptr);
    EXPECT_TRUE(f[6].elemReads.get("C")->all);
}

TEST(ElemRegions, MergeWriteRecordsWriteRegionOnly)
{
    auto f = factsOf("C{5,2} = x + 1;\n");
    ASSERT_EQ(f.size(), 1u);
    ASSERT_NE(f[0].elemWrites.get("C"), nullptr);
    EXPECT_FALSE(f[0].elemWrites.get("C")->all);
    m_lang::ElemRegion w = f[0].elemWrites.get("C")->rects[0];
    EXPECT_EQ(w.r0, 5u); EXPECT_EQ(w.c0, 2u);
    EXPECT_FALSE(f[0].elemReads.contains("C"));
    EXPECT_TRUE(f[0].lhsMergeBases.contains("C"));
}

TEST(ElemRegions, SheetDirtySetElement)
{
    auto f = factsOf(
        "C = cell(10, 4);\n"
        "C{1,1} = 5;\n"
        "C{1,2} = 7;\n"
        "C{2,1} = C{1,1} * 2;\n"
        "C{2,2} = sum(cell2mat(C(:,2)));\n"
        "C{3,1} = C{2,1} + C{1,2};\n");
    DependencyGraph g(toEngineFacts(f.as_ref()));
    auto dirty = g.dirtySetForElement("C", 1, 1);
    ASSERT_EQ(dirty.size(), 2u);
    EXPECT_EQ(dirty[0], 3u);
    EXPECT_EQ(dirty[1], 5u);
    auto dirty2 = g.dirtySetForElement("C", 1, 2);
    ASSERT_EQ(dirty2.size(), 2u);
    EXPECT_EQ(dirty2[0], 4u);
    EXPECT_EQ(dirty2[1], 5u);
    auto dirty3 = g.dirtySetForElement("C", 9, 9);
    EXPECT_TRUE(dirty3.empty());
}

TEST(ElemRegions, WholeVarReaderAccumulates)
{
    auto f = factsOf(
        "C = cell(5,5);\n"
        "C{1,1} = 1;\n"
        "C{2,2} = 2;\n"
        "D = C;\n");
    DependencyGraph g(toEngineFacts(f.as_ref()));
    auto dirty = g.dirtySetForElement("C", 2, 2);
    ASSERT_EQ(dirty.size(), 1u);
    EXPECT_EQ(dirty[0], 3u);
}

TEST(ElemRegions, EndIndexIsAll)
{
    auto f = factsOf("x = C(end, 1);\n");
    ASSERT_EQ(f.size(), 1u);
    ASSERT_NE(f[0].elemReads.get("C"), nullptr);
    EXPECT_TRUE(f[0].elemReads.get("C")->all);
}

TEST(DepGraph, BareCallChainsThroughFigureState)
{
    auto f = factsOf(
        "x = cos(2*pi*50*t) .* exp(-decay*t);\n"
        "figure;\n"
        "plot(t, x);\n"
        "legend('x(t)');\n"
        "title('envelope');\n"
        "grid on;\n");
    ASSERT_EQ(f.size(), 6u);
    EXPECT_FALSE(f[0].reads.contains(m_lang::kFigureStateVar));
    for (keel::usize i = 1; i < 6; ++i) {
        EXPECT_TRUE(f[i].reads.contains(m_lang::kFigureStateVar)) << "stmt " << i;
        EXPECT_TRUE(f[i].writes.contains(m_lang::kFigureStateVar)) << "stmt " << i;
    }

    DependencyGraph g(toEngineFacts(f.as_ref()));
    auto dirty = g.dirtySetFor("decay");
    ASSERT_EQ(dirty.size(), 5u);
    EXPECT_EQ(dirty[0], 0u);
    EXPECT_EQ(dirty[1], 2u);
    EXPECT_EQ(dirty[2], 3u);
    EXPECT_EQ(dirty[3], 4u);
    EXPECT_EQ(dirty[4], 5u);
}
