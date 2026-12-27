# 0150. Neighbours in a panel are passed by only while the cloth is flat between them

**Date:** 24 December 2026, for the owner to accept
**Issues/PRs:** #248
**Changes:** [0083](0083-a-second-solver-beside-the-first.md): what is passed by when near cloth is looked for

## Context

- Two parts of a panel nearer than 1.2 sides in the flat pattern were passed by, both when cloth is pushed off cloth and
  when it is looked through for crossings. The reason given was that the mesh holds them apart.
- The mesh does not. In a heap a triangle folds over onto one that is next to its neighbour, with no corner in common,
  and goes through it unseen. From there the tangle spreads to cloth that is looked at.
- A light sheet stood on its edge that sinks in a heap under a heavy one went through itself at 11 of 24 particle
  distances from 1.9 to 2.6 cm. Each first crossing that was traced was between two triangles 0.7 to 1.04 sides apart
  in the pattern.

## Decision

- Two parts of one panel nearer than 1.2 sides in the pattern are passed by only while the cloth lies flat between them:
  while their middles are at least 0.8 as far apart as in the pattern. Once it folds there, they are looked at like any
  other cloth. What has a corner in common is passed by always, as before.
- Across a seam nothing changes: a particle and what lies within 1.2 sides of the one it is sewn to are always passed by.
  Two panels have no common pattern that says how near the two may come.
- Across a pressed crease nothing changes either: neighbours on either side of it are always passed by. The crease itself says
  how its two sides lie.
- Parts of one panel are still not asked to be further apart than 0.8 of what they are in the pattern (0083), so a fine
  mesh of a thick fabric does not push itself out of shape.
- A particle may go part of the way to the nearest cloth. A neighbour counts for that only once the two may touch: else the
  pair that is looked at in one step and passed by in the next would hold cloth back in the one and not in the other.
- Two neighbours on either side of a fold are asked to be as far apart as the wedge between them is wide when the fold is
  shut: a layer where the fold's triangles end, nothing at its line.
- The search keeps a list of neighbours made once. In each search it only looks how far their middles are apart, so flat
  cloth costs next to nothing.

Tried, and not kept:

- To look at every pair. Flat cloth held itself back when it fell fast: a sheet fell 1.4 m where it should fall 1.9. Two
  panels sewn with a fold turned in the air at 18 of 24 particle distances (main 4).
- To let folded neighbours count for the way a particle may go, and to ask a whole layer of room at a fold: two pressed
  pleats went on moving at up to 4.5 cm/s and never came to rest.
- To look at neighbours across a pressed crease too. It kept two pressed knife pleats clean (0 crossings, else 3), but pushed the
  pleats of a skirt open, and they tipped over the waistband sewn to them. Folded places of the band, 12 particle distances and 8
  starts each: 185, on main 87, and 87 with creases passed by. Without the push, only kept from going through: 102.
- To look at every pair in the search itself: right, but a step of a T-shirt of 1 cm particles took 895 ms (main 275).

## What follows

- The sheet in a heap is clean at all 24 distances.
- In the physics rating cloth that is folded sharply goes through itself less. Mean number of crossings at the end, 20 particle
  distances each: a ruffle three times as long as its seam 7 (before 49), one twice as long 3 (4), a box with
  folded corners 2 (4). Two pressed knife pleats are as before (3).
- Cloth pressed with creases gains less or nothing, whatever the crease's angle (a second check, particle distances at which it goes through
  itself: before, creases looked at too, as decided): two knife pleats 4, 0, 3; six creases under a heavy sheet 8, 0, 8; a light sheet with a few
  creases of 40 degrees dropped in a heap 23, 0, 7 of 24. Not tried: to pass by only across creases that are folded nearly shut.
- A narrow band of finer particles, folded up over the end of a tube on a post, goes through the tube at 2 of 24 distances
  (before 24).
- Pressed pleats come to rest as before.
- Step time (Linux, 4 cores): the T-shirt 22 ms (before 20), the Fitted shirt 39 to 47 ms (38 to 45), with trousers 130 to 133 ms while it is sewn
  (105 to 128). The two pleated skirts take as long as before.
- Neighbours that lie flat when near cloth is searched for are not in the list, and nothing keeps them apart until the next search. That comes at the latest
  when two particles may have come 0.3 cm nearer to each other. By that, particles 0.7 cm apart and more should not fold shut unseen; finer cloth that moves fast could.

To see it: open [cloth-in-a-heap.twintail](../../tests/scenes/cloth-in-a-heap.twintail) and press Play. A heavy sheet
falls on a light one, which sinks in a heap; before this change it went through itself at hundreds of places.

## Added 24 December 2026: across a crease that is pressed shut, or nearly, they are looked at

**Replaced on 25 December 2026** by what [0141](0141-beside-a-crease-cloth-keeps-the-room-of-its-fold.md) does at every crease that divides a panel. What was measured stays here.

- A crease turns only the two triangles at its line. Pressed shut or nearly, to 170 degrees and more, it lays the cloth beyond them on itself, and nothing kept that cloth from going through.
  Neighbours on either side of such a crease are now looked at like others in a panel, and asked no more room than the wedge
  between the two layers has. They are so once the panel's seams are shut, not while it is sewn (below).
- A crease pressed less is passed by as before. Its two sides stand clear of each other: a strip with four knife pleats of 140, 150, 160
  and 170 degrees went through itself at none of 40 particle distances each.
- Why 170: with neighbours passed by across every crease the same strip, particles 1.7 to 2.6 cm apart, went through itself at 2 of 40 distances
  with 172 degrees, 4 with 174 and 18 with 177. Looked at from 170 on, it does at 1 of 280 (170 to 176 degrees, 40 each).
