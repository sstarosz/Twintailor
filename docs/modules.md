# Modules and their codes

Every part of Twintailor that a person uses has a short code. A module is a
part of the program, not a library: one module may be spread over `core`,
`session` and `ui`. The code is used wherever something belongs to the module,
so that one search finds all of it:

- **Labels** on issues and pull requests: `SEAM`.
- **Meta issues**, one for each module, such as "[SEAM] Seams". It has the
  labels `SEAM` and `meta`, no milestone, and a list of the module's issues.
- **Known limits**, which are grouped by module in
  [known limits](known-limits.md).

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

An issue may have two codes, when it changes two modules; it is then in both
lists. A new module gets a row here, a label and a meta issue together. A code
is never used again for something else.

Why there are modules, and why these:
[decision 0105](decisions/0105-modules-have-codes.md).
