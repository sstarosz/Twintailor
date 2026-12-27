# A program that makes pictures of the window without a screen: each card on
# the table, to look at a change of the window by eye (WindowShots.cpp says how
# to run it). Built when the window is.
if(TARGET twintailor::ui)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
    add_executable(twintailor_window_shots WindowShots.cpp)
    target_link_libraries(twintailor_window_shots PRIVATE twintailor::ui)
    twintailor_warnings(twintailor_window_shots)
    twintailor_avatars_beside(twintailor_window_shots)
    # Qt's libraries next to it, so that it runs from the build folder as the program does.
    if(WIN32 AND TARGET Qt6::windeployqt)
        add_custom_command(TARGET twintailor_window_shots POST_BUILD
            COMMAND Qt6::windeployqt --no-translations --no-compiler-runtime --no-opengl-sw $<TARGET_FILE:twintailor_window_shots>
            COMMENT "Putting Qt's libraries next to twintailor_window_shots")
    endif()
    # The off-screen platform, which windeployqt leaves out: without it Qt stops before the window is made.
    if(TARGET Qt6::QOffscreenIntegrationPlugin)
        add_custom_command(TARGET twintailor_window_shots POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:twintailor_window_shots>/platforms"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>" "$<TARGET_FILE_DIR:twintailor_window_shots>/platforms"
            COMMENT "Putting Qt's off-screen platform next to twintailor_window_shots")
    endif()
    add_test(NAME "probes: the window shots program saves a picture of each card on the table"
             COMMAND twintailor_window_shots ${CMAKE_CURRENT_BINARY_DIR}/window-shots-test)
    set_tests_properties("probes: the window shots program saves a picture of each card on the table" PROPERTIES LABELS integration-slow TIMEOUT 1200)
endif()

# Asks the solver questions of physics with a known right answer and shows each on a page (ClothPhysics.cpp says how to run it).
add_executable(twintailor_cloth_physics ClothPhysics.cpp)
target_link_libraries(twintailor_cloth_physics PRIVATE twintailor::sim)
target_include_directories(twintailor_cloth_physics PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests)
target_compile_definitions(twintailor_cloth_physics PRIVATE TWINTAILOR_PHYSICS_PAGE="${CMAKE_CURRENT_SOURCE_DIR}/physics.html")
twintailor_warnings(twintailor_cloth_physics)
add_test(NAME "probes: the cloth physics program asks how far a seam's fold turns and writes its page" COMMAND twintailor_cloth_physics --only fold --out ${CMAKE_CURRENT_BINARY_DIR}/physics-test)
set_tests_properties("probes: the cloth physics program asks how far a seam's fold turns and writes its page" PROPERTIES
    LABELS integration-slow TIMEOUT 600 PASS_REGULAR_EXPRESSION "angle of the half that turns .*points.*index.html")

