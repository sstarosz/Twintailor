function(twintailor_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            # False alarms of GCC 12 inside its own standard library in optimised builds.
            target_compile_options(${target} PRIVATE -Wno-maybe-uninitialized -Wno-restrict)
        endif()
    endif()
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ON)
    twintailor_clang_tidy(${target})
endfunction()

# The one that comes with Visual Studio is taken first: it is the compiler's own age.
function(twintailor_find_clang_tidy)
    if(NOT TWINTAILOR_CLANG_TIDY MATCHES "^(checks|analyzer)$")
        message(FATAL_ERROR "TWINTAILOR_CLANG_TIDY is OFF, checks or analyzer, not ${TWINTAILOR_CLANG_TIDY}.")
    endif()
    find_program(TWINTAILOR_CLANG_TIDY_PROGRAM clang-tidy HINTS "$ENV{VCINSTALLDIR}/Tools/Llvm/x64/bin")
    if(NOT TWINTAILOR_CLANG_TIDY_PROGRAM)
        message(FATAL_ERROR "clang-tidy was not found. Install it (on Windows: add \"C++ Clang tools for Windows\" "
                            "in the Visual Studio Installer), or do not ask for it: leave TWINTAILOR_CLANG_TIDY off.")
    endif()
endfunction()

# What is right in a test, benchmark or probe: an exception that gets out fails it, as it should, chance is the same in
# every run on purpose, and pi is written out where it is what is tested.
set(TWINTAILOR_NOT_FOR_TESTS
    ,-bugprone-exception-escape
    ,-bugprone-float-loop-counter
    ,-bugprone-implicit-widening-of-multiplication-result
    ,-bugprone-random-generator-seed
    ,-bugprone-throwing-static-initialization
    ,-bugprone-unchecked-optional-access
    ,-bugprone-unchecked-string-to-number-conversion
    ,-cppcoreguidelines-pro-type-vararg
    ,-modernize-raw-string-literal
    ,-modernize-use-std-numbers
    ,-modernize-use-std-print
    ,-performance-*
    ,-readability-suspicious-call-argument)

# A new library or folder of tests is named in the HeaderFilterRegex of .clang-tidy, or its headers are not read.
function(twintailor_clang_tidy target)
    if(NOT TWINTAILOR_CLANG_TIDY)
        return()
    endif()
    set(command "${TWINTAILOR_CLANG_TIDY_PROGRAM}")
    if(MSVC)
        # CMake's command line leaves clang-tidy thinking exceptions are off.
        # And a newer MSVC is given -std:c++23, which clang-tidy does not know:
        # it would read the code as an old C++. The standard is said again, in
        # words it knows, and its complaint about the others is turned off.
        list(APPEND command "--extra-arg=/EHsc" "--extra-arg=/std:c++latest" "--extra-arg=-Wno-unused-command-line-argument")
    endif()
    list(APPEND command "--warnings-as-errors=*")
    if(TWINTAILOR_CLANG_TIDY STREQUAL "analyzer")
        list(APPEND command "--checks=-*,clang-analyzer-*")
    else()
        set(left_out "-clang-analyzer-*")
        cmake_path(RELATIVE_PATH CMAKE_CURRENT_SOURCE_DIR BASE_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE folder)
        if(folder MATCHES "(^|/)tests(/|$)")
            string(JOIN "" not_asked ${TWINTAILOR_NOT_FOR_TESTS})
            string(APPEND left_out "${not_asked}")
        endif()
        list(APPEND command "--checks=${left_out}")
    endif()
    set_target_properties(${target} PROPERTIES CXX_CLANG_TIDY "${command}")
endfunction()

function(twintailor_library name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPENDS;PRIVATE_DEPENDS" ${ARGN})
    add_library(twintailor_${name} STATIC ${ARG_SOURCES})
    add_library(twintailor::${name} ALIAS twintailor_${name})
    target_include_directories(twintailor_${name}
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_features(twintailor_${name} PUBLIC cxx_std_23)
    target_link_libraries(twintailor_${name} PUBLIC ${ARG_DEPENDS} PRIVATE ${ARG_PRIVATE_DEPENDS})
    twintailor_warnings(twintailor_${name})
endfunction()

function(twintailor_unit_tests name)
    cmake_parse_arguments(ARG "HAS_SLOW" "" "SOURCES;DEPENDS" ${ARGN})
    add_executable(twintailor_${name}_tests ${ARG_SOURCES})
    target_link_libraries(twintailor_${name}_tests PRIVATE twintailor::${name} ${ARG_DEPENDS} Catch2::Catch2WithMain)
    target_include_directories(twintailor_${name}_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src ${PROJECT_SOURCE_DIR}/tests/support)
    twintailor_warnings(twintailor_${name}_tests)
    if(ARG_HAS_SLOW)
        twintailor_discover_slow_and_other_tests(twintailor_${name}_tests LABEL unit TEST_PREFIX "${name}: ")
    else()
        catch_discover_tests(twintailor_${name}_tests TEST_PREFIX "${name}: " PROPERTIES LABELS unit)
    endif()
endfunction()

# A label is asked for as a pattern: "unit" also finds "unit-slow". The program needs tests of both kinds: for a kind it
# has none of, Catch2 adds a test that fails.
function(twintailor_discover_slow_and_other_tests target)
    cmake_parse_arguments(ARG "" "LABEL" "PROPERTIES" ${ARGN})
    catch_discover_tests(${target} ${ARG_UNPARSED_ARGUMENTS} TEST_SPEC "~[slow]" PROPERTIES LABELS ${ARG_LABEL} ${ARG_PROPERTIES})
    catch_discover_tests(${target} ${ARG_UNPARSED_ARGUMENTS} TEST_SPEC "[slow]" PROPERTIES LABELS ${ARG_LABEL}-slow ${ARG_PROPERTIES})
endfunction()

function(twintailor_avatars_beside target)
    file(GLOB avatars CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/assets/*.obj")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${avatars} "$<TARGET_FILE_DIR:${target}>/assets"
        COMMENT "Putting the avatars beside ${target}")
endfunction()
