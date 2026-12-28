twintailor_program(core_and_sim_benchmarks SOURCES CoreAndSimBenchmarks.cpp DEPENDS twintailor::session)
twintailor_check("core and sim"
    COMMAND twintailor_core_and_sim_benchmarks ${CMAKE_CURRENT_SOURCE_DIR}/baselines/CoreAndSim.txt
    PROPERTIES RUN_SERIAL TRUE TIMEOUT 1800)

if(TWINTAILOR_BUILD_UI)
    twintailor_program(window_benchmarks SOURCES WindowBenchmarks.cpp DEPENDS twintailor::ui)
    twintailor_check("window"
        COMMAND twintailor_window_benchmarks ${CMAKE_CURRENT_SOURCE_DIR}/baselines/Window.txt
        PROPERTIES RUN_SERIAL TRUE TIMEOUT 1800
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
