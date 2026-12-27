add_executable(twintailor_core_and_sim_benchmarks CoreAndSimBenchmarks.cpp)
target_link_libraries(twintailor_core_and_sim_benchmarks PRIVATE twintailor::sim twintailor::session)
target_include_directories(twintailor_core_and_sim_benchmarks PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
target_compile_definitions(twintailor_core_and_sim_benchmarks PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_core_and_sim_benchmarks)
add_test(NAME "benchmark: core and sim" COMMAND twintailor_core_and_sim_benchmarks ${CMAKE_CURRENT_SOURCE_DIR}/baselines/CoreAndSim.txt)
set_tests_properties("benchmark: core and sim" PROPERTIES LABELS benchmark RUN_SERIAL TRUE TIMEOUT 1800)

add_executable(twintailor_solver_parts SolverParts.cpp ${PROJECT_SOURCE_DIR}/tests/support/Memory.cpp)
target_link_libraries(twintailor_solver_parts PRIVATE twintailor::sim twintailor::session)
target_include_directories(twintailor_solver_parts PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/src)
target_compile_definitions(twintailor_solver_parts PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_solver_parts)
# This program and the one after it go on from what their folders have, so their tests empty them first: a build before this one
# had another cloth, or moved it another way.
add_test(NAME "benchmark: the folders of the step's parts and cost are emptied" COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_CURRENT_BINARY_DIR}/solver-parts-moments ${CMAKE_CURRENT_BINARY_DIR}/step-cost-test)
set_tests_properties("benchmark: the folders of the step's parts and cost are emptied" PROPERTIES LABELS integration-slow FIXTURES_SETUP folders-of-the-step)
add_test(NAME "benchmark: the parts of the solver, one after another, are a step of it, and none asks for memory" COMMAND twintailor_solver_parts ${CMAKE_CURRENT_BINARY_DIR}/solver-parts-moments 11 --runs 2)
set_tests_properties("benchmark: the parts of the solver, one after another, are a step of it, and none asks for memory" PROPERTIES LABELS integration-slow TIMEOUT 300 FIXTURES_REQUIRED folders-of-the-step)
# The parts that keep a garment over another have nothing to do in one garment alone.
add_test(NAME "benchmark: the parts of the solver are a step of it where garments are worn over each other, and those that keep them so ask for no memory" COMMAND twintailor_solver_parts ${CMAKE_CURRENT_BINARY_DIR}/solver-parts-moments 15 --only garments --runs 2)
set_tests_properties("benchmark: the parts of the solver are a step of it where garments are worn over each other, and those that keep them so ask for no memory" PROPERTIES LABELS integration-slow TIMEOUT 300 FIXTURES_REQUIRED folders-of-the-step)

# It times the library's spread() from outside: Spread.cpp is compiled in once more, with the function that deals out the
# work under another name, and the program puts its own in that one's place.
add_executable(twintailor_step_cost StepCost.cpp ${PROJECT_SOURCE_DIR}/libs/sim/src/Spread.cpp)
set_source_files_properties(${PROJECT_SOURCE_DIR}/libs/sim/src/Spread.cpp PROPERTIES COMPILE_DEFINITIONS spreadOverWorkers=spreadOverTheLibrarysWorkers)
target_link_libraries(twintailor_step_cost PRIVATE twintailor::sim twintailor::session)
target_include_directories(twintailor_step_cost PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/src)
target_compile_definitions(twintailor_step_cost PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_step_cost)
add_test(NAME "benchmark: the cloth goes the same way however many cores work on it, and in whatever order" COMMAND twintailor_step_cost ${CMAKE_CURRENT_BINARY_DIR}/step-cost-test 0 9 --runs 2)
set_tests_properties("benchmark: the cloth goes the same way however many cores work on it, and in whatever order" PROPERTIES LABELS integration-slow TIMEOUT 300 FIXTURES_REQUIRED folders-of-the-step)

if(TWINTAILOR_BUILD_UI)
    add_executable(twintailor_qt_window_benchmarks QtWindowBenchmarks.cpp)
    target_link_libraries(twintailor_qt_window_benchmarks PRIVATE twintailor::ui)
    twintailor_warnings(twintailor_qt_window_benchmarks)
    target_include_directories(twintailor_qt_window_benchmarks PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
    target_compile_definitions(twintailor_qt_window_benchmarks PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
    add_test(NAME "benchmark: window" COMMAND twintailor_qt_window_benchmarks ${CMAKE_CURRENT_SOURCE_DIR}/baselines/QtWindow.txt)
    set_tests_properties("benchmark: window" PROPERTIES LABELS benchmark RUN_SERIAL TRUE TIMEOUT 1800
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
