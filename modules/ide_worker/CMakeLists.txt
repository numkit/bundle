cmake_minimum_required(VERSION 3.21)
project(numkit_ide_worker VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_library(numkit_ide_worker STATIC
    src/ide_session.cpp
    src/ide_figure_service.cpp
)
add_library(numkit::ide_worker ALIAS numkit_ide_worker)

target_include_directories(numkit_ide_worker
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../ide/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/../numkit/src
)

target_link_libraries(numkit_ide_worker
    PUBLIC numkit numkit_graphics keel::ipc
    PRIVATE keel::imagefile
)

if(MSVC)
    target_compile_options(numkit_ide_worker PRIVATE /W4 /MP /bigobj)
else()
    target_compile_options(numkit_ide_worker PRIVATE -Wall -Wextra -fPIC)
endif()
