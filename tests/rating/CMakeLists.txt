twintailor_program(cloth_physics SOURCES ClothPhysics.cpp DEPENDS twintailor::sim)
target_compile_definitions(twintailor_cloth_physics PRIVATE TWINTAILOR_PHYSICS_PAGE="${CMAKE_CURRENT_SOURCE_DIR}/physics.html")

twintailor_check("the cloth physics program asks how far a seam's fold turns and writes its page" SLOW
    COMMAND twintailor_cloth_physics --only fold --out ${CMAKE_CURRENT_BINARY_DIR}/fold
    PRINTS "angle of the half that turns .*points.*index.html"
    PROPERTIES TIMEOUT 600)
twintailor_check("the cloth physics program runs set-ups side by side"
    COMMAND twintailor_cloth_physics --only stiffness --at-once 2 --out ${CMAKE_CURRENT_BINARY_DIR}/at-once
    PRINTS "way its end droops .*points.*index.html")

if(TWINTAILOR_NODE)
    twintailor_check("two runs of the cloth physics are compared, and kept as a history"
        COMMAND ${TWINTAILOR_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/ratingTests.mjs)
endif()
