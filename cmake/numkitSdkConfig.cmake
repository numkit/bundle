# numkitSdkConfig.cmake — Canonical NumKit Modular SDK Package Config
#
# Installed to <prefix>/lib/cmake/numkitSdk/numkitSdkConfig.cmake by numkit/bundle.
# Consumers link only the modules they actually use — no umbrella target exists.
# Provides GLOBAL IMPORTED targets (when installed):
#   - Core L0/L1: numkit_value (numkit::value), numkit_value_c (numkit::value_c),
#                 numkit_sys (numkit::sys), numkit_rt_keel (numkit::rt_keel),
#                 numkit_engine (numkit::engine), numkit_engine_c (numkit::engine_c)
#   - Languages:  numkit_m_lang (numkit::m_lang), numkit_nk_lang (numkit::nk_lang),
#                 numkit_nk_ui (numkit::nk_ui)
#   - Codegen:    numkit_codegen_core (numkit::codegen),
#                 numkit_m_codegen (numkit::m_codegen), numkit_nk_codegen (numkit::nk_codegen)
#   - Domain/Pkg: numkit_crypto (numkit::crypto), numkit_str (numkit::str),
#                 numkit_time (numkit::time), numkit_table (numkit::table),
#                 numkit_math (numkit::math), numkit_linalg (numkit::linalg),
#                 numkit_dsp (numkit::dsp), numkit_ode (numkit::ode),
#                 numkit_optim (numkit::optim), numkit_io (numkit::io),
#                 numkit_hdf5 (numkit::hdf5), numkit_pkg (numkit::pkg)
#   - Graphics:   numkit_graphics (numkit::graphics), numkit_graphics_c (numkit::graphics_c)
#   - IDE Worker: numkit_ide_worker (numkit::ide_worker)
# and resolves pre-installed keel / stem / highway targets from <prefix>.

if(TARGET numkit_value AND TARGET numkit_value_c AND TARGET numkit_sys)
    set(numkitSdk_FOUND TRUE)
    return()
endif()

include(CMakeFindDependencyMacro)

