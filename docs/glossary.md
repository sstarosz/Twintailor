# Glossary

One word for one thing, the same in the window, the docs and the code, so that
a word you read in the program finds its code with a search. When you add a
name, look here first; when you add a word for a thing, add it here in the same
change. A word that means two things below is a fault to be fixed, not a thing
to remember.

How to read the tables: **Word** is what the artist reads. **Code** is what to
search for. A word marked *(renaming)* is in the table of
[renames](#renames-agreed-and-proposed) and the code still has the old name.

## The work

| Word | Code | What it is |
|---|---|---|
| **Document** | `Document` | The pattern and everything that makes it: panels, layers, seams, parameters, fabric, measurements, the avatar. A value, saved and undone as a whole. |
| **Panel** | `Panel`, `PanelId` | One piece of cloth in the pattern. Not a dock: see **Dock**. |
| **Pattern** | `Pattern` | A panel's outline worked out from its layers: corners, edges, points, lines. Never saved; always worked out again. |
| **Layer** | `OpId`, `OpRef`, `OpData` *(renaming)* | One step in a panel's stack, in the order it was made. Has a name, an on/off switch and one operation. The Attribute Editor lists them. |
| **Operation** | `Rect`, `Cut`, `Pleats`, … in `Operations.h` | What a layer does: the kind of step, with its numbers. `Rect` is an operation; "the Rect layer" is its place in a panel. |
| **Corner** | `CornerRef`, `Vertex` | A point where two edges of a panel meet. |
| **Edge** | `EdgeRef`, `Edge` | A side of a panel's outline between two corners; straight, arc or free curve. |
| **Point** | `InnerPoint`, `AddPoint` | A point inside a panel or on its edge, made by a Point layer or the end of a line. |
| **Line** | `LineRef`, `InternalLine` | A line drawn inside a panel (not an outline edge). A pleat's folds are lines too. |
| **Seam** | `Seam`, `SeamId` | Edges of one or more panels sewn to edges of others (M to N). Has a direction, a fold, and can be switched off. |
| **Parameter** | `Parameter`, `Param` | A named number (`waist`) that formulas use. Shown in Parameters. |
| **Formula** | `Expr` | A number written with parameters and units (`waist / 2`). |
| **Fabric** | `Fabric` | The cloth the garment is cut from. Today only its thickness; how it bends and stretches is in the simulation's settings. |
| **Avatar** | `Avatar` | The character the garment is made on, as read from its OBJ file. The only body there is. |
| **Body** | `sim::Body` | The avatar's surface made ready for the cloth to touch. Say *avatar* to the artist, *body* inside the simulation. |
| **Measurement** | `Measurement`, `MeasurementId` | A length taken on the avatar and kept (round, or along the skin). Made with Measure and Measure along. |
| **Cloth** | `sim::Cloth` | The simulated mesh of all the panels. |
| **Drape** | `SavedDrape`, `Drapes` | The cloth as it fell on the avatar. The artist's work: saved, undone, kept through edits. |
| **Scene state** | `SceneState` | The drape, and what was hidden or frozen, saved beside the document and not part of it. |
| **Sample** | `Samples` | An example garment that ships with the program. |

## Seeing and working

| Word | Code | What it is |
|---|---|---|
| **The table** | `TableView`, `Table*` in `session` | The 2D view where panels are drawn and arranged flat. |
| **The 3D view** | `SpaceView` *(renaming to `View3D`)* | The view of the avatar and cloth in space. |
| **On the table / in space** | `TableField`, `SpaceField`, `Arrangement` | The two places a panel has: flat on the table, and arranged round the avatar before the cloth runs. |
| **Tool** | `Tool` | What a click does: Select, Move, Rectangle, Pleats, Sew, Measure… One at a time. |
| **Selection mode** | `SelectionMode` | What Select takes: panels, corners, edges, seams. |
| **Gizmo** | `render::Gizmo`, `TableGizmo`, `GizmoMode` | The arrows, ring and square on the selected panel that Move, Rotate and Scale drag. |
| **Handle** | `TableHandle`, `handleAt` | A part of a gizmo, or a corner or point, that is dragged. (The code also uses "handle" for typed names; see [open words](#open-words).) |
| **Label** | `render::Label` | A number or name drawn on the table or in 3D, such as a length on an edge. |
| **Card** | `DartCard`, `PointCard`, `PleatsCard`, `CreaseCard`, `LengthCard`, `NameCard` | The small panel that opens on the table beside the thing it sets, with its numbers, a tick and a bin. Only on the table. |
| **Seam card** | `seamHead` in `AttributeEditor` *(renaming)* | One line in the Attribute Editor's Seams list. It is a row, not a card: it does not open on the table. |
| **Shelf** | `Shelf::row` | The rows of tools (Draft, Sew, Simulate) under the action row. The class `Shelf` also makes the action row and the toolbox. |
| **Toolbox** | `Shelf::toolbox` | The strip at the left edge: Select, Move, Rotate, Scale, selection modes, view layouts. |
| **Action row** | `Shelf::actionRow` | The row under the menu: new, open, save, undo, redo, play, reset. |
| **Dock** | `QDockWidget` | A panel of the window that folds and stacks as tabs: Outliner, Parameters, Attribute Editor. |
| **Section** | `Section` | A part of a dock that folds away under its header. |
| **Help line** | `helpLine` | The line at the bottom that says what the pointer or the tool will do. |
| **Value field** | `ValueField` | A number that is typed or dragged, always with its unit. |

## Doing and undoing

| Word | Code | What it is |
|---|---|---|
| **Command** | `session::Commands.h` | A plain struct that says one change (`AddLayer`, `SetField`). One undo step. |
| **Session** | `Session` | One open document and everything worked out from it; runs commands. |
| **Editor** | `Editor` | Keeps the document's history; refuses a change that breaks what works now. |
| **Drafting** | `Drafting` | What a person does on the table and in 3D (tool, selection, drags) turned into commands. |
| **Offer** | `Offer`, `offersFor` | A layer the Attribute Editor's list can add, with a hint. The list is the other way to add what a tool adds. |

## What the folds are called

Four words, kept apart:

- **Pleats** is the operation that adds cloth along an edge and folds it. It is made of **pleats** (`Pleat`), each with lines.
- **Crease** is the operation that presses cloth along one line; **a crease** is its numbers: *folded* (angle), *hold*, *opens*.
- **Fold** on a seam card is how far the cloth is turned at a seam.
- The struct `Fold` holds a crease's numbers (see [open words](#open-words)).

## Renames, agreed and proposed

Status: **agreed** is the owner's choice of 2026-12-15; **proposed** waits for
the owner; **decide** has more than one good answer. Each is one pull request,
built and tested alone; the counts are lines found by search on 2026-12-15.

| Now | Becomes | Status | Why | Size |
|---|---|---|---|---|
| `OpId`, `OpRef`, `OpData`, `Document::add` names, "operation" for a step in the docs | `LayerId`, `LayerRef`, `Operation`, "layer" for a step | agreed | The window, the user guide and `session` say layer; only `core` says op. A search for "layer" must reach the code. | ~1800 lines in ~100 files |
| `SpaceView`, `SpaceWindow`, `SpacePicture` | `View3D`, `View3DWindow`, `View3DPicture` | agreed | The docs and the artist say "the 3D view". `SpaceField` and "In space" stay: they name a place, not a view. | 126 lines in 13 files |
| `ParametersPanel` | `ParametersDock` | proposed | A panel is a piece of cloth. The two other docks are `Outliner` and `AttributeEditor`. | 45 lines in 8 files |
| The Attribute Editor's seam "card" in docs and `seamHead` | seam row | proposed | A card opens on the table. | docs and one file |
| `NameCard` header: "the bar that opens" | "the card that opens" | proposed | Bar means the toolbars. | one comment |
| `Vertex`, `Pattern::vertices` | `Corner`, `Pattern::corners` | proposed | The docs, `CornerRef`, `SelectionMode::Corner` and the cards say corner; only the struct says vertex. | to count |
| `Fold` (crease numbers) | `CreaseShape`, or keep | decide | Four meanings of fold above; this one is the crease's. | to count |

## Open words

Words with more than one meaning that no rename above settles.

- **Handle.** `CLAUDE.md` says "typed handles" for `PanelId`, `Param`; the window says handle for what a gizmo drags (`TableHandle`). About 700 lines use the word. Choice: call typed names *references* or *ids* (`CornerRef`, `PanelId` already are), and keep *handle* for what is dragged.
- **Ring.** A selected point is "ringed" in the docs; a Ring is also a panel shape (`RingSector`, the Ring tool) and an edge Pleats can run along. The first is the odd one: say "circled".
- **Panel** is cloth; **dock** is the window part. The user guide still says "dockable panels" in one place.
- **Shelf** is the rows of tools, and the class `Shelf` also owns the action row and the toolbox. Either the class is renamed (`Toolbars`?) or the docs call all three the shelf.
- **Instance, Offcut, copy.** Three different things: an *instance* shows another panel's edges and follows it (`Instance`, optionally mirrored); an *offcut* is the piece a cut takes away (`Offcut`); a *copy* is an independent duplicate of a panel's layers (`Document::copy`, `PanelCopy`). Not yet checked against the user guide's words.
- **Curve, FreeCurve, Bezier, CubicCurve.** Layers and structs for the same free curve; to be checked.
- **Measure** is a tool on the avatar (`Measurement`, `sim/Measure.h`) and "a length on the table" (`Lengths.h`, `LengthCard`, `SetLength`) is another. Not checked whether the artist can mix them up.
