cmake_minimum_required(VERSION 3.25)
project(Twintailor VERSION 0.2.0 LANGUAGES CXX)

# Dependencies come from vcpkg (see vcpkg.json and CMakePresets.json). What
# each folder holds and may use: docs/architecture.md.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TWINTAILOR_BUILD_TESTS "Unit tests, integration tests and benchmarks" ON)
option(TWINTAILOR_BUILD_QT_APP "The window, when Qt 6 and the Vulkan SDK are found" ON)
# Off: build the window's code and its tests, but not the program that opens
# a window. For machines without a display, such as a build server.
option(TWINTAILOR_WINDOW "Build the program that opens a window" ON)
# Warnings are defects: a warning stops the build. Off only to try something
# out with a compiler that warns about things the project's compilers do not.
option(TWINTAILOR_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
# The code is checked by clang-tidy as it is built, and its findings count as
# warnings: ALL of it, or CHANGED, what a change touched since
# TWINTAILOR_ANALYZE_SINCE (the files of a pull request; also what is not
# committed yet). Empty: not run, as it makes a build two to three times slower.
# The preset x64-win-msvc2026-tidy asks for CHANGED, in a build folder of its
# own (decision 0049). Its static analyzer is left out of these checks: it is
# most of the time, and is run by itself (decision 0051).
set(TWINTAILOR_CLANG_TIDY "" CACHE STRING "Check the code with clang-tidy, without its static analyzer: ALL, CHANGED, or empty for none")
set_property(CACHE TWINTAILOR_CLANG_TIDY PROPERTY STRINGS "" ALL CHANGED)
# clang-tidy's static analyzer alone, on the libraries: ALL of their sources, or
# CHANGED. The preset x64-win-msvc2026-analyze asks for CHANGED.
set(TWINTAILOR_CLANG_ANALYZER "" CACHE STRING "Run clang-tidy's static analyzer on the libraries: ALL, CHANGED, or empty for none")
set_property(CACHE TWINTAILOR_CLANG_ANALYZER PROPERTY STRINGS "" ALL CHANGED)
set(TWINTAILOR_ANALYZE_SINCE "origin/main" CACHE STRING "For CHANGED: the commit or branch to count changes from")

# Debug symbols for a release too, in .pdb files that are not part of the
# package: a crash dump is read with them. They leave the code as fast. The
# compiler writes them into each object file (/Z7) and the linker makes the
# .pdb: unlike /Zi, that lets a compile cache keep an object (CI's sccache,
# decision 0050) and lets files compile side by side without waiting for one
# shared .pdb.
if(MSVC)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,Release,RelWithDebInfo>:Embedded>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")
endif()

# What Windows' header leaves out, wherever it is included: its macros min and max, and what is seldom used.
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)

# Each product and each sum is rounded by itself, as MSVC does it. GCC and Clang may round both at once for processors
# that can, as Ubuntu's GCC does on GitHub, and meshes and drapes then differ from Windows' by more than they need to.
if(NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

include(cmake/Twintailor.cmake)
if(TWINTAILOR_CLANG_TIDY AND TWINTAILOR_CLANG_ANALYZER)
    message(FATAL_ERROR "Choose one: TWINTAILOR_CLANG_TIDY (the checks) or TWINTAILOR_CLANG_ANALYZER (the static "
                        "analyzer). Each has a preset and a build folder of its own.")
endif()
if(TWINTAILOR_CLANG_TIDY OR TWINTAILOR_CLANG_ANALYZER)
    twintailor_find_clang_tidy()
    twintailor_choose_analyzed_sources()
endif()

if(TWINTAILOR_BUILD_TESTS)
    enable_testing()
    find_package(Catch2 3 CONFIG REQUIRED)
    include(Catch)
endif()

add_subdirectory(libs/core)
add_subdirectory(libs/sim)
add_subdirectory(libs/session)
add_subdirectory(libs/render)
if(TWINTAILOR_BUILD_QT_APP)
    # The Windows package is flat: whoever unpacks the zip finds twintailor.exe
    # at its top, not in bin. Set before Qt is first looked for: its deploy
    # script takes the program's folder from here.
    if(WIN32)
        set(CMAKE_INSTALL_BINDIR ".")
    endif()
    add_subdirectory(libs/ui)
    add_subdirectory(apps/twintailor)
endif()
if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
