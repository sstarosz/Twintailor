# Helpers shared by every target of the project.

# Warnings are defects: the same strict set on every compiler, and clang-tidy's
# checks where they are asked for. Every target of the project calls this.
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

# clang-tidy, which looks for mistakes the compiler does not. The one that comes
# with Visual Studio is taken first, so that it is the compiler's own age.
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

# Checks of .clang-tidy that the tests, benchmarks and probes are not asked:
# an empty optional or an exception that gets out fails the test, as it should;
# tables are printed with printf; small numbers are multiplied; a count goes up
# by a fraction; chance is the same in every run on purpose; a probe's numbers
# are typed by one who can see what it made of them; the names of a helper's
# arguments are free; pi and roots are written out where they are what is
# tested; JSON is written with its quotes escaped; and a test need not be the
# fastest.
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

# Checks a target's sources with clang-tidy as they are compiled. The checks are
# in .clang-tidy, whose HeaderFilterRegex names the folders whose headers are
# checked: a new library or folder of tests is named there. The static
# analyzer is run apart from the other checks, in a build of its own.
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
        # Added to the checks of .clang-tidy, after them.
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

# A library of the project: sources in src/, public headers in
# include/twintailor/<name>/, private headers in src/.
#
#   twintailor_library(core SOURCES src/Document.cpp ... DEPENDS ...)
#
# makes the target twintailor_<name> and its alias twintailor::<name>.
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

# The unit tests of a library: one test file per header, all in one
# program, each test case its own CTest test, labelled "unit". HAS_SLOW: some are tagged "[slow]"
# and labelled "unit-slow" (see twintailor_discover_slow_and_other_tests).
#
#   twintailor_unit_tests(core SOURCES ExprTests.cpp ...)
function(twintailor_unit_tests name)
    cmake_parse_arguments(ARG "HAS_SLOW" "" "SOURCES;DEPENDS" ${ARGN})
    add_executable(twintailor_${name}_tests ${ARG_SOURCES})
    target_link_libraries(twintailor_${name}_tests PRIVATE twintailor::${name} ${ARG_DEPENDS} Catch2::Catch2WithMain)
    # The tests may use a library's private headers: they test its insides too.
    target_include_directories(twintailor_${name}_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src ${PROJECT_SOURCE_DIR}/tests/support)
    twintailor_warnings(twintailor_${name}_tests)
    if(ARG_HAS_SLOW)
        twintailor_discover_slow_and_other_tests(twintailor_${name}_tests LABEL unit TEST_PREFIX "${name}: ")
    else()
        catch_discover_tests(twintailor_${name}_tests TEST_PREFIX "${name}: " PROPERTIES LABELS unit)
    endif()
endfunction()

# Each test case of a program is a CTest test with this label; those tagged
# "[slow]" get "<label>-slow", so that a run can leave them out. A label is
# asked for as a pattern: "unit" also finds "unit-slow". The program needs
# tests of both kinds: for a kind it has none of, Catch2 adds a test that fails.
#
#   twintailor_discover_slow_and_other_tests(twintailor_avatar_tests LABEL integration TEST_PREFIX "avatar: ")
function(twintailor_discover_slow_and_other_tests target)
    cmake_parse_arguments(ARG "" "LABEL" "PROPERTIES" ${ARGN})
    catch_discover_tests(${target} ${ARG_UNPARSED_ARGUMENTS} TEST_SPEC "~[slow]" PROPERTIES LABELS ${ARG_LABEL} ${ARG_PROPERTIES})
    catch_discover_tests(${target} ${ARG_UNPARSED_ARGUMENTS} TEST_SPEC "[slow]" PROPERTIES LABELS ${ARG_LABEL}-slow ${ARG_PROPERTIES})
endfunction()

# The samples are draped on the avatars in assets/; the window looks for them
# in an assets/ folder beside the program, so that a build folder or an
# installed package works wherever it is. Only the OBJ files are needed.
function(twintailor_avatars_beside target)
    file(GLOB avatars CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/assets/*.obj")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${avatars} "$<TARGET_FILE_DIR:${target}>/assets"
        COMMENT "Putting the avatars beside ${target}")
endfunction()
