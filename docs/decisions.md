# Decisions

Choices between real alternatives, that someone could want to turn back. Each says what was chosen, why, and what was
turned down. A rule for the code is in [conventions](conventions.md) or [architecture](architecture.md), not here, and how
the solver works is in its code. Before going against one of these, ask the owner.

A new one gets a few lines here. The numbers are those of the longer records kept before 27 December 2026 in
`docs/decisions/`, which git still has: `git log --all -- 'docs/decisions/0011*'`.

## The program

- **The drape is the artist's work** (0013, 0026). It is saved, undone and carried through edits of the pattern, so it depends
  on what was done before, not on the document alone. A garment corrected by hand in stages cannot be simulated again from
  its flat panels.
- **Qt Widgets, laid out as Maya is** (0004), not Dear ImGui, which was small and hard to read at 4K.
- **A Vulkan renderer of our own** (0005), not a ready 3D engine: full control of speed, and tests draw without a window.
- **Libraries from vcpkg, Qt from its own installer** (0007). Building Qt through vcpkg is very slow.
- **The MIT licence** (0018), also for the avatar that ships with the program, which was made with AI.

## The document and its files

- **Undo keeps copies** (0002, 0027), not a reversal written for each command. A copy cannot get out of step with the change.
- **`core` works everything out anew each time** (0003). Results are kept only in `session`, so there is one place where
  something can be out of date.
- **One file holds the whole scene, the avatar too** (0011). A file sent to someone opens as it was. The price is files of
  80 to 155 MB with a very detailed avatar.
- **Files that were saved keep opening** (0012), from 0.1 on. Old lines may have to be read for ever.
- **After a crash the work comes back from a copy written after every change** (0028). Storing the commands and running them
  again was turned down: it has far more ways to go wrong. The undo history does not come back.

## Drafting

- **The table and space are separate** (0009). A panel gets its place in space once; moved on the table it stays there.
  Laying out for cutting and placing for sewing are different jobs.
- **Selection modes: panels, corners, edges, seams** (0047), not "whatever is nearest wins", as one line can be an edge and a
  seam.
- **A line inside a panel has two ends, each a corner and an offset** (0055). Points of their own were tried and dropped.
  `Line`, a corner and an angle, stays an operation beside it (0023), since there the angle is what is edited.
- **Which way a seam runs is chosen, not guessed from the table** (0061, 0063). The first click sets the way, every other
  edge is sewn straight. Guessing failed at a collar, where mirror halves and a back beside a front lie every way.
- **A point leaves a seam whole** (0097). Dividing the seam there was tried: the halves came apart when the point moved.
- **A pleat is creases and stitches, and the solver knows nothing of pleats** (0077, 0080). Pressing pleats in the solver gave
  a still skirt and much code for one garment. How far down they are stitched is a number of its own, apart from the hip line.
- **A dart is one layer, also inside a panel** (0091, 0092), not three points and a seam, which do not stay a dart. Inside a
  panel it is a hole that the outline goes in to by a slit.
- **An instance is drafted further, unless it is an exact copy** (0104). Only the artist knows which of the two it is.
- **A measurement is placed again by hand on another body** (0048). Nothing is guessed; it keeps its last length until then.

## Working with the cloth

- **A change pauses the cloth** (0043). The artist looks at it, then presses Play. Given up: the cloth following a number
  while it is dragged.
- **Play is an undo step** (0062), so a drape that went wrong is undone apart from the seam sewn before it.
- **A frozen panel is still touched, and keeps its particles** (0135); a deactivated one is touched by nothing. Meshed anew, a
  frozen front moved up to 17 mm after some thirty edits.
- **The program works out which garment is worn over which** (0131), from how they lie as sewing begins. It does not ask.

## Fabrics

- **Each panel is cut from a fabric of the pattern's own list** (0106). A ready fabric is copied into the pattern, so that a
  later version of the program changes no garment.
- **Weight, stiffness and friction are in the units a laboratory gives** (0107), so a data sheet can be copied.
- **No buckling, cloth that bends more easily once folded** (0110). Tried at two strengths: no steady difference, and no
  measured numbers were found.
- **How round a fold is follows from Hold and the thickness** (0099), not from a radius of its own, which would be one more
  number on every card.

## The solver

- **Particles lie evenly at random, not in rows** (0103), and triangles keep cloth from cloth. In rows the cloth folded along
  the rows. CDT only joins the points into triangles; placing them is our own code.
- **Planes between pieces of cloth** (0116), the method "Divide and Truncate", not a ball round each particle, which held back
  cloth that has to slide.
- **A closed seam is one row of points** (0126), not two rows held by stitches, which everything that pushed on them opened.
- **As many sub-steps from first to last** (0127). With fewer once a garment was sewn, its waistband slid 2.4 cm.
- **Speed never changes the result** (0128). A slow computer shows slow motion, and the solver never goes over to a cheaper way.
- **The solver may break the rules of style for speed** (0088): threads kept for the whole run, for example.
- **Not done: ordering the edges by graph colouring** (0016). A step was 30 % faster and the cloth stretched 12 to 44 % more.
- **The solver is rated on physics with a known answer, not on garments** (0117, 0123). The rating informs and blocks nothing: the
  solver is far from right on several set-ups.
