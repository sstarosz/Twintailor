set(out ${CMAKE_CURRENT_BINARY_DIR})

if(NOT TWINTAILOR_BUILD_UI)
    return()
endif()

twintailor_program(window_shots SOURCES WindowShots.cpp DEPENDS twintailor::ui)
twintailor_avatars_beside(twintailor_window_shots)
if(WIN32 AND TARGET Qt6::windeployqt)
    add_custom_command(TARGET twintailor_window_shots POST_BUILD
        COMMAND Qt6::windeployqt --no-translations --no-compiler-runtime --no-opengl-sw $<TARGET_FILE:twintailor_window_shots>
        COMMENT "Putting Qt's libraries next to twintailor_window_shots")
endif()
# The off-screen platform, which windeployqt leaves out: without it Qt stops before the window is made.
if(TARGET Qt6::QOffscreenIntegrationPlugin)
    set(platforms "$<TARGET_FILE_DIR:twintailor_window_shots>/platforms")
    add_custom_command(TARGET twintailor_window_shots POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${platforms}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>" "${platforms}"
        COMMENT "Putting Qt's off-screen platform next to twintailor_window_shots")
endif()
twintailor_check("the window shots program saves the pictures of a card"
    COMMAND twintailor_window_shots ${out}/window-shots pleats
    PRINTS "2 pictures saved")
