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
    if(TWINTAILOR_WARNINGS_AS_ERRORS)
        set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ON)
    endif()
    twintailor_clang_tidy(${target})
endfunction()

# clang-tidy, which looks for mistakes the compiler does not. The one that comes
# with Visual Studio is taken first, so that it is the compiler's own age.
function(twintailor_find_clang_tidy)
    find_program(TWINTAILOR_CLANG_TIDY_PROGRAM clang-tidy HINTS "$ENV{VCINSTALLDIR}/Tools/Llvm/x64/bin")
    if(NOT TWINTAILOR_CLANG_TIDY_PROGRAM)
        message(FATAL_ERROR "clang-tidy was not found. Install it (on Windows: add \"C++ Clang tools for Windows\" "
                            "in the Visual Studio Installer), or do not ask for it: leave TWINTAILOR_CLANG_TIDY and TWINTAILOR_CLANG_ANALYZER empty.")
    endif()
endfunction()

# Which sources clang-tidy reads (TWINTAILOR_CLANG_TIDY), or its static analyzer
# (TWINTAILOR_CLANG_ANALYZER), which reads those of the libraries only: sets
# TWINTAILOR_ANALYZED_SOURCES to ALL, or to their full paths. CHANGED asks
# git what changed since where this branch left TWINTAILOR_ANALYZE_SINCE, what
# is not committed yet and files git does not know yet included.
include(${CMAKE_CURRENT_LIST_DIR}/AnalyzedSources.cmake)
function(twintailor_choose_analyzed_sources)
    if(TWINTAILOR_CLANG_TIDY)
        set(asked TWINTAILOR_CLANG_TIDY)
        set(everywhere EVERYWHERE)
    else()
        set(asked TWINTAILOR_CLANG_ANALYZER)
    endif()
    if("${${asked}}" STREQUAL "ALL")
        set(TWINTAILOR_ANALYZED_SOURCES ALL PARENT_SCOPE)
        return()
    elseif(NOT "${${asked}}" STREQUAL "CHANGED")
        message(FATAL_ERROR "${asked} is '${${asked}}': say ALL or CHANGED.")
    endif()
    find_package(Git REQUIRED)
    execute_process(COMMAND "${GIT_EXECUTABLE}" merge-base "${TWINTAILOR_ANALYZE_SINCE}" HEAD
                    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE base
                    OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE failed ERROR_QUIET)
    if(failed)
        message(FATAL_ERROR "git cannot tell where this branch left '${TWINTAILOR_ANALYZE_SINCE}'. Fetch it "
                            "(git fetch origin main), name another commit with -DTWINTAILOR_ANALYZE_SINCE=<commit>, "
                            "or read every file with -D${asked}=ALL.")
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" diff --name-only "${base}"
                    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE committed OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND "${GIT_EXECUTABLE}" ls-files --others --exclude-standard
                    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE new OUTPUT_STRIP_TRAILING_WHITESPACE)
    string(REPLACE "\n" ";" changed "${committed}\n${new}")
    twintailor_analyzed_sources(chosen ${everywhere} ROOT "${PROJECT_SOURCE_DIR}" CHANGED ${changed})
    if(chosen STREQUAL "ALL")
        message(STATUS "clang-tidy reads every file: the checks changed")
        set(TWINTAILOR_ANALYZED_SOURCES ALL PARENT_SCOPE)
        return()
    endif()
    list(LENGTH chosen count)
    message(STATUS "clang-tidy reads ${count} file(s) changed since ${TWINTAILOR_ANALYZE_SINCE}")
    set(full "")
    foreach(path IN LISTS chosen)
        message(STATUS "  ${path}")
        list(APPEND full "${PROJECT_SOURCE_DIR}/${path}")
    endforeach()
    set(TWINTAILOR_ANALYZED_SOURCES "${full}" PARENT_SCOPE)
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
# analyzer is run apart from the other checks, in a build of its own. The sources
# TWINTAILOR_ANALYZED_SOURCES names are read, the others only compiled; a target
# with none of them is built only where another needs it.
function(twintailor_clang_tidy target)
    if(NOT TWINTAILOR_CLANG_TIDY AND NOT TWINTAILOR_CLANG_ANALYZER)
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
    if(TWINTAILOR_WARNINGS_AS_ERRORS)
        list(APPEND command "--warnings-as-errors=*")
    endif()
    if(TWINTAILOR_CLANG_ANALYZER)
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
    if(NOT TWINTAILOR_ANALYZED_SOURCES STREQUAL "ALL")
        set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL ON)
        get_target_property(sources ${target} SOURCES)
        foreach(source IN LISTS sources)
            cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE OUTPUT_VARIABLE full)
            if(full IN_LIST TWINTAILOR_ANALYZED_SOURCES)
                set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL OFF)
            else()
                set_source_files_properties(${source} PROPERTIES SKIP_LINTING ON)
            endif()
        endforeach()
    endif()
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
