#pragma once
// What can be done to the work, each as a plain struct that holds all it
// needs: no selection, no tool, no drag in progress. A Session runs them (its
// Editor does the work on the document). A command is made on a copy of the
// document: one that cannot be done changes nothing. A command run by itself is
// one undo step:
//
//   auto made = session.run(DuplicatePanels{.panels = {front}, .how = Follow::MirroredInstance});
//   if (!made) say(made.error());
//   else select(made->panels);
//
// What takes several commands, or follows the mouse, is done in an edit: all of
// it is one undo step, kept or taken back whole. In an edit, `run` adds a
// command to it, and `preview` shows a command in place of the preview before
// it, so a command that follows the mouse says how far the mouse has come in all:
//
//   const Edit edit = session.begin();
//   session.preview(edit, MoveCorners{.panel = front, .corners = {corner}, .by = {1, 0}});
//   session.preview(edit, MoveCorners{.panel = front, .corners = {corner}, .by = {3, 0}});  // 3 cm in all
//   session.commit(edit);  // it stays; or session.cancel(edit): as if it never was
//
// One edit is open at a time. A command run by itself, undo, redo or another
// begin ends it first, and what it made stays. A call with an edit that is over
// changes nothing.
//
// A new command is a struct in the header of its kind, with its name for the log
// (logName), what it hands back (Done), how it may change the document (rules)
// and what it does (apply), and a place in DocumentCommand below.

#include <variant>

#include "twintailor/session/ChangeRules.h"
#include "twintailor/session/ClothCommands.h"
#include "twintailor/session/CornerCommands.h"
#include "twintailor/session/DrawingCommands.h"
#include "twintailor/session/LayerCommands.h"
#include "twintailor/session/LengthCommands.h"
#include "twintailor/session/MeasureCommands.h"
#include "twintailor/session/PanelCommands.h"
#include "twintailor/session/PlacingCommands.h"
#include "twintailor/session/SeamCommands.h"
#include "twintailor/session/SettingCommands.h"

namespace twintailor::session {

// Every command that changes the document.
using DocumentCommand = std::variant<SetField, MoveCorners, DuplicatePanels, DeletePanels, DeleteCorners, GiveEdgeLength, GiveLineLength, RemoveEdgeLength, NameEdgeLength, SetKeeping,
                                     MovePanels, TurnPanels, ScalePanels, MovePanelInSpace, TurnPanelInSpace, PlaceFromTable, AddPanel, CurveEdge,
                                     MoveCurveHandle, AddCorner, AddDart, AddLine, MoveLineEnd, BendLine, ArcEdge, FoldLine, CutPanel, SplitPanel, AddMirror, AddPleats, AddLayer, RemoveLayer, SwitchLayer, RenameLayer,
                                     MoveLayer, SetReference, SetCutSide, SetPointMeasure, SetPleatKind, SetDartLegs, SetMirrorLast, SetInstance, BakePanel, AddSeam, SetSeam,
                                     SwitchSeam, FoldSeam, RemoveSeam, SewInstances, RenamePanel, SetConstruction, SetParticleDistance, SetWearOrder, AddFabric, RenameFabric, RemoveFabric,
                                     SetPanelFabric, SetGrain, ColourFabric, SetFabricNumber, AddParameter, RenameParameter,
                                     RemoveParameter, SetAvatar, AddMeasurement, PlaceMeasurement, RenameMeasurement, EaseMeasurement, RemoveMeasurement>;

template <class C>
concept DocumentChange = isAlternative<C, DocumentCommand>;

} // namespace twintailor::session
