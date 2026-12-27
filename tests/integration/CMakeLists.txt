add_executable(twintailor_avatar_tests AvatarTests.cpp)
target_link_libraries(twintailor_avatar_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_avatar_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests)
target_compile_definitions(twintailor_avatar_tests PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_avatar_tests)
twintailor_discover_slow_and_other_tests(twintailor_avatar_tests LABEL integration TEST_PREFIX "avatar: ")

add_executable(twintailor_drape_through_operations_tests DrapeThroughOperationsTests.cpp)
target_link_libraries(twintailor_drape_through_operations_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_drape_through_operations_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests ${PROJECT_SOURCE_DIR}/libs/sim/src)
twintailor_warnings(twintailor_drape_through_operations_tests)
twintailor_discover_slow_and_other_tests(twintailor_drape_through_operations_tests LABEL integration TEST_PREFIX "drape through operations: ")

add_executable(twintailor_autosave_tests AutosaveTests.cpp)
target_link_libraries(twintailor_autosave_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_autosave_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_autosave_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/autosave")
twintailor_warnings(twintailor_autosave_tests)
catch_discover_tests(twintailor_autosave_tests TEST_PREFIX "autosave: " PROPERTIES LABELS integration)

add_executable(twintailor_crash_report_tests CrashReportTests.cpp)
target_link_libraries(twintailor_crash_report_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_crash_report_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_crash_report_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/crash-report")
twintailor_warnings(twintailor_crash_report_tests)
catch_discover_tests(twintailor_crash_report_tests TEST_PREFIX "crash reports: " PROPERTIES LABELS integration)

if(WIN32)
    add_executable(twintailor_crashing_program CrashingProgram.cpp)
    target_link_libraries(twintailor_crashing_program PRIVATE twintailor::session)
    twintailor_warnings(twintailor_crashing_program)
    add_executable(twintailor_crash_dump_tests CrashDumpTests.cpp)
    target_link_libraries(twintailor_crash_dump_tests PRIVATE twintailor::session Catch2::Catch2WithMain dbghelp)
    target_include_directories(twintailor_crash_dump_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
    target_compile_definitions(twintailor_crash_dump_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/crash-dump"
        TWINTAILOR_CRASHING_PROGRAM="$<TARGET_FILE:twintailor_crashing_program>")
    add_dependencies(twintailor_crash_dump_tests twintailor_crashing_program)
    twintailor_warnings(twintailor_crash_dump_tests)
    # A crash that waits for someone would hang the test: each has a time of its own.
    catch_discover_tests(twintailor_crash_dump_tests TEST_PREFIX "crash dumps: " PROPERTIES LABELS integration TIMEOUT 120)
endif()

add_executable(twintailor_saving_tests SavingTests.cpp)
target_link_libraries(twintailor_saving_tests PRIVATE twintailor::core Catch2::Catch2WithMain)
target_include_directories(twintailor_saving_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_saving_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/saving")
twintailor_warnings(twintailor_saving_tests)
catch_discover_tests(twintailor_saving_tests TEST_PREFIX "saving: " PROPERTIES LABELS integration)

add_executable(twintailor_damaged_file_tests DamagedFileTests.cpp)
target_link_libraries(twintailor_damaged_file_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_damaged_file_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
twintailor_warnings(twintailor_damaged_file_tests)
catch_discover_tests(twintailor_damaged_file_tests TEST_PREFIX "damaged files: " PROPERTIES LABELS integration-slow)

add_executable(twintailor_scene_tests SceneTests.cpp)
target_link_libraries(twintailor_scene_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_scene_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_scene_tests PRIVATE TWINTAILOR_SCENES_DIR="${PROJECT_SOURCE_DIR}/tests/scenes")
twintailor_warnings(twintailor_scene_tests)
catch_discover_tests(twintailor_scene_tests TEST_PREFIX "scenes: " PROPERTIES LABELS integration)

# A program of its own: Memory.cpp replaces operator new, which runs out of memory when a test says so.
add_executable(twintailor_failure_tests FailureTests.cpp ${PROJECT_SOURCE_DIR}/tests/support/Memory.cpp)
target_link_libraries(twintailor_failure_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_failure_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_failure_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/failure")
twintailor_warnings(twintailor_failure_tests)
# A failure that is not caught ends or hangs the program: each test has a time of its own.
twintailor_discover_slow_and_other_tests(twintailor_failure_tests LABEL integration TEST_PREFIX "failures: " PROPERTIES TIMEOUT 120)

if(TWINTAILOR_BUILD_UI)
    add_executable(twintailor_qt_window_tests QtWindowTests.cpp ${PROJECT_SOURCE_DIR}/tests/support/Memory.cpp)
    target_link_libraries(twintailor_qt_window_tests PRIVATE twintailor::ui Qt6::Test Catch2::Catch2WithMain)
    target_include_directories(twintailor_qt_window_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
    twintailor_warnings(twintailor_qt_window_tests)
    twintailor_avatars_beside(twintailor_qt_window_tests)
    target_compile_definitions(twintailor_qt_window_tests PRIVATE TWINTAILOR_PROJECT_VERSION="${PROJECT_VERSION}")
    twintailor_discover_slow_and_other_tests(twintailor_qt_window_tests
        LABEL integration
        TEST_PREFIX "qt: "
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        DISCOVERY_MODE PRE_TEST
        DL_PATHS "$<TARGET_FILE_DIR:Qt6::Core>"
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_test(NAME "release: the workflows name exact tools"
    COMMAND ${CMAKE_COMMAND} -DFOLDER=${PROJECT_SOURCE_DIR}/.github/workflows -P ${PROJECT_SOURCE_DIR}/cmake/CheckWorkflows.cmake)
set_tests_properties("release: the workflows name exact tools" PROPERTIES LABELS integration)

set(version_pattern "${PROJECT_VERSION}")
string(REPLACE "." "\\." version_pattern "${version_pattern}")
foreach(tag "v${PROJECT_VERSION}" "v${PROJECT_VERSION}-rc1")
    add_test(NAME "release: ${tag} has this version's notes"
        COMMAND ${CMAKE_COMMAND} -DTAG=${tag} -DNOTES=${CMAKE_CURRENT_BINARY_DIR}/notes-${tag}.md
                -P ${PROJECT_SOURCE_DIR}/cmake/ReleaseNotes.cmake)
    set_tests_properties("release: ${tag} has this version's notes" PROPERTIES LABELS integration)
endforeach()
foreach(tag "v99.0.0" "${PROJECT_VERSION}" "v${PROJECT_VERSION}-beta")
    add_test(NAME "release: the tag ${tag} is refused"
        COMMAND ${CMAKE_COMMAND} -DTAG=${tag} -DNOTES=${CMAKE_CURRENT_BINARY_DIR}/notes-refused.md
                -P ${PROJECT_SOURCE_DIR}/cmake/ReleaseNotes.cmake)
    set_tests_properties("release: the tag ${tag} is refused" PROPERTIES LABELS integration WILL_FAIL TRUE)
endforeach()

set(version_line "Twintailor ${version_pattern}(\\+[0-9]+)? \\(([0-9a-f]+|unknown)\\), built [0-9][0-9]-[0-9][0-9]-20[0-9][0-9] [0-9][0-9]:[0-9][0-9]")
add_test(NAME "release: twintailor-cli --version prints the version and ends" COMMAND twintailor-cli --version)
set_tests_properties("release: twintailor-cli --version prints the version and ends" PROPERTIES
    LABELS integration TIMEOUT 60
    PASS_REGULAR_EXPRESSION "${version_line}")
if(TWINTAILOR_BUILD_UI)
    add_test(NAME "release: twintailor --version prints the version and ends" COMMAND twintailor --version)
    set_tests_properties("release: twintailor --version prints the version and ends" PROPERTIES
        LABELS integration TIMEOUT 60
        PASS_REGULAR_EXPRESSION "${version_line}")
    # A Debug build is not handed out: its libraries are not in the package.
    if(WIN32)
        add_test(NAME "release: the installed folder is complete, and its program starts"
            COMMAND ${CMAKE_COMMAND} -DBUILD=${CMAKE_BINARY_DIR} -DCONFIG=$<CONFIG>
                    -DFOLDER=${CMAKE_CURRENT_BINARY_DIR}/package-$<CONFIG> -DVERSION=${PROJECT_VERSION}
                    -P ${PROJECT_SOURCE_DIR}/cmake/CheckPackage.cmake
            CONFIGURATIONS Release RelWithDebInfo)
        set_tests_properties("release: the installed folder is complete, and its program starts" PROPERTIES LABELS integration)
    endif()
    if(MSVC)
        add_test(NAME "release: the program has its debug symbols"
            COMMAND ${CMAKE_COMMAND} -E sha256sum $<TARGET_PDB_FILE:twintailor>
            CONFIGURATIONS Release RelWithDebInfo)
        set_tests_properties("release: the program has its debug symbols" PROPERTIES LABELS integration)
    endif()
endif()
