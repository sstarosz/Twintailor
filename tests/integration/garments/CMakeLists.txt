twintailor_tests(garment_tests
    SOURCES GarmentTests.cpp
    DEPENDS twintailor::session)
target_include_directories(twintailor_garment_tests PRIVATE ${PROJECT_SOURCE_DIR}/libs/sim/src)
target_compile_definitions(twintailor_garment_tests PRIVATE TWINTAILOR_SCENES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scenes")
