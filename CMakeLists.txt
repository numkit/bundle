cmake_minimum_required(VERSION 3.20)
project(numkit_bundle VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(NUMKIT_WASM_LTO "Enable whole-program LTO and Binaryen wasm-opt -O3 for WebAssembly (slow link, compact release)" OFF)
if(EMSCRIPTEN)
    set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
    set(KEEL_AUDIODEVICE_ENABLE_WEBAUDIO OFF CACHE BOOL "" FORCE)
    set(NUMKIT_STATIC_PLUGINS ON CACHE BOOL "" FORCE)
    add_compile_options(-fwasm-exceptions -msimd128)
    add_link_options(-fwasm-exceptions -msimd128)
    if(NUMKIT_WASM_LTO)
        add_compile_options("$<$<CONFIG:Release>:-flto>")
        add_link_options("$<$<CONFIG:Release>:-flto>")
    else()
        add_compile_options(-ffunction-sections -fdata-sections)
        add_link_options(-Wl,--gc-sections)
    endif()
else()
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    if(UNIX)
        # Keep Linux/macOS binaries hermetic (pure 0BSD keel::net TLS 1.3, zero libcurl.so dependency).
        set(KEEL_HTTP_USE_KEEL_NET ON CACHE BOOL "" FORCE)
    endif()
endif()

# Hermetic superbuild guard: never let find_package() inside subprojects pull
# stale libraries/configs from a previously installed ~/.numkit prefix in PATH.
set(_NUMKIT_HERMETIC_IGNORE_PREFIXES "${CMAKE_INSTALL_PREFIX}")
if(DEFINED ENV{NUMKIT_PREFIX} AND NOT "$ENV{NUMKIT_PREFIX}" STREQUAL "")
    list(APPEND _NUMKIT_HERMETIC_IGNORE_PREFIXES "$ENV{NUMKIT_PREFIX}")
endif()
if(DEFINED ENV{USERPROFILE} AND NOT "$ENV{USERPROFILE}" STREQUAL "")
    list(APPEND _NUMKIT_HERMETIC_IGNORE_PREFIXES "$ENV{USERPROFILE}/.numkit")
endif()
if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
    list(APPEND _NUMKIT_HERMETIC_IGNORE_PREFIXES "$ENV{HOME}/.numkit")
endif()
foreach(_ig_raw IN LISTS _NUMKIT_HERMETIC_IGNORE_PREFIXES)
    if(NOT "${_ig_raw}" STREQUAL "")
        file(TO_CMAKE_PATH "${_ig_raw}" _ig_pfx)
        list(APPEND CMAKE_IGNORE_PREFIX_PATH "${_ig_pfx}")
        list(APPEND CMAKE_IGNORE_PATH
            "${_ig_pfx}/bin"
            "${_ig_pfx}/lib"
            "${_ig_pfx}/lib64"
            "${_ig_pfx}/lib/cmake"
            "${_ig_pfx}/lib64/cmake"
        )
        get_cmake_property(_nk_cache_vars CACHE_VARIABLES)
        foreach(_nk_cv IN LISTS _nk_cache_vars)
            if(_nk_cv MATCHES "^(hwy|keel.*|stem.*|numkitSdk|_KEEL_GUIDELINES_CMAKE)_DIR$")
                file(TO_CMAKE_PATH "${${_nk_cv}}" _nk_cv_val)
                string(FIND "${_nk_cv_val}" "${_ig_pfx}" _nk_pos)
                if(_nk_pos EQUAL 0)
                    unset(${_nk_cv} CACHE)
                endif()
            endif()
        endforeach()
    endif()
endforeach()
list(REMOVE_DUPLICATES CMAKE_IGNORE_PREFIX_PATH)
list(REMOVE_DUPLICATES CMAKE_IGNORE_PATH)

option(NUMKIT_WITH_SIMD "Enable Highway SIMD acceleration" ON)
option(NUMKIT_BUILD_CLI "Build numkit CLI executable" ON)
option(NUMKIT_BUILD_CODEGEN "Enable AOT/JIT codegen backends in numkit CLI and SDK" ON)
option(NUMKIT_BUILD_IDE "Build NumKit desktop IDE (numkit_ide)" ON)
option(NUMKIT_BUILD_TESTS "Build GoogleTest suites for core and all toolboxes" ON)
option(NUMKIT_BUNDLE_SYSTEM_RUNTIME "Bundle compiler/OS redistributable runtime libraries into COMPONENT runtime" OFF)
set(NUMKIT_TOOLBOXES
    "signal;control;stats;wavelet;audio;comm;image;cas"
    CACHE STRING "Semicolon-separated list of domain plugin toolboxes to build"
)
set(NUMKIT_INSTALL_VERSION_REF
    "main"
    CACHE STRING "Version tag or git ref recorded in installed plugin manifests"
)

if(NOT DEFINED CMAKE_INSTALL_LIBDIR)
    set(CMAKE_INSTALL_LIBDIR "lib" CACHE PATH "Library install directory")
endif()
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME "sdk")
include(GNUInstallDirs)

# Unified output directory for executables and shared libraries
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../engine/build/_deps/googletest-src/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_GOOGLETEST
        "${CMAKE_CURRENT_SOURCE_DIR}/../engine/build/_deps/googletest-src"
        CACHE PATH "" FORCE)
endif()

# Local sibling keelcpp checkouts (offline / developer fast-path)
foreach(_keel_pair
    "KEEL:keel"
    "KEEL_AUDIODEVICE:audiodevice"
    "KEEL_AUDIOFILE:audiofile"
    "KEEL_ARCHIVE:archive"
    "KEEL_BIGNUM:bignum"
    "KEEL_COMPRESS:compress"
    "KEEL_DICOM:dicom"
    "KEEL_FFT:fft"
    "KEEL_FIGFILE:figfile"
    "KEEL_FONT:font"
    "KEEL_FTP:ftp"
    "KEEL_HDF5:hdf5"
    "KEEL_HWINFO:hwinfo"
    "KEEL_IMAGEFILE:imagefile"
    "KEEL_LINALG:linalg"
    "KEEL_MATFILE:matfile"
    "KEEL_MOBILE:mobile"
    "KEEL_NET:net"
    "KEEL_RANDOM:random"
    "KEEL_REGEX:regex"
    "KEEL_VMATH:vmath"
    "KEEL_CRYPTO:crypto"
    "KEEL_HTTP:http"
    "KEEL_IPC:ipc"
    "KEEL_JSON:json"
    "KEEL_CSV:csv"
    "KEEL_SPARSE:sparse"
    "KEEL_XLS:xls"
    "KEEL_XML:xml"
)
    string(REPLACE ":" ";" _keel_parts "${_keel_pair}")
    list(GET _keel_parts 0 _keel_var)
    list(GET _keel_parts 1 _keel_dir)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../keelcpp/${_keel_dir}/CMakeLists.txt"
       AND NOT FETCHCONTENT_SOURCE_DIR_${_keel_var})
        set(FETCHCONTENT_SOURCE_DIR_${_keel_var}
            "${CMAKE_CURRENT_SOURCE_DIR}/../../keelcpp/${_keel_dir}"
            CACHE PATH "" FORCE)
    endif()
