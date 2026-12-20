# Panels in space: meshing, arrangement, bodies and the cloth solver.
find_package(CDT CONFIG REQUIRED)
find_package(Threads REQUIRED)
twintailor_library(sim
    SOURCES
        src/AvatarImport.cpp
        src/Body.cpp
        src/Cloth.cpp
        src/Export.cpp
        src/Layout.cpp
        src/Locator.cpp
        src/Measure.cpp
        src/Mesh.cpp
        src/Normals.cpp
        src/ObjRead.cpp
        src/Spread.cpp
        src/Step.cpp
        src/xpbd/Bends.cpp
        src/xpbd/ClothContact.cpp
        src/xpbd/Creases.cpp
        src/xpbd/Lengths.cpp
        src/xpbd/OnBody.cpp
        src/xpbd/FlatCloth.cpp
        src/xpbd/Solver.cpp
        src/xpbd/StepClock.cpp
        src/xpbd/Stitches.cpp
        src/xpbd/Touching.cpp
    DEPENDS twintailor::core
    PRIVATE_DEPENDS CDT::CDT Threads::Threads
)
twintailor_clang_tidy(twintailor_sim)
if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
