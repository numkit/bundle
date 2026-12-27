#pragma once
// numkit/bundle/nk_ui_native_entry.hpp
// Engine-free entry point launching a native GuiKit window backing numkit::nk_lang::UiHost.

#include <keel/function_ref.h>
#include <numkit/nk_lang/ui_host.hpp>

namespace numkit {

void runWithNativeGuiKitUiHost(keel::FunctionRef<void(nk_lang::UiHost &)> fn);

} // namespace numkit
