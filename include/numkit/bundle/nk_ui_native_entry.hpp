#pragma once
// numkit/bundle/nk_ui_native_entry.hpp
// Engine-free entry point launching a native GuiKit window backing numkit::NkUiHost.

#include <keel/function_ref.h>
#include <numkit/nk_lang/nk_ui_host.hpp>

namespace numkit {

void runWithNativeGuiKitUiHost(keel::FunctionRef<void(NkUiHost &)> fn);

} // namespace numkit
