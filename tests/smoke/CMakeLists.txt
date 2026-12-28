twintailor_program(smoke_test SOURCES SmokeTest.cpp DEPENDS twintailor::session)
twintailor_check("the samples show no fault that is seen at a glance" SLOW
    COMMAND twintailor_smoke_test ${CMAKE_CURRENT_BINARY_DIR}/pictures
    PROPERTIES RUN_SERIAL TRUE TIMEOUT 900)
