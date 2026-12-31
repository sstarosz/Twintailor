twintailor_library(sim
    SOURCES
        src/AvatarImport.cpp
        src/Body.cpp
        src/Simulator.cpp
        src/Export.cpp
        src/Layout.cpp
        src/Locator.cpp
        src/Measure.cpp
        src/Mesh.cpp
        src/Normals.cpp
        src/ObjRead.cpp
        src/SpotsBefore.cpp
        src/Spread.cpp
        src/Step.cpp
        src/xpbd/Solver.cpp
        src/xpbd/Touching.cpp
        src/cloth/BuildScene.cpp
        src/cloth/Material.cpp
        src/cloth/NearCloth.cpp
        src/cloth/Protection.cpp
        src/cloth/SimulationWorld.cpp
    DEPENDS twintailor::core
    PRIVATE_DEPENDS CDT::CDT Threads::Threads
)
if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
