// src/standard_library.cpp
//
// StandardLibrary::install — composes language backends (m_lang, nk_lang),
// domain toolboxes, and domain fusion extensions into an Engine.

#include <keel/memory.h>
#include <keel/smart_ptr.h>
#include <numkit/bundle/standard_library.hpp>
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

#include "fusion/fusion.hpp"

namespace numkit {

void StandardLibrary::install(Engine &engine)
{
    m_lang::install(engine);
    nk_lang::install(engine);
    m_lang::installLanguageRuntime(engine);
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
    fusion::install(engine);
}

keel::UniquePtr<Engine> makeStandardEngine(keel::Allocator *mr)
{
    auto engine = keel::make_unique<Engine>(mr);
    StandardLibrary::install(*engine);
    return engine;
}

} // namespace numkit
