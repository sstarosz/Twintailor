include_directories(support)
add_compile_definitions(
    TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets"
    TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/files")
find_program(TWINTAILOR_NODE node)

function(twintailor_program name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPENDS" ${ARGN})
    add_executable(twintailor_${name} ${ARG_SOURCES})
    target_link_libraries(twintailor_${name} PRIVATE ${ARG_DEPENDS})
    twintailor_warnings(twintailor_${name})
endfunction()

# Runs a command. It fails when the command does, or when PRINTS is given and is not in what it prints.
# Its label is its folder, with "-slow" after it for a SLOW one.
function(twintailor_check name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "SLOW" "PRINTS" "COMMAND;CONFIGURATIONS;PROPERTIES")
    cmake_path(GET CMAKE_CURRENT_SOURCE_DIR FILENAME folder)
    if(ARG_CONFIGURATIONS)
        list(PREPEND ARG_CONFIGURATIONS CONFIGURATIONS)
    endif()
    add_test(NAME "${folder}: ${name}" COMMAND ${ARG_COMMAND} ${ARG_CONFIGURATIONS})
    set_tests_properties("${folder}: ${name}" PROPERTIES LABELS ${folder}$<$<BOOL:${ARG_SLOW}>:-slow> TIMEOUT 300 ${ARG_PROPERTIES})
    if(ARG_PRINTS)
        set_tests_properties("${folder}: ${name}" PROPERTIES PASS_REGULAR_EXPRESSION "${ARG_PRINTS}")
    endif()
endfunction()

add_subdirectory(smoke)
add_subdirectory(integration)
add_subdirectory(release)
add_subdirectory(rating)
add_subdirectory(tools)
add_subdirectory(benchmarks)
