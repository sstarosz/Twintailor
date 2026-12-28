# The Catch2 tests of a group: "ctest -L garments" runs that one, "ctest -L integration" all of them.
# DISCOVERY is handed on to catch_discover_tests.
function(twintailor_tests group)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPENDS;DISCOVERY" ${ARGN})
    twintailor_program(${group}_tests SOURCES ${ARG_SOURCES} DEPENDS ${ARG_DEPENDS} Catch2::Catch2WithMain)
    twintailor_discover_slow_and_other_tests(twintailor_${group}_tests
        LABEL integration-${group} TEST_PREFIX "${group}: " ${ARG_DISCOVERY})
endfunction()

# Spread.cpp is compiled in once more, its function under another name, so that a test can put its own in that one's place.
twintailor_tests(solver SOURCES SolverTests.cpp ${PROJECT_SOURCE_DIR}/libs/sim/src/Spread.cpp DEPENDS twintailor::sim)
target_include_directories(twintailor_solver_tests PRIVATE ${PROJECT_SOURCE_DIR}/libs/sim/src)
set_source_files_properties(${PROJECT_SOURCE_DIR}/libs/sim/src/Spread.cpp
    PROPERTIES COMPILE_DEFINITIONS spreadOverWorkers=spreadOverTheLibrarysWorkers)

twintailor_tests(garments SOURCES GarmentTests.cpp DEPENDS twintailor::session)
target_include_directories(twintailor_garments_tests PRIVATE ${PROJECT_SOURCE_DIR}/libs/sim/src)
target_compile_definitions(twintailor_garments_tests PRIVATE TWINTAILOR_SCENES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scenes")

# Memory.cpp replaces operator new, which runs out of memory when a test says so.
# A crash that waits for someone, or a failure that is not caught, would hang the test.
twintailor_tests(safety
    SOURCES SafetyTests.cpp ../support/Memory.cpp
    DEPENDS twintailor::session
    DISCOVERY PROPERTIES TIMEOUT 300)
if(WIN32)
    twintailor_program(crashing_program SOURCES CrashingProgram.cpp DEPENDS twintailor::session)
    target_sources(twintailor_safety_tests PRIVATE CrashDumpTests.cpp)
    target_link_libraries(twintailor_safety_tests PRIVATE dbghelp)
    target_compile_definitions(twintailor_safety_tests PRIVATE TWINTAILOR_CRASHING_PROGRAM="$<TARGET_FILE:twintailor_crashing_program>")
    add_dependencies(twintailor_safety_tests twintailor_crashing_program)
endif()

if(TWINTAILOR_BUILD_UI)
    twintailor_tests(window
        SOURCES WindowTests.cpp ../support/Memory.cpp
        DEPENDS twintailor::ui Qt6::Test
        DISCOVERY
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            DISCOVERY_MODE PRE_TEST
            DL_PATHS "$<TARGET_FILE_DIR:Qt6::Core>"
            PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    target_compile_definitions(twintailor_window_tests PRIVATE TWINTAILOR_PROJECT_VERSION="${PROJECT_VERSION}")
    twintailor_avatars_beside(twintailor_window_tests)
endif()
