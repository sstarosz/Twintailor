# 0092. A dart inside a panel is the same layer, a hole the outline goes in to by a slit

**Date:** 11 December 2026, with the owner
**Issues/PRs:** #100, follows [0091](0091-a-dart-is-one-layer.md)

## Context

A dart was a V into an edge (0091). The owner asked for the dart inside a panel too: the diamond that is
often used on a back panel to make the fabric fit the back better. The case is the waist dart of a shirt's
back: its widest place at the waist, 22 cm over the hem and 10 cm from the centre back, 3 cm wide, one tip
14 cm up and the other 12 cm down.

A panel was one closed outline with nothing inside it but lines. A full ring is the one shape with a hole:
its outline goes from the outer circle to the inner one and back by a closing slit, two edges that are not
edges of the cloth.

## Decision

- **It is the same Dart layer**, with two more numbers: `fromEdge`, how far in from the edge its widest
  place is (0: a V on the edge), and `tail`, how far its second tip is from the widest place, back towards
  the edge. A second kind of layer, or a second tool, was not added.
- **It is measured from an edge.** Its foot is the place on the edge square under it, kept in cm from a
  corner as the V's middle is, and the dart stands square to the edge there. So the dart follows when the
  hem or the waist changes, and a dart 10 cm from the centre back stays 10 cm from it.
- **It is drawn by hand, the card corrects**: with the Dart tool a press inside any panel, selected or not,
  and a drag draw the dart from one tip to the other, shown on the way; its widest place is half way and it
  is 2 cm wide. It is measured from the edge it runs most nearly square to, so the way it is drawn chooses
  the edge, and it leans from square to that edge as it was drawn (`Dart::lean`; with Ctrl square to the edge or leaning 45 degrees. A snap that was always on, square within
  15 degrees and steps of 5 past that, was tried and dropped: the owner wanted the tip under the pointer, and
  the snap only when asked for): the owner could not draw a dart diagonally in a rectangle. The diamond is turned about the middle
  of its widest place, so its legs stay two equal pairs; its foot stays square under that middle. Dragging its
  tip turns it the same way. A dart into an edge does not lean: its legs would be of two lengths. The owner asked for this: a dart put by a click and then sized by typing in its card was not a
  thing done with the mouse. A click without a drag still puts a dart of the usual size.
- **The tool chooses the edge**: a click inside a panel is measured from the edge the dart
  stands most upright on, along the panel's own y (the grain); of two it stands as upright on, within 5
  degrees, from the nearer. On a shirt's back that is the hem, not the side seam beside the click, and not
  a sloping shoulder that is nearer: the owner's first dart leaned with the shoulder.
- **The dart is a hole, made as a ring's is**: the outline comes along the edge to the foot, goes in by a
  slit to the tail, round the four legs, and out again by a second slit. `Pattern` stays one closed
  outline, and the mesh, the mirror, a copy and the file needed nothing new for it.
- **A seam passes the slits**: a stretch along the edge goes on past the foot and does not walk round the
  dart, so a seam over the hem stays one seam.
- **The four legs are sewn by one ordinary seam** with two stretches a side, each side walked from the
  tail to the tip. On the table it is a seam sewn from one place and is drawn quietly (0091).
- **A drag changes the layer**: the tip its depth and the place along the edge, the tail its length, an
  end of the widest place the width and `fromEdge`, the foot the place along the edge.
- **On the table** the dart has its dashed middle line from tip to tail; the selected panel's darts have a
  dotted line from the foot with how far in the dart is, and their width, depth and tail written by them.
  The legs of a dart, of either kind, have no length written by them.
- **What holds a panel in place** when its outline changes counts a sewn edge that a point or a dart
  divided as one edge, and does not count a seam that sews the panel to itself alone. Without this a dart
  added to a panel with a sewn hem moved the panel on the table.

## Why

One layer keeps the dart a dart: the card, the drags and the three kinds of legs are the V's. Measuring
from an edge is what a pattern maker does (square up from the hem, so far from the centre back) and it is
what makes the dart follow a change made earlier. The slit keeps the rule that a panel is one outline,
which every operation and the drawing rely on; a list of holes beside the outline would have had to be
taught to each of them.

## What we gave up

- The edge the dart is measured from is divided at the foot: it has a corner there and its length is
  written in two parts. A new seam over it is sewn along both parts.
- The dart's cloth is cut away, as the V's is, not folded inside the garment.
- It is measured from one edge only: not from a line or from two edges.
- Only its four corners are checked against the outline. A cut through it is refused: neither piece
  keeps half a dart.
