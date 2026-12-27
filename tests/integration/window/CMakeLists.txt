twintailor_tests(window_tests
    SOURCES WindowTests.cpp ${TWINTAILOR_TESTS_DIR}/support/Memory.cpp
    DEPENDS twintailor::ui Qt6::Test
    DISCOVERY
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        DISCOVERY_MODE PRE_TEST
        DL_PATHS "$<TARGET_FILE_DIR:Qt6::Core>"
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_compile_definitions(twintailor_window_tests PRIVATE TWINTAILOR_PROJECT_VERSION="${PROJECT_VERSION}")
twintailor_avatars_beside(twintailor_window_tests)
