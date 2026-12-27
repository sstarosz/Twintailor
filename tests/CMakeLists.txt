# A test's label is its folder, and "-slow" after it for the slow ones: "ctest -L garments" runs tests/integration/garments.
set(TWINTAILOR_TESTS_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
include_directories(support)
add_compile_definitions(
    TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets"
    TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/files")

function(twintailor_label label group)
    cmake_path(RELATIVE_PATH CMAKE_CURRENT_SOURCE_DIR BASE_DIRECTORY "${TWINTAILOR_TESTS_DIR}" OUTPUT_VARIABLE folder)
    string(REPLACE "/" "-" folder_label "${folder}")
    cmake_path(GET folder FILENAME folder_name)
    set(${label} "${folder_label}" PARENT_SCOPE)
    set(${group} "${folder_name}" PARENT_SCOPE)
endfunction()

function(twintailor_program name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPENDS" ${ARGN})
    add_executable(twintailor_${name} ${ARG_SOURCES})
    target_link_libraries(twintailor_${name} PRIVATE ${ARG_DEPENDS})
    twintailor_warnings(twintailor_${name})
endfunction()

# The Catch2 tests of a folder. DISCOVERY is handed on to catch_discover_tests.
function(twintailor_tests name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPENDS;DISCOVERY" ${ARGN})
    twintailor_label(label group)
    twintailor_program(${name} SOURCES ${ARG_SOURCES} DEPENDS ${ARG_DEPENDS} Catch2::Catch2WithMain)
    twintailor_discover_slow_and_other_tests(twintailor_${name} LABEL ${label} TEST_PREFIX "${group}: " ${ARG_DISCOVERY})
endfunction()

# Runs a command. It fails when the command does, or when PRINTS is given and is not in what it prints.
function(twintailor_check name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "SLOW" "PRINTS" "COMMAND;CONFIGURATIONS;PROPERTIES")
    twintailor_label(label group)
    if(ARG_SLOW)
        string(APPEND label "-slow")
    endif()
    if(ARG_CONFIGURATIONS)
        list(PREPEND ARG_CONFIGURATIONS CONFIGURATIONS)
    endif()
    add_test(NAME "${group}: ${name}" COMMAND ${ARG_COMMAND} ${ARG_CONFIGURATIONS})
    set_tests_properties("${group}: ${name}" PROPERTIES LABELS ${label} TIMEOUT 300 ${ARG_PROPERTIES})
    if(ARG_PRINTS)
        set_tests_properties("${group}: ${name}" PROPERTIES PASS_REGULAR_EXPRESSION "${ARG_PRINTS}")
    endif()
endfunction()

find_program(TWINTAILOR_NODE node)

add_subdirectory(integration/garments)
add_subdirectory(integration/safety)
add_subdirectory(integration/solver)
if(TWINTAILOR_BUILD_UI)
    add_subdirectory(integration/window)
endif()
add_subdirectory(release)
add_subdirectory(rating)
add_subdirectory(tools)
add_subdirectory(benchmarks)
