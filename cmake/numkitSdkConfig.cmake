# numkitSdkConfig.cmake — Canonical NumKit Plugin & Embedded SDK Package Config
#
# Installed to <prefix>/lib/cmake/numkitSdk/numkitSdkConfig.cmake by numkit/bundle.
# Provides GLOBAL IMPORTED targets:
#   - numkit_value    (alias numkit::value)
#   - numkit_value_c  (alias numkit::value_c)
#   - numkit_sys      (alias numkit::sys)
#   - numkit_math     (alias numkit::math, when installed)
#   - numkit_dsp      (alias numkit::dsp, when installed)
#   - numkit_linalg   (alias numkit::linalg, when installed)
# and resolves pre-installed keel / stem / highway targets from <prefix>.

if(TARGET numkit_value AND TARGET numkit_value_c AND TARGET numkit_sys)
    set(numkitSdk_FOUND TRUE)
    return()
endif()

include(CMakeFindDependencyMacro)

get_filename_component(_NUMKIT_SDK_PREFIX "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
list(PREPEND CMAKE_PREFIX_PATH "${_NUMKIT_SDK_PREFIX}")

macro(_numkit_sdk_import_keel pkg short_name)
    find_package(${pkg} QUIET CONFIG)
    if(TARGET keel::${pkg})
        set_target_properties(keel::${pkg} PROPERTIES IMPORTED_GLOBAL TRUE)
        if(NOT TARGET keel::${short_name})
            add_library(keel::${short_name} ALIAS keel::${pkg})
        endif()
    endif()
endmacro()

macro(_numkit_sdk_import_stem pkg short_name)
    find_package(${pkg} QUIET CONFIG)
    if(TARGET stem::${pkg})
        set_target_properties(stem::${pkg} PROPERTIES IMPORTED_GLOBAL TRUE)
        if(NOT TARGET stem::${short_name})
            add_library(stem::${short_name} ALIAS stem::${pkg})
        endif()
    endif()
endmacro()

find_package(hwy QUIET CONFIG)
if(TARGET hwy::hwy)
    set_target_properties(hwy::hwy PROPERTIES IMPORTED_GLOBAL TRUE)
    if(NOT TARGET hwy)
        add_library(hwy ALIAS hwy::hwy)
    endif()
endif()

find_package(keel QUIET CONFIG)
if(TARGET keel::keel)
    set_target_properties(keel::keel PROPERTIES IMPORTED_GLOBAL TRUE)
endif()

_numkit_sdk_import_keel(keel_vmath  vmath)
_numkit_sdk_import_keel(keel_sparse sparse)
_numkit_sdk_import_keel(keel_random random)
_numkit_sdk_import_keel(keel_fft    fft)
_numkit_sdk_import_keel(keel_linalg linalg)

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

    # Optional pre-installed L1 static libraries used by signal/image/stats plugins
    _numkit_sdk_import_stem(stem_poly    poly)
    _numkit_sdk_import_stem(stem_interp  interp)
    _numkit_sdk_import_stem(stem_quad    quad)
    _numkit_sdk_import_stem(stem_geom    geom)
    _numkit_sdk_import_stem(stem_specfun specfun)
    _numkit_sdk_import_stem(stem_stats   stats)
    _numkit_sdk_import_stem(stem_signal  signal)

    find_library(_NUMKIT_SDK_LIB_MATH
        NAMES numkit_math
        PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64"
        NO_DEFAULT_PATH
    )
    if(_NUMKIT_SDK_LIB_MATH
       AND TARGET keel::linalg
       AND TARGET stem::poly AND TARGET stem::interp AND TARGET stem::quad
       AND TARGET stem::geom AND TARGET stem::specfun AND TARGET stem::stats
       AND NOT TARGET numkit_math)
        add_library(numkit_math STATIC IMPORTED GLOBAL)
        set_target_properties(numkit_math PROPERTIES
            IMPORTED_LOCATION "${_NUMKIT_SDK_LIB_MATH}"
            INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_MATH_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;keel::keel;keel::linalg;keel::vmath;keel::random;stem::poly;stem::interp;stem::quad;stem::geom;stem::specfun;stem::stats"
        )
        if(NOT TARGET numkit::math)
            add_library(numkit::math ALIAS numkit_math)
        endif()
    endif()

    find_library(_NUMKIT_SDK_LIB_DSP
        NAMES numkit_dsp
        PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64"
        NO_DEFAULT_PATH
    )
    if(_NUMKIT_SDK_LIB_DSP
       AND TARGET stem::signal AND TARGET keel::fft
       AND NOT TARGET numkit_dsp)
        add_library(numkit_dsp STATIC IMPORTED GLOBAL)
        set_target_properties(numkit_dsp PROPERTIES
            IMPORTED_LOCATION "${_NUMKIT_SDK_LIB_DSP}"
            INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_DSP_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;stem::signal;keel::fft"
        )
        if(NOT TARGET numkit::dsp)
            add_library(numkit::dsp ALIAS numkit_dsp)
        endif()
    endif()

    find_library(_NUMKIT_SDK_LIB_LINALG
        NAMES numkit_linalg
        PATHS "${_NUMKIT_SDK_PREFIX}/lib" "${_NUMKIT_SDK_PREFIX}/lib64"
        NO_DEFAULT_PATH
    )
    if(_NUMKIT_SDK_LIB_LINALG
       AND TARGET numkit_math AND TARGET keel::linalg AND TARGET stem::poly
       AND NOT TARGET numkit_linalg)
        add_library(numkit_linalg STATIC IMPORTED GLOBAL)
        set_target_properties(numkit_linalg PROPERTIES
            IMPORTED_LOCATION "${_NUMKIT_SDK_LIB_LINALG}"
            INTERFACE_INCLUDE_DIRECTORIES "${_NUMKIT_SDK_PREFIX}/include"
            INTERFACE_COMPILE_DEFINITIONS "NUMKIT_LINALG_STATIC=1"
            INTERFACE_LINK_LIBRARIES "numkit_value;numkit_sys;numkit_math;keel::linalg;keel::vmath;keel::random;stem::poly"
        )
        if(NOT TARGET numkit::linalg)
            add_library(numkit::linalg ALIAS numkit_linalg)
        endif()
    endif()

    unset(_NUMKIT_SDK_LIB_MATH CACHE)
    unset(_NUMKIT_SDK_LIB_DSP CACHE)
    unset(_NUMKIT_SDK_LIB_LINALG CACHE)

    set(NUMKIT_SDK_PREFIX "${_NUMKIT_SDK_PREFIX}")
    set(numkitSdk_FOUND TRUE)
else()
    set(numkitSdk_FOUND FALSE)
endif()

unset(_NUMKIT_SDK_LIB_VALUE CACHE)
unset(_NUMKIT_SDK_LIB_SYS CACHE)
unset(_NUMKIT_SDK_LIB_VALUE_C CACHE)
