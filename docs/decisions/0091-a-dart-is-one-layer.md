# 0091. A dart is one layer, cut out of its edge and sewn shut

**Date:** 11 December 2026, with the owner
**Issues/PRs:** #100, follows [0089](0089-a-point-is-one-layer.md) and [0068](0068-a-point-on-a-sewn-edge-divides-its-seam.md)

## Context

There was no dart. By hand it took three points on an edge, the middle one moved into the panel, and a
seam between the two new edges: four layers and a seam that do not say "dart" and do not stay a dart when
one of them is changed. The cases are a skirt's back waist dart (2.5 cm wide, 12 cm long, 9 cm from the
side) and a shirt's shoulder dart (1.5 cm wide, 8 cm long).

The owner asked for straight, concave and convex darts, with a depth and a width, and for darts to be
shown in the 2D view.

## Decision

- **One Dart layer holds all of a dart**: where its middle is on the edge (in cm from either corner or as
  a share, as a Point's place), its width at the edge, its depth, its kind of legs and their bow. The flow
  of three points, a move and a seam was not kept as the way to make one: it does not stay a dart, and it
  has no place for "concave".
- **It is a V cut out of the edge.** The tip is `depth` in from the middle of the opening, square to the
  line between the opening's two ends, so the legs are the same length on a curved edge too. The part of
  the edge before the dart keeps the edge's name, the part after it is the dart's after-part, and the
  legs and the three corners have names of their own.
- **Legs are straight, concave or convex.** Concave legs bow into the dart, convex ones out of it, each an
  arc that rises `bow` over the straight leg. Concave legs that would cross before the tip are a problem
  of the layer; the command that chooses concave makes a larger plain bow the most it can be.
- **The legs are sewn by an ordinary seam**, added by the tool in the same undo step, on the drawn half
  and on each mirror image. `sim` has nothing of its own for a dart.
- **A seam over the edge is divided at the dart** into two seams that sew the edge on either side of it,
  the other side at the same share of what is sewn, as a point divides a seam (0068). The legs are not
  sewn to the other side.
- **A drag of a dart's corner changes the Dart layer**: the tip its depth and its place along the edge,
  an end of the opening its width. No Adjust point is added, so it stays a dart.
- **On the table** every dart has a dashed middle line, and the selected panel's darts have their width
  and depth written by them. The card opens when the tool adds the dart, since a dart is made to numbers,
  and again on a double-click of one of its corners.
- **A dart's seam is drawn quietly.** A seam sewn from one place (the tip) has no notches and no dashed
  links, and no other seam has a link to an end of the opening it closes: the dart shows what meets. The
  rule is about the seam's shape on the table, not about the Dart layer, so a V sewn by hand is drawn
  the same.

## Why

One layer with its numbers is what the owner can type "2.5 cm wide, 12 cm deep" into, and what follows
when the waist changes. An ordinary seam for the legs keeps the cloth code generic and lets the artist
take the seam away or sew the legs elsewhere.

## What we gave up

- A dart inside a panel (a diamond) is not made by this layer: it has no edge to be cut out of. It is
  still to come.
- The dart's cloth is cut away, not folded inside, so nothing says which way it is pressed.
- Switching the layer off leaves its seam without edges and a divided seam in two, as a point does.
- A dart cannot lean: its legs are always equal. One that must lean is shaped by hand with an Adjust
  point on its tip.
