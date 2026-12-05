# 0066. A line drawn after pressed pleats is trued

**Date:** 5 December 2026, with the owner
**Issues/PRs:** #228

## Context

The uniform's skirt has a ribbon 2 cm wide round it, 4 cm above the hem. In the owner's reference draft it
is sewn on at two marked lines before the pleats are pressed, across the cloth the pleats hide as well. In
Twintailor a line drawn across the Pleated skirt sample after its Pleats layer was one straight or curved
piece on the flat panel. With the pleats pressed shut, each layer of a pleat then had the line at a
different height: folded, the marks stepped at every fold, as the hem did before it was trued
([0065](0065-a-hem-shaped-after-pressed-pleats-is-trued.md)).

## Decision

- **A line drawn across pressed pleats below their hip line is trued**, as the hem is, with the same
  code. Worn, it is the line drawn; on the flat panel it zigzags across each pleat, so that every layer of
  a pleat is marked where the face over it is.
- **The line keeps what was drawn**: `InternalLine::start`, `end` and `bulge` are the line as drawn, which
  is the line worn. `InternalLine::flat` holds where it lies on the flat panel, and `linePoints` follows
  it: the table draws it, a click finds it there. `pointOnLine` stays on the line as drawn, so that its
  handle bends what was drawn.
- **Lines are trued once a panel's layers have all been applied** (`outline::trueTheLines`, at the end of
  each panel's build). The layers work on the drawn lines: a cut along a line cuts along the drawn line,
  and the hem that leaves is trued by 0065. An instance's layers start from its source's drawn lines.
- **The 3D view draws the selected panel's lines on its cloth**, in grey, as it draws the hip line: on the
  face, the cloth a pressed pleat hides left out. A trued line lies straight there, as drawn.

## Why

It is how the ribbon is placed on a real pleated skirt: marked on every layer, so that once pressed it
runs level round the body. The owner chose truing for the hem (0065); a line under the same pleats has
the same reason. Truing at the end of the build keeps every layer working on the line the user drew.

## What we gave up

- A trued line's handle in its middle is where the drawn line is: on the sample's skirt that is on its
  zigzag, but across a few wide pleats it can be off it by as much as the zigzag rises across one pleat.
- A line crossing a pleat above its hip line, where its lines slant, is left as drawn, as a hem is.
- A line is a mark only: the ribbon on it is not cloth, and it does not stiffen the pleats.
