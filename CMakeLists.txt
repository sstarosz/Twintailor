cmake_minimum_required(VERSION 3.25)
project(Twintailor VERSION 0.2.0 LANGUAGES CXX)

# Dependencies come from vcpkg (see vcpkg.json and CMakePresets.json). What
# each folder holds and may use: docs/architecture.md.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TWINTAILOR_BUILD_TESTS "Unit tests, integration tests, benchmarks and probes" ON)
option(TWINTAILOR_BUILD_UI "The 3D view, the window and the program; needs Qt 6 and the Vulkan SDK" ON)
# clang-tidy reads the code as it is built, which makes a build several times slower. Its static analyzer is most of
# that time, so it is run by itself. The presets x64-win-msvc2026-tidy and -analyze turn them on.
set(TWINTAILOR_CLANG_TIDY OFF CACHE STRING "What clang-tidy asks of the code: OFF, checks or analyzer")
set_property(CACHE TWINTAILOR_CLANG_TIDY PROPERTY STRINGS OFF checks analyzer)

# Debug symbols for a release too, in .pdb files that are not part of the
# package: a crash dump is read with them. They leave the code as fast. The
# compiler writes them into each object file (/Z7) and the linker makes the
# .pdb: unlike /Zi, that lets a compile cache keep an object (CI's sccache)
# and lets files compile side by side without waiting for one shared .pdb.
if(MSVC)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,Release,RelWithDebInfo>:Embedded>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")
endif()

# What Windows' header leaves out, wherever it is included: its macros min and max, and what is seldom used.
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)

include(cmake/Twintailor.cmake)
if(TWINTAILOR_CLANG_TIDY)
    twintailor_find_clang_tidy()
endif()

find_package(CDT CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(Git QUIET)  # only for the commit that --version names
if(TWINTAILOR_BUILD_UI)
    # The Windows package is flat: twintailor.exe is at its top, not in bin.
    # Qt's deploy script takes the folder from here when Qt is found.
    if(WIN32)
        set(CMAKE_INSTALL_BINDIR ".")
    endif()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
    find_package(Vulkan REQUIRED COMPONENTS glslangValidator)
endif()
if(TWINTAILOR_BUILD_TESTS)
    enable_testing()
    find_package(Catch2 3 CONFIG REQUIRED)
    include(Catch)
    if(TWINTAILOR_BUILD_UI)
        find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    endif()
endif()

add_subdirectory(libs/core)
add_subdirectory(libs/sim)
add_subdirectory(libs/session)
if(TWINTAILOR_BUILD_UI)
    add_subdirectory(libs/render)
    add_subdirectory(libs/ui)
endif()
add_subdirectory(apps/twintailor)
if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
