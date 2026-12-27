# Tests on the project's avatar (assets/avatarV1.obj): read from its file
# and dressed. Labelled "integration"; the unit tests read no files.
add_executable(twintailor_avatar_tests AvatarTests.cpp)
target_link_libraries(twintailor_avatar_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
# Avatar.h and Expect.h, and the solver tests' helpers (run, worstStretch).
target_include_directories(twintailor_avatar_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests)
target_compile_definitions(twintailor_avatar_tests PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_avatar_tests)
twintailor_discover_slow_and_other_tests(twintailor_avatar_tests LABEL integration TEST_PREFIX "avatar: ")

# Every operation on the pattern of a garment that hangs. Labelled "integration".
add_executable(twintailor_drape_through_operations_tests DrapeThroughOperationsTests.cpp)
target_link_libraries(twintailor_drape_through_operations_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
# The solver's own Locator.h finds the same spot of a panel in another mesh.
target_include_directories(twintailor_drape_through_operations_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests ${PROJECT_SOURCE_DIR}/libs/sim/src)
twintailor_warnings(twintailor_drape_through_operations_tests)
twintailor_discover_slow_and_other_tests(twintailor_drape_through_operations_tests LABEL integration TEST_PREFIX "drape through operations: ")

# The recovery copy, which is written to disk. Labelled "integration".
add_executable(twintailor_autosave_tests AutosaveTests.cpp)
target_link_libraries(twintailor_autosave_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_autosave_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_autosave_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/autosave")
twintailor_warnings(twintailor_autosave_tests)
catch_discover_tests(twintailor_autosave_tests TEST_PREFIX "autosave: " PROPERTIES LABELS integration)

# The log of actions and the crash report: files too.
add_executable(twintailor_crash_report_tests CrashReportTests.cpp)
target_link_libraries(twintailor_crash_report_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_crash_report_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_crash_report_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/crash-report")
twintailor_warnings(twintailor_crash_report_tests)
catch_discover_tests(twintailor_crash_report_tests TEST_PREFIX "crash reports: " PROPERTIES LABELS integration)

# The crash dump: a program of its own crashes on purpose, and what it leaves is
# read with the symbols made beside it.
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

# Saving over a file that another program holds. Labelled "integration".
add_executable(twintailor_saving_tests SavingTests.cpp)
target_link_libraries(twintailor_saving_tests PRIVATE twintailor::core Catch2::Catch2WithMain)
target_include_directories(twintailor_saving_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_saving_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/saving")
twintailor_warnings(twintailor_saving_tests)
catch_discover_tests(twintailor_saving_tests TEST_PREFIX "saving: " PROPERTIES LABELS integration)

# Damaged files, from reading them to meshing what opens. Labelled "integration".
add_executable(twintailor_damaged_file_tests DamagedFileTests.cpp)
target_link_libraries(twintailor_damaged_file_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_damaged_file_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
twintailor_warnings(twintailor_damaged_file_tests)
catch_discover_tests(twintailor_damaged_file_tests TEST_PREFIX "damaged files: " PROPERTIES LABELS integration-slow)

# The scenes in tests/scenes, opened and played. Labelled "integration".
add_executable(twintailor_scene_tests SceneTests.cpp)
target_link_libraries(twintailor_scene_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_scene_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_scene_tests PRIVATE TWINTAILOR_SCENES_DIR="${PROJECT_SOURCE_DIR}/tests/scenes")
twintailor_warnings(twintailor_scene_tests)
catch_discover_tests(twintailor_scene_tests TEST_PREFIX "scenes: " PROPERTIES LABELS integration)

# Work on other threads that fails. Its own program: it brings its own
# operator new, which runs out of memory when a test says so. Labelled "integration".
add_executable(twintailor_failure_tests FailureTests.cpp ${PROJECT_SOURCE_DIR}/tests/support/Memory.cpp)
target_link_libraries(twintailor_failure_tests PRIVATE twintailor::session Catch2::Catch2WithMain)
target_include_directories(twintailor_failure_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_failure_tests PRIVATE TWINTAILOR_TEST_FOLDER="${CMAKE_CURRENT_BINARY_DIR}/failure")
twintailor_warnings(twintailor_failure_tests)
# A failure that is not caught ends or hangs the program: each test has a time of its own.
twintailor_discover_slow_and_other_tests(twintailor_failure_tests LABEL integration TEST_PREFIX "failures: " PROPERTIES TIMEOUT 120)

# Tests that run the whole window: driven through its widgets by mouse and
# keys, without a screen. Labelled "integration".
#
# Built when the window is. Its tests are listed when ctest runs (not when
# built), with Qt's libraries on the path; the avatars are put beside them,
# as beside the program.
if(TARGET twintailor_ui)
    # Targets are seen only where Qt was found. Qt Test sends keys as the system does;
    # it is for the tests only and is not shipped.
    find_package(Qt6 6.2 REQUIRED COMPONENTS Core Test)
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

# What a release is made of. The tag and the notes are checked everywhere; the
# installed folder and the program in it where the window is built.
add_test(NAME "release: the workflows name exact tools"
    COMMAND ${CMAKE_COMMAND} -DFOLDER=${PROJECT_SOURCE_DIR}/.github/workflows -P ${PROJECT_SOURCE_DIR}/cmake/CheckWorkflows.cmake)
set_tests_properties("release: the workflows name exact tools" PROPERTIES LABELS integration)
# Which files clang-tidy and its static analyzer read for a change (decision 0051):
# "|" stands between files, as a ";" would split the command.
function(analyzer_reads name changed expect)
    add_test(NAME "analyzer: ${name}"
        COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} "-DCHANGED=${changed}" "-DEXPECT=${expect}" ${ARGN}
                -P ${PROJECT_SOURCE_DIR}/cmake/AnalyzedSources.cmake)
    set_tests_properties("analyzer: ${name}" PROPERTIES LABELS integration)
endfunction()
analyzer_reads("a changed source is read" "libs/core/src/Document.cpp" "libs/core/src/Document.cpp")
analyzer_reads("a changed header is read through the source of its name" "libs/core/include/twintailor/core/Fields.h" "libs/core/src/Fields.cpp")
analyzer_reads("a header with no source of its name is read through one that includes it" "libs/core/include/twintailor/core/Find.h" "libs/core/src/Document.cpp")
analyzer_reads("a header that is only included by other headers is read through a source that includes them" "libs/core/include/twintailor/core/SceneState.h" "libs/core/src/File.cpp")
analyzer_reads("the same file named twice is read once" "libs/core/src/Document.cpp|libs/core/include/twintailor/core/Document.h|libs/core/src/Document.cpp" "libs/core/src/Document.cpp")
analyzer_reads("documents, tests and CMake are no reason to read a library" "docs/building.md|libs/core/tests/ExprTests.cpp|tests/integration/QtWindowTests.cpp|CMakeLists.txt" "")
analyzer_reads("a file that was deleted is not read" "libs/core/src/ThereWasNoSuchFile.cpp" "")
analyzer_reads("a change of the checks has every file read" "docs/building.md|.clang-tidy|libs/core/src/Document.cpp" "ALL")
analyzer_reads("the checks read a changed test, probe and program too" "apps/twintailor/main.cpp|libs/core/tests/ExprTests.cpp|tests/probes/QuickCheck.cpp|docs/building.md" "apps/twintailor/main.cpp|libs/core/tests/ExprTests.cpp|tests/probes/QuickCheck.cpp" -DEVERYWHERE=ON)
analyzer_reads("a tests' header is read through a source beside it, or one that includes it" "tests/probes/Sheet.h|libs/sim/tests/Helpers.h|tests/support/Expect.h" "libs/sim/tests/ClothTests.cpp|tests/integration/AutosaveTests.cpp|tests/probes/Sheet.cpp" -DEVERYWHERE=ON)
analyzer_reads("a library's header is read through a source of the library" "libs/core/include/twintailor/core/Find.h" "libs/core/src/Document.cpp" -DEVERYWHERE=ON)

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
if(TARGET twintailor)
    add_test(NAME "release: twintailor --version prints the version and ends" COMMAND twintailor --version)
    set_tests_properties("release: twintailor --version prints the version and ends" PROPERTIES
        LABELS integration TIMEOUT 60
        PASS_REGULAR_EXPRESSION "${version_line}")
    # A Debug build is not handed out: its libraries are not in the package.
    # Only Windows has a package to hand out.
    if(WIN32)
        add_test(NAME "release: the installed folder is complete, and its program starts"
            COMMAND ${CMAKE_COMMAND} -DBUILD=${CMAKE_BINARY_DIR} -DCONFIG=$<CONFIG>
                    -DFOLDER=${CMAKE_CURRENT_BINARY_DIR}/package-$<CONFIG> -DVERSION=${PROJECT_VERSION}
                    -P ${PROJECT_SOURCE_DIR}/cmake/CheckPackage.cmake
            CONFIGURATIONS Release RelWithDebInfo)
        set_tests_properties("release: the installed folder is complete, and its program starts" PROPERTIES LABELS integration)
    endif()
    if(MSVC)
        # Kept beside a release, apart from the package, so that its crash dumps can be read.
        add_test(NAME "release: the program has its debug symbols"
            COMMAND ${CMAKE_COMMAND} -E sha256sum $<TARGET_PDB_FILE:twintailor>
            CONFIGURATIONS Release RelWithDebInfo)
        set_tests_properties("release: the program has its debug symbols" PROPERTIES LABELS integration)
    endif()
endif()
