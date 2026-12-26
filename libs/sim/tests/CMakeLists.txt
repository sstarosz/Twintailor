# One test file per header of the library.
twintailor_unit_tests(sim HAS_SLOW SOURCES
    AvatarImportTests.cpp
    BodyTests.cpp
    ClothTests.cpp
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
