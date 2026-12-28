#pragma once
// tests/support/test_engine.hpp — Test-only Engine helper for bundle integration tests.

#include <keel/memory.h>
#include <keel/smart_ptr.h>
#include <numkit/crypto.hpp>
#include <numkit/dsp.hpp>
#include <numkit/engine/engine.hpp>
#include <numkit/hdf5.hpp>
#include <numkit/io.hpp>
#include <numkit/linalg.hpp>
#include <numkit/m_lang/lang.hpp>
#include <numkit/math.hpp>
#include <numkit/nk_lang/lang.hpp>
#include <numkit/ode.hpp>
#include <numkit/optim.hpp>
#include <numkit/pkg.hpp>
#include <numkit/str.hpp>
#include <numkit/table.hpp>
#include <numkit/time.hpp>

namespace numkit::test_support {

inline void installTestModules(Engine &engine)
{
    m_lang::installLanguageRuntime(engine);
    nk_lang::install(engine);
    crypto::install(engine);
    str::install(engine);
    time::install(engine);
    table::install(engine);
    math::install(engine);
    linalg::install(engine);
    dsp::install(engine);
    ode::install(engine);
    optim::install(engine);
    io::install(engine);
    hdf5::install(engine);
    pkg::install(engine);
}

struct TestEngine : Engine {
    TestEngine() { installTestModules(*this); }
    explicit TestEngine(NamespaceMode mode) { setNamespaceMode(mode); installTestModules(*this); }
    explicit TestEngine(keel::Allocator *mr) : Engine(mr) { installTestModules(*this); }
    TestEngine(keel::Allocator *mr, NamespaceMode mode) : Engine(mr) { setNamespaceMode(mode); installTestModules(*this); }
};

inline keel::UniquePtr<Engine> makeTestEngine(keel::Allocator *mr = nullptr)
{
    auto engine = keel::make_unique<Engine>(mr);
    installTestModules(*engine);
    return engine;
}

} // namespace numkit::test_support
