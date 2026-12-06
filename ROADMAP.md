# Roadmap

Small steps, each useful on its own. Within a group they are in the order I
would do them. Sizes: S is an evening, M a weekend, L more than that. A
number like #54 is a GitHub issue, and the milestones "0.2", "0.3" and
"0.x" (after 0.3) on GitHub hold the issues of each version. GitHub says what
is open; this file says why and in which order.

## Where it stands (30 November 2026)

Patterns, formulas, seams, instances, the drape on an avatar, and the Qt
window with its Vulkan 3D view all work. A skirt, a T-shirt body and a pair of
trousers can be made.

0.1.0 is tagged: a zip to download, under the MIT licence, and a garment can
be taken out of the program as an OBJ file. 0.2 is about drafting on the
table, with five target garments as its goal; placing on the body and the
cloth follow in 0.3.

## 0.1 - the first release

**The aim:** someone who is not me downloads a zip, makes a garment on their
own avatar, and takes it into Blender or Maya without losing work. Everything
else waits for 0.2: each feature added before 0.1 delays what other people's
use of it would teach.

In pull requests, in this order:

| PR | What | Issues | Size | Why this order |
| --- | --- | --- | --- | --- |
| 1 | **Trousers sample, benchmarks to trust.** A seventh sample and example: front, back, a mirrored instance, waist and ankle by Set length. The benchmarks pass on an unchanged `main` on my machine, or the reason is known | #88, #57, #68 | S | Everything after it is measured and tried on the trousers |
| 2 | **Real frame times.** A View switch that shows, in the real window, the time between shown frames, the time of `tick` and of painting, the cloth step and the particle count | #56, #28 (closes #41) | S | Decides what PRs 3 and 4 work on |
| 3 | **Frames at the screen's pace.** The window ticks once for every picture of its screen, not every 16 ms, and the table is painted only when what it shows changed. On the 240 Hz screen a panel carried in 3D goes from 16 ms a frame to 4 ms; the table's painting was 2-4 ms, so repainting only part of it (#58, #59) waits for 0.2 | #41 | S | PR 2's numbers named it: the work in a frame was small, the frames came too seldom |
| 4 | **A faster cloth at 2 cm.** A step asks the body only where the cloth may touch it, and the search for cloth touching cloth is cheaper: the trousers' step from 12.6 ms to 9.5 ms, the drape the same. That is within the 16.7 ms a step may take, so a preview quality with fewer sub-steps and a particle distance from the panel's size wait until a garment needs them. The solver on several threads is 0.2 (#104). Then pulling the cloth: it keeps the clock's pace while pulled and carries on at once when let go, and a paused cloth moves as soon as it is held | #54, #107, #106 | M | The cloth's speed is felt on every garment |
| 5 | **Fitting the trousers.** A see-through body (View menu and the body's row); a mirrored instance of a panel at one side of the body stands in space mirrored from it, so the second leg drapes without arranging it by hand | #53, #69 | S | The last of the trousers list |
| 6 | **Fixes from 25 November.** Scaling a rectangle in 3D keeps its middle where it is, as on the table; a change of wrap bends cloth that is already draped, keeping how it hangs; with the cloth paused, a drag in 3D moves the selected panel (Move) instead of pulling it and running the cloth, which is for a playing cloth or the Pull tool. Then, found on the way: the 3D gizmo follows the draped cloth | #94, #93, #92, #115 | M | Bugs met in ordinary work, better gone before anyone else meets them |
| 7 | **Never lose work.** Ask before unsaved changes are lost (closing, New, Open, a sample), with "*" in the title. One file holds the whole scene and opens as it was left, on any computer: the avatar itself, the draped cloth, what is deactivated and hidden, and the body's looks. A save that fails leaves the old file, names may use any letters, and unsaved work is copied now and then and offered again after a crash. A file written by 0.1 must open in every later version, held by the texts kept in `FileTests` | #87, #26 (the avatar), #86 | S | Other people's work is at stake from now on. The file holds the avatar before its format is promised |
| 8 | **Export OBJ.** File > Export OBJ… writes the garment as it hangs (as it is arranged if it was not simulated), in the avatar's units so it lines up with the character, one group per panel, the pattern as it lies on the table as UVs, normals smooth across closed seams. Hidden panels are left out | #85 | M | Without it the garment cannot be used anywhere else |
| 9 | **A first user is not left stuck.** Say when a seam could not close, on its card and its lines in 3D, and what to do. Sew the way the clicks say, so that a seam is not reversed by surprise. Parameter names show their start. A copy keeps the turn of the panel it copies. Found on the way: on pieces that do not fit, the cloth mostly stretches and the seam closes, so telling the user of a misfit needs more than the open seam (#129, in 0.2) | #14, #11, #75, #62 | M | A seam that silently stays open is the worst first impression |
| 10 | **The release.** The MIT licence, and the notices of what the zip ships (Qt under LGPL 3, CDT under MPL 2.0, the MSVC runtime, the avatar). Help > About and `twintailor --version`. A tag `v0.1.0` makes CI build and test, install into a folder, start the installed program once, zip it, and draft a GitHub Release; I publish it. `CHANGELOG.md`, and a README part for users: Windows 10 or 11 (x64), a graphics card with Vulkan 1.1, how to start, a first garment on the trousers sample | #84, #83, #82, #81 | M | Last, so the first zip has everything. The `LICENSE` file goes in at once, though: the code is public already, and without a licence nobody may use it |

**Also before the tag**, found or put off while PRs 1-10 were made:

- Done: avatar import options. After choosing an OBJ file a dialog sets the
  file's unit, a scale (or the body's height), the up axis and the facing,
  filled in with a guess, and the 3D view shows the body as it is chosen. How
  the file was read is kept in the pattern, so that the garment is exported in
  the file's units and axes. A large avatar is read and made ready for the cloth
  in a second or two instead of most of a minute, with a progress bar at the
  bottom of the window; the cloth plays on it as smoothly as on a small one;
  and every file dialog starts in the folder last used (#121).
- Done: the window benchmark's row for a running cloth no longer depends on how
  long Windows sleeps: frames with new cloth and frames without are timed apart
  (#109). On 27 November the benchmark passed on an unchanged `main` three times
  in a row on an idle machine (#116); why it failed on 26 November is not known.
- Done: hardening, so that bad input and errors do not lose work. A panel of a
  size out of all reason is refused before any memory is taken for its mesh
  (#152). A file with a number that is not a number, or a particle distance
  outside its limits, is not opened, and its line is named (#150). A failure of
  the work on another thread (the avatar, the mesh, the cloth, a recovery copy)
  is said in the help line; any other error the program cannot handle writes the
  recovery copy at once, says so and closes (#151).
- Done: housekeeping. The tools a release is built with are named exactly, the
  Vulkan SDK by number and each action by commit (#162), and the zip holds
  `twintailor.exe` at its top (#160). The icon and the program's file
  properties are for 0.2 (#161).
- Done: the program has its name, Twintailor, in the window, the files, the
  release and the code. A formula's teal is now #39C5BB.
- Done: three window fixes from my notes. The mouse wheel passes over a list
  without changing it, until the list is clicked (#145); a Set length's card
  fits the dock, naming the corners it keeps in few words (#144); Enter and
  Escape in a parameter's name leave the box (#143).
- Done: Save no longer fails now and then because the file is held for a
  moment. Replacing it is tried again for about half a second, in Save, the
  recovery copy and Export OBJ (#166).
- Done: every change is a command, only the Session runs them, and Reset can
  be undone ([decision 0027](docs/decisions/0027-every-change-is-a-command.md)).
- Done: the recovery copy follows every change, so a crash loses little, and a
  run that did not close properly leaves a crash report on the user's computer,
  with the last actions, the error and, for a crash, a dump; each release keeps
  its debug symbols
  ([decision 0028](docs/decisions/0028-recovery-copy-after-every-change.md)).
- Done: every library was reviewed, simplified, put under clang-tidy and split
  into clearer files, and the faults found are fixed (decisions
  [0029](docs/decisions/0029-clang-tidy-on-core.md) to
  [0041](docs/decisions/0041-clang-tidy-on-the-window.md)). The window is a
  library, `libs/ui`.
- Done: the release workflow makes a draft from a tag (tried up to
  `v0.1.0-rc3`), and a zip started on another PC (#82; that PC has Vulkan and
  developer tools).
- Last, the release's own pull request, when all of the above is done: the
  changelog and the README's part for users read again and brought up to date
  (#81), and 0.1 marked done here.

**Before the tag**, checked by hand on the 4K display:

- Done: Alt pressed during a number drag does not open the menu bar (#6).
- Done: Space and the tool keys typed into a field, a parameter's name, the
  Outliner's rename box and the box for a length on the table do only that. A
  test sends them as the system does (#33).
- Done: the window looks right after the Cloth tab change (#30).
- The zip, unpacked on a Windows PC that never built the project, starts,
  opens every sample, and drapes the trousers on the shipped avatar and on
  another OBJ. The exported OBJ opens in Blender with its UVs.
- `docs/known-limits.md` is read through once more, and each one is still true.

**0.1 is out when** all of the above is done, the tests pass in CI, the
benchmarks pass on my machine, and the Release is published.

## 0.2 - drafting on the table

**The aim:** a fitted garment is drafted by hand on the table, without
writing code, and stays parametric: a changed bust or waist is followed by
every piece. The docks only show and fine-tune. Why this aim, and what it
leaves for 0.3, is in
[decision 0042](docs/decisions/0042-0-2-is-about-drafting-on-the-table.md).

**0.2 is out when** the five target garments below can be drafted on the
table, each is an example and a sample, and the steps they needed are done.

### What drafting by hand found

I drafted stockings and a shirt by hand in 0.1.0. A pattern cannot be judged
on a drape that moves by itself, and the stockings do not go round a leg, so
these come into 0.2.

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 20 | **Done.** **A drape that stays put:** any change in 2D or 3D pauses the cloth; draped cloth keeps its weight and friction, so that it can be sewn in stages; a panel under the floor or moved into the body is not thrown out of it | M | #137, #260, #259 |
| 21 | **Done.** The Attribute Editor holds still: a closed section moves up, and switching a layer does not shift the list | S | #257, #256 |
| 22 | **Done.** A stocking drapes. A gently tapered panel wraps all the way down. Reset works on the selected panels only. The ground can be switched off | M | #212, #258, #251 |
| 23 | **Done.** A point keeps a seam whole, and several edges are sewn to several in one go (Sew several, Shift+S), part of an edge too; a seam is sewn straight unless an edge is turned, edges of one panel that meet are sewn in the order round the outline, a notch shows which way every edge runs, its two sides are blue and green with the pieces sewn to each other told apart, the seam being sewn shows in 3D, and a seam is changed after it is made ([decisions 0061](docs/decisions/0061-which-way-a-seam-runs-is-chosen-not-guessed.md), [0063](docs/decisions/0063-a-seam-is-sewn-straight-unless-turned.md)) | M | #96, #252 |
| 24 | **Partly done:** the body is measured round and along the skin, the measurements are kept and drawn on the body with their lengths, and a formula can use one. Still to come: a line across a panel sets its width at a height | M | #250, #249 |

### The target garments

Each becomes an example in `examples/` and a sample in File > Samples, when
the steps it needs are in.

| # | Garment | Size | Needs steps | Issues |
| --- | --- | --- | --- | --- |
| T1 | **Thigh-high stockings:** a leg shaped by points, a top band as long as the leg's top | S | 20, 22, 2, 23, 24 | #229 |
| T2 | **A pleated skirt:** twelve panels whose tops fold to a third, fold lines in place, a waistband as long as the waist | M | 2, 12, 13 | #228 |
| T3 | **A shirt:** front and back with waist darts, a front placket, set-in sleeves whose cap fits the armhole, cuffs, a collar stand as long as the neckline and a collar | L | 9, 10, 11, 12 | #227 |
| T4 | **A cropped jacket:** open fronts, a back with a V-shaped hem, set-in sleeves, lapels and a collar | M | 8, 9, 12 | #226 |
| T5 | **The school uniform:** T1 to T4 on one avatar as one sample, parametric from one set of measurements | M | T1-T4 | #225 |

### Working on the table

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 1 | **A card for each drawing tool.** The length bar becomes a card that every tool uses: Rectangle (width, height), Circle (radius or diameter, sweep), Ring (inner length, fullness, depth). Numbers with units and formulas; Enter keeps, Escape takes it all back. A number typed during a drag sets that distance exactly | M | #242, #241, #21, #22, #38 |
| 2 | **Cards for the other tools, and the last step adjusted.** Point (where on the edge, as a fraction or in cm from either end, and several points at once), Curve, Line, Mirror, Cut, Scale. After a click the card stays to change the step just made, until the next action | M | #240, #134, #133 |
| 3 | **Exact moves.** Guides to snap to while dragging, a gizmo on the chosen corner, its place typed in cm, and the readout names the axis a corner is held to | M | #141, #204, #203, #202 |
| 4 | **A right-click menu.** A right-click on an edge, a corner or a panel offers what can be done there (add a point, curve, length, mirror, sew, dart) | M | #239 |
| 5 | **Smaller things on the table:** a whole ring has no line across it, a paste follows the pointer, instances stand out from the background, the shelf shows what the pointer is over, F frames the selection, a panel's name is not hidden under a length, long names end in "…", Delete on a shape's corner opens its layer, number fields drag past the screen's edge, the shelf gets room for the new tools | M | #138, #142, #135, #140, #207, #35, #126, #61, #5, #196, #32, #255 |

### Shapes that behave

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 6 | **No impossible outlines, and lines that follow.** An outline that would cross itself is refused, as any change that breaks a panel is. Internal lines drawn before a corner moves follow it | M | #190, #199 |
| 7 | **Locks and instances.** The ends that a formula's length places stay locked after a point is added. A Set length starts at the edge's own length. An instance is an exact copy or a base for its own edits. Scaling a panel leaves its instances in place, and an instance of a turned panel is turned | M | #198, #197, #192, #117, #127 |
| 8 | **A piece becomes a shape of its own.** A piece cut from a panel can be drafted further by itself (the lapel cut from the jacket's front). The design is agreed first, since decision 0030 ties a piece to its cut | M | #209 |

### New ways to draft

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 9 | **Partly done:** an edge's length is named (the edge mode, then Measure) and changed on the table or in Parameters alike ([decision 0060](docs/decisions/0060-an-edge-length-can-be-named.md)). Every edge shows its length on the table, and selected edges their total. Still to come: one panel following another's edges (with step 12), the two sides of a seam compared, a free curve given a length. **Measure, and use what is measured.** The length of any edge, a free curve too, and of several edges together (a neckline in four parts). The two sides of a seam compared. A formula can use an edge's length: a sleeve cap as long as the armhole plus ease, a collar stand as long as the neckline | L | #238, #237, #200 |
| 10 | **Darts:** a V into an edge, and a diamond inside a panel, as an operation and a tool. Their width and length are numbers or formulas | M | #100 |
| 11 | **Curves and lines of several parts.** One edge shaped by a smooth curve through several points (an armhole, a neckline). Internal lines with free points and curves (lines between any two places, inside a panel too and from the end of another line, are in; arcs for lines, with a cut that leaves the curve, are in too; the distance between two points of the outline, typed on the table, is in too; free curves, sewing to a line, construction lines are next). A mirror across an internal line | M | #236, #235, #234 |
| 12 | **A band along an edge:** a panel one of whose edges follows another panel's edge or edges, at a width: a collar stand, a waistband, a cuff, a placket, a lapel's facing. A band drawn by hand is sewn round a neckline or a waist with Sew several (step 23); the band made and sewn in one go is still to come | M | #233 |
| 13 | **Done.** **Pleats:** knife and box pleats spread along a straight edge with the Pleats tool, their count, depth and way set on a card by the edge. The panel widens by the pleats, their folds are drawn, a seam on the edge sews it folded, and in 3D the pleats start pressed at the edge and open towards the side across. A hip line fits them to the hips, and then they are pressed shut all the way down in 3D, their hidden layers flat behind the face and their folds turned round, on rows of particles of their own (#316) ([decision 0064](docs/decisions/0064-pleats-widen-a-panel-along-a-straight-edge.md)). A split through pleats leaves them to both pieces, which fold as the whole did, their folds as round next to the cut: a plain line down a pleat's inner fold and a split put a piece of another cloth into the pleats, its seam hidden inside them ([decision 0067](docs/decisions/0067-a-split-through-pleats-leaves-them-to-both-pieces.md)) | M | #232, #304, #316 |
| 14 | **Construction lines set by measurements:** waist, hip, bust and knee lines and the grain line, at heights in cm, with points put on them | L | #99 |
| 15 | **Smaller operations:** a circle stretched one way is an ellipse; an arrow shows which way a panel will grow before a parameter changes it. A pen tool that draws an outline point by point, if step 0 shows that a rectangle and its points are not enough | M | #132, #231, #230 |

### Seams, as far as the targets need them

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 16 | **Done:** selection modes on the table ([decision 0047](docs/decisions/0047-selection-modes-on-the-table.md)), for panels, corners, edges and seams. A click or a box on the table chooses seams, and Delete removes them. The Attribute Editor shows their cards, pointing at a card lights its edges, and a card removes its seam or switches it off. Selected edges are sewn, curved, given a length or mirrored across by the tool's key. A corner of any panel is selected and dragged at once | M | #80, #79, #78, #9, #254, #253, #201, #271 |
| 17 | Copies come sewn, and Sew as source leaves an edge that is sewn elsewhere alone. The selected panels are hidden or deactivated with a key, for a table that holds a whole outfit | S | #72, #70, #77 |

### Never lose work

These come first when they collide with anything above.

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 18 | **Done.** **Crashes and files.** A failing mesh does not end the program. An avatar or a pattern too large for memory is refused, not a crash, and running out of memory leaves the panels as they were. A file cut short is reported. A long chain of parameters cannot overflow the stack. A huge avatar saves a file that opens. A power cut during a save keeps the old file | M | #193, #157, #194, #155, #154, #147, #215 |
| 19 | The window tests stop crashing as the program ends, and the Attribute Editor is tested with every section open | S | #165, #36 |

### Also in 0.2

- The program's icon, and its name and version in the file's properties
  (#161).
- If the table is slow with a whole outfit on it, measured with View > Frame
  times: repaint only what changed, and square caps on thick lines (#58,
  #59).

**Order:** 20, 21, 18, 16, 22, 1, 6, 2, 23, 24, T1, 3, 4, 9, 10, 11, 12, T3,
13, T2, 14, 7, 8, T4, 17, 5, 15, T5. Step 19 goes with the first window step,
and step 5's issues fill gaps between the larger steps.

## 0.3 - placing and cloth

**The aim:** a garment drafted in 0.2 goes onto the body without detours,
and the cloth is quick and can be held and tuned. These are the steps of the
old 0.2 that are not about drafting. What users of 0.1 and 0.2 report comes
first and may push steps out.

### Placing and fitting

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 1 | Alignment points on the avatar (chest, waist, hips, sides, shoulders, arms, legs): one click puts a panel there instead of seven numbers | M | #90 |
| 2 | Pins: click particles in 3D to hold them while the rest drapes. Freeze a panel: it keeps still and cloth rests on it | S | #211 |
| 3 | Several panels selected in the 3D view and the Outliner, as on the table; the scale gizmo's point chosen; F frames the selection in 3D | M | #89, #139 |
| 4 | A deactivated panel in front does not stop the cloth behind it being pulled | S | #76 |
| 5 | A copy or an instance of a draped panel starts with its source's drape, mirrored for a mirrored instance. A copy keeps its wrap and turn in space | M | #91, #128 |
| 6 | Stretch shown as colour on the cloth, to see where a garment is tight, and a word when the pieces do not fit though their seams closed | M | #129 |
| 7 | Avatars that are not one closed surface (game characters, scans); the avatar can be removed, and read again with other settings without loading it again; a detailed avatar does not make the file huge | M | #119, #146, #148 |

### A cloth that is pleasant to work with

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 8 | The solver on several threads: finer meshes at the same speed | M | #104, #29 |
| 9 | **Partly done:** the fabric has a row of its own in the Outliner; its thickness is saved in the file and undone, the 3D view draws the cloth that thick, layers that touch and pressed pleats follow it (#307), and a thicker fabric bends less easily (#315). Still to come: presets (cotton, denim, jersey, silk) and weight, stretch, bend and friction of their own, saved in the file; the thickness given to an exported file | M | #307 |
| 10 | Cloth resists folding across a seam as it does inside a panel | S | #74 |
| 11 | The particle distance of all, or the selected, panels at once; dragging it does not mesh again on every move | S | #24, #23 |
| 12 | Back to the start of the simulation with the pattern kept, easy to find | S | #136 |
| 13 | The cloth's faults: one particle moving fast for ever; the trousers' widened ankle bunching between the legs; a panel changed on the table showing in 3D more slowly than it did | M | #206, #208, #221 |
| 14 | Layers of cloth that stay apart (the targets of 0.2 worn together), and pressed pleats that open a little where they are pulled | L | #248 |

### Seams, the window and taking a garment out

| # | Step | Size | Issues |
| --- | --- | --- | --- |
| 15 | Tell seams apart: uneven seams in orange on the table and in 3D, rows in the Outliner that name their edges; move one side of a seam to another edge | M | #10, #12, #13 |
| 16 | The window opens as it was left; one key folds the docks away; the window is checked with a screen too | S | #37, #27, #34 |
| 17 | A panel with no cloth says why without the cloth mesh shown; a 3D view that can no longer draw says so | S | #158, #156 |
| 18 | Export options for OBJ: panels as separate objects or one, seams welded or not; only the selected panels | M | #124, #125 |

## After 0.3

Sorted for clothes for 3D characters. The order between these groups is
decided when 0.3 is out; their issues are in the milestone "0.x".

### Patterns and seams

| Step | Size | Issues | Why |
| --- | --- | --- | --- |
| Seams along part of an edge, and one edge to several: the seam itself, and sewing one edge to several in the Sew tool | M | #15: #98, #97 | A waistband sewn to twelve pleats without splitting it, sleeves into armholes, collars, gathers in one place. Moves into 0.2 if the targets are too slow to sew without it |
| An instance's seams worked out from its source, not copied once. With the step above, since both change what a seam is | L | #71 | Nothing baked in |

### Trims and hard parts

What the target garments of 0.2 wear besides cloth panels. Wanted, after
0.3, since 0.2 drafts the panels and 0.3 makes layers and pleats hold.

| Step | Size | Issues | Why |
| --- | --- | --- | --- |
| Binding and piping: a narrow strip that follows one or more edges (a jacket's front and hem, a lapel, a belt's edges), sewn on or shown as a line in its colour | M | #247 | Trim on a jacket's edges is part of its look; a strip a few mm wide is too narrow for the cloth's particles |
| Hard parts: a buckle, buttons or a badge as a rigid mesh fixed to a place on a panel, carried by the cloth and not simulated as cloth | L | #246 | A belt's buckle, a shirt's buttons |
| A belt: a band worn round the hips (also on a slant) and closed with an overlap through its buckle, with a keeper loop | M | #245 | Needs hard parts and friction between layers |
| A tie: a pre-tied tie of small sewn pieces, its blade gathered into the knot, worn under a collar | S | #244 | Needs gathers (#16) and layers of cloth |
| Boots and shoes: cloth draped over a rigid last, from the avatar's feet or an imported mesh, as a second body to collide with | L | #243 | Boot covers and shoes cannot be cloth alone |

### Fitting tools

Tools that help a pattern fit real body proportions, kept together.

| Step | Size | Issues | Why |
| --- | --- | --- | --- |
| A section through the body and the cloth in 3D: a plane put where wanted shows the outline of both, so the edges around an armpit can be made to follow it | M | #112 | The see-through body does not show the body's shape under the cloth |
| Trousers fitted to a body's proportions: seat height, the curve through the crotch and the crotch widths measured on the avatar, shown beside the pattern's, and put right by parameters | L | #111 | Bodies differ in more than waist and hips |

### Simulation quality

| Step | Size | Issues | Why |
| --- | --- | --- | --- |
| Cloth against cloth with triangles, not only particles | L | | Thin layers, no slipping through |
| A fabric per panel, and different stretch along and across the weave | M | | Linings, knits, bias cuts |
| Bending from the angle between triangles | M | | Stiffness that does not depend on the mesh |
| Friction between layers of cloth | S | | Layers that stay where they are put |
| Gathers: cloth that hardly resists being pushed shorter, so a longer edge gathers onto a shorter one | M | #16 | Tried in 0.1.1: seams closed tighter (0.06 cm), but every cloth step took about a quarter longer, because buckling cloth moves and touches itself more |
| A corner where three seams meet closes | M | #17 | A band's side seam meeting a skirt |
| Even triangles where panels of different particle distances are sewn | S | #25 | |

### Picture, bodies and output

| Step | Size | Issues | Why |
| --- | --- | --- | --- |
| Fabric colour and a texture per panel | M | | Seeing the garment, not grey cloth |
| Smooth edges in the 3D view (multisampling) | S | | |
| A better avatar: the one shipped with 0.1 was generated by AI and its topology is poor | M | | Even triangles to collide with, and a body worth showing |
| An avatar from measurements; poses | L | | Fit for a person, not for one mesh |
| Seam allowance and export of outlines (SVG, DXF, PDF at 1:1) | M | | Getting a pattern out to paper or a cutter |
| A panel placed back to front is exported the right way out | S | #123 | The other program shows it with flipped normals |
| Grading: a table of sizes for the parameters | M | | The parametric model makes this nearly free |
| An installer, and a signed program, so Windows does not warn | M | | A zip and an unknown publisher are enough for 0.1 |

## Later

- Wrapping patterns onto the body (tights, socks, shoes): flattening a 3D
  surface into panels. This is its own project.
- A scripting layer (Python) over the document's verbs.
- Symmetric base with the symmetry broken later, the base kept in step.
- How the program starts: an empty scene instead of a sample, with recent files
  in the File menu and a file dropped on the window, or a list of recent
  projects at start to pick from. Which, is still to be decided.

## Things to keep true

The rules every step must keep are in
[`docs/architecture.md`](docs/architecture.md) ("Rules that must stay true").

## Done before the first release

### 0.1.1 - consistency

Agreed on 16 November. In this order; each step is something to try.

| # | Step | State |
| --- | --- | --- |
| 1 | Structure: libraries under `libs/` with public and private headers, C++23, vcpkg, Catch2 with one test file per source file, integration tests and benchmarks in CTest, a `session` library that owns the document, undo and redo, the mesh, the body and the cloth's thread, clear ownership | done |
| 2 | Fixes: a hole where several panels share a seam corner; dragging a corner lags. The hole came from the body's friction holding cloth while seams pulled in, not from the shared corner: while sewing, nothing rubs now (band and skirt on the mannequin: widest stitch 3.3 cm before, 0.4 cm now). The lag came from making the mesh in the frame (64 ms a frame at 1 cm particles): it is made in the background now (4 ms a frame) | done |
| 3 | Behaviour: a new panel gets a place in space once (wrapped into ±100 cm across and 0-200 cm up around the body, a step further forward each time round), then the table and space are independent; panels grow away from their seams, on the table and in space alike (an arrangement's anchor moves with the sewn edges that kept their length; a shape dragged by hand keeps its own coordinates instead); dragging draped cloth in 3D pulls it, and the cloth runs while it is held; the gizmo carries a draped panel, drape and all; nothing starts a panel again except Reset; undo and redo bring the drape back (the last 64 states) | done |
| 4 | Adding points on an edge, so that shirts can be made: the AddPoint operation and the Point tool (a click on the mirrored side of a symmetric panel adds the point on the drawn side); the new corner is dragged like any other; sample and example 6 are a T-shirt body | done |
| 5 | The Qt 6.12 window, laid out as approved (Maya-like: shelf, dockable panels, 3D left and table right, operations as layers, units everywhere). In pieces: (a) the frame: shelf, docks, help line, layouts, Outliner, Parameters, Attribute Editor with layers and the panel's particle distance, the body's eye in the Outliner, the table showing and selecting (done); (b) the table's gestures, through the shared `session::Drafting`: Select (move, corners, box select, handles, turning knob, length by double-click), every drawing tool, choosing a layer's edge, corner or line on the table, the cloth mesh over the panels (done); (c) the 3D view: our own Vulkan renderer with Vulkan-Hpp (`libs/render`), tested off screen: drawing the body, cloth and floor with a Maya camera (done); a click selects a panel, the move gizmo (an arrow per axis and a middle square, drawn in front of everything, `render/Gizmo`) or a drag on the panel carries it as one undo step, and dragging draped cloth pulls it (done); (d) the ImGui window compared feature by feature (what it had and the Qt window lacked was added: lengths on the table, seam ends linked, placing from the table, the grid's step, axes in 3D), its tests moved to the Qt window and `session::Drafting`, then removed with Dear ImGui and GLFW; the program is `twintailor` again | done |

### After that

- Move gizmo in 3D on the selected panel: an arrow per axis and a centre square. It stands at the panel's arranged centre, so while the cloth is draped it can be away from where the cloth hangs. It is drawn over everything.
- Gizmos as in Maya, on Q, W, E and R, in the 3D view (`render/Gizmo`) and on the table (`session/TableGizmo`): Q selects only; W moves (arrows, a square per plane, the middle across the view); E turns (a ring per axis showing only what is not behind the gizmo, a ring about the line of sight, and between them a ball that turns freely, as Maya's trackball; one ring on the table, in place of the turning knob); R scales along the panel's own x and y, or evenly (the square between them, the middle; its z is grey: a panel has no thickness), as a new `Scale` operation at the end of the panel (the last one is changed again by the next drag). Moving and turning in space only place a panel (`sim::turnedAbout` works out turn, tilt and roll again). Keys typed in the 3D view's own window reach the shelf's shortcuts. In 3D the gizmos are drawn flat (`Surface::lit`), without light and shade. Rectangle has no key any more.
- Performance: an unchanged frame costs 0.1 ms with or without the 3D view; the cloth runs on its own thread; benchmarks with baselines catch regressions.
- Native file dialogs for open, save and the avatar.
- The trousers list (#42 to #52): delete, copy and paste on the table, the origin on the grid; a corner or panels held to one axis, several panels selected and worked on together; Set length, the Length tool and the length bar; instances that come sewn, and Sew as source.
- Legibility in 3D: a panel's back is a darker, cooler shade of its front; an open seam is lined along both edges, with a line from each point to the one it is sewn to, a seam chosen in the Outliner is shown in amber there and on the table, and each seam's lines can be hidden; each panel can be hidden (it stays in the simulation) or deactivated (it stands still, seen through, and nothing touches it), neither saved in the file; the two sides of a closed seam are shaded as one cloth.