endforeach()

# Local sibling stemcpp checkouts (offline / developer fast-path)
foreach(_stem_pair
    "STEM_AUDIO:audio"
    "STEM_CAS:cas"
    "STEM_COMM:comm"
    "STEM_CONTROL:control"
    "STEM_GEOM:geom"
    "STEM_IMAGE:image"
    "STEM_INTERP:interp"
    "STEM_ODE:ode"
    "STEM_OPTIM:optim"
    "STEM_POLY:poly"
    "STEM_QUAD:quad"
    "STEM_SIGNAL:signal"
    "STEM_SPECFUN:specfun"
    "STEM_STATS:stats"
    "STEM_WAVELET:wavelet"
)
    string(REPLACE ":" ";" _stem_parts "${_stem_pair}")
    list(GET _stem_parts 0 _stem_var)
    list(GET _stem_parts 1 _stem_dir)
    if(NOT FETCHCONTENT_SOURCE_DIR_${_stem_var})
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../stemcpp/${_stem_dir}/CMakeLists.txt")
            set(FETCHCONTENT_SOURCE_DIR_${_stem_var}
                "${CMAKE_CURRENT_SOURCE_DIR}/../../stemcpp/${_stem_dir}"
                CACHE PATH "" FORCE)
        elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../keelcpp/${_stem_dir}/include/stem")
            set(FETCHCONTENT_SOURCE_DIR_${_stem_var}
                "${CMAKE_CURRENT_SOURCE_DIR}/../../keelcpp/${_stem_dir}"
                CACHE PATH "" FORCE)
        endif()
    endif()
endforeach()

# Local sibling guikit checkouts (offline / developer fast-path for modules/ide)
foreach(_gk_pair
    "GUIKIT:guikit"
    "GUIKIT_PLOT:plot"
    "GUIKIT_SIGNAL:signal"
    "GUIKIT_INSPECTOR:inspector"
    "GUIKIT_TEXT:text"
    "GUIKIT_GL:gl"
    "GUIKIT_SW:sw"
    "GUIKIT_SDL:sdl"
    "GUIKIT_NATIVE:native"
    "GUIKIT_WEBVIEW:webview"
)
    string(REPLACE ":" ";" _gk_parts "${_gk_pair}")
    list(GET _gk_parts 0 _gk_var)
    list(GET _gk_parts 1 _gk_dir)
    if(NOT FETCHCONTENT_SOURCE_DIR_${_gk_var})
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../guikit/bundle/${_gk_dir}/CMakeLists.txt")
            set(FETCHCONTENT_SOURCE_DIR_${_gk_var}
                "${CMAKE_CURRENT_SOURCE_DIR}/../../guikit/bundle/${_gk_dir}"
                CACHE PATH "" FORCE)
        elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../guikit/${_gk_dir}/CMakeLists.txt")
            set(FETCHCONTENT_SOURCE_DIR_${_gk_var}
                "${CMAKE_CURRENT_SOURCE_DIR}/../../guikit/${_gk_dir}"
                CACHE PATH "" FORCE)
        endif()
    endif()
endforeach()

# ---------------------------------------------------------------------------
# 1. Foundation layers (compiled once for the entire ecosystem)
# ---------------------------------------------------------------------------
if(DEFINED FETCHCONTENT_SOURCE_DIR_KEEL
   AND EXISTS "${FETCHCONTENT_SOURCE_DIR_KEEL}/cmake/KeelGuidelines.cmake"
   AND NOT COMMAND keel_enforce_guidelines)
    include("${FETCHCONTENT_SOURCE_DIR_KEEL}/cmake/KeelGuidelines.cmake")
endif()

if(NOT TARGET keel::keel AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_KEEL)
    include(FetchContent)
    set(KEEL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(KEEL_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        keel
        GIT_REPOSITORY https://github.com/keelcpp/keel.git
        GIT_TAG        9a80ccd58a325f34098f501b5f8a45ed5cf779ee
    )
endif()

add_subdirectory(modules/value)
if(MSVC)
    foreach(_hwy_tgt hwy hwy_contrib hwy_test hwy_list_targets)
        if(TARGET ${_hwy_tgt})
            get_target_property(_hwy_opts ${_hwy_tgt} COMPILE_OPTIONS)
            if(_hwy_opts)
                list(REMOVE_ITEM _hwy_opts "/EHs-c-" "-EHs-c-" "/EHs-" "/EHc-" "-EHs-" "-EHc-")
                set_target_properties(${_hwy_tgt} PROPERTIES COMPILE_OPTIONS "${_hwy_opts}")
            endif()
        endif()
    endforeach()
endif()
add_subdirectory(modules/sys)
add_subdirectory(modules/math)
add_subdirectory(modules/linalg)
add_subdirectory(modules/ode)
add_subdirectory(modules/optim)
add_subdirectory(modules/dsp)
add_subdirectory(modules/os)
add_subdirectory(modules/io)
add_subdirectory(modules/hdf5)
add_subdirectory(modules/str)
add_subdirectory(modules/time)
add_subdirectory(modules/table)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/crypto/CMakeLists.txt")
    add_subdirectory(modules/crypto)
endif()

# ---------------------------------------------------------------------------
# 2. Pure L1 Engine, Codegen Core, L2 Language Modules (m_lang, nk_lang), Pkg, CLI
# ---------------------------------------------------------------------------
add_subdirectory(modules/engine)

if(NUMKIT_BUILD_CODEGEN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/codegen/CMakeLists.txt")
    add_subdirectory(modules/codegen)
endif()

add_subdirectory(modules/m_lang)
add_subdirectory(modules/nk_lang)

if(NUMKIT_BUILD_CODEGEN AND TARGET numkit_codegen_core)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/m_codegen/CMakeLists.txt")
        add_subdirectory(modules/m_codegen)
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/nk_codegen/CMakeLists.txt")
        add_subdirectory(modules/nk_codegen)
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/nk_ui/CMakeLists.txt")
    set(NUMKIT_NK_UI_DEFER_OPTIONAL_TARGETS ON)
    add_subdirectory(modules/nk_ui)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/pkg/CMakeLists.txt")
    add_subdirectory(modules/pkg)
endif()

set(NUMKIT_DIST_MODULES
    numkit_engine
    numkit_m_lang
    numkit_nk_lang
    numkit_nk_ui_core
    numkit_crypto
    numkit_str
    numkit_time
    numkit_table
    numkit_math
    numkit_linalg
    numkit_ode
    numkit_optim
    numkit_dsp
    numkit_os
    numkit_io
    numkit_hdf5
    numkit_pkg
)

if(NUMKIT_BUILD_CLI)
    add_executable(numkit_cli apps/numkit/main.cpp apps/numkit/cli_repl.cpp apps/numkit/cli_host.cpp)
    set_target_properties(numkit_cli PROPERTIES
        RUNTIME_OUTPUT_NAME numkit
        ARCHIVE_OUTPUT_NAME numkit_cli
    )
    target_include_directories(numkit_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/apps/numkit")
    target_link_libraries(numkit_cli PRIVATE ${NUMKIT_DIST_MODULES})
    if(TARGET numkit_pkg)
        target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_PKG=1)
    endif()
    if(MSVC)
        target_link_options(numkit_cli PRIVATE /STACK:8388608)
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/graphics/CMakeLists.txt")
    add_subdirectory(modules/graphics)
    if(TARGET numkit_cli AND TARGET numkit_graphics)
        target_link_libraries(numkit_cli PRIVATE numkit_graphics)
        target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_GRAPHICS=1)
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/m_ui/CMakeLists.txt")
    add_subdirectory(modules/m_ui)
    if(TARGET numkit_cli AND TARGET numkit_m_ui)
        target_link_libraries(numkit_cli PRIVATE numkit_m_ui)
        target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_M_UI=1)
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide_worker/CMakeLists.txt")
    set(NUMKIT_IDE_WORKER_BUILD_TESTS ${NUMKIT_BUILD_TESTS} CACHE BOOL "" FORCE)
    add_subdirectory(modules/ide_worker)
    if(TARGET numkit_cli AND TARGET numkit_ide_worker)
        target_link_libraries(numkit_cli PRIVATE numkit_ide_worker keel::ipc)
        target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_IDE_WORKER=1)
    endif()
