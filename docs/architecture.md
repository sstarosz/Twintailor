# How Twintailor is built

The modules a user knows, what each part of the code holds and may use, and the rules that must stay true. How the code is
written is in [conventions](conventions.md), what must hold for the user in [requirements](requirements.md), why things are so
in [decisions](decisions.md). A rule that changes is changed here, in the same pull request.

## Core data model

`Document` holds the garment definition. Solid arrows below show containment
in the model. Dotted arrows show references that can cross ownership boundaries.

```mermaid
flowchart TD
    doc["Document"]
    doc --> parameter["Parameter<br/>name, unit, value"]
    doc --> panel["Panel<br/>table position and angle, 3D Arrangement"]
    doc --> seam["Seam"]
    doc --> measurement["Measurement<br/>tape placement, measured length, ease"]
    doc --> avatar["Avatar (optional)<br/>BodySurface and import settings"]

    panel -->|ordered layers| op["OpId + enabled flag + OpData<br/>e.g. Rect, Instance, SetLength, Cut"]
    parameter --> expr["Expr"]
    op -->|numeric fields| expr
    expr -.->|Param| parameter
    expr -.->|MeasurementId| measurement
    op -.->|Instance source| panel
    seam -->|two ordered sides| stretch["SeamStretch<br/>PanelId, two OnEdge endpoints, direction"]
    stretch -.->|PanelId| panel
    stretch -->|each endpoint| edge["EdgeRef + fraction along edge"]
    measurement -.->|SurfaceSpot on a triangle| avatar
```

**Table placement belongs to each panel.** `Panel::at` and `Panel::angle`
locate its local outline on the table. `Panel::arrangement` places it in
3D before simulation. Panning or zooming changes the view. Moving a whole
panel on the table edits its saved 2D placement.

**References let geometry be rebuilt.** An `EdgeRef` names the operation
that created an edge, its role (such as the top of a rectangle), and any
operations through which that edge was further identified. A seam can
therefore follow the same edge when a dimension changes. If an edit removes
the referenced edge, evaluation reports the broken seam.

### Commands, evaluated geometry and saved state

| Kind of data | Types | Example |
| --- | --- | --- |
| Edit request | Document command executed through `Session` and `Editor` | `SetField` changes the expression stored in a layer. The editor records the edit for undo. |
| Authored construction | `OpData` in a panel's ordered layers | A `Rect` keeps its width expression. A later `SetLength` layer can refer to an edge the rectangle created. |
| Evaluated geometry | `evaluate(Document)` produces `Result`, including a `Pattern` per panel, resolved values, seam results and errors | The Table draws the vertices, edges and internal lines at their evaluated positions. |
| Cloth geometry | `ClothMesh` and `Placement` | Meshing produces cloth triangles. Arrangement gives them initial 3D positions, and simulation produces draped positions. |
| Saved scene state | `SceneState`, including an optional `SavedDrape` | A project file keeps panel visibility, participation and the current drape alongside the document. |

For a waistband, the data path is short. A rectangle's width expression
refers to the waist parameter. Changing the parameter preserves that
expression. Evaluation produces the new edge positions, and the same seam
reference still identifies the top edge. The Table displays the outline,
and the 3D renderer displays the arranged or draped cloth.

## Modules