# Several set-ups at once, as GitHub runs it (.github/workflows/rating.yml), and what is made there of two runs.
add_test(NAME "probes: the cloth physics program runs set-ups side by side" COMMAND twintailor_cloth_physics --only stiffness --at-once 2 --out ${CMAKE_CURRENT_BINARY_DIR}/physics-at-once-test)
set_tests_properties("probes: the cloth physics program runs set-ups side by side" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "way its end droops .*points.*index.html")
find_program(TWINTAILOR_NODE node)
if(TWINTAILOR_NODE)
    add_test(NAME "probes: two runs of the cloth physics are compared, and kept as a history" COMMAND ${TWINTAILOR_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/ratingTests.mjs)
    set_tests_properties("probes: two runs of the cloth physics are compared, and kept as a history" PROPERTIES LABELS integration TIMEOUT 60)
    add_test(NAME "probes: the check before a hand-over says which steps are slower than main's" COMMAND ${TWINTAILOR_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/beforeHandOverTests.mjs)
    set_tests_properties("probes: the check before a hand-over says which steps are slower than main's" PROPERTIES LABELS integration TIMEOUT 60)
endif()

# How differently two versions of the solver drape a garment, beside chance (DrapeDifference.cpp says how to run it).
add_executable(twintailor_drape_difference DrapeDifference.cpp)
target_link_libraries(twintailor_drape_difference PRIVATE twintailor::sim twintailor::session)
target_include_directories(twintailor_drape_difference PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests)
target_compile_definitions(twintailor_drape_difference PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_drape_difference)
add_test(NAME "probes: the same drapes compared are alike to 100 %" COMMAND twintailor_drape_difference ${CMAKE_CURRENT_BINARY_DIR}/drape-difference-test 6 --seconds 0.5 --starts 3 --name again --beside again)
set_tests_properties("probes: the same drapes compared are alike to 100 %" PROPERTIES LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "the same start in both +0.0 %.*ALIKE 100.0 %")

# Pictures of a few garments beside main's, for beforeHandOver.mjs and by itself (QuickCheck.cpp says how to run it).
add_executable(twintailor_quick_check QuickCheck.cpp Sheet.cpp Sheet.h Labels.h)
target_link_libraries(twintailor_quick_check PRIVATE twintailor::sim twintailor::session)
target_include_directories(twintailor_quick_check PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests)
target_compile_definitions(twintailor_quick_check PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_quick_check)
add_test(NAME "probes: the quick check sees a band that is folded over what it is sewn to, and draws it" COMMAND twintailor_quick_check ${CMAKE_CURRENT_BINARY_DIR}/quick-check-test ${CMAKE_CURRENT_SOURCE_DIR}/band-folded-over.twintail --seconds 0.02 --starts 2 --name again --beside again)
set_tests_properties("probes: the quick check sees a band that is folded over what it is sewn to, and draws it" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "a seam is folded over .band to sheet. at 2 of 2 starts, also as it opens; again: 2 of 2[^/]*[^\n]*band-folded-over.again.png")

# Programs that drape garments without a window and print how the cloth gets
# on, to look at a change of the solver over many cases (ClothProbe.cpp says
# how to run it). They check nothing; one short run is a test that the program
# still works.
# The sheet's pictures of the 3D view are drawn by the renderer, which is built only with the Vulkan SDK.
if(NOT TARGET twintailor::render)
    message(STATUS "The 3D view is not built: the cloth probe is not built either.")
    return()
endif()
add_executable(twintailor_cloth_probe ClothProbe.cpp Sheet.cpp Sheet.h Views.cpp Views.h)
target_link_libraries(twintailor_cloth_probe PRIVATE twintailor::sim twintailor::session twintailor::render)
# Avatar.h, and the solver tests' measures (crossings, worstStretch).
target_include_directories(twintailor_cloth_probe PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests)
target_compile_definitions(twintailor_cloth_probe PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_cloth_probe)
add_test(NAME "probes: the cloth probe drapes a sample and says how fast a step is" COMMAND twintailor_cloth_probe 1 --seconds 0.5)
set_tests_properties("probes: the cloth probe drapes a sample and says how fast a step is" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "ms a step on average")
add_test(NAME "probes: the cloth probe hangs a pleated strip from a band held still and says how far its creases are folded" COMMAND twintailor_cloth_probe strip-creases-knife --seconds 0.5)
set_tests_properties("probes: the cloth probe hangs a pleated strip from a band held still and says how far its creases are folded" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "folded %[^
]*
[^
]*[0-9]+/[0-9]+/[0-9]+  sewn")
add_test(NAME "probes: the cloth probe writes a sheet: a picture of the case and a page that shows it" COMMAND twintailor_cloth_probe strip-creases-knife --seconds 0.1 --sheet ${CMAKE_CURRENT_BINARY_DIR}/sheet-test)
set_tests_properties("probes: the cloth probe writes a sheet: a picture of the case and a page that shows it" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "The sheet: [^\n]*sheet.html" RESOURCE_LOCK probe_sheet_test)
# With a graphics card the pictures are written; with none the probe says that they are left out, and the sheet is whole without them.
add_test(NAME "probes: the cloth probe's sheet has each case as the 3D view draws it, or says that there is no graphics card to draw it" COMMAND twintailor_cloth_probe strip-creases-knife --seconds 0.1 --sheet ${CMAKE_CURRENT_BINARY_DIR}/sheet-test)
set_tests_properties("probes: the cloth probe's sheet has each case as the 3D view draws it, or says that there is no graphics card to draw it" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "The 3D view's pictures (of each case are in it and beside it, 5 a case|are left out of the sheet)" RESOURCE_LOCK probe_sheet_test)