endif()

# ---------------------------------------------------------------------------
# 2b. Wire Multi-Language AOT/JIT Codegen Backends into numkit CLI
# ---------------------------------------------------------------------------
if(NUMKIT_BUILD_CODEGEN AND TARGET numkit_codegen_core AND NOT EMSCRIPTEN AND TARGET numkit_cli)
    include("${CMAKE_CURRENT_SOURCE_DIR}/modules/codegen/cmake/NumkitCollectAotDeps.cmake")
    numkit_collect_aot_static_deps(_CLI_SDK_LIBS _CLI_SDK_INCS numkit_m_codegen ${NUMKIT_DIST_MODULES})
    numkit_format_cxx_string_array(_CLI_SDK_LIBS_INIT ${_CLI_SDK_LIBS})
    numkit_format_cxx_string_array(_CLI_SDK_INCS_INIT ${_CLI_SDK_INCS})
    set(_CLI_HAS_GFX 0)
    set(_CLI_GFX_LIBS_INIT "")
    set(_CLI_GFX_INCS_INIT "")
    set(_CLI_GFX_OWN_INC "")
    if(TARGET numkit_graphics)
        set(_CLI_HAS_GFX 1)
        numkit_collect_aot_static_deps(_CLI_GFX_LIBS _CLI_GFX_INCS numkit_graphics numkit_m_codegen ${NUMKIT_DIST_MODULES})
        numkit_format_cxx_string_array(_CLI_GFX_LIBS_INIT ${_CLI_GFX_LIBS})
        numkit_format_cxx_string_array(_CLI_GFX_INCS_INIT ${_CLI_GFX_INCS})
        get_target_property(_cgfx_sd numkit_graphics SOURCE_DIR)
        if(_cgfx_sd AND IS_DIRECTORY "${_cgfx_sd}/include")
            file(TO_CMAKE_PATH "${_cgfx_sd}/include" _CLI_GFX_OWN_INC)
        endif()
    endif()
    set(_CLI_AOT_HDR "${CMAKE_CURRENT_BINARY_DIR}/generated/cli_sdk_aot_paths.hpp")
    string(CONCAT _CLI_AOT_TEXT
        "#pragma once\n"
        "#define NUMKIT_CLI_SDK_LIBS_INIT ${_CLI_SDK_LIBS_INIT}\n"
        "#define NUMKIT_CLI_SDK_INCS_INIT ${_CLI_SDK_INCS_INIT}\n"
        "#define NUMKIT_CLI_HAS_GRAPHICS ${_CLI_HAS_GFX}\n"
        "#define NUMKIT_CLI_GFX_LIBS_INIT ${_CLI_GFX_LIBS_INIT}\n"
        "#define NUMKIT_CLI_GFX_INCS_INIT ${_CLI_GFX_INCS_INIT}\n"
        "#define NUMKIT_CLI_GFX_OWN_INC \"${_CLI_GFX_OWN_INC}\"\n"
    )
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
    set(_CLI_WRITE_AOT_HDR TRUE)
    if(EXISTS "${_CLI_AOT_HDR}")
        file(READ "${_CLI_AOT_HDR}" _CLI_EXISTING_AOT_HDR)
        if(_CLI_EXISTING_AOT_HDR STREQUAL "${_CLI_AOT_TEXT}")
            set(_CLI_WRITE_AOT_HDR FALSE)
        endif()
    endif()
    if(_CLI_WRITE_AOT_HDR)
        file(WRITE "${_CLI_AOT_HDR}" "${_CLI_AOT_TEXT}")
    endif()

    target_include_directories(numkit_cli PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_link_libraries(numkit_cli PRIVATE
        numkit_codegen_core
        numkit_m_codegen
        numkit_nk_codegen
    )
    target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_JIT=1 NUMKIT_CLI_WITH_CODEGEN=1)
endif()

# ---------------------------------------------------------------------------
# 2c. Desktop IDE (numkit/ide — pure GuiKit + NKIP client, zero engine link)
# ---------------------------------------------------------------------------
if(NUMKIT_BUILD_IDE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide/CMakeLists.txt")
    set(NUMKIT_IDE_BUILD_TESTS ${NUMKIT_BUILD_TESTS} CACHE BOOL "" FORCE)
    add_subdirectory(modules/ide)
endif()

if(COMMAND numkit_nk_ui_enable_optional_targets)
    numkit_nk_ui_enable_optional_targets()
endif()
if(COMMAND numkit_nk_ui_enable_tests)
    numkit_nk_ui_enable_tests()
endif()
if(COMMAND numkit_m_ui_enable_tests)
    numkit_m_ui_enable_tests()
endif()

if(TARGET numkit_cli AND TARGET numkit::nk_ui_aot)
    target_link_libraries(numkit_cli PRIVATE numkit::nk_ui_aot)
    target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_NK_UI_AOT=1)
