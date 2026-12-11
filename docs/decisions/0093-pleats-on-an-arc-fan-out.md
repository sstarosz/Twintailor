# 0093. Pleats on an arc fan out along its radii

**Date:** 11 December 2026, with the owner
**Issues/PRs:** #322, #319, follows [0064](0064-pleats-widen-a-panel-along-a-straight-edge.md), [0077](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md) and [0080](0080-how-far-down-pleats-are-stitched.md)

## Context

Pleats went only on a straight edge, their lines square to it, so a pleated skirt was a tube: as wide at
the hem as its cloth at the waist. A skirt that flares, with folds that are pressed at the waist and soft
and wide at the hem, could not be made. The case: a skirt of two halves, each 36 cm at the waist and
40 cm long, flaring by 60 degrees, with 12 pleats 2 cm deep at the waist.

Three ways were put to the owner with drapes in numbers: a number for how far every fold opens, folds
pressed only as far as they are stitched, and pleats on a flared panel. The owner chose: the Pleats layer
works on a ring, since more cloth on a ring gives soft folds by itself; how sharp each fold is, for all
folds or for one, comes after it as numbers of the Pleats layer.

## Decision

- **The Pleats layer takes an arc as well as a straight edge.** No new layer, tool or card. The arc must
  curve into its panel, as the inner edge of a ring does, and each pleat's line must reach an arc about
  the same centre across the panel, crossing no other edge.
- **The lines run along the radii.** A pleat `depth` deep at the edge takes `2 * depth / radius` of angle,
  so it is deeper the further it is from the edge: the fan.
- **The cloth is put in by turning.** What lies past a pleat's place is turned about the arc's centre by
  the angle the pleat takes, and the arcs between grow by it. Then the whole panel is turned back by half
  of all the cloth, so the ring grows as much at either side and hangs on the table as it did.
- **The ring stays open**: with its pleats it goes at most 359 degrees round. More is a problem of the
  layer that says to make the pleats fewer or shallower. The Pleats tool guesses a depth that fits.
- **No hip line on a fan.** The ring's sweep already sets the width at the hips. A hip line typed on such
  a layer is a problem of the layer, and the card's Hip line row cannot be typed.
- **`sim` has nothing of its own for a fan.** A pleat is still two creases and its stitches (0077). The
  evaluated `Pleat` carries the centre only so that its middle line and its share of an edge are found on
  the arc.
- **A fanned panel wrapped round a body is laid as a cone.** When a panel's creases all meet in one point
  outside it and it is wrapped further than its folded cloth goes round, it is laid folded on a cone:
  the narrow end is the waist, placed where the panel's anchor is, and the cloth widens down from it.
  Wrapped less, it is laid flat and folded as other pleated panels are. The rule reads the creases, not
  the Pleats layer, so creases drawn by hand as a fan are laid the same.
- **The sample "Flared pleated skirt"** is the case above, on the avatar.

For the hand that pulls a fold: since pleats are real layers of cloth (0077 too), a fold pulled 2 cm sideways
parts from the cloth it lies on by more than a layer and shuts again within 2 seconds. A test now says so.

## Why

A ring is what a pattern maker draws for a flared skirt, and it was there already; pleats on it need no
new thing to learn. Turning about the centre keeps every edge an arc or a straight line, so the layers
after the pleats and the seams work as on any ring. The cone is the shape the cloth has when worn, so it
starts with no cloth through cloth, where the flat folded layout of a ring over 180 degrees crossed itself.

## What we gave up

- Pleats on a free curve, on the hem of a ring, or on a straight top of a panel that is wider at the hem.
- A hip line on a fan, and a full circle with pleats (two halves do it).
- A hem shaped after fanned pleats is not trued (0065 trues only pleats square to their edge).
- How sharp a fold is and how far it opens is not a number of the Pleats layer yet. It is the next step
  of this task, for all folds and for one.
- A flare smaller than the body at the hips starts inside it: nothing pushes the folded cloth out.
