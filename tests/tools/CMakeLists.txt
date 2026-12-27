set(out ${CMAKE_CURRENT_BINARY_DIR})

twintailor_program(drape_difference SOURCES DrapeDifference.cpp DEPENDS twintailor::session)
twintailor_check("the same drapes compared are alike to 100 %"
    COMMAND twintailor_drape_difference ${out}/drape-difference 6 --seconds 0.5 --starts 3 --name again --beside again
    PRINTS "the same start in both +0.0 %.*ALIKE 100.0 %")

twintailor_program(quick_check SOURCES QuickCheck.cpp Sheet.cpp Sheet.h Labels.h DEPENDS twintailor::session)
twintailor_check("the quick check sees a band that is folded over what it is sewn to, and draws it"
    COMMAND twintailor_quick_check ${out}/quick-check ${CMAKE_CURRENT_SOURCE_DIR}/band-folded-over.twintail
            --seconds 0.02 --starts 2 --name again --beside again
    PRINTS "a seam is folded over .band to sheet. at 2 of 2 starts, also as it opens; again: 2 of 2[^/]*[^\n]*band-folded-over.again.png")

if(TWINTAILOR_NODE)
    twintailor_check("the check before a hand-over says which steps are slower than main's"
        COMMAND ${TWINTAILOR_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/beforeHandOverTests.mjs)
endif()

twintailor_program(solver_parts SOURCES SolverParts.cpp ${TWINTAILOR_TESTS_DIR}/support/Memory.cpp DEPENDS twintailor::session)
target_include_directories(twintailor_solver_parts PRIVATE ${PROJECT_SOURCE_DIR}/libs/sim/src)

# It times the library's spread() from outside: Spread.cpp is compiled in once more, with the function that deals out the
# work under another name, and the program puts its own in that one's place.
twintailor_program(step_cost SOURCES StepCost.cpp ${PROJECT_SOURCE_DIR}/libs/sim/src/Spread.cpp DEPENDS twintailor::session)
set_source_files_properties(${PROJECT_SOURCE_DIR}/libs/sim/src/Spread.cpp
    PROPERTIES COMPILE_DEFINITIONS spreadOverWorkers=spreadOverTheLibrarysWorkers)
target_include_directories(twintailor_step_cost PRIVATE ${PROJECT_SOURCE_DIR}/libs/sim/src)

# Both programs go on from what their folders have, which an older build may have written.
twintailor_check("the folders of the step's parts and cost are emptied" SLOW
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${out}/solver-parts ${out}/step-cost
    PROPERTIES FIXTURES_SETUP folders-of-the-step)
twintailor_check("the parts of the solver, one after another, are a step of it, and none asks for memory" SLOW
    COMMAND twintailor_solver_parts ${out}/solver-parts 11 --runs 2
    PROPERTIES FIXTURES_REQUIRED folders-of-the-step)
# The parts that keep a garment over another have nothing to do in one garment alone.
twintailor_check("the parts of the solver are a step of it where garments are worn over each other, and those that keep them so ask for no memory" SLOW
    COMMAND twintailor_solver_parts ${out}/solver-parts 15 --only garments --runs 2
    PROPERTIES FIXTURES_REQUIRED folders-of-the-step)
twintailor_check("the cloth goes the same way however many cores work on it, and in whatever order" SLOW
    COMMAND twintailor_step_cost ${out}/step-cost 0 9 --runs 2
    PROPERTIES FIXTURES_REQUIRED folders-of-the-step)

if(NOT TWINTAILOR_BUILD_UI)
    return()
endif()

twintailor_program(cloth_probe
    SOURCES ClothProbe.cpp Sheet.cpp Sheet.h Views.cpp Views.h
    DEPENDS twintailor::session twintailor::render)
twintailor_check("the cloth probe drapes a sample and says how fast a step is"
    COMMAND twintailor_cloth_probe 1 --seconds 0.5
    PRINTS "ms a step on average")
twintailor_check("the cloth probe hangs a pleated strip from a band held still and says how far its creases are folded"
    COMMAND twintailor_cloth_probe strip-creases-knife --seconds 0.5
    PRINTS "folded %[^\n]*\n[^\n]*[0-9]+/[0-9]+/[0-9]+  sewn")
twintailor_check("the cloth probe writes a sheet: a picture of the case and a page that shows it"
    COMMAND twintailor_cloth_probe strip-creases-knife --seconds 0.1 --sheet ${out}/sheet
    PRINTS "The sheet: [^\n]*sheet.html"
    PROPERTIES RESOURCE_LOCK sheet)
twintailor_check("the cloth probe's sheet has each case as the 3D view draws it, or says that there is no graphics card to draw it"
    COMMAND twintailor_cloth_probe strip-creases-knife --seconds 0.1 --sheet ${out}/sheet
    PRINTS "The 3D view's pictures (of each case are in it and beside it, 5 a case|are left out of the sheet)"
    PROPERTIES RESOURCE_LOCK sheet)

twintailor_program(window_shots SOURCES WindowShots.cpp DEPENDS twintailor::ui)
twintailor_avatars_beside(twintailor_window_shots)
if(WIN32 AND TARGET Qt6::windeployqt)
    add_custom_command(TARGET twintailor_window_shots POST_BUILD
        COMMAND Qt6::windeployqt --no-translations --no-compiler-runtime --no-opengl-sw $<TARGET_FILE:twintailor_window_shots>
        COMMENT "Putting Qt's libraries next to twintailor_window_shots")
endif()
# The off-screen platform, which windeployqt leaves out: without it Qt stops before the window is made.
if(TARGET Qt6::QOffscreenIntegrationPlugin)
    set(platforms "$<TARGET_FILE_DIR:twintailor_window_shots>/platforms")
    add_custom_command(TARGET twintailor_window_shots POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${platforms}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>" "${platforms}"
        COMMENT "Putting Qt's off-screen platform next to twintailor_window_shots")
endif()
twintailor_check("the window shots program saves a picture of each card on the table" SLOW
    COMMAND twintailor_window_shots ${out}/window-shots
    PROPERTIES TIMEOUT 1200)