endif()

if(TARGET numkit_cli AND TARGET numkit::nk_ui AND TARGET guikit::native)
    target_link_libraries(numkit_cli PRIVATE numkit::nk_ui)
    target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_GUIKIT=1 NUMKIT_GUIKIT_WITH_NATIVE=1)
endif()

if(TARGET numkit_cli AND TARGET guikit::plot AND TARGET numkit_ide_worker AND TARGET numkit_m_ui)
    target_link_libraries(numkit_cli PRIVATE guikit::plot)
    if(TARGET guikit::text)
        target_link_libraries(numkit_cli PRIVATE guikit::text)
    endif()
    if(TARGET guikit::webview AND NOT EMSCRIPTEN)
        target_link_libraries(numkit_cli PRIVATE guikit::webview)
        target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_WEBVIEW=1)
    endif()
    target_include_directories(numkit_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide/include")
    target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_PLOT_EXPORTER=1)
endif()

# ---------------------------------------------------------------------------
# 2d. WebAssembly Dedicated Web Worker Engine (numkit_worker) & Starter VFS
# ---------------------------------------------------------------------------
add_executable(numkit_pack apps/numkit_pack/main.cpp)
target_link_libraries(numkit_pack PRIVATE
    keel::keel
    keel::compress
    keel::archive
    keel::crypto
    keel::json
)
if(EMSCRIPTEN)
    set_target_properties(numkit_pack PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        SUFFIX ".js"
    )
    set(_NK_PACK_LINK_OPT "$<$<CONFIG:Release>:-O1>")
    if(NUMKIT_WASM_LTO)
        set(_NK_PACK_LINK_OPT "$<$<CONFIG:Release>:-O2>" "$<$<CONFIG:Release>:-flto>")
    endif()
    target_link_options(numkit_pack PRIVATE
        ${_NK_PACK_LINK_OPT}
        "-Wl,-u,__get_tp"
        "-Wl,-u,emscripten_futex_wake"
        "-sENVIRONMENT=node"
        "-sNODERAWFS=1"
        "-sALLOW_MEMORY_GROWTH=1"
    )
endif()

if(EMSCRIPTEN)
    set(_NK_WASM_STARTER_DIR "${CMAKE_CURRENT_BINARY_DIR}/wasm_starter")
    set(_NK_HAS_WASM_STARTER FALSE)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/starter/welcome.m")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/starter/welcome.m"
            "${_NK_WASM_STARTER_DIR}/welcome.m"
            COPYONLY
        )
        set(_NK_HAS_WASM_STARTER TRUE)
    endif()
    file(TO_CMAKE_PATH "${_NK_WASM_STARTER_DIR}" _NK_WASM_STARTER_DIR)

    if(TARGET numkit_ide_worker)
        file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/apps/numkit_worker/worker_pre.js" _NK_WORKER_PRE_JS)
        add_executable(numkit_worker apps/numkit_worker/main.cpp)
        set_target_properties(numkit_worker PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
            SUFFIX ".js"
        )
        target_link_libraries(numkit_worker
            PRIVATE
                ${NUMKIT_DIST_MODULES}
                numkit_graphics
                numkit_ide_worker
                keel::ipc
                keel::keel
        )
        set(_NK_WORKER_LINK_OPT "$<$<CONFIG:Release>:-O1>")
        if(NUMKIT_WASM_LTO)
            set(_NK_WORKER_LINK_OPT "$<$<CONFIG:Release>:-O3>" "$<$<CONFIG:Release>:-flto>")
        endif()
        target_link_options(numkit_worker PRIVATE
            ${_NK_WORKER_LINK_OPT}
            "$<$<CONFIG:Release>:-Wl,--strip-all>"
            "-sASSERTIONS=0"
            "-sFETCH=1"
            "-sFETCH_SUPPORT_INDEXEDDB=0"
            # Emscripten 7.0.1 LTO can materialize fputc.o inside libc.a after archive scan.
            "-Wl,-u,__get_tp"
            "-Wl,-u,emscripten_futex_wake"
            "-sSTACK_SIZE=4194304"
            "-Wl,--stack-first"
            "-sALLOW_MEMORY_GROWTH=1"
            "-sINITIAL_MEMORY=67108864"
            "-sEXIT_RUNTIME=0"
            "-sENVIRONMENT=worker"
            "-sEXPORTED_FUNCTIONS=['_main','_malloc','_free']"
            "-sEXPORTED_RUNTIME_METHODS=['UTF8ToString','HEAPU8']"
            "--pre-js" "${_NK_WORKER_PRE_JS}"
        )
        set_property(TARGET numkit_worker APPEND PROPERTY LINK_DEPENDS "${_NK_WORKER_PRE_JS}")
    endif()

    if(TARGET numkit_ide AND _NK_HAS_WASM_STARTER)
        target_link_options(numkit_ide PRIVATE
            "--embed-file" "${_NK_WASM_STARTER_DIR}@/.builtin_starter"
        )
    endif()

    set(_NK_NODE_RUNNER ${CMAKE_CROSSCOMPILING_EMULATOR})
    if(NOT _NK_NODE_RUNNER)
        find_program(_NK_NODE_RUNNER NAMES node node.exe HINTS "$ENV{EMSDK_NODE}")
    endif()
    if(_NK_NODE_RUNNER)
        set(_NK_WEB_PACKAGES_STAMP "${CMAKE_BINARY_DIR}/web_packages/registry.json")
        add_custom_command(
            OUTPUT "${_NK_WEB_PACKAGES_STAMP}"
            COMMAND ${_NK_NODE_RUNNER} "${CMAKE_BINARY_DIR}/numkit_pack.js"
                --repo-root "${CMAKE_CURRENT_SOURCE_DIR}"
                --out-dir "${CMAKE_BINARY_DIR}/web_packages"
                --platform "wasm32"
            DEPENDS numkit_pack "${CMAKE_CURRENT_SOURCE_DIR}/packaging/starter/welcome.m"
            COMMENT "Packing lazy .nkpkg archives and registry.json for WebAssembly"
            VERBATIM
        )
        add_custom_target(numkit_web_packages ALL DEPENDS "${_NK_WEB_PACKAGES_STAMP}")
        if(TARGET numkit_ide)
            add_dependencies(numkit_ide numkit_web_packages)
        endif()
    endif()
endif()

