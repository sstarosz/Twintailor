# 0064. Pleats widen a panel along a straight edge

**Date:** 4 December 2026, with the owner
**Issues/PRs:** #232, #304
**Changed by:** [0077](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md): pleats are not pressed in 3D; what is said
here of pressed pleats, their hidden cloth and their layers no longer holds.

## Context

The school uniform's skirt has knife pleats all round: each half 33 cm at the waist, 12 pleats each hiding
2 x 3 cm, so 105 cm of cloth, sewn to a 66 cm waistband. Drawn by hand, every pleat was a panel of its own,
and the band had to be sewn to every top: twelve panels and twelve seams for one half.

## Decision

- **Pleats are one layer on a straight edge**: how many, how deep and which kind (knife laid towards the
  edge's end or its start, or box). They are spread evenly along the edge as it is before the layer, so its
  finished length stays. A knife pleat takes twice its depth of cloth, a box pleat four times.
- **Each pleat runs straight across the panel** to the side across, which must be a straight edge parallel to
  the pleated one; everything past it moves along the edge. No edge is split, so the edges keep their names
  and a seam on the top is one click. Where that cannot be, the layer says why.
- **A seam on the pleated edge sews only what shows**: the cloth folded away is skipped, and both ends of each
  hidden stretch are stitched to one place of the other side. The band is as long as the finished top.
- **The Pleats tool** pleats the edge clicked with a guess (about one pleat every 4 cm, half as deep as the
  room between them) and opens a card by the edge for the count, the depth and the kind; Enter keeps, Escape
  takes it back, one undo step. Every pleat has the same depth.
- **In 3D a pleated panel starts folded at the pleated edge, opening towards the side across**: at the edge
  each pleat lies pressed flat, its hidden cloth behind the face; it opens evenly until it lies flat at the
  side across. Each height is laid about its own middle. The mesh has particles along every fold, so no
  triangle lies across one.
- **A hip line fits pleats to the hips**: two more numbers, how far down it is and how wide the panel is
  there with its pleats folded. The pleats grow shallower in a straight line down to it and stay so to the
  side across; their lines bend there. The card on the table asks for both, under the count and the depth.
- **Pleats with a hip line are pressed in 3D**, shut from the pleated edge to the side across. The cloth
  hidden under a pleat's face is not cloth of its own in the simulation: each hidden particle follows the
  face triangle it lies under when the pleat is folded, one layer (1 mm) behind it, and gives it its weight.
  The links that reach it pull on that face, so what hangs from the pleat is carried by it; links that cross
  a pleat keep their length as it is folded. Cloth with a pleat under it bends as three layers do. Where a
  pleat ends, the cloth is held against the face at its fold, so the pleat stays shut where the cloth is
  pulled open.
- **What is shown of pressed pleats has their thickness, and what they hide lies under it as a Z.** The
  cloth between two pleats rises from where it comes out under one fold to three layers at the next fold, so
  each fold stands over the cloth beside it and the pleats read in 3D. At the pleated edge the pleats lie
  flat, as they are sewn into the band, and rise to that within 2 cm. The cloth a pleat hides is lifted with
  the face over it, its layers 1 mm apart as the cloth keeps them, no deeper towards the body: back from the
  fold as deep as the pleat is, and forward to where the cloth comes out, so that from below the hem each
  pleat is a Z as wide as it is deep. The 3D view
  draws it 1 mm further from the eye than it is. An exported file has it as a strip from the fold straight
  down to the cloth that comes out under it, each point as far down as it lies from the fold in the flat
  pleat, so that the skirt shows no slit at a fold. The simulation keeps its own places, and a drape read
  back from what was shown has the layers taken off again.
- **At least 1 cm of cloth shows between two folds, and a pleat is at least 0.5 cm deep.** The cloth is
  meshed as finely as the narrowest strip between pleat lines needs; folds 2 mm apart made 134,000
  particles, and building that cloth kept the window from answering for minutes.
- **Pressed pleats mesh only as finely as the cloth that shows asks**: the cloth they hide follows the face
  and needs no particles of its own to fold with.

## Why

One layer keeps the skirt parametric: the waist changed, the pleats follow; twelve pleats become eight with
one number. Sewing what shows lets the band be as long as the waist, as it is sewn in real life. Starting
folded at the waist puts every stitch next to its place on the band, so the seam closes; opening below it
keeps the hidden cloth out of the body, since a hem with all its pleats pressed would be 72 cm round over
hips of about 100.

Pressing by following the face is the only way tried that holds: the cloth keeps layers apart by keeping
particles apart, about a centimetre, while a pressed pleat is three layers within a few millimetres. Creases
held at 180 degrees, and particles of the layers linked to each other, fought that distance and crumpled the
cloth; finer particles made the cloth softer, and the skirt slid down. The ties measure to where a hidden
particle is in its face, not behind it: measured behind it, they turned the face and fed the cloth motion it
never lost.

The hidden layers' triangles and the face's do not line up, and drawn where they are, the layers come
through the face in patches wherever it is not flat; there is not room enough to lay them deeper, the body
is 3 mm under the cloth. Left out, they left a slit at every fold that the background showed through from
below and from the side. Standing straight in the fold, they closed it, but a knife pleat showed as an L at
the hem, and its depth showed nowhere in 3D. Sunk 1 mm, less than a layer, the face hides them, and seen
from inside they still lie over the face's back; 5 mm hid them behind it in jagged pieces. Another program
cannot sink them, so a file keeps the strip. At the pleated edge the folds stood 4.5 mm out from the band
they are sewn to. Holding the cloth where a pleat ends only by
its links to the hidden layers let it swing out on them, so the pleats stood open by up to 1.5 cm.

## What we gave up

- Pleats laid flat in 3D from the start were tried: the band then had to gather three times its length and
  tore. Pleats folded all the way down started inside the hips.
- Pleats without a hip line are not pressed below the seam: knife pleats open into a flare.
- Pressed pleats never open: not where the skirt is tight, nor as the wearer moves. The hidden cloth does not
  meet the body or other cloth.
- Pleats of different depths, or on part of an edge, are separate panels.
