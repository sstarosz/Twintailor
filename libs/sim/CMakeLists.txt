# Panels in space: meshing, arrangement, bodies and the cloth solver.
find_package(CDT CONFIG REQUIRED)
find_package(Threads REQUIRED)
twintailor_library(sim
    SOURCES
        src/AvatarImport.cpp
        src/Body.cpp
        src/Cloth.cpp
        src/ClothAgainstCloth.cpp
        src/ClothCarriedOver.cpp
        src/ClothSeams.cpp
        src/ClothStep.cpp
        src/Export.cpp
        src/Layout.cpp
        src/Measure.cpp
        src/MeasureAlong.cpp
        src/Mesh.cpp
        src/Normals.cpp
        src/ObjRead.cpp
    DEPENDS twintailor::core
    PRIVATE_DEPENDS CDT::CDT Threads::Threads
)
twintailor_clang_tidy(twintailor_sim)
if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
