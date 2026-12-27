# The window's parts (Qt 6 Widgets), a library, so that tests can drive them
# without a screen; the program that opens it is in apps/twintailor.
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
    DEPENDS twintailor::version twintailor::core twintailor::sim twintailor::session twintailor::render Qt6::Widgets)
set_target_properties(twintailor_ui PROPERTIES AUTOMOC ON)
# Windows takes a window's icon from the program's file (apps/twintailor); elsewhere the window carries it.
if(NOT WIN32)
    qt_add_resources(twintailor_ui twintailor_icon PREFIX /icon BASE ${PROJECT_SOURCE_DIR}/assets/icon
        FILES ${PROJECT_SOURCE_DIR}/assets/icon/twintailor-256.png)
endif()
