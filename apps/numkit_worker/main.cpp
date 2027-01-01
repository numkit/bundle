// apps/numkit_worker/main.cpp — Dedicated WebAssembly Web Worker hosting IdeSession over keel::ipc.

#include <emscripten/emscripten.h>
#include <keel/core.h>
#include <keel/env.h>
#include <keel/exception.h>
#include <keel/fs.h>
#include <keel/ipc.h>
#include <numkit/crypto.hpp>
#include <numkit/dsp.hpp>
#include <numkit/ide/ide_protocol.hpp>
#include <numkit/ide/ide_session.hpp>
#include <numkit/linalg.hpp>
#include <numkit/math.hpp>
#include <numkit/ode.hpp>
#include <numkit/optim.hpp>
#include <numkit/pkg.hpp>
#include <numkit/str.hpp>
#include <numkit/table.hpp>
#include <numkit/time.hpp>
#include "numkit_wasm_static_toolboxes.hpp"

namespace {

void installWorkerModules(numkit::Engine& eng) {
    numkit::crypto::install(eng);
    numkit::str::install(eng);
    numkit::time::install(eng);
    numkit::table::install(eng);
    numkit::math::install(eng);
    numkit::linalg::install(eng);
    numkit::dsp::install(eng);
    numkit::ode::install(eng);
    numkit::optim::install(eng);
    numkit::pkg::install(eng);
}

struct WasmWorkerRuntime {
    numkit::ide::IdeSession session{&installWorkerModules};
    keel::ipc::IpcChannel channel{};
    bool drain_scheduled = false;
};

WasmWorkerRuntime* g_runtime = nullptr;

void drainIncomingFrames(void* /*arg*/) {
    if (g_runtime == nullptr || !g_runtime->channel.is_open()) {
        return;
    }
    g_runtime->drain_scheduled = false;
    for (;;) {
        auto got = g_runtime->channel.try_recv();
        if (got.is_err() || !got.value().has_value()) {
            break;
        }
        const keel::ipc::Frame frame = keel::move(*got.value());
        if (!g_runtime->session.processFrame(frame, g_runtime->channel)) {
            g_runtime->channel.close();
            break;
        }
    }
}

void onWorkerChannelWake(void* /*user_data*/) noexcept {
    if (g_runtime != nullptr && !g_runtime->drain_scheduled) {
        g_runtime->drain_scheduled = true;
        emscripten_async_call(&drainIncomingFrames, nullptr, 0);
    }
}

} // namespace

int main() {
    keel::discard(keel::env_set("HOME", "/home/user"));
    keel::discard(keel::fs_create_dirs("/home/user/projects"));
    keel::discard(keel::fs_create_dirs("/home/user/.numkit/modules"));

    numkit::wasm::registerStaticToolboxes();
    static WasmWorkerRuntime runtime{};
    g_runtime = &runtime;

    if (keel::fs_is_dir("/home/user/projects")) {
        try {
            runtime.session.engine().setCwd("/home/user/projects");
        } catch (const keel::Exception&) {
        } catch (...) {
        }
    }

    keel::ipc::ChannelOptions opts{};
    opts.magic = numkit::ide::kIdeMagic;
    opts.on_wake = &onWorkerChannelWake;
    auto ch_res = keel::ipc::IpcChannel::bind_web_worker_scope(opts);
    if (ch_res.is_ok()) {
        runtime.channel = keel::move(ch_res.value());
        onWorkerChannelWake(nullptr);
    }
    return 0;
}
