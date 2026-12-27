#pragma once
// A new command is a struct in the header of its kind, with its name for the log
// (logName), what it does (apply) and a place in DocumentCommand below. Where it
// may change the document otherwise than ChangeRules has it, it says so (rules).

#include <utility>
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
using DocumentCommand = std::variant<SetField,
                                     MoveCorners,
                                     DuplicatePanels,
                                     DeletePanels,
                                     DeleteCorners,
                                     GiveEdgeLength,
                                     GiveLineLength,
                                     RemoveEdgeLength,
                                     NameEdgeLength,
                                     SetKeeping,
                                     MovePanels,
                                     TurnPanels,
                                     ScalePanels,
                                     MovePanelInSpace,
                                     TurnPanelInSpace,
                                     PlaceFromTable,
                                     AddPanel,
                                     CurveEdge,
                                     MoveCurveHandle,
                                     AddCorner,
                                     AddDart,
                                     AddLine,
                                     MoveLineEnd,
                                     BendLine,
                                     ArcEdge,
                                     FoldLine,
                                     CutPanel,
                                     SplitPanel,
                                     AddMirror,
                                     AddPleats,
                                     AddLayer,
                                     RemoveLayer,
                                     SwitchLayer,
                                     RenameLayer,
                                     MoveLayer,
                                     SetReference,
                                     SetCutSide,
                                     SetPointMeasure,
                                     SetPleatKind,
                                     SetDartLegs,
                                     SetMirrorLast,
                                     SetInstance,
                                     BakePanel,
                                     AddSeam,
                                     SetSeam,
                                     SwitchSeam,
                                     FoldSeam,
                                     RemoveSeam,
                                     SewInstances,
                                     RenamePanel,
                                     SetConstruction,
                                     SetParticleDistance,
                                     SetWearOrder,
                                     AddFabric,
                                     RenameFabric,
                                     RemoveFabric,
                                     SetPanelFabric,
                                     SetGrain,
                                     ColourFabric,
                                     SetFabricNumber,
                                     AddParameter,
                                     RenameParameter,
                                     RemoveParameter,
                                     SetAvatar,
                                     AddMeasurement,
                                     PlaceMeasurement,
                                     RenameMeasurement,
                                     EaseMeasurement,
                                     RemoveMeasurement>;

template <class C>
concept DocumentChange = isAlternative<C, DocumentCommand>;

// What a command hands back, or why it was refused.
template <DocumentChange C>
using Answer = decltype(std::declval<const C&>().apply(std::declval<Document&>(), std::declval<const Result&>()));

}  // namespace twintailor::session
