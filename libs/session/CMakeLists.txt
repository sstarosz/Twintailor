# One open document and everything worked out from it, for any window to
# show: editing with undo, the mesh and arrangement, the body, the cloth on
# its own thread. Knows nothing of windows.
find_package(Threads REQUIRED)
twintailor_library(session
    SOURCES
        src/Autosave.cpp
        src/AvatarBody.cpp
        src/ClothMesher.cpp
        src/CornerCommands.cpp
        src/CrashDump.cpp
        src/CrashReport.cpp
        src/Drafting.cpp
        src/DraftingDrags.cpp
        src/DraftingGuides.cpp
        src/DraftingLengths.cpp
        src/DraftingPanels.cpp
        src/DraftingSelection.cpp
        src/DraftingTools.cpp
        src/Drags.cpp
        src/Drapes.cpp
        src/DrawingCommands.cpp
        src/Editor.cpp
        src/FrameTimes.cpp
        src/LayerCommands.cpp
        src/LengthCommands.cpp
        src/Lengths.cpp
        src/Locks.cpp
        src/Offers.cpp
        src/GuideCommands.cpp
        src/MeasureCommands.cpp
        src/OnTable.cpp
        src/PanelCommands.cpp
        src/PlacingCommands.cpp
        src/Samples.cpp
        src/SeamCommands.cpp
        src/Session.cpp
        src/SessionCloth.cpp
        src/SessionFile.cpp
        src/SessionScene.cpp
        src/SettingCommands.cpp
        src/Simulation.cpp
        src/Symmetry.cpp
        src/TableGizmo.cpp
        src/TableCorners.cpp
        src/TableEdges.cpp
        src/TableGuides.cpp
        src/TablePanels.cpp
        src/TableSeams.cpp
    DEPENDS twintailor::core twintailor::sim Threads::Threads
)
twintailor_clang_tidy(twintailor_session)
if(WIN32)
    target_link_libraries(twintailor_session PRIVATE dbghelp)  # part of Windows: it writes crash dumps
endif()
if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