# Embed Windows application icon PE resource into CLI executables as well
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide/assets/icons/numkit.ico")
    enable_language(RC OPTIONAL)
    if(CMAKE_RC_COMPILER)
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide/assets/icons/numkit.ico"
            "${CMAKE_CURRENT_BINARY_DIR}/generated/numkit.ico"
            COPYONLY
        )
        set(_NUMKIT_BUNDLE_WIN32_ICON_RC "${CMAKE_CURRENT_BINARY_DIR}/generated/numkit_bundle_app_icon.rc")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide/assets/icons/numkit_app_icon.rc.in"
            "${_NUMKIT_BUNDLE_WIN32_ICON_RC}"
            COPYONLY
        )
        set_source_files_properties("${_NUMKIT_BUNDLE_WIN32_ICON_RC}" PROPERTIES
            OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/numkit.ico"
        )
        if(TARGET numkit_cli)
            target_sources(numkit_cli PRIVATE "${_NUMKIT_BUNDLE_WIN32_ICON_RC}")
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# 3. Domain plugin toolboxes
# ---------------------------------------------------------------------------
set(NKCAS_BUILD_TESTS ${NUMKIT_BUILD_TESTS} CACHE BOOL "" FORCE)

set(STAGE_COMMANDS "")
set(STAGE_DEPENDS "")

foreach(tb IN LISTS NUMKIT_TOOLBOXES)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/CMakeLists.txt")
        add_subdirectory("modules/${tb}")
        if(TARGET numkit_${tb} AND TARGET numkit_cli)
            list(APPEND STAGE_DEPENDS numkit_${tb} numkit_cli)
            list(APPEND STAGE_COMMANDS
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:numkit_cli>/modules/${tb}"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:numkit_${tb}>"
                    "$<TARGET_FILE_DIR:numkit_cli>/modules/${tb}/"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/manifest.json"
                    "$<TARGET_FILE_DIR:numkit_cli>/modules/${tb}/manifest.json"
            )
        endif()
    endif()
endforeach()

