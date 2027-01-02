twintailor_unit_tests(sim HAS_SLOW SOURCES
    AvatarImportTests.cpp
    BodyTests.cpp
    SimulatorTests.cpp
    ExportTests.cpp
    LayoutTests.cpp
    LocatorTests.cpp
    MeasureTests.cpp
    MeshTests.cpp
    NormalsTests.cpp
    ObjReadTests.cpp
    SpotsBeforeTests.cpp
    SpreadTests.cpp
    StepTests.cpp
    xpbd/ConservationTests.cpp
    xpbd/SolverTests.cpp
    xpbd/TouchingTests.cpp
)

# The new solver's, a program of their own: SeamTests.cpp counts what the program asks operator new for, and Memory.cpp
# gives it back. TODO(refactor/solver): the tests above are of the old solver and do not build until it is gone.
add_executable(twintailor_cloth_tests SkinTests.cpp cloth/ClothFrictionTests.cpp cloth/ClothOnBodyTests.cpp cloth/ClothOnClothTests.cpp cloth/ClothProtectionTests.cpp cloth/CrossedClothTests.cpp cloth/NearClothTests.cpp cloth/NearSkinTests.cpp cloth/SeamTests.cpp cloth/ThreadsOverClothTests.cpp ${PROJECT_SOURCE_DIR}/tests/support/Memory.cpp)
target_link_libraries(twintailor_cloth_tests PRIVATE twintailor::sim Catch2::Catch2WithMain)
target_include_directories(twintailor_cloth_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
twintailor_warnings(twintailor_cloth_tests)
catch_discover_tests(twintailor_cloth_tests TEST_PREFIX "cloth: " PROPERTIES LABELS unit)
