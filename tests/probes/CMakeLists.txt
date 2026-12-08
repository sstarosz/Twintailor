# Programs that drape garments without a window and print how the cloth gets
# on, to look at a change of the solver over many cases (ClothProbe.cpp says
# how to run it). They check nothing; one short run is a test that the program
# still works.
add_executable(twintailor_cloth_probe ClothProbe.cpp Sheet.cpp Sheet.h)
target_link_libraries(twintailor_cloth_probe PRIVATE twintailor::sim twintailor::session)
# Avatar.h, and the solver tests' measures (crossings, worstStretch).
target_include_directories(twintailor_cloth_probe PRIVATE ${PROJECT_SOURCE_DIR}/tests/support ${PROJECT_SOURCE_DIR}/libs/sim/tests)
target_compile_definitions(twintailor_cloth_probe PRIVATE TWINTAILOR_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
twintailor_warnings(twintailor_cloth_probe)
add_test(NAME "probes: the cloth probe drapes a sample and says how fast a step is" COMMAND twintailor_cloth_probe 1 --seconds 0.5)
set_tests_properties("probes: the cloth probe drapes a sample and says how fast a step is" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "ms a step on average")
add_test(NAME "probes: the cloth probe hangs a pleated strip from a band held still and says how far its creases are folded" COMMAND twintailor_cloth_probe strip-creases-knife --seconds 0.5)
set_tests_properties("probes: the cloth probe hangs a pleated strip from a band held still and says how far its creases are folded" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "folded %[^
]*
[^
]*[0-9]+/[0-9]+/[0-9]+  sewn")
add_test(NAME "probes: the cloth probe writes a sheet: a picture of the case and a page that shows it" COMMAND twintailor_cloth_probe strip-creases-knife --seconds 0.1 --sheet ${CMAKE_CURRENT_BINARY_DIR}/sheet-test)
set_tests_properties("probes: the cloth probe writes a sheet: a picture of the case and a page that shows it" PROPERTIES
    LABELS integration TIMEOUT 120 PASS_REGULAR_EXPRESSION "The sheet: [^\n]*sheet.html")
