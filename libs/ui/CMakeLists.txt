# The window's parts (Qt 6 Widgets), a library, so that tests can drive them
# without a screen; the program that opens it is in apps/twintailor. Built when
# Qt 6 is found: on Windows the presets point CMAKE_PREFIX_PATH at
# C:/Qt/6.12.0/msvc2022_64.
find_package(Qt6 6.5 QUIET COMPONENTS Widgets)  # 6.5: apps/twintailor's qt_generate_deploy_app_script
if(NOT Qt6_FOUND)
    message(STATUS "Qt 6 was not found: the Qt window is not built. Set CMAKE_PREFIX_PATH to your Qt to build it.")
    return()
endif()
# Its 3D view draws with libs/render, which needs the Vulkan SDK.
if(NOT TARGET twintailor::render)
    message(STATUS "The Qt window needs the Vulkan SDK for its 3D view: it is not built.")
    return()
endif()

twintailor_library(ui
    SOURCES
        src/Application.cpp
        src/AttributeEditor.cpp
        src/AvatarDialog.cpp
        src/Card.cpp
        src/CornerCard.cpp
        src/CreaseCard.cpp
        src/DartCard.cpp
        src/DeveloperPanel.cpp
        src/Icons.cpp
        src/LengthCard.cpp
        src/NameCard.cpp
        src/PleatsCard.cpp
        src/PointCard.cpp
        src/Lists.cpp
        src/MainWindow.cpp
        src/Outliner.cpp
        src/ParametersPanel.cpp
        src/Run.cpp
        src/Section.cpp
        src/ShapeCard.cpp
        src/Shelf.cpp
        src/SpaceView.cpp
        src/TableView.cpp
        src/Theme.cpp
        src/ValueField.cpp
        src/ValueLine.cpp
        src/Version.cpp
        # Headers with Q_OBJECT: moc does not look for them in include/ by itself.
        include/twintailor/ui/AttributeEditor.h
        include/twintailor/ui/AvatarDialog.h
        include/twintailor/ui/Card.h
        include/twintailor/ui/CornerCard.h
        include/twintailor/ui/CreaseCard.h
        include/twintailor/ui/DartCard.h
        include/twintailor/ui/DeveloperPanel.h
        include/twintailor/ui/LengthCard.h
        include/twintailor/ui/NameCard.h
        include/twintailor/ui/PleatsCard.h
        include/twintailor/ui/PointCard.h
        include/twintailor/ui/MainWindow.h
        include/twintailor/ui/Outliner.h
        include/twintailor/ui/ParametersPanel.h
        include/twintailor/ui/ShapeCard.h
        include/twintailor/ui/Shelf.h
        include/twintailor/ui/SpaceView.h
        include/twintailor/ui/TableView.h
        include/twintailor/ui/ValueField.h
        include/twintailor/ui/ValueLine.h
    DEPENDS twintailor::core twintailor::sim twintailor::session twintailor::render Qt6::Widgets)
set_target_properties(twintailor_ui PROPERTIES AUTOMOC ON)
twintailor_clang_tidy(twintailor_ui)
# Windows takes a window's icon from the program's file (apps/twintailor); elsewhere the window carries it.
if(NOT WIN32)
    qt_add_resources(twintailor_ui twintailor_icon PREFIX /icon BASE ${PROJECT_SOURCE_DIR}/assets/icon
        FILES ${PROJECT_SOURCE_DIR}/assets/icon/twintailor-256.png)
endif()

# The version and the commit, for this library only (Help > About, --version).
set(commit unknown)
find_package(Git QUIET)
if(Git_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        RESULT_VARIABLE result OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(result EQUAL 0)
        set(commit ${head})
    endif()
endif()
# Configured again after a commit or a checkout, so that it names what is built.
if(EXISTS "${PROJECT_SOURCE_DIR}/.git/logs/HEAD")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/.git/logs/HEAD")
endif()
set_source_files_properties(src/Version.cpp PROPERTIES
    COMPILE_DEFINITIONS "TWINTAILOR_VERSION=\"${PROJECT_VERSION}\";TWINTAILOR_COMMIT=\"${commit}\"")
