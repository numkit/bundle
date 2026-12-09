/// @file standard_library.hpp
/// @ingroup group_bundle
// include/numkit/bundle/standard_library.hpp
//
// The composition layer for NumKit. StandardLibrary::install wires all
// standard subsystems (runtime, toolboxes, fusion) into an Engine instance.
#pragma once
#ifndef NUMKIT_BUNDLE_STANDARD_LIBRARY_HPP
#define NUMKIT_BUNDLE_STANDARD_LIBRARY_HPP

#include <keel/memory.h>
#include <keel/smart_ptr.h>

namespace numkit {

class Engine;

class StandardLibrary {
public:
    static void install(Engine &engine);
};

/// @brief Forwarder for backward compatibility.
inline void installStandardLibrary(Engine &engine)
{
    StandardLibrary::install(engine);
}

/// @brief Construct an Engine on the heap with the standard library installed.
/// Returned by UniquePtr because Engine is non-movable.
keel::UniquePtr<Engine> makeStandardEngine(keel::Allocator *mr = nullptr);

} // namespace numkit

#endif // NUMKIT_BUNDLE_STANDARD_LIBRARY_HPP
