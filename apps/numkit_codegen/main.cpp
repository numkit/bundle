// apps/numkit_codegen/main.cpp — thin pure-keel multi-language AOT CLI wrapper.

#include <numkit/bundle/standard_library.hpp>
#include <numkit/codegen/lang_aot_backend.hpp>
#include <numkit/m_lang/codegen/driver.hpp>
#include <numkit/m_lang/codegen/rt_sdk.hpp>
#include <numkit/nk_lang/codegen/aot.hpp>

#include <keel/array.h>
#include <keel/ref.h>

int main(int argc, char **argv)
{
    numkit::m_lang::codegen::rt::setDefaultSdkEngineFactory(&numkit::makeStandardEngine);
    numkit::m_lang::codegen::registerAotBackend();
    numkit::nk_lang::codegen::registerAotBackend();

    const keel::StringRef prog = (argc >= 1 && argv[0]) ? keel::StringRef(argv[0])
                                                        : keel::StringRef("numkit_codegen");
    keel::Array<keel::StringRef> args;
    for (keel::i32 i = 1; i < argc; ++i) {
        if (argv[i]) args.push_back(keel::StringRef(argv[i]));
    }
    return numkit::codegen::driver::runCodegenCli(prog, args.as_ref(), /*defaultBuild=*/false);
}