if(EMSCRIPTEN AND TARGET numkit_worker)
    set(_NK_WASM_TB_INCLUDES "")
    set(_NK_WASM_TB_REGISTRATIONS "")
    foreach(tb IN LISTS NUMKIT_TOOLBOXES)
        if(TARGET numkit_${tb})
            target_link_libraries(numkit_worker PRIVATE numkit_${tb})
            target_compile_options(numkit_${tb} PRIVATE "$<$<CONFIG:Release>:-Os>")
            set(_tb_manifest "")
            if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/manifest.json")
                file(READ "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/manifest.json" _tb_manifest)
            endif()
            string(APPEND _NK_WASM_TB_INCLUDES "#include <numkit/${tb}.hpp>\n")
            string(APPEND _NK_WASM_TB_REGISTRATIONS
                "    numkit::PluginLoader::registerStaticModule(\"${tb}\", &numkit::${tb}::install, R\"NK_MANIFEST(${_tb_manifest})NK_MANIFEST\");\n"
            )
        endif()
    endforeach()
    set(_NK_WASM_TB_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/numkit_wasm_static_toolboxes.hpp")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
    string(CONCAT _NK_WASM_TB_CONTENT
        "#pragma once\n\n"
        "#include <numkit/engine/plugin_loader.hpp>\n"
        "${_NK_WASM_TB_INCLUDES}\n"
        "namespace numkit::wasm {\n\n"
        "inline void registerStaticToolboxes() {\n"
        "${_NK_WASM_TB_REGISTRATIONS}"
        "}\n\n"
        "} // namespace numkit::wasm\n"
    )
    set(_NK_WRITE_TB_HDR TRUE)
    if(EXISTS "${_NK_WASM_TB_HEADER}")
        file(READ "${_NK_WASM_TB_HEADER}" _NK_EXISTING_TB_HDR)
        if(_NK_EXISTING_TB_HDR STREQUAL "${_NK_WASM_TB_CONTENT}")
            set(_NK_WRITE_TB_HDR FALSE)
        endif()
    endif()
    if(_NK_WRITE_TB_HDR)
        file(WRITE "${_NK_WASM_TB_HEADER}" "${_NK_WASM_TB_CONTENT}")
    endif()
    target_include_directories(numkit_worker PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
endif()

if(EMSCRIPTEN)
    function(_numkit_finalize_emscripten_tree _dir)
        get_property(_dir_opts DIRECTORY "${_dir}" PROPERTY COMPILE_OPTIONS)
        if(_dir_opts)
            list(REMOVE_ITEM _dir_opts "-fPIC" "-fexceptions")
            set_property(DIRECTORY "${_dir}" PROPERTY COMPILE_OPTIONS "${_dir_opts}")
        endif()
        get_property(_tgts DIRECTORY "${_dir}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach(_tgt IN LISTS _tgts)
            get_property(_ttype TARGET "${_tgt}" PROPERTY TYPE)
            get_property(_is_imp TARGET "${_tgt}" PROPERTY IMPORTED)
            if(_is_imp OR _ttype STREQUAL "INTERFACE_LIBRARY" OR _ttype STREQUAL "UTILITY")
                continue()
            endif()
            set_property(TARGET "${_tgt}" PROPERTY POSITION_INDEPENDENT_CODE OFF)
            get_property(_t_opts TARGET "${_tgt}" PROPERTY COMPILE_OPTIONS)
            if(_t_opts)
                list(REMOVE_ITEM _t_opts "-fPIC" "-fexceptions")
                set_property(TARGET "${_tgt}" PROPERTY COMPILE_OPTIONS "${_t_opts}")
            endif()
        endforeach()
        get_property(_subdirs DIRECTORY "${_dir}" PROPERTY SUBDIRECTORIES)
        foreach(_sub IN LISTS _subdirs)
            _numkit_finalize_emscripten_tree("${_sub}")
        endforeach()
    endfunction()
    _numkit_finalize_emscripten_tree("${CMAKE_CURRENT_SOURCE_DIR}")

    foreach(_noeh_tgt guikit_core guikit_text guikit_plot guikit_signal guikit_native)
        if(TARGET "${_noeh_tgt}")
            target_compile_options("${_noeh_tgt}" PRIVATE -fno-exceptions)
        endif()
    endforeach()

    foreach(_ui_tgt guikit_core guikit_text guikit_native)
        if(TARGET "${_ui_tgt}")
            target_compile_options("${_ui_tgt}" PRIVATE "$<$<CONFIG:Release>:-Oz>")
        endif()
    endforeach()
endif()

if(STAGE_COMMANDS)
    if(WIN32)
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|aarch64")
            set(_NK_STAGE_PLATFORM "windows-arm64")
        else()
            set(_NK_STAGE_PLATFORM "windows-x64")
        endif()
    elseif(APPLE)
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
            set(_NK_STAGE_PLATFORM "macos-arm64")
        else()
            set(_NK_STAGE_PLATFORM "macos-x64")
        endif()
    else()
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
            set(_NK_STAGE_PLATFORM "linux-arm64")
        elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "riscv64")
            set(_NK_STAGE_PLATFORM "linux-riscv64")
        elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "loongarch64")
            set(_NK_STAGE_PLATFORM "linux-loongarch64")
        else()
            set(_NK_STAGE_PLATFORM "linux-x64")
        endif()
    endif()
    if(TARGET numkit_pack AND TARGET numkit_cli)
        list(APPEND STAGE_DEPENDS numkit_pack)
        list(APPEND STAGE_COMMANDS
            COMMAND "$<TARGET_FILE:numkit_pack>"
                --repo-root "${CMAKE_CURRENT_SOURCE_DIR}"
                --out-dir "$<TARGET_FILE_DIR:numkit_cli>/packages"
                --bin-modules-dir "$<TARGET_FILE_DIR:numkit_cli>/modules"
                --platform "${_NK_STAGE_PLATFORM}"
        )
    endif()
    add_custom_target(numkit_stage_plugins ALL
        ${STAGE_COMMANDS}
        DEPENDS ${STAGE_DEPENDS}
        COMMENT "Staging NumKit plugin libraries, manifests, and .nkpkg packages"
    )
endif()

# ---------------------------------------------------------------------------
# 3b. Build-time Keel Guidelines enforcement across all ecosystem modules
#     (numkit_value and numkit_sys enforce strict BAN_RAW_INTS ALL directly)
# ---------------------------------------------------------------------------
if(COMMAND keel_enforce_guidelines)
    set(_NUMKIT_GUIDELINE_TARGETS
        "numkit_math:modules/math/include"
        "numkit_linalg:modules/linalg/include"
        "numkit_ode:modules/ode/include"
        "numkit_optim:modules/optim/include"
        "numkit_dsp:modules/dsp/include"
        "numkit_io:modules/io/include"
        "numkit_hdf5:modules/hdf5/include"
        "numkit_str:modules/str/include"
        "numkit_time:modules/time/include"
        "numkit_table:modules/table/include"
        "numkit_crypto:modules/crypto/include"
        "numkit_pkg:modules/pkg/include"
        "numkit_engine:modules/engine/include"
        "numkit_m_lang:modules/m_lang/include"
        "numkit_m_codegen:modules/m_codegen/include"
        "numkit_nk_lang:modules/nk_lang/include"
        "numkit_nk_codegen:modules/nk_codegen/include"
        "numkit_graphics:modules/graphics/include"
        "numkit_ide_worker:modules/ide_worker/include"
        "numkit_codegen_core:modules/codegen/include"
    )
    foreach(tb IN LISTS NUMKIT_TOOLBOXES)
        if(TARGET numkit_${tb}_core)
            list(APPEND _NUMKIT_GUIDELINE_TARGETS "numkit_${tb}_core:modules/${tb}/include")
        endif()
        list(APPEND _NUMKIT_GUIDELINE_TARGETS "numkit_${tb}:modules/${tb}/include")
    endforeach()
    foreach(_gt_pair IN LISTS _NUMKIT_GUIDELINE_TARGETS)
        string(REPLACE ":" ";" _gt_parts "${_gt_pair}")
        list(GET _gt_parts 0 _gt_target)
        list(GET _gt_parts 1 _gt_inc)
        if(TARGET "${_gt_target}" AND NOT TARGET "${_gt_target}_keel_guidelines")
            set(_gt_extra_args "")
            set(_gt_excludes "c_api\\.h$" "c_api\\.cpp$" "c_api_gfx\\.cpp$")
            keel_enforce_guidelines("${_gt_target}"
                SCOPE ALL
                BAN_STL ON
                BAN_RAW_INTS ALL
                BAN_RAW_FLOATS ALL
                ALLOW_STDEXCEPT OFF
                ALLOW_STDEXCEPT_IN_HEADERS OFF
                HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/${_gt_inc}"
                ALLOWED_ANGLE_PREFIXES "numkit/" "stem/"
                EXCLUDE_FILES ${_gt_excludes}
                ${_gt_extra_args}
                WARNINGS OFF
            )
        endif()
    endforeach()
    if(TARGET numkit_cli AND NOT TARGET numkit_cli_keel_guidelines)
        keel_enforce_guidelines(numkit_cli
            SCOPE ALL
            BAN_STL ON
            BAN_RAW_INTS ALL
            BAN_RAW_FLOATS ALL
            BAN_ARITHMETIC_STATIC_CAST ALL
            BAN_VOID_CAST ALL
            ALLOW_STDEXCEPT OFF
            ALLOW_STDEXCEPT_IN_HEADERS OFF
            SCAN_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/apps/numkit"
            ALLOWED_ANGLE_PREFIXES "numkit/" "stem/" "guikit/"
            EXCLUDE_FILES "\\.rc$"
            WARNINGS OFF
        )
    endif()
endif()

# ---------------------------------------------------------------------------
# 4. Unified GoogleTest suite & architectural checks (core + all toolboxes)
# ---------------------------------------------------------------------------
if(NUMKIT_BUILD_TESTS)
    enable_testing()

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(
            NAME numkit_check_layering
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_layering.py"
        )
        add_test(
            NAME numkit_check_api
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_api.py"
        )
    endif()

    # Per-toolbox GoogleTest executables
    foreach(tb IN LISTS NUMKIT_TOOLBOXES)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/CMakeLists.txt" AND TARGET numkit_${tb})
            if(NOT TARGET numkit_${tb}_test)
                file(GLOB TB_TEST_SOURCES "modules/${tb}/tests/*_test.cpp")
                if(TB_TEST_SOURCES)
                    add_executable(numkit_${tb}_test ${TB_TEST_SOURCES})
                    target_include_directories(numkit_${tb}_test PRIVATE
                        "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/src"
                        "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/tests"
                    )
                    if(tb STREQUAL "cas")
                        target_link_libraries(numkit_${tb}_test PRIVATE
                            numkit_engine numkit_m_lang numkit_math numkit_str numkit_io
                            GTest::gtest_main
                        )
                    else()
                        target_link_libraries(numkit_${tb}_test PRIVATE
                            numkit_engine numkit_m_lang numkit_math numkit_linalg
                            numkit_dsp numkit_ode numkit_optim numkit_io
                            numkit_str numkit_time numkit_table
                            GTest::gtest_main
                        )
                    endif()
                    if(TARGET numkit_${tb}_core)
                        target_link_libraries(numkit_${tb}_test PRIVATE numkit_${tb}_core)
                    else()
                        target_link_libraries(numkit_${tb}_test PRIVATE numkit_${tb})
                    endif()
                    if(tb STREQUAL "image" AND TARGET keel::compress)
                        target_link_libraries(numkit_${tb}_test PRIVATE keel::compress)
                    endif()
                    add_dependencies(numkit_${tb}_test numkit_${tb})
                    if(TARGET numkit_stage_plugins)
                        add_dependencies(numkit_${tb}_test numkit_stage_plugins)
                    endif()
                    if(MSVC)
                        target_compile_options(numkit_${tb}_test PRIVATE /W3 /MP /bigobj)
                    endif()
                    add_test(NAME numkit_${tb}_test COMMAND numkit_${tb}_test)
                endif()
            elseif(TARGET numkit_stage_plugins)
                add_dependencies(numkit_${tb}_test numkit_stage_plugins)
            endif()
        endif()
    endforeach()

    # Relocated domain integration tests (Eval/VM tests linking explicit modules)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/hdf5/tests/hdf5_eval_test.cpp")
        add_executable(numkit_hdf5_eval_test modules/hdf5/tests/hdf5_eval_test.cpp)
        target_include_directories(numkit_hdf5_eval_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests/support")
        target_link_libraries(numkit_hdf5_eval_test PRIVATE ${NUMKIT_DIST_MODULES} GTest::gtest_main)
        if(MSVC)
            target_compile_options(numkit_hdf5_eval_test PRIVATE /W3 /MP /bigobj)
        endif()
        add_test(NAME numkit_hdf5_eval_test COMMAND numkit_hdf5_eval_test)
    endif()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/linalg/tests/decomposition_eval_test.cpp")
        add_executable(numkit_linalg_eval_test modules/linalg/tests/decomposition_eval_test.cpp)
        target_include_directories(numkit_linalg_eval_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests/support")
        target_link_libraries(numkit_linalg_eval_test PRIVATE ${NUMKIT_DIST_MODULES} GTest::gtest_main)
        if(MSVC)
            target_compile_options(numkit_linalg_eval_test PRIVATE /W3 /MP /bigobj)
        endif()
        add_test(NAME numkit_linalg_eval_test COMMAND numkit_linalg_eval_test)
    endif()

    # Superbuild integration & C-ABI test suites
    set(NUMKIT_BUNDLE_TEST_SOURCES
        tests/main.cpp
        tests/builtins_test.cpp
        tests/known_bugs_test.cpp
        tests/matrix_test.cpp
        tests/numeric_test.cpp
        tests/ops_test.cpp
        tests/plugin_loader_test.cpp
        tests/reactive_session_test.cpp
        tests/lang_integration_test.cpp
        tests/bundle_integration_test.cpp
        tests/wave1_safety_test.cpp
        tests/wave2_vm_tw_independence_test.cpp
        tests/wave3_semantics_isolation_test.cpp
        tests/wave4_perf_and_debloat_test.cpp
        tests/wave5_production_hardening_test.cpp
        tests/nk_bundle_stdmods_test.cpp
        tests/nk_stage2_ui_test.cpp
        tests/nk_m_interop_test.cpp
        tests/dep_graph_test.cpp
    )
    add_executable(numkit_bundle_test ${NUMKIT_BUNDLE_TEST_SOURCES})
    target_include_directories(numkit_bundle_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/support"
        "${CMAKE_CURRENT_SOURCE_DIR}/modules/engine/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/modules/m_lang/src"
    )
    target_compile_definitions(numkit_bundle_test PRIVATE NUMKIT_TEST_WITH_GRAPHICS=1)
    target_link_libraries(numkit_bundle_test PRIVATE ${NUMKIT_DIST_MODULES} GTest::gtest)
    if(TARGET numkit_graphics)
        target_link_libraries(numkit_bundle_test PRIVATE numkit_graphics)
    endif()
    if(TARGET numkit_nk_ui)
        target_link_libraries(numkit_bundle_test PRIVATE numkit_nk_ui)
        target_compile_definitions(numkit_bundle_test PRIVATE NUMKIT_TEST_WITH_GUIKIT=1)
    endif()
    if(TARGET keel::compress)
        target_link_libraries(numkit_bundle_test PRIVATE keel::compress)
    endif()
    if(TARGET keel::archive)
        target_link_libraries(numkit_bundle_test PRIVATE keel::archive)
    endif()
    if(TARGET numkit_stage_plugins)
        add_dependencies(numkit_bundle_test numkit_stage_plugins)
    endif()
    if(MSVC)
        target_compile_options(numkit_bundle_test PRIVATE /W3 /MP /bigobj)
        target_link_options(numkit_bundle_test PRIVATE /STACK:8388608)
    endif()
    add_test(NAME numkit_bundle_test COMMAND numkit_bundle_test)

    add_executable(numkit_bundle_cpp_api_test tests/cpp_api_test.cpp)
    target_include_directories(numkit_bundle_cpp_api_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests/support")
    target_link_libraries(numkit_bundle_cpp_api_test PRIVATE ${NUMKIT_DIST_MODULES} GTest::gtest_main)
    if(MSVC)
        target_compile_options(numkit_bundle_cpp_api_test PRIVATE /W3 /MP /bigobj)
    endif()
    add_test(NAME numkit_bundle_cpp_api_test COMMAND numkit_bundle_cpp_api_test)

    add_executable(numkit_c_test tests/c_api/engine_c_api.cpp)
    target_link_libraries(numkit_c_test PRIVATE numkit_engine_c numkit_engine numkit_m_lang numkit_math numkit_linalg GTest::gtest_main)
    if(MSVC)
        target_compile_options(numkit_c_test PRIVATE /W3 /MP /bigobj)
    endif()
    add_test(NAME numkit_c_test COMMAND numkit_c_test)

    if(NUMKIT_BUILD_CODEGEN AND TARGET numkit_m_codegen AND TARGET numkit_nk_codegen)
        add_executable(numkit_aot_interop_test tests/nk_m_aot_interop_test.cpp)
        target_include_directories(numkit_aot_interop_test PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/support"
            "${CMAKE_CURRENT_SOURCE_DIR}/modules/codegen/tests"
        )
        target_link_libraries(numkit_aot_interop_test PRIVATE
            ${NUMKIT_DIST_MODULES}
            numkit_codegen_core
            numkit_m_codegen
            numkit_nk_codegen
            GTest::gtest_main
        )
        if(TARGET numkit_nk_ui_aot)
            target_link_libraries(numkit_aot_interop_test PRIVATE numkit_nk_ui_aot)
        endif()
        if(TARGET numkit_nk_ui AND TARGET guikit::native)
            target_link_libraries(numkit_aot_interop_test PRIVATE numkit_nk_ui)
            target_compile_definitions(numkit_aot_interop_test PRIVATE NUMKIT_TEST_WITH_GUIKIT=1 NUMKIT_GUIKIT_WITH_NATIVE=1)
        endif()
        if(TARGET numkit_stage_plugins)
            add_dependencies(numkit_aot_interop_test numkit_stage_plugins)
        endif()
        if(MSVC)
            target_compile_options(numkit_aot_interop_test PRIVATE /W3 /MP /bigobj)
        endif()
        add_test(NAME numkit_aot_interop_test COMMAND numkit_aot_interop_test)
    endif()
endif()

# ---------------------------------------------------------------------------
# 5. Canonical SDK & Runtime Installation Rules (cmake --install)
# ---------------------------------------------------------------------------
set(_NUMKIT_INSTALL_STATIC_TARGETS "")
foreach(_st_target
    numkit_engine
    numkit_m_lang
    numkit_m_codegen
    numkit_nk_lang
    numkit_nk_codegen
    numkit_math
    numkit_linalg
    numkit_ode
    numkit_optim
    numkit_dsp
    numkit_os
    numkit_io
    numkit_hdf5
    numkit_str
    numkit_time
    numkit_table
    numkit_crypto
    numkit_pkg
    numkit_graphics
    numkit_m_ui
    numkit_ide_worker
    numkit_codegen_core
    numkit_nk_ui_core
    numkit_nk_ui
    numkit_nk_ui_aot
)
    if(TARGET "${_st_target}")
        list(APPEND _NUMKIT_INSTALL_STATIC_TARGETS "${_st_target}")
    endif()
endforeach()

if(_NUMKIT_INSTALL_STATIC_TARGETS)
    install(TARGETS ${_NUMKIT_INSTALL_STATIC_TARGETS}
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT sdk
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT sdk
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT sdk
    )
endif()

if(NUMKIT_BUNDLE_SYSTEM_RUNTIME)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT "runtime")
    set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)
    include(InstallRequiredSystemLibraries)
endif()

if(TARGET numkit_engine_c)
    install(TARGETS numkit_engine_c
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime NAMELINK_COMPONENT sdk
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT sdk
    )
endif()
if(TARGET numkit_graphics_c)
    install(TARGETS numkit_graphics_c
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime NAMELINK_COMPONENT sdk
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT sdk
    )
endif()

set(_NUMKIT_INSTALL_EXE_TARGETS "")
foreach(_exe_target
    numkit_cli
    numkit_ide
    numkit_filesystem
    numkit_workspace
    numkit_figures
    numkit_terminal
)
    if(TARGET "${_exe_target}")
        list(APPEND _NUMKIT_INSTALL_EXE_TARGETS "${_exe_target}")
    endif()
endforeach()

if(_NUMKIT_INSTALL_EXE_TARGETS)
    install(TARGETS ${_NUMKIT_INSTALL_EXE_TARGETS}
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
    )
endif()

if(UNIX AND NOT APPLE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide/assets/icons/numkit.png")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide/assets/icons/numkit.png"
        DESTINATION "share/icons/hicolor/512x512/apps"
        COMPONENT runtime
    )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
        DESTINATION "."
        COMPONENT runtime
    )
endif()

foreach(_hdr_mod
    value
    sys
    math
    linalg
    ode
    optim
    dsp
    io
    hdf5
    str
    time
    table
    crypto
    engine
    m_lang
    m_codegen
    nk_lang
    nk_codegen
    nk_ui
    pkg
    graphics
    ide
    ide_worker
    codegen
)
    if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/modules/${_hdr_mod}/include")
        install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/modules/${_hdr_mod}/include/"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
            COMPONENT sdk
        )
    endif()
