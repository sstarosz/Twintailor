cmake_minimum_required(VERSION 3.25)
project(Twintailor VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TWINTAILOR_BUILD_TESTS "The tests, the rating, the benchmarks and the tools for the cloth" ON)
option(TWINTAILOR_BUILD_UI "The 3D view, the window and the program; needs Qt 6 and the Vulkan SDK" ON)
# Each makes a build several times slower, the analyzer most of all: so it is run by itself.
set(TWINTAILOR_CLANG_TIDY OFF CACHE STRING "What clang-tidy asks of the code: OFF, checks or analyzer")
set_property(CACHE TWINTAILOR_CLANG_TIDY PROPERTY STRINGS OFF checks analyzer)

# /Z7 and not /Zi: a compile cache can keep the object, and files compile side by side without waiting for one .pdb.
if(MSVC)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,Release,RelWithDebInfo>:Embedded>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")
endif()

add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)

include(cmake/Twintailor.cmake)
if(TWINTAILOR_CLANG_TIDY)
    twintailor_find_clang_tidy()
endif()

find_package(CDT CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(Git QUIET)  # only for the commit that --version names
if(TWINTAILOR_BUILD_UI)
    # The package is flat: Qt's deploy script takes this folder when Qt is found.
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
