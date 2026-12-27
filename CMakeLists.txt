cmake_minimum_required(VERSION 3.25)
project(Twintailor VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TWINTAILOR_BUILD_TESTS "Unit tests, integration tests and benchmarks" ON)
option(TWINTAILOR_BUILD_QT_APP "The window, when Qt 6 and the Vulkan SDK are found" ON)
# Off for machines without a display: the window's code and tests are built, the program is not.
option(TWINTAILOR_WINDOW "Build the program that opens a window" ON)
# Off only to try a compiler the project does not use.
option(TWINTAILOR_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
# Makes a build two to three times slower, so it has a preset and a build folder of its own.
option(TWINTAILOR_CLANG_TIDY "Check the libraries with clang-tidy, without its static analyzer" OFF)
# CHANGED reads the library files changed since TWINTAILOR_ANALYZE_SINCE, what is not committed included.
set(TWINTAILOR_CLANG_ANALYZER "" CACHE STRING "Run clang-tidy's static analyzer on the libraries: ALL, CHANGED, or empty for none")
set_property(CACHE TWINTAILOR_CLANG_ANALYZER PROPERTY STRINGS "" ALL CHANGED)
set(TWINTAILOR_ANALYZE_SINCE "origin/main" CACHE STRING "For CHANGED: the commit or branch to count changes from")

# A release has .pdb files too, kept out of the package, to read crash dumps with. /Z7 (in the object
# files) rather than /Zi lets a compile cache keep objects and files compile side by side.
if(MSVC)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,Release,RelWithDebInfo>:Embedded>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")
endif()

include(cmake/Twintailor.cmake)
if(TWINTAILOR_CLANG_TIDY AND TWINTAILOR_CLANG_ANALYZER)
    message(FATAL_ERROR "Choose one: TWINTAILOR_CLANG_TIDY (the checks) or TWINTAILOR_CLANG_ANALYZER (the static "
                        "analyzer). Each has a preset and a build folder of its own.")
endif()
if(TWINTAILOR_CLANG_TIDY OR TWINTAILOR_CLANG_ANALYZER)
    twintailor_find_clang_tidy()
endif()
if(TWINTAILOR_CLANG_ANALYZER)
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
    # The Windows package is flat: twintailor.exe is at its top. Set before Qt is first looked for, as Qt's
    # deploy script takes the program's folder from here.
    if(WIN32)
        set(CMAKE_INSTALL_BINDIR ".")
    endif()
    add_subdirectory(libs/ui)
    add_subdirectory(apps/twintailor)
endif()
if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