get_filename_component(_NUMKIT_SDK_PREFIX "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
list(PREPEND CMAKE_PREFIX_PATH "${_NUMKIT_SDK_PREFIX}")

macro(_numkit_sdk_import_static tgt lib_name)
    find_library(_nk_tmp
        NAMES ${lib_name}
        PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64"
        NO_DEFAULT_PATH
    )
    if(_nk_tmp AND NOT TARGET ${tgt})
        add_library(${tgt} STATIC IMPORTED GLOBAL)
        set_target_properties(${tgt} PROPERTIES
            IMPORTED_LOCATION "${_nk_tmp}"
            INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
        )
    endif()
    unset(_nk_tmp CACHE)
endmacro()

macro(_numkit_sdk_set_link_if_unset tgt libs)
    if(TARGET ${tgt})
        get_target_property(_nk_cur_links ${tgt} INTERFACE_LINK_LIBRARIES)
        if(NOT _nk_cur_links)
            set_target_properties(${tgt} PROPERTIES INTERFACE_LINK_LIBRARIES "${libs}")
        endif()
    endif()
endmacro()

macro(_numkit_sdk_import_keel pkg short_name)
    find_package(${pkg} QUIET CONFIG)
    if(TARGET keel::${pkg})
        set_target_properties(keel::${pkg} PROPERTIES IMPORTED_GLOBAL TRUE)
    else()
        _numkit_sdk_import_static(keel::${pkg} ${pkg})
    endif()
    if(TARGET keel::${pkg} AND NOT TARGET keel::${short_name})
        add_library(keel::${short_name} ALIAS keel::${pkg})
    endif()
endmacro()

macro(_numkit_sdk_import_stem pkg short_name)
    find_package(${pkg} QUIET CONFIG)
    if(TARGET stem::${pkg})
        set_target_properties(stem::${pkg} PROPERTIES IMPORTED_GLOBAL TRUE)
    else()
        _numkit_sdk_import_static(stem::${pkg} ${pkg})
    endif()
    if(TARGET stem::${pkg} AND NOT TARGET stem::${short_name})
        add_library(stem::${short_name} ALIAS stem::${pkg})
    endif()
endmacro()

find_package(hwy QUIET CONFIG)
if(TARGET hwy::hwy)
    set_target_properties(hwy::hwy PROPERTIES IMPORTED_GLOBAL TRUE)
else()
    _numkit_sdk_import_static(hwy::hwy hwy)
endif()
if(TARGET hwy::hwy AND NOT TARGET hwy)
    add_library(hwy ALIAS hwy::hwy)
endif()

find_package(keel QUIET CONFIG)
if(TARGET keel::keel)
    set_target_properties(keel::keel PROPERTIES IMPORTED_GLOBAL TRUE)
else()
    _numkit_sdk_import_static(keel::keel keel)
endif()

_numkit_sdk_import_keel(keel_bignum    bignum)
_numkit_sdk_import_keel(keel_crypto    crypto)
_numkit_sdk_import_keel(keel_regex     regex)
_numkit_sdk_import_keel(keel_random    random)
_numkit_sdk_import_keel(keel_vmath     vmath)
_numkit_sdk_import_keel(keel_linalg    linalg)
_numkit_sdk_import_keel(keel_sparse    sparse)
_numkit_sdk_import_keel(keel_fft       fft)
_numkit_sdk_import_keel(keel_json      json)
_numkit_sdk_import_keel(keel_compress  compress)
_numkit_sdk_import_keel(keel_ipc       ipc)
_numkit_sdk_import_keel(keel_font      font)
_numkit_sdk_import_keel(keel_imagefile imagefile)
_numkit_sdk_import_keel(keel_net       net)
_numkit_sdk_import_keel(keel_http      http)
_numkit_sdk_import_keel(keel_csv       csv)
_numkit_sdk_import_keel(keel_xls       xls)
_numkit_sdk_import_keel(keel_hdf5      hdf5)
_numkit_sdk_import_keel(keel_matfile   matfile)

if(WIN32)
    set(_NUMKIT_SDK_SYS_LIBS user32 gdi32 winhttp advapi32 ws2_32 secur32 crypt32 ncrypt bcrypt)
elseif(UNIX AND NOT EMSCRIPTEN)
    find_package(Threads QUIET)
    if(TARGET Threads::Threads)
        set(_NUMKIT_SDK_SYS_LIBS Threads::Threads ${CMAKE_DL_LIBS} m)
    else()
        set(_NUMKIT_SDK_SYS_LIBS ${CMAKE_DL_LIBS} m)
    endif()
else()
    set(_NUMKIT_SDK_SYS_LIBS "")
endif()

# Minimal transitive link deps for fallback-imported keel::* targets (when no keel_*Config.cmake was found)
_numkit_sdk_set_link_if_unset(keel::keel "${_NUMKIT_SDK_SYS_LIBS}")
_numkit_sdk_set_link_if_unset(keel::vmath "hwy::hwy;keel::keel")
_numkit_sdk_set_link_if_unset(keel::linalg "keel::vmath;keel::keel")
_numkit_sdk_set_link_if_unset(keel::fft "keel::vmath;keel::keel")
foreach(_k_simple keel::sparse keel::random keel::regex keel::bignum keel::crypto keel::json
                  keel::compress keel::ipc keel::font keel::net keel::csv)
    _numkit_sdk_set_link_if_unset(${_k_simple} "keel::keel")
endforeach()
_numkit_sdk_set_link_if_unset(keel::http "keel::net;keel::keel")
foreach(_k_comp keel::imagefile keel::xls keel::hdf5 keel::matfile)
    _numkit_sdk_set_link_if_unset(${_k_comp} "keel::compress;keel::keel")
endforeach()

find_library(_NUMKIT_SDK_LIB_VALUE
    NAMES numkit_value
    PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64"
    NO_DEFAULT_PATH
)
find_library(_NUMKIT_SDK_LIB_SYS
    NAMES numkit_sys
    PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64"
    NO_DEFAULT_PATH
)
find_library(_NUMKIT_SDK_LIB_VALUE_C
    NAMES numkit_value_c
    PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64" "${_NUMKIT_SDK_PREFIX}/bin"
    NO_DEFAULT_PATH
)

set(_NUMKIT_SDK_DLL_VALUE_C "")
if(WIN32 AND EXISTS "${_NUMKIT_SDK_PREFIX}/bin/numkit_value_c.dll")
    set(_NUMKIT_SDK_DLL_VALUE_C "${_NUMKIT_SDK_PREFIX}/bin/numkit_value_c.dll")
endif()

if(_NUMKIT_SDK_LIB_VALUE
   AND _NUMKIT_SDK_LIB_SYS
   AND _NUMKIT_SDK_LIB_VALUE_C
   AND (NOT WIN32 OR _NUMKIT_SDK_DLL_VALUE_C)
   AND EXISTS "${_NUMKIT_SDK_PREFIX}/include/numkit/value/value.hpp"
   AND EXISTS "${_NUMKIT_SDK_PREFIX}/include/numkit/sys/plugin.hpp"
   AND TARGET keel::keel
   AND TARGET keel::vmath
   AND TARGET keel::sparse
   AND TARGET keel::random)

    if(NOT TARGET numkit_value)
        add_library(numkit_value STATIC IMPORTED GLOBAL)
        set_target_properties(numkit_value PROPERTIES
            IMPORTED_LOCATION "${_NUMKIT_SDK_LIB_VALUE}"
            INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
            INTERFACE_LINK_LIBRARIES "keel::keel;keel::vmath;keel::sparse"
        )
    endif()
    if(NOT TARGET numkit::value)
        add_library(numkit::value ALIAS numkit_value)
    endif()

    if(NOT TARGET numkit_value_c)
        add_library(numkit_value_c SHARED IMPORTED GLOBAL)
        if(WIN32)
            set_target_properties(numkit_value_c PROPERTIES
                IMPORTED_IMPLIB "${_NUMKIT_SDK_LIB_VALUE_C}"
                IMPORTED_LOCATION "${_NUMKIT_SDK_DLL_VALUE_C}"
                INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
                INTERFACE_LINK_LIBRARIES "numkit_value"
            )
        else()
            set_target_properties(numkit_value_c PROPERTIES
                IMPORTED_LOCATION "${_NUMKIT_SDK_LIB_VALUE_C}"
                INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
                INTERFACE_LINK_LIBRARIES "numkit_value"
            )
        endif()
    endif()
    if(NOT TARGET numkit::value_c)
        add_library(numkit::value_c ALIAS numkit_value_c)
    endif()

    if(NOT TARGET numkit_sys)
        add_library(numkit_sys STATIC IMPORTED GLOBAL)
        set_target_properties(numkit_sys PROPERTIES
            IMPORTED_LOCATION "${_NUMKIT_SDK_LIB_SYS}"
            INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
            INTERFACE_LINK_LIBRARIES "numkit_value;keel::random"
        )
    endif()
    if(NOT TARGET numkit::sys)
        add_library(numkit::sys ALIAS numkit_sys)
    endif()

    # Zero-Engine pure-keel runtime interface target
    if(NOT TARGET numkit_rt_keel)
        set(_NUMKIT_RT_KEEL_LIBS "")
        foreach(_rk_dep keel::linalg keel::vmath hwy keel::keel)
            if(TARGET "${_rk_dep}")
                list(APPEND _NUMKIT_RT_KEEL_LIBS "${_rk_dep}")
            endif()
        endforeach()
        list(APPEND _NUMKIT_RT_KEEL_LIBS ${_NUMKIT_SDK_SYS_LIBS})
        add_library(numkit_rt_keel INTERFACE IMPORTED GLOBAL)
        set_target_properties(numkit_rt_keel PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
            INTERFACE_LINK_LIBRARIES "${_NUMKIT_RT_KEEL_LIBS}"
        )
    endif()
    if(NOT TARGET numkit::rt_keel)
        add_library(numkit::rt_keel ALIAS numkit_rt_keel)
    endif()

    # Optional pre-installed stem static libraries used by domain modules
    _numkit_sdk_import_stem(stem_poly    poly)
    _numkit_sdk_import_stem(stem_specfun specfun)
    _numkit_sdk_import_stem(stem_geom    geom)
    _numkit_sdk_import_stem(stem_interp  interp)
    _numkit_sdk_import_stem(stem_quad    quad)
    _numkit_sdk_import_stem(stem_stats   stats)
    _numkit_sdk_import_stem(stem_ode     ode)
    _numkit_sdk_import_stem(stem_optim   optim)
    _numkit_sdk_import_stem(stem_signal  signal)
    _numkit_sdk_import_stem(stem_image   image)

    # Import all installed NumKit static libraries
    foreach(_nk_lib
        numkit_pkg
        numkit_nk_codegen
        numkit_m_codegen
        numkit_nk_ui_core
        numkit_nk_ui
        numkit_nk_ui_aot
        numkit_nk_lang
        numkit_m_lang
        numkit_engine
        numkit_crypto
        numkit_table
        numkit_time
        numkit_str
        numkit_hdf5
        numkit_io
        numkit_dsp
        numkit_optim
        numkit_ode
        numkit_linalg
        numkit_math
        numkit_graphics
        numkit_ide_worker
        numkit_codegen_core
    )
        _numkit_sdk_import_static(${_nk_lib} ${_nk_lib})
    endforeach()

    # L1 Engine & L2 Languages (exact minimal dependencies)
    if(TARGET numkit_engine)
        set(_NUMKIT_ENG_LINKS "numkit_value;numkit_sys;keel::keel")
        if(UNIX AND NOT EMSCRIPTEN AND CMAKE_DL_LIBS)
            list(APPEND _NUMKIT_ENG_LINKS "${CMAKE_DL_LIBS}")
        endif()
        set_target_properties(numkit_engine PROPERTIES
            INTERFACE_LINK_LIBRARIES "${_NUMKIT_ENG_LINKS}"
        )
        if(NOT TARGET numkit::engine)
            add_library(numkit::engine ALIAS numkit_engine)
        endif()
    endif()
    if(TARGET numkit_m_lang)
        set_target_properties(numkit_m_lang PROPERTIES
            INTERFACE_LINK_LIBRARIES "numkit_engine;keel::keel;keel::vmath;keel::linalg;keel::regex"
        )
        if(NOT TARGET numkit::m_lang)
            add_library(numkit::m_lang ALIAS numkit_m_lang)
        endif()
    endif()
    if(TARGET numkit_nk_lang)
        set_target_properties(numkit_nk_lang PROPERTIES
            INTERFACE_LINK_LIBRARIES "numkit_engine;keel::keel;keel::vmath;keel::regex"
        )
        if(NOT TARGET numkit::nk_lang)
            add_library(numkit::nk_lang ALIAS numkit_nk_lang)
        endif()
    endif()
    if(TARGET numkit_nk_ui_core)
        set_target_properties(numkit_nk_ui_core PROPERTIES
            INTERFACE_LINK_LIBRARIES "numkit_engine;numkit_nk_lang;keel::keel"
        )
        if(NOT TARGET numkit::nk_ui_core)
            add_library(numkit::nk_ui_core ALIAS numkit_nk_ui_core)
        endif()
    endif()
    if(TARGET numkit_nk_ui)
        set(_NUMKIT_NK_UI_LIBS "numkit_engine;numkit_nk_lang")
        if(TARGET numkit_nk_ui_core)
            list(APPEND _NUMKIT_NK_UI_LIBS "numkit_nk_ui_core")
        endif()
        foreach(_gk_dep guikit::core guikit::text guikit::native)
            if(TARGET "${_gk_dep}")
                list(APPEND _NUMKIT_NK_UI_LIBS "${_gk_dep}")
            endif()
        endforeach()
        set_target_properties(numkit_nk_ui PROPERTIES
            INTERFACE_LINK_LIBRARIES "${_NUMKIT_NK_UI_LIBS}"
        )
        if(NOT TARGET numkit::nk_ui)
            add_library(numkit::nk_ui ALIAS numkit_nk_ui)
        endif()
    endif()
    if(TARGET numkit_nk_ui_aot AND TARGET numkit_nk_ui_core AND TARGET numkit_nk_codegen)
        set(_NUMKIT_NK_UI_AOT_LIBS "numkit_nk_ui_core;numkit_nk_codegen")
        if(TARGET numkit_nk_ui)
            list(APPEND _NUMKIT_NK_UI_AOT_LIBS "numkit_nk_ui")
        endif()
        set_target_properties(numkit_nk_ui_aot PROPERTIES
            INTERFACE_LINK_LIBRARIES "${_NUMKIT_NK_UI_AOT_LIBS}"
        )
        if(NOT TARGET numkit::nk_ui_aot)
            add_library(numkit::nk_ui_aot ALIAS numkit_nk_ui_aot)
        endif()
    endif()

    # Domain & Package static modules (exact minimal deps + NUMKIT_*_STATIC=1)
    if(TARGET numkit_crypto)
        set_target_properties(numkit_crypto PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_CRYPTO_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel;keel::crypto"
        )
        if(NOT TARGET numkit::crypto)
            add_library(numkit::crypto ALIAS numkit_crypto)
        endif()
    endif()
    if(TARGET numkit_str)
        set_target_properties(numkit_str PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_STR_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel;keel::regex"
        )
        if(NOT TARGET numkit::str)
            add_library(numkit::str ALIAS numkit_str)
        endif()
    endif()
    if(TARGET numkit_time)
        set_target_properties(numkit_time PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_TIME_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel"
        )
        if(NOT TARGET numkit::time)
            add_library(numkit::time ALIAS numkit_time)
        endif()
    endif()
    if(TARGET numkit_table)
        set_target_properties(numkit_table PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_TABLE_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel"
        )
        if(NOT TARGET numkit::table)
            add_library(numkit::table ALIAS numkit_table)
        endif()
    endif()
    if(TARGET numkit_math AND TARGET keel::linalg
       AND TARGET stem::poly AND TARGET stem::interp AND TARGET stem::quad
       AND TARGET stem::geom AND TARGET stem::specfun AND TARGET stem::stats)
        set_target_properties(numkit_math PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_MATH_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel;keel::linalg;keel::vmath;keel::random;stem::poly;stem::interp;stem::quad;stem::geom;stem::specfun;stem::stats"
        )
        if(NOT TARGET numkit::math)
            add_library(numkit::math ALIAS numkit_math)
        endif()
    endif()
    if(TARGET numkit_linalg AND TARGET numkit_math AND TARGET keel::linalg AND TARGET stem::poly)
        set_target_properties(numkit_linalg PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_LINALG_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;numkit_math;keel::linalg;keel::vmath;keel::random;stem::poly"
        )
        if(NOT TARGET numkit::linalg)
            add_library(numkit::linalg ALIAS numkit_linalg)
        endif()
    endif()
    if(TARGET numkit_dsp AND TARGET stem::signal AND TARGET keel::fft)
        set_target_properties(numkit_dsp PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_DSP_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;stem::signal;keel::fft"
        )
        if(NOT TARGET numkit::dsp)
            add_library(numkit::dsp ALIAS numkit_dsp)
        endif()
    endif()
    if(TARGET numkit_ode AND TARGET stem::ode AND TARGET keel::linalg)
        set_target_properties(numkit_ode PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_ODE_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;stem::ode;keel::linalg"
        )
        if(NOT TARGET numkit::ode)
            add_library(numkit::ode ALIAS numkit_ode)
        endif()
    endif()
    if(TARGET numkit_optim AND TARGET stem::optim)
        set_target_properties(numkit_optim PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_OPTIM_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;stem::optim"
        )
        if(NOT TARGET numkit::optim)
            add_library(numkit::optim ALIAS numkit_optim)
        endif()
    endif()
    if(TARGET numkit_io)
        set_target_properties(numkit_io PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_IO_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel;keel::csv;keel::xls;keel::matfile;keel::compress;keel::http;keel::json"
        )
        if(NOT TARGET numkit::io)
            add_library(numkit::io ALIAS numkit_io)
        endif()
    endif()
    if(TARGET numkit_hdf5)
        set_target_properties(numkit_hdf5 PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_HDF5_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel;keel::hdf5"
        )
        if(NOT TARGET numkit::hdf5)
            add_library(numkit::hdf5 ALIAS numkit_hdf5)
        endif()
    endif()
    if(TARGET numkit_pkg)
        set_target_properties(numkit_pkg PROPERTIES
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_PKG_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_engine;keel::keel"
        )
        if(NOT TARGET numkit::pkg)
            add_library(numkit::pkg ALIAS numkit_pkg)
        endif()
    endif()

    # Graphics & IDE Worker (exact minimal dependencies)
    if(TARGET numkit_graphics)
        set_target_properties(numkit_graphics PROPERTIES
            INTERFACE_LINK_LIBRARIES "numkit_engine;numkit_math;keel::font;keel::imagefile"
        )
        if(NOT TARGET numkit::graphics)
            add_library(numkit::graphics ALIAS numkit_graphics)
        endif()
    endif()
    if(TARGET numkit_ide_worker)
        set_target_properties(numkit_ide_worker PROPERTIES
            INTERFACE_LINK_LIBRARIES "numkit_engine;numkit_graphics;numkit_m_lang;numkit_nk_lang;numkit_nk_ui_core;numkit_io;numkit_hdf5;keel::ipc;keel::imagefile"
        )
        if(NOT TARGET numkit::ide_worker)
            add_library(numkit::ide_worker ALIAS numkit_ide_worker)
        endif()
    endif()

    # Codegen modules (exact minimal dependencies)
    if(TARGET numkit_codegen_core)
        set_target_properties(numkit_codegen_core PROPERTIES
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel;keel::vmath;keel::linalg"
        )
        if(NOT TARGET numkit::codegen)
            add_library(numkit::codegen ALIAS numkit_codegen_core)
        endif()
    endif()
    if(TARGET numkit_m_codegen)
        set_target_properties(numkit_m_codegen PROPERTIES
            INTERFACE_LINK_LIBRARIES "numkit_m_lang;numkit_codegen_core;keel::crypto"
        )
        if(NOT TARGET numkit::m_codegen)
            add_library(numkit::m_codegen ALIAS numkit_m_codegen)
        endif()
    endif()
    if(TARGET numkit_nk_codegen)
        set_target_properties(numkit_nk_codegen PROPERTIES
            INTERFACE_LINK_LIBRARIES "numkit_nk_lang;numkit_codegen_core"
        )
        if(NOT TARGET numkit::nk_codegen)
            add_library(numkit::nk_codegen ALIAS numkit_nk_codegen)
        endif()
    endif()

    # Shared C-API libraries (numkit_engine_c, numkit_graphics_c)
    if(TARGET numkit_engine)
        find_library(_NUMKIT_ENG_C_LIB
            NAMES numkit_engine_c
            PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64" "${_NUMKIT_SDK_PREFIX}/bin"
            NO_DEFAULT_PATH
        )
        set(_NUMKIT_ENG_C_DLL "")
        if(WIN32 AND EXISTS "${_NUMKIT_SDK_PREFIX}/bin/numkit_engine_c.dll")
            set(_NUMKIT_ENG_C_DLL "${_NUMKIT_SDK_PREFIX}/bin/numkit_engine_c.dll")
        endif()
        if(_NUMKIT_ENG_C_LIB AND (NOT WIN32 OR _NUMKIT_ENG_C_DLL) AND NOT TARGET numkit_engine_c)
            add_library(numkit_engine_c SHARED IMPORTED GLOBAL)
            if(WIN32)
                set_target_properties(numkit_engine_c PROPERTIES
                    IMPORTED_IMPLIB "${_NUMKIT_ENG_C_LIB}"
                    IMPORTED_LOCATION "${_NUMKIT_ENG_C_DLL}"
                    INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
                    INTERFACE_LINK_LIBRARIES "numkit_value_c"
                )
            else()
                set_target_properties(numkit_engine_c PROPERTIES
                    IMPORTED_LOCATION "${_NUMKIT_ENG_C_LIB}"
                    INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
                    INTERFACE_LINK_LIBRARIES "numkit_value_c"
                )
            endif()
            if(NOT TARGET numkit::engine_c)
                add_library(numkit::engine_c ALIAS numkit_engine_c)
            endif()
        endif()
        unset(_NUMKIT_ENG_C_LIB CACHE)
    endif()

    if(TARGET numkit_engine_c)
        find_library(_NUMKIT_GFX_C_LIB
            NAMES numkit_graphics_c
            PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64" "${_NUMKIT_SDK_PREFIX}/bin"
            NO_DEFAULT_PATH
        )
        set(_NUMKIT_GFX_C_DLL "")
        if(WIN32 AND EXISTS "${_NUMKIT_SDK_PREFIX}/bin/numkit_graphics_c.dll")
            set(_NUMKIT_GFX_C_DLL "${_NUMKIT_SDK_PREFIX}/bin/numkit_graphics_c.dll")
        endif()
        if(_NUMKIT_GFX_C_LIB AND (NOT WIN32 OR _NUMKIT_GFX_C_DLL) AND NOT TARGET numkit_graphics_c)
            add_library(numkit_graphics_c SHARED IMPORTED GLOBAL)
            if(WIN32)
                set_target_properties(numkit_graphics_c PROPERTIES
                    IMPORTED_IMPLIB "${_NUMKIT_GFX_C_LIB}"
                    IMPORTED_LOCATION "${_NUMKIT_GFX_C_DLL}"
                    INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
                    INTERFACE_LINK_LIBRARIES "numkit_engine_c"
                )
            else()
                set_target_properties(numkit_graphics_c PROPERTIES
                    IMPORTED_LOCATION "${_NUMKIT_GFX_C_LIB}"
                    INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
                    INTERFACE_LINK_LIBRARIES "numkit_engine_c"
                )
            endif()
            if(NOT TARGET numkit::graphics_c)
                add_library(numkit::graphics_c ALIAS numkit_graphics_c)
            endif()
        endif()
        unset(_NUMKIT_GFX_C_LIB CACHE)
    endif()

    set(NUMKIT_SDK_PREFIX "${_NUMKIT_SDK_PREFIX}")
    set(numkitSdk_FOUND TRUE)
else()
    set(numkitSdk_FOUND FALSE)
endif()

unset(_NUMKIT_SDK_LIB_VALUE CACHE)
unset(_NUMKIT_SDK_LIB_SYS CACHE)
unset(_NUMKIT_SDK_LIB_VALUE_C CACHE)
