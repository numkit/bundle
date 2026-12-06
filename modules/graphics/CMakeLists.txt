cmake_minimum_required(VERSION 3.21)
project(numkit_graphics VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

file(GLOB_RECURSE NUMKIT_GRAPHICS_SOURCES CONFIGURE_DEPENDS
    "src/graphics/*.cpp"
    "src/register/*.cpp"
)

add_library(numkit_graphics STATIC ${NUMKIT_GRAPHICS_SOURCES})
add_library(numkit::graphics ALIAS numkit_graphics)

target_include_directories(numkit_graphics
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/graphics
        ${CMAKE_CURRENT_SOURCE_DIR}/src/register
        ${CMAKE_CURRENT_SOURCE_DIR}/../numkit/src
)

target_link_libraries(numkit_graphics
    PUBLIC numkit
    PRIVATE keel::font keel::imagefile
)

add_library(numkit_graphics_hook OBJECT src/graphics_hook.cpp)
target_include_directories(numkit_graphics_hook PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../numkit/include
)
target_link_libraries(numkit_graphics_hook PRIVATE numkit)
target_link_libraries(numkit_graphics INTERFACE $<TARGET_OBJECTS:numkit_graphics_hook>)

if(MSVC)
    target_compile_options(numkit_graphics PRIVATE /W4 /MP /bigobj)
else()
    target_compile_options(numkit_graphics PRIVATE -Wall -Wextra -fPIC)
endif()
