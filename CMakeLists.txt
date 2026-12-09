cmake_minimum_required(VERSION 3.20)
project(numkit_bundle CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NUMKIT_WITH_SIMD "Enable Highway SIMD acceleration" ON)
option(NUMKIT_BUILD_CLI "Build numkit CLI executable" ON)
option(NUMKIT_BUILD_CODEGEN "Build numkit_codegen AOT transpiler CLI" ON)
option(NUMKIT_BUILD_IDE "Build NumKit desktop IDE (numkit_ide)" ON)
option(NUMKIT_BUILD_TESTS "Build GoogleTest suites for core and all toolboxes" ON)

# Unified output directory for executables and shared libraries
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../numkit/build/_deps/googletest-src/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_GOOGLETEST
        "${CMAKE_CURRENT_SOURCE_DIR}/../numkit/build/_deps/googletest-src"
        CACHE PATH "" FORCE)
endif()

# Local sibling keelcpp checkouts (offline / developer fast-path)
foreach(_keel_pair
    "KEEL:keel"
    "KEEL_AUDIODEVICE:audiodevice"
    "KEEL_AUDIOFILE:audiofile"
    "KEEL_BIGNUM:bignum"
    "KEEL_COMPRESS:compress"
    "KEEL_DICOM:dicom"
    "KEEL_FFT:fft"
    "KEEL_FONT:font"
    "KEEL_HDF5:hdf5"
    "KEEL_IMAGEFILE:imagefile"
    "KEEL_LINALG:linalg"
    "KEEL_MATFILE:matfile"
    "KEEL_RANDOM:random"
    "KEEL_REGEX:regex"
    "KEEL_VMATH:vmath"
    "KEEL_CRYPTO:crypto"
    "KEEL_HTTP:http"
    "KEEL_IPC:ipc"
    "KEEL_JSON:json"
    "KEEL_CSV:csv"
    "KEEL_XLS:xls"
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
    "GUIKIT_TEXT:text"
    "GUIKIT_NATIVE:native"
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
option(NUMKIT_STRICT_KEEL14_LINT "Run keel 1.4+ strict lint on legacy/third-party targets" OFF)
if(DEFINED FETCHCONTENT_SOURCE_DIR_KEEL
   AND EXISTS "${FETCHCONTENT_SOURCE_DIR_KEEL}/cmake/KeelGuidelines.cmake"
   AND NOT NUMKIT_STRICT_KEEL14_LINT
   AND NOT DEFINED _NUMKIT_WRAPPED_KEEL_GUIDELINES)
    set(_NUMKIT_WRAPPED_KEEL_GUIDELINES ON)
    include("${FETCHCONTENT_SOURCE_DIR_KEEL}/cmake/KeelGuidelines.cmake")
    function(keel_enforce_guidelines TARGET_NAME)
        if("${TARGET_NAME}" MATCHES "^(numkit_ide|numkit_inspector|numkit_figure|test_ide)")
            _keel_enforce_guidelines("${TARGET_NAME}" ${ARGN})
        elseif(NOT TARGET "${TARGET_NAME}_keel_guidelines")
            set(_NK_GL_STAMP "${CMAKE_CURRENT_BINARY_DIR}/keel_guidelines/${TARGET_NAME}.stamp")
            file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/keel_guidelines")
            add_custom_command(
                OUTPUT "${_NK_GL_STAMP}"
                COMMAND "${CMAKE_COMMAND}" -E touch "${_NK_GL_STAMP}"
                VERBATIM
            )
            add_custom_target("${TARGET_NAME}_keel_guidelines" DEPENDS "${_NK_GL_STAMP}")
        endif()
    endfunction()
endif()

add_subdirectory(modules/value)
add_subdirectory(modules/sys)
add_subdirectory(modules/math)
add_subdirectory(modules/linalg)
add_subdirectory(modules/ode)
add_subdirectory(modules/optim)
add_subdirectory(modules/dsp)
add_subdirectory(modules/io)
add_subdirectory(modules/hdf5)
add_subdirectory(modules/str)
add_subdirectory(modules/time)
add_subdirectory(modules/table)

# ---------------------------------------------------------------------------
# 2. Core runtime & CLI (numkit, numkit_cli, numkit_gtest)
# ---------------------------------------------------------------------------
add_subdirectory(modules/numkit)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/pkg/CMakeLists.txt")
    add_subdirectory(modules/pkg)
    if(TARGET numkit_cli AND TARGET numkit_pkg)
        target_link_libraries(numkit_cli PRIVATE numkit_pkg)
        target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_PKG=1)
    endif()
    if(TARGET numkit_gtest AND TARGET numkit_pkg)
        target_link_libraries(numkit_gtest PRIVATE numkit_pkg)
    endif()
    if(TARGET numkit_c AND TARGET numkit_pkg)
        target_link_libraries(numkit_c PRIVATE numkit_pkg)
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/graphics/CMakeLists.txt")
    add_subdirectory(modules/graphics)
    if(TARGET numkit_cli AND TARGET numkit_graphics)
        target_link_libraries(numkit_cli PRIVATE numkit_graphics)
    endif()
    if(TARGET numkit_gtest AND TARGET numkit_graphics)
        target_link_libraries(numkit_gtest PRIVATE numkit_graphics)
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
# 2b. AOT C++ Transpiler & Static Type Inference (numkit/codegen)
# ---------------------------------------------------------------------------
if(NUMKIT_BUILD_CODEGEN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/codegen/CMakeLists.txt")
    add_subdirectory(modules/codegen)
    if(TARGET numkit_cli AND TARGET numkit_codegen_core)
        target_link_libraries(numkit_cli PRIVATE numkit_codegen_core)
        target_compile_definitions(numkit_cli PRIVATE NUMKIT_CLI_WITH_JIT=1)
    endif()
endif()

# ---------------------------------------------------------------------------
# 2c. Desktop IDE (numkit/ide — pure GuiKit + NKIP client, zero engine link)
# ---------------------------------------------------------------------------
if(NUMKIT_BUILD_IDE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/ide/CMakeLists.txt")
    set(NUMKIT_IDE_BUILD_TESTS ${NUMKIT_BUILD_TESTS} CACHE BOOL "" FORCE)
    add_subdirectory(modules/ide)
endif()

# ---------------------------------------------------------------------------
# 3. Domain plugin toolboxes
# ---------------------------------------------------------------------------
set(NUMKIT_TOOLBOXES
    signal
    control
    stats
    wavelet
    audio
    comm
    image
    cas
)

set(STAGE_COMMANDS "")
set(STAGE_DEPENDS "")

foreach(tb IN LISTS NUMKIT_TOOLBOXES)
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
endforeach()

if(STAGE_COMMANDS)
    add_custom_target(numkit_stage_plugins ALL
        ${STAGE_COMMANDS}
        DEPENDS ${STAGE_DEPENDS}
        COMMENT "Staging all NumKit plugin libraries and manifests into <exe_dir>/modules/*"
    )
endif()

# ---------------------------------------------------------------------------
# 3b. Build-time Keel Guidelines enforcement across non-foundation modules
#     (numkit_value and numkit_sys enforce strict BAN_RAW_INTS ALL directly)
# ---------------------------------------------------------------------------
if(COMMAND keel_enforce_guidelines)
    set(_NUMKIT_ALLOW_TRANSITIONAL_HEADERS
        cstdio cstdlib
    )
    set(_NUMKIT_ZERO_TRANSITIONAL_TARGETS
        numkit_math numkit_linalg numkit_ode numkit_optim numkit_dsp numkit_io numkit_hdf5
        numkit_str numkit_time numkit_table numkit_pkg numkit_engine numkit
    )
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
        "numkit_pkg:modules/pkg/include"
        "numkit_engine:modules/numkit/include"
        "numkit:modules/numkit/include"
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
            if(_gt_target IN_LIST _NUMKIT_ZERO_TRANSITIONAL_TARGETS)
                set(_gt_allow_headers "")
            else()
                set(_gt_allow_headers ${_NUMKIT_ALLOW_TRANSITIONAL_HEADERS})
            endif()
            set(_gt_extra_args "")
            if(_gt_allow_headers)
                list(APPEND _gt_extra_args ALLOW_HEADERS ${_gt_allow_headers})
            endif()
            if(_gt_target STREQUAL "numkit")
                list(APPEND _gt_extra_args STANDALONE_HEADERS ${NUMKIT_BUILD_TESTS})
                if(MSVC)
                    list(APPEND _gt_extra_args COMPILE_DEFINITIONS "__EXCEPTIONS=1")
                endif()
            endif()
            keel_enforce_guidelines("${_gt_target}"
                SCOPE ALL
                BAN_STL ON
                BAN_RAW_INTS ALL
                BAN_RAW_FLOATS ALL
                ALLOW_STDEXCEPT OFF
                ALLOW_STDEXCEPT_IN_HEADERS OFF
                HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/${_gt_inc}"
                ALLOWED_ANGLE_PREFIXES "numkit/" "stem/"
                EXCLUDE_FILES "c_api\\.h$" "c_api\\.cpp$" "numkit_codegen_rt\\.cpp$"
                ${_gt_extra_args}
                WARNINGS OFF
            )
        endif()
    endforeach()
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
        if(NOT TARGET numkit_${tb}_test)
            file(GLOB TB_TEST_SOURCES "modules/${tb}/tests/*_test.cpp")
            if(TB_TEST_SOURCES)
                add_executable(numkit_${tb}_test ${TB_TEST_SOURCES})
                target_include_directories(numkit_${tb}_test PRIVATE
                    "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/src"
                    "${CMAKE_CURRENT_SOURCE_DIR}/modules/${tb}/tests"
                )
                target_link_libraries(numkit_${tb}_test PRIVATE
                    numkit
                    GTest::gtest_main
                )
                if(TARGET numkit_${tb}_core)
                    target_link_libraries(numkit_${tb}_test PRIVATE numkit_${tb}_core)
                else()
                    target_link_libraries(numkit_${tb}_test PRIVATE numkit_${tb})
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
    endforeach()
endif()