endforeach()

set(_NUMKIT_DEP_LIBS
    numkit_sys
    hwy
    keel
    keel_bignum
    keel_crypto
    keel_vmath
    keel_linalg
    keel_regex
    keel_random
    keel_sparse
    keel_fft
    keel_compress
    keel_imagefile
    keel_ipc
    keel_font
    keel_net
    keel_http
    keel_json
    keel_csv
    keel_xls
    keel_hdf5
    keel_matfile
    stem_signal
    stem_stats
    stem_poly
    stem_optim
    stem_quad
    stem_ode
    stem_interp
    stem_geom
    stem_specfun
    stem_image
)

foreach(_kh_tgt IN LISTS _NUMKIT_DEP_LIBS)
    if(TARGET "${_kh_tgt}")
        get_target_property(_kh_src "${_kh_tgt}" SOURCE_DIR)
        if(_kh_src AND IS_DIRECTORY "${_kh_src}/include")
            install(DIRECTORY "${_kh_src}/include/"
                DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
                COMPONENT sdk
            )
        endif()
    endif()
endforeach()

foreach(_dep_lib IN LISTS _NUMKIT_DEP_LIBS)
    if(TARGET "${_dep_lib}")
        get_target_property(_dep_type "${_dep_lib}" TYPE)
        if(_dep_type STREQUAL "STATIC_LIBRARY")
            install(FILES "$<TARGET_FILE:${_dep_lib}>"
                DESTINATION "${CMAKE_INSTALL_LIBDIR}"
                COMPONENT sdk
            )
        endif()
    endif()
