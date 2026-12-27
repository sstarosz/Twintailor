set(crash_dumps)
if(WIN32)
    twintailor_program(crashing_program SOURCES CrashingProgram.cpp DEPENDS twintailor::session)
    set(crash_dumps CrashDumpTests.cpp)
endif()

# Memory.cpp replaces operator new, which runs out of memory when a test says so.
twintailor_tests(safety_tests
    SOURCES
        AutosaveTests.cpp
        CrashReportTests.cpp
        DamagedFileTests.cpp
        FailureTests.cpp
        SavingTests.cpp
        ${crash_dumps}
        ${TWINTAILOR_TESTS_DIR}/support/Memory.cpp
    DEPENDS twintailor::session
    # A crash that waits for someone, or a failure that is not caught, would hang the test.
    DISCOVERY PROPERTIES TIMEOUT 300)

if(WIN32)
    target_link_libraries(twintailor_safety_tests PRIVATE dbghelp)
    target_compile_definitions(twintailor_safety_tests PRIVATE TWINTAILOR_CRASHING_PROGRAM="$<TARGET_FILE:twintailor_crashing_program>")
    add_dependencies(twintailor_safety_tests twintailor_crashing_program)
endif()
