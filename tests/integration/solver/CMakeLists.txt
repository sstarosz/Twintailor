twintailor_tests(solver_tests
    SOURCES SolverTests.cpp
    DEPENDS twintailor::sim)
target_include_directories(twintailor_solver_tests PRIVATE ${PROJECT_SOURCE_DIR}/libs/sim/src)