A module is a part of the program that a person uses, and may be spread over several libraries. Its code is the label on issues
and pull requests, the name of its meta issue (which lists the module's issues) and its heading in the
[known limits](known-limits.md). A new one gets a row here, a label and a meta issue together.

| Code | Module | What it covers | Meta issue |
| --- | --- | --- | --- |
| `SYS` | The program as a whole | What Twintailor is, how the parts fit, choices that touch everything | [#485](https://github.com/sstarosz/Twintailor/issues/485) |
| `PAR` | Parameters and formulas | Parameters, formulas, named lengths, size sets | [#486](https://github.com/sstarosz/Twintailor/issues/486) |
| `SHP` | Shapes and lines | Shapes, points, corners, edges, lines inside a panel, curves, lengths | [#487](https://github.com/sstarosz/Twintailor/issues/487) |
| `OPS` | Operations | Cut, split, darts, pleats, creases, scale | [#488](https://github.com/sstarosz/Twintailor/issues/488) |
| `SYM` | Symmetry and instances | Mirror, instances, exact copies, and how seams follow them | [#489](https://github.com/sstarosz/Twintailor/issues/489) |
| `LAY` | Layers | The list of steps of a panel: order, names, groups, on and off, problems | [#490](https://github.com/sstarosz/Twintailor/issues/490) |
| `SEAM` | Seams | Sew, Sew several, seam folds, gathering, closures | [#491](https://github.com/sstarosz/Twintailor/issues/491) |
| `TBL` | The table | Selecting, dragging, snapping, cards and labels in the 2D view | [#492](https://github.com/sstarosz/Twintailor/issues/492) |
| `AVT` | Avatar | The body: its unit, scale, axes and looks | [#493](https://github.com/sstarosz/Twintailor/issues/493) |
| `MEA` | Measuring | Tapes round the body and along the skin, ease | [#494](https://github.com/sstarosz/Twintailor/issues/494) |
| `PLC` | Placing on the body | Arrangement in 3D, wrap, wear order, 3D gizmos | [#495](https://github.com/sstarosz/Twintailor/issues/495) |
| `MSH` | Cloth mesh | Panels into triangles, particle distance, carrying a drape over an edit | [#496](https://github.com/sstarosz/Twintailor/issues/496) |
| `SOL` | Cloth solver | Collision, seams closing, speed, coming to rest | [#497](https://github.com/sstarosz/Twintailor/issues/497) |
| `FAB` | Fabrics | Thickness, weight, stretch, stiffness, friction, colour and texture | [#498](https://github.com/sstarosz/Twintailor/issues/498) |
| `DRP` | Working with the drape | Play, pause, reset, pulling, pins and freezing | [#499](https://github.com/sstarosz/Twintailor/issues/499) |
| `V3D` | The 3D view | Drawing, camera, picking | [#500](https://github.com/sstarosz/Twintailor/issues/500) |
| `UI` | The window | Menus, shelf, docks, keys, messages, Developer dock | [#501](https://github.com/sstarosz/Twintailor/issues/501) |
| `FIL` | Files and safety | Twintailor's own files, undo, recovery, crash reports | [#502](https://github.com/sstarosz/Twintailor/issues/502) |
| `IO` | Import and export | Avatars and textures in; OBJ, later SVG or PDF, out | [#503](https://github.com/sstarosz/Twintailor/issues/503) |
| `SMP` | Samples and guide | Samples and the user guide | [#504](https://github.com/sstarosz/Twintailor/issues/504) |
| `BLD` | Build and tests | Build, CI, tests, benchmarks, releases | [#505](https://github.com/sstarosz/Twintailor/issues/505) |

## The parts and what they may use

| Folder | Holds | May use |
| --- | --- | --- |
| `libs/core/` | The document (parameters, panels, operations, seams, the avatar, the measurements of it), formulas, evaluation to 2D outlines, files, and what every library shares: the vector maths (`core/Math.h`) and finding one of many (`core/Find.h`) | the standard library; to put a saved file on the disk, the system |
| `libs/sim/` | Meshing, arrangement in space, bodies (an avatar's file read in its unit and axes), measuring round them and along their skin (`Measure`), the cloth solver, the garment as OBJ text | `core`, CDT |
| `libs/session/` | One document being edited and everything worked out from it: `Commands` (what can be done to it, each kind in a header and source of its own), `Editor` (changes, refusals, undo, redo), `Simulation` (the cloth's thread; `Threading` says how it runs), `Session` (mesh, arrangement, body, cloth kept in step), `Drafting` (what a gesture on the table or in the 3D view changes, what is selected, and the tool and selection mode in use, from `Tools`), `TableGizmo` (the table's gizmo), `TableCorners`, `TableEdges` and `TableSeams` (the corners, edges and seams as they lie on the table, and which a click or a box takes), `TablePanels` (whether a box takes a panel), `MeasureCommands` (the measurements of the body: made, placed again, renamed, removed), `Lengths` (an outline's lengths and the formulas that set them), `Offers` (the operations a panel can be given from a list), `Locks`, `Samples`, `Autosave` (the recovery copy of unsaved work), `CrashReport` (the log of what is done, and the report of a run that crashed), `CrashDump` (the dump a crash writes), `FrameTimes` (what the window's frames and the cloth's steps take, part by part, for View > Developer) | `core`, `sim` |
| `libs/render/` | The 3D view's drawing with Vulkan through Vulkan-Hpp (`vk::raii`, loaded at run time, no VMA): `Scene` is plain data, `View` (from `OrbitCamera`) says how a picture of one size sees it, and `Renderer` draws the two, with what is in front, into a picture (tests) or a window's `Swapchain`; `sceneOf` turns a session into a scene (its `labels` are words, such as a tape's length, that `Labels` draws flat to the screen in front of it); `Picking` finds what is under the mouse, `Gizmo` is the move, rotate and scale gizmo. Its tests skip where there is no Vulkan | `session`, Vulkan headers |
| `libs/ui/` | The window's parts (Qt 6 Widgets), laid out as Maya is: `MainWindow` owns the session and decides; `Shelf`, `Outliner`, `ParametersPanel`, `AttributeEditor`, `TableView`, `SpaceView`, `DeveloperPanel` only show and report; `run` is the program as it runs. | `session`, `render`, Qt 6 Widgets |
| `apps/twintailor/` | The program, `twintailor`: `--version`, a call of `ui::run`, and what goes into the package; `cli.cpp` is `twintailor-cli`, the program for a terminal: `--version` | `ui`; `cli.cpp` only `version`, which is `core/Version.h` in a library of its own |
| `tests/integration/` | Tests across libraries, and the whole window driven through its widgets without a screen (`QtWindowTests`) | anything |
| `tests/scenes/` | Project files that show one thing each, to open in the window; `SceneTests` opens and plays them all | |
| `tests/benchmarks/` | Frame and step times against baselines (`Perf.h`) | anything |

Never make `core` depend on anything, never put drawing in `core`, `sim` or
`session`, and never put computing in a window: a window shows what the
`Session` holds and hands it what the user did.

### Inside a library

Each library has `include/twintailor/<library>/` (its public headers, the only ones other code may include), `src/` (sources and
private headers) and `tests/`. CMake makes it with `twintailor_library()` from `cmake/Twintailor.cmake`, as
`twintailor::<library>`, and its unit tests with `twintailor_unit_tests()`.

### Adding an operation

An operation is one step in a panel's chain (a `Rect`, a `Cut`, a `Mirror`). Every place it must appear:

1. `Operations.h`: the struct, its `Names` (roles as enums) and the `OpData` variant.
2. `Fields.cpp`: `describe` (label, fields, limits, units), `describeReferences` (what a copy of a panel follows too), and
   `dimensions` if a field is an edge's length.
3. `Evaluate.cpp`: an `apply` that never throws. Its geometry goes in `Shapes.cpp` (an outline a panel starts as), `Curves.cpp` (one
   edge) or `Outline.cpp` (a change of the outline).
4. `File.cpp`: its name in `typeNames`, in the order of `OpData` and never renamed once released, and `extras` if it holds more
   than formulas and references.
5. Tests: `EvaluateTests`, `DocumentTests` (it survives a copy), `FileTests` (it survives saving, with a text of its own) and a
   line in `DrapeThroughOperationsTests`.
6. With a tool: a gesture in `Drafting.h`, reported by `TableView`, with an icon, a hint and an entry in `Shelf.cpp`. Added from
   a list: an entry in `Offers`.

### The cloth and its solver

`sim::Cloth` is one garment's cloth through its life: it is carried over when the
pattern changes, brought back by undo, and keeps the drape of a panel that has no
mesh for a while. How a step is worked out is a solver's, and each solver has a
folder of its own in `libs/sim/src/`, with its own code and memory. The one
there is now is `xpbd::Solver`.

- A solver is given the `ClothMesh`, a `Drape` (where each panel starts, how fast,
  and whether it is draped already), the `Behaviour` and, at each step, the
  `Body`. It gives back where the cloth is and what `Step.h` names: the times of a
  step and what can be watched.
- A solver never includes another solver's files, nor `Cloth.h`. What it may use
  of `libs/sim/src/` is what knows no solver: `Drape`, `Locator`, `Spread`.
- Only `Cloth.cpp` names a solver.

## How data flows

    Document ──evaluate──▶ Result (2D outlines, problems)
                              │
                         sim::meshOf ──▶ ClothMesh ──arranged──▶ Placement
                                                                   │
                                                              sim::Cloth (own thread)
                                                                   │
    session::Session keeps all of it in step with the document ◀───┘
                              │
            a window shows what the session holds, and reports
            what the user did (a session::Gesture or a signal)

- `core` turns a document into outlines, from scratch, every time.
- `sim::meshOf` makes the mesh from those outlines alone, but for frozen panels: they keep the particles they have in the
  mesh before.
- The open document is changed through `session::Session`, by commands; its
  `Editor` does the work, and `Session` works out again only what a change
  touched (version numbers, see Performance).
- `TableView` and `SpaceView` report gestures; the docks report what was
  typed or clicked. `MainWindow` decides what that changes, through
  `session::Drafting` and the session's commands.
- What the views need worked out (picking, the gizmo, lengths, locks) lives
  in `libs/render` or `libs/session`, where it is tested without Qt.

## How to think about each library

The picture to have in mind before reading the code. The numbers in brackets are the old records with what was measured, and
what was tried and failed; [decisions](decisions.md) says how to read them.

**`core`: a panel is one closed outline, walked counter-clockwise.** Each layer takes the outline and hands on another. There is
no list of holes: a dart inside a panel, or the hole of a ring, is reached by a slit that the outline goes in and out by (0092).
Edges and corners are named by the layer that made them, so a seam finds its edge again after a change. Pleats only add cloth
and folds; what is drawn across them later is the line as worn, and zigzags on the flat panel (0065, 0066).

**`sim`, the mesh: everything becomes particles, triangles, creases and stitches.** The solver never hears of a dart, a pleat or
a hip line. Both edges of a seam get the same number of particles, one for one. A seam sews only what shows: cloth folded away
is skipped, and the layers of a pleat are sewn under it (0073, 0078).

**`sim`, the solver: move freely, then correct.** Each sub-step lets the particles fly, then puts right lengths, bends, folds,
stitches and cloth against cloth, and last the body, which always wins. From this follows most of what surprises:

- A correction reaches one particle further each time, so finer cloth needs more sub-steps. Too few make the cloth stretchy, and
  it comes to rest elsewhere (0127).
- Two rules that want different distances for the same particles never rest: the cloth trembles or creeps. So layers, stitches
  and folds share one distance, and beside a fold cloth asks only for the room the fold leaves (0103, 0141).
- Moving a particle gives it speed. A push out of cloth or body must not, or the cloth is thrown (0103, 0143, 0160).
- Friction comes once, at the end of a sub-step. Between the corrections it turned skirts round the waist (0103).
- Being sewn and being worn are two states, with rules of their own, for each garment by itself: while it is sewn, its pieces
  are held up and do not stretch (0121, 0133).
- Cloth is kept from going through cloth, not brought back by it. Once it is through, how near the two are does not say which way
  is out. That comes from which garment is worn over which, or from the smaller part that a crossing cuts off (0131, 0160).
- The order of the corrections changes the drape a little. Panels share no particle, so they run side by side with the same
  result; a large panel is cut into strips, as many on every computer (0111, 0114).

**`sim`, the body: a grid of distances to the skin,** not its triangles, as an avatar may have two million. A particle leaves by
the nearest skin, also when that is the wrong side of an arm. Between the particles, planes keep round skin under flat
triangles (0120, 0143, 0161).

**`session`: a document, and what was worked out from it, each with a version number.** Undo swaps the document and hangs the
drape that was kept for it. The cloth has its own thread, which stops once nothing has moved 0.05 cm in a second (0086).

**`render`: a scene that never changes once drawn, and a view of it.** Turning the camera makes a new view, not a new scene (0037).

**`ui`: shows and reports.** If a widget has to work something out, that belongs in `session` or `render`.

## Rules that must stay true

### The document

- **The document is a value.** Copying it is an undo snapshot. Every change
  goes through a verb of `Document`; reading gives `const` access. What is big
  and never changed in place (the avatar's mesh) is shared by the copies.
- **Typed handles, never names.** Things are named by `Param`, `PanelId`,
  `OpId`, `SeamId`, `EdgeRef`, `CornerRef`, `LineRef`, `OpRef<T>`, never by
  text or bare indices. Strings are for people to read.
- **One file holds the whole scene.** What a pattern needs is saved in its
  file, never as a path to another file: the avatar's mesh is part of the
  document (`Document::setAvatar`), and putting on another is an undo step.
- **The document holds only what a file gives back.** An avatar larger than a
  file holds (`mostOfAnAvatar`) is refused (`session::SetAvatar`).
- **A file is saved whole or not at all**: written beside the old one, put on
  the disk, then put in its place (`writeFile`). Its last line is `end`, and a
  file without it is not opened.
- **How the scene is left is saved, but is not the document.** Hidden,
  deactivated and frozen panels, hidden seams, the body hidden or see-through and the
  drape are `SceneState` (`core/SceneState.h`): saved in the file beside the
  pattern, never an undo step, and a change of it counts as unsaved (the
  title's "*"), as a change of the document does.
- **Unsaved work follows into a recovery copy** after every finished change
  (`session::Autosave`); an
  unfinished edit and cloth in motion wait. In that copy, and nowhere else, the
  avatar is in a file of its own.
- **The file format is held in place by kept texts** in
  `core/tests/FileTests.cpp`, each read and written back to the letter. Files
  that were saved keep opening, the texts are never changed, and a new kind of
  line gets a case with a text of its own.
- **Fields have a contract.** Every formula field is listed in
  `core/Fields.cpp` with its `Limits` and its `Unit`; evaluation reads values
  through that table. A new field without limits is a bug.
- **Units are shown everywhere.** The window shows `formatValue` ("26 cm",
  "25°", "66.7 %") and reads what is typed with `parseValue` (a bare number is
  in the field's unit); a parameter carries its unit too.

### Computing

- **`evaluate`, `sim::meshOf`, `sim::Cloth` never throw** for a problem of the
  pattern. Problems are reported where they are (`Result::errors`,
  `SeamResult::problem`, `PanelMesh::problem`). Document verbs throw only for
  an unknown handle. Errors a caller must handle come back as
  `std::expected<T, std::string>`.
- **Running out of memory is told, and nothing is left half done.** `evaluate`
  says it in `Result::outOfMemory`; `meshOf` and `Cloth` let `std::bad_alloc`
  through. A change is refused then, and undo, redo and opening change
  nothing. `session` and the window catch it where nothing is half done.
- **`core` recomputes from scratch.** No caches, dirty flags or threads in
  `core`. `session` keeps results and works them out again only when their
  inputs change.
- **Ownership is plain.** Results shared beyond one call are immutable
  snapshots in a `std::shared_ptr<const T>` (the mesh, the outlines). A
  pointer or reference handed to a function is for that call only; no class
  keeps a raw pointer to something another class owns.
- **The simulation counts in cm, seconds and grams.**

### Editing

- **An action is a command** (`session/Commands.h`): a struct that
  holds all it needs. Every change of the pattern, a panel's place and the
  avatar is one, and so are pulling the cloth and Reset. New actions are
  commands.
- **`run` is one undo step; several changes are one in an edit.** `begin`
  opens it, `run` adds to it, `preview` takes the place of the preview before
  (what follows the mouse), `commit` keeps it and `cancel` takes all of it
  back. One edit is open at a time, and anything else that changes the history
  ends it, so a forgotten edit cannot gather later changes. A drag whose edit
  was ended is over until the next begins.
- **A drag leaves one change.** A command says the whole change
  (`MoveCorners::by` is all of a drag) and each preview takes the place of the
  one before: the table and the 3D view show the result as it goes, while the
  layers get the difference from where the drag began to where it ended, never
  one for each mouse move, and the history gets one step. A window may also
  draw what is coming itself and run the command once, on release; what such a
  picture needs worked out comes from `session`.
- **Only `session::Session` changes the open document**, by the commands it
  runs, undo, redo and opening another: it hands its editor out for reading, so
  it sees every change. `Editor::change` (any change at all) is for tests,
  which reach a session's through `tests/support/Change.h`.
- **Nothing is kept for the whole process but where a crash dump goes**
  (`session/CrashDump.h`): Windows hands whoever catches a crash nothing of the
  caller's. Everything else has an owner.
- **What changes the work is noted before it is done** (`Session::note`,
  `session/CrashReport.h`), for the crash report: the session notes its
  commands and what else it does, a window what it does outside it, as saving.
  A note holds no name of a panel or of the user's files.
- **A change is made on a copy of the document** and taken only if all of it
  can be done. It is refused, with why, if it adds a problem, unless its rules
  say `IfItBreaks::Allow`. Even then, an operation on the table that is refused
  adds no layer: a layer the change adds that does not work itself refuses the
  change. Only a layer added from the list (`IfItBreaks::Unfinished`) is added
  with a problem, until what it needs is chosen. Moving panels is `Touches::PlacementOnly`, so
  nothing is evaluated again; a change to the measurements is
  `Touches::Measurements`, which evaluates again only if a formula used a
  measurement that is now another length or gone.
- **What a formula drives is locked** in the viewport (`libs/session/Locks`).
- **On a symmetric panel** (mirrors applied last), what is done on a mirrored
  side is done on the drawn side, the mirrored way (`drawnSide`,
  `acrossTheMirrors`).
- **A card on the table is a `Card`,** which has the look, the buttons and what
  Enter, Escape and a click elsewhere do. It never covers what it sets: every card is put by
  `TableView::placeBeside`, which is given the thing the card sets (a dart, a
  point) and moves the card to another side of it where the view's border
  would push the card over it. A new card passes what it sets, and is added to
  the test "a card on the table never covers what it sets".
- **A button is one of three, made one way.** On the shelf and its two bars, a
  `QAction`; small, in a row of a dock, `smallButton` (`libs/ui/src/Icons.h`);
  on a card on the table, one made by `Card::addButton`. Every
  button lights under the pointer and is faint when switched off; the tests
  "every kind of button is lit under the pointer" and "a switched-off button
  looks switched off" sweep them. Menus, tabs and tree rows light the same way
  from the app's style sheet, and a layer's whole bar and a seam card's line
  light and take a click.
- **A number is typed and pulled in a `ValueField`,** never in a plain line
  edit: it reads the number with or without its unit, in every `Unit`, keeps
  the unit in sight while a bare number is typed, selects the number without
  its unit on a click, Tab or a double-click, and is pulled sideways. It is
  filled with `show`, not `setText`, or it cannot be pulled. A new
  `Unit` is added to the test "only a plain number in the field's own unit is
  dragged from what is typed".
- **A number that several selected things take together has a `ValueLine`**
  under its field, filled with `showValues`, which fills the field as well.
- **A dart's seams go and come with it.** Removing a dart takes the seam of
  its legs away; switching it off keeps that seam in the document, where it
  sews nothing and its card stays in the Seams list, grey, so that no row
  under the pointer moves. Both put the ends of the seams over its edge back
  on the whole edge (`unsewDart`); switching it on makes them as when it was
  put (`sewDart`). A seam over the edge stays sewn through all of it; the
  test "a seam over an edge stays sewn whatever is done with a dart in it"
  sweeps the cases.

### Placing and the cloth

- **Placement is not shape.** A panel's place on the table, its angle and its
  `Arrangement` in space never change its outline.
- **The table and space are separate.** A panel gets its place in space once,
  when it first has an outline (`session::Editor`, `sim::firstPlace`); after
  that, moving or turning it on the table does not move it in space.
- **Panels grow away from their seams.** An arrangement places a panel by its
  anchor (`Arrangement::anchor`); when the outline changes, the editor moves
  the anchor with the sewn edges that kept their length, and the draped cloth
  is carried over by the same anchor. A sewn edge or a crease that a change moves
  in the panel keeps its place in the drape, and the cloth between shares the new
  width; only a free edge grows outwards. An edge that a point, a dart or a cut divides keeps its
  place as a whole, all its pieces one after the other (`EdgeParticles::whole`), and pleats that come or go
  are laid folded over the cloth that hung there (`spotsBefore`). A new operation gets a line in
  `tests/integration/DrapeThroughOperationsTests.cpp`, which does each to a garment that hangs. A moved anchor is a change of shape,
  never a reason to place the cloth again. A shape dragged by hand on the
  table (`Grows::WhereDragged`) keeps its own coordinates instead.
- **A change pauses the cloth**: every command
  and preview, undo, redo, and what takes part. `Session` does it, in one place;
  a window only shows it. Pulling the cloth is no change.
- **Draped cloth keeps its weight and friction** while new seams close
  (`sim::Cloth::draped`); the drapes kept for undo and the file say which cloth
  is draped. Of the rest, only pieces sewn to each other are held up, until their threads are drawn in.
- **Nothing starts a panel's cloth again but Reset** (of some panels only, too: the others keep their drape), and another avatar. A
  panel moved in space takes its drape along (`sim::Motion`); undo and redo
  bring the drape back (`Session` keeps it per `Editor::step`, for states they
  can come to, the newest 64), an avatar's
  drape too; an opened file hangs its saved drape. A panel with no cloth for a
  while (`PanelMesh::problem`) keeps its drape in `sim::Cloth` and takes it
  back. Pulling the cloth and Reset change no document, and each is an undo
  step of its own (`Editor::addStep`): a state that Reset left with no cloth
  comes back with none.

### Performance

The budgets and the measured times are in
[`benchmarks.md`](benchmarks.md).

- **Never work something out every frame that has not changed.** `Session`
  makes the mesh again only when `Editor::meshVersion()` moves, and while a drag
  changes only how the outlines are meshed (`Touches::MeshOnly`), only when it
  stands still or is let go; and a 3D
  view redraws only when `Session::sceneVersion()` or its camera changed.
  Anything new that a 3D view shows must make it go up when it changes.
- **A 3D scene is sent to the graphics card once.** A view makes a
  `render::Scene` when what it shows changed and does not change it after it is
  drawn; the camera and the gizmo are handed over beside it.
- **The interface never waits for the cloth.** It runs in
  `session::Simulation` on its own thread; nothing else touches it.
- **Hot loops are written for speed:** no allocation per step or per pixel,
  flat arrays, what does not change within a step worked out once before it.

### Testing

- **Render's tests run under Vulkan's validation layers too**, where the SDK has them, and any report fails them: a picture
  that looks right does not say that Vulkan was used right.
- The rest is in [conventions](conventions.md#tests).