endforeach()

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/numkitSdkConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/numkitSdkConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/numkitSdkConfigVersion.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/numkitSdk"
    COMPONENT sdk
)

foreach(tb IN LISTS NUMKIT_TOOLBOXES)
    if(TARGET numkit_${tb})
        install(TARGETS numkit_${tb}
            RUNTIME DESTINATION "modules/${tb}" COMPONENT runtime
            LIBRARY DESTINATION "modules/${tb}" COMPONENT runtime NAMELINK_COMPONENT runtime
            ARCHIVE DESTINATION "modules/${tb}" COMPONENT sdk
        )
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/manifest.json")
            install(CODE "
                execute_process(
                    COMMAND \"${CMAKE_COMMAND}\"
                        \"-DSRC_MANIFEST=${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/manifest.json\"
                        \"-DSRC_MODULE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}\"
                        \"-DDEST_MANIFEST=\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/modules/${tb}/manifest.json\"
                        \"-DPKG_NAME=${tb}\"
                        \"-DVERSION_REF=${NUMKIT_INSTALL_VERSION_REF}\"
                        -P \"${CMAKE_CURRENT_SOURCE_DIR}/cmake/InstallPluginManifest.cmake\"
                )
            " COMPONENT runtime)
        endif()
    endif()
endforeach()

if(TARGET numkit_cli AND NOT EMSCRIPTEN)
    install(DIRECTORY "$<TARGET_FILE_DIR:numkit_cli>/packages/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/numkit/packages"
        COMPONENT runtime
        OPTIONAL
    )
endif()
