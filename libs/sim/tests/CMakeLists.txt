# One test file per header of the library.
twintailor_unit_tests(sim SOURCES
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
    SpreadTests.cpp
    StepTests.cpp
    xpbd/BendsTests.cpp
    xpbd/ClothContactTests.cpp
    xpbd/CreasesTests.cpp
    xpbd/LengthsTests.cpp
    xpbd/OnBodyTests.cpp
    xpbd/FlatClothTests.cpp
    xpbd/StepClockTests.cpp
    xpbd/StitchesTests.cpp
    xpbd/SubStepsTests.cpp
    xpbd/TouchingTests.cpp
)