- Not an angle worked out from the room between the layers: with room for not one more layer 172 and 173 degrees were left out (9 of 80); with
  room for two or three more, fine and thick cloth would have reached the pleats of 140 degrees, which are better passed by.
- A crease is looked at, too, where its two layers already lie on each other at its triangles' far corners, at any angle: fine or thick cloth.
- A strip with four knife pleats of 180 degrees 3 cm deep, sewn to a band held still, 60 particle distances from 1.6 to 2.6 cm (Linux):
  cloth through cloth after 2 s at 0 (before 26); still faster than 2 cm/s at 0 (before 14). Pleats 2 cm deep, about one particle distance,
  still go through themselves, at 22 of 40 (before 40).
- The skirt samples have pleats of 140 degrees, so this changes nothing in them.
- The price is asked by the Pleated skirt with all its pleats pressed to 180 degrees, on the body, 120 particle distances (Linux):
  mean number of crossings 28 (before 89), without any at 44 (before 6). But its waistband folded over the skirt at 21 (before 12):
  the pleats that were pushed open tipped it, as when every crease was looked at. This is cured, see the next point.
- **Not while the panel is sewn** (25 December). A waistband sewn to a skirt with pleats of 180 degrees over a loose shirt was folded over after 1 s at 9 of
  48 particle distances, on main at 1. The pleats' layers pushed each other, and were moved out of each other, while the seams were still
  drawn shut, and tipped the band: with both left out until the seams are shut it is folded at 1. Leaving out either alone, half the push, or the row at the seam did
  not do. Of what crosses while it is sewn, not all comes apart after: the strip above goes through itself at 3 of 280 (170 to 180 degrees, 40 each).
  On the body less of it does: that skirt with all its pleats at 174 degrees goes through itself at 26 of 48 (12 when looked at from the start, 39 before all this),
  at 180 at 31 (29, 46).
- What that costs, by a second check (Linux; "from the start": looked at while the seams close too):

  | Goes through itself, drapes | before all this | from the start | once the seams are shut |
  | --- | ---: | ---: | ---: |
  | Pleated skirt, every pleat at 180 degrees | 35 of 36, 76 places on average | 20 of 72, 3 places | 44 of 72, 18 places |
  | the same at 174 degrees | not asked | 12 of 72 | 37 of 72 |
  | a pleated strip that starts 25 cm from its band | 25 of 50 | 0 of 50 | 7 of 50 |
  | the same with a second seam along a pleat | 32 of 50 | 1 of 50 | 15 of 50 |
  | the waistband is folded over | 4 of 48 | 6 of 48 | 2 of 48 |

  Tried: from when each stitch has been within 2 cm on. No gain: the skirt at 174 degrees 21 of 48, with less room asked 23, as decided 26.
- Not done: the same across a seam that folds the cloth shut. Tried, it left such a seam as it was (19 of 40 particle distances with all pleats
  shut, before 17), and pushing cloth apart there while it is tangled made it worse.

## Added 26 December 2026: across a seam that asks for no fold they are looked at too

**Replaces** the point "Across a seam nothing changes" above, for such seams. Across a seam with a fold it stays as it was.

- A tube whose hem is turned up already went through itself at 8 of 60 particle distances from 1.9 to 2.1 cm. Six times that began
  where the tube's side seam meets the crease of the hem: a triangle on one side of the seam went through one on the other.
  Twice the tube folded onto itself along its seam. Nothing was looked at there.
- Where a seam asks for no fold the cloth goes on as inside a panel ([0134](0134-cloth-bends-across-a-seam-as-beside-it.md)), so the two sides do have a common pattern:
  the one beyond the seam laid flat beside the other, as the seam joins it on. Measured in that, neighbours across the seam are passed by while the cloth is flat
  between them and looked at once it folds, and they are not asked to be further apart than 0.8 of what they are there.
- What shares a particle, or a point of the seam, is passed by always, as inside a panel.
- They are asked for a whole layer of room, not for the wedge of a fold: no fold is pressed there, and with the wedge's room 8 of
  60 went on failing, as the stitches have the last word in a sub-step and pull the two through what little room is left.
- Only once the seams of the garment are shut. Drawn to its seam, cloth has to find its way past what lies there.
- What goes through itself there already is passed by until it is clear. A seam that snaps shut can flip the corner at its end, at a skirt's
  hem, through the other side's; the seam's own bend turns it back. Kept apart, or moved out as other crossed cloth is, it stayed so at 11 of
  48 starts, and new cloth went on from it through the other side when the skirt was made longer. Either of the two alone held it.
  Now 6 of 192 stay so, as many as with nothing looked at there. Tried on those: to look at what goes through beside a stitch that both have
  a corner at, and to keep nothing there apart. No gain, 6 of 192.

What follows, on Linux:

- The hem goes through itself at none of those 60 distances, and at none of 24 from 1.55 to 2.5 cm (before 6). At 2 of the 60 and 5 of the
  24 a part of it ends inside the tube, which twists under it, with nothing through anything: the rating counts that as wrong too.
- A sheet of two halves that sinks in a heap whose folds run aslant to its seam goes through itself at 1 of 24 distances, before at 9.
  The same sheet of one piece does at 3.

Tried, and not kept: to look at them while the seams are drawn shut too. A T-shirt then went through itself at 10 places and not 20 (mean of 48
starts; 23 before), but its seams took 0.51 seconds to shut and not 0.38, and at 2 of the 48 starts they were not shut after 2 seconds.
From when all stitches are within 2 cm: 20 places, and one start that did not shut.
