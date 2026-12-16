// include/numkit/bundle/standard_engine.hpp
//
// StandardEngine — an Engine with the standard library already installed, as a
// stack-constructible convenience:
//
//     numkit::StandardEngine engine;          // ready to eval("sin(1)") etc.
//
// It is a thin subclass over the public installStandardLibrary() composition
// API — no new behaviour, just "construct + install" in one step.

#pragma once
#ifndef NUMKIT_BUNDLE_STANDARD_ENGINE_HPP
#define NUMKIT_BUNDLE_STANDARD_ENGINE_HPP

#include <keel/memory.h>
#include <numkit/bundle/standard_library.hpp>
#include <numkit/engine/engine.hpp>

namespace numkit {

struct StandardEngine : Engine {
    StandardEngine()
    {
        installStandardLibrary(*this);
    }
    explicit StandardEngine(NamespaceMode mode)
    {
        setNamespaceMode(mode);
        installStandardLibrary(*this);
    }
    explicit StandardEngine(keel::Allocator *mr)
        : Engine(mr)
    {
        installStandardLibrary(*this);
    }
    StandardEngine(keel::Allocator *mr, NamespaceMode mode)
        : Engine(mr)
    {
        setNamespaceMode(mode);
        installStandardLibrary(*this);
    }
};

} // namespace numkit

#endif // NUMKIT_BUNDLE_STANDARD_ENGINE_HPP
