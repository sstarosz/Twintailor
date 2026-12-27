twintailor_tests(solver_tests
    SOURCES
        BodyTests.cpp
        ChangeTests.cpp
        FabricTests.cpp
        FoldTests.cpp
        HandTests.cpp
        LayersTests.cpp
        SeamTests.cpp
    DEPENDS twintailor::sim)
target_include_directories(twintailor_solver_tests PRIVATE ${PROJECT_SOURCE_DIR}/libs/sim/src)
