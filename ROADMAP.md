# Roadmap

Small steps, each useful on its own. Within a group they are in the order I
would do them. Sizes: S is an evening, M a weekend, L more than that. A
number like #54 is a GitHub issue, and the milestones "0.3" and "0.x"
(after 0.3) on GitHub hold the issues of each version. GitHub says what is
open; this file says why and in which order. What is done is in
[`CHANGELOG.md`](CHANGELOG.md).

## Where it stands (19 December 2026)

Patterns, formulas, seams, instances, the drape on an avatar, and the Qt
window with its Vulkan 3D view all work. A pleated skirt, a shirt with a
collar, trousers with a waistband and stockings can be made, and taken out of
the program as an OBJ file.

0.2.0, drafting on the table, came out on 19 December 2026, the first public
release. Fabrics, placing on the body and the cloth follow in 0.3.

## 0.3 - fabrics, placing and cloth

**The aim:** choose a cloth, put the panels on the body, shape the drape by
hand, and do it at a good speed. Beside that, every module
([modules](docs/modules.md)) gets small improvements, planned in its meta issue.
Planned on 19 December 2026. The issues that were in the milestone before that
are gone through with this plan, and each one stays or moves.

### Major features

In this order. Each starts with one page that says which garment it is for and
what can be done with it.

| | Feature | What the artist can do | Modules |
| --- | --- | --- | --- |
| A | **Fabrics** | Give each panel a fabric, with weight, stretch, stiffness, friction, colour and texture, and see it in a better 3D view | FAB, SOL, V3D, IO |
| B | **Placing on the body** | Click a place on the body and the panel lies round that part, also an arm, a neck or a foot | PLC, AVT |
| C | **Hold and freeze the cloth** | Pin points of the cloth, and freeze a panel that others still rest on (**freezing a panel done**, #211) | DRP, SOL |
| D | **Faster cloth** | Play a whole outfit, and finer cloth, without waiting | SOL, MSH |

### Must have

- Sewing onto a line inside a panel, so that the Trousers sample gets pockets
  (SEAM).
- Running out of memory never closes the program (FIL).
- Seams that follow symmetry: a right sleeve sewn to the right front and back
  has its mirrored instance sewn on the left, and every later change follows
  (SYM).
- A panel may start inside the body: the cloth is brought out gently, and never
  thrown (SOL).

### Beside them

- One snapping for all tools on the table (TBL).
- Size sets: one garment in S, M and L (PAR).
- A better model of operations, designed first: pleats, darts and lines that
  work the same way and can be edited after any later step (OPS).

Not decided: panels that follow each other, as a collar as long as its neckline.
Zips, buttons and plackets wait for 0.4.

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
| Cloth against cloth with triangles, not only particles: Triangles is the program's solver, on particles spread evenly ([decision 0103](docs/decisions/0103-even-particles-and-cloth-kept-from-cloth-by-triangles.md)), the only one since [decision 0112](docs/decisions/0112-each-solver-has-a-place-of-its-own.md) | Done | | Thin layers, no slipping through |
| A faster search for cloth near cloth: points in its grid, not boxes (tried: a step about 15 % faster, but one seam-fold test then misses by a few degrees), and searching again only round the cloth that moved | M | | It is the slowest part of a step while cloth is sewn |
| Bending from the angle between triangles | M | | Stiffness that does not depend on the mesh |
| Friction between layers of cloth | S | | Layers that stay where they are put |
| Gathers: cloth that hardly resists being pushed shorter, so a longer edge gathers onto a shorter one | M | #16 | Tried in 0.1.1: seams closed tighter (0.06 cm), but every cloth step took about a quarter longer, because buckling cloth moves and touches itself more |
| A corner where three seams meet closes | M | #17 | A band's side seam meeting a skirt |
| Even triangles where panels of different particle distances are sewn | S | #25 | |

### Picture, bodies and output

| Step | Size | Issues | Why |
| --- | --- | --- | --- |
| A better avatar: the one shipped with 0.1 was generated by AI and its topology is poor | M | | Even triangles to collide with, and a body worth showing |
| An avatar from measurements; poses | L | | Fit for a person, not for one mesh |
| Seam allowance and export of outlines (SVG, DXF, PDF at 1:1) | M | | Getting a pattern out to paper or a cutter |
| A panel placed back to front is exported the right way out | S | #123 | The other program shows it with flipped normals |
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
