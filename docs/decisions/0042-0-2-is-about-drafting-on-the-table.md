# 0042. 0.2 is about drafting on the table; placing and cloth wait for 0.3

**Date:** 30 November 2026, with the owner
**Issues/PRs:** milestones 0.2 and 0.3

## Context

The 0.2 milestone was filled while 0.1 was made, from notes taken while using
the program: seams, placing on the body, the cloth, export, the window. It
held sixty issues with no single aim, so it could not be finished in one
piece or checked against a garment.

Drafting a pattern is what the program does that a mesh editor cannot, and
it is where 0.1 is thinnest: the starting shapes are a rectangle, a circle and
a ring; corners are moved one at a time; a value is typed in a dock; there are
no darts, pleats or bands; and an edge's length cannot be used in a formula.
The costumes that 3D characters wear need all of these.

## Decision

- **0.2, "drafting on the table":** an artist drafts a fitted garment by hand
  on the table, without writing code. The docks only show and fine-tune.
  What is drafted stays parametric: a changed bust or waist is followed by
  every piece made from it.
- **The aim is a set of target garments, not a list of features.** Each one
  becomes a sample in File > Samples, with its tests in `SamplesTests.cpp`:
  1. thigh-high stockings with a top band;
  2. a pleated skirt with a waistband;
  3. a shirt: a bodice with waist darts, a front placket, set-in sleeves with
     cuffs, and a collar stand with a collar;
  4. a cropped jacket with a V-shaped back hem, lapels and a collar;
  5. the four together as one school uniform.

  A feature is in 0.2 when one of these needs it or when it makes drafting
  them easier. The targets are named for what they are, never after a
  costume or a product they resemble.
- **On the table:** a card next to the pointer for every drawing tool, with
  its numbers and units (a circle by its radius or its diameter), as the
  length bar has. A number typed during a drag, handles for exact moves,
  selected edges, and a right-click menu on edges, corners and panels.
- **New operations:** darts, pleats, a band along an edge, curves of several
  segments on one edge, internal lines with free points, construction lines
  set by measurements, and lengths that can be measured and used in formulas.
- **Never lose work comes first, whatever the milestone:** the crashes and
  the file faults found while 0.1 was made stay in 0.2.
- **Seams on the table come only as far as the targets need:** choosing a
  seam with a click, deleting it, and copies that come sewn.
- **A new milestone, 0.3 "placing and cloth",** takes the rest of the old
  0.2: alignment points on the avatar, several panels selected in 3D,
  fabrics, the solver on several threads, export options, the cloth's
  faults. "0.x" is what comes after 0.3.
- **A drape that stays put comes into 0.2**, before the drafting steps, after
  the owner drafted stockings and a shirt by hand in 0.1.0. Any change in 2D or
  3D pauses the cloth; draped cloth is not disturbed by a change elsewhere or
  by sewing in stages; a stocking wraps all the way down a leg; selected panels
  are reset by themselves. A pattern cannot be judged on a drape that moves by
  itself. The rest of 0.3 stays there.
- A point added on a sewn edge keeping it sewn (#96) comes into 0.2 too.
- Seams along part of an edge, and one edge sewn to several, stay in 0.x.
  The targets sew to several edges by adding points to the longer edge
  (a waistband split at each pleat). If that is too slow to work with, they
  move into 0.2.

## Why

- One aim can be finished and checked: a target garment either can be drafted
  by hand or it cannot.
- Drafting is the part only a parametric pattern program does. A drape is
  only as good as the pattern under it.
- The owner made such costumes before with scripts. Doing them on the table
  shows what is missing faster than lists of ideas do.

## What we gave up

- Placing panels on the body by alignment points, pins, fabric presets, the
  solver on several threads and export options wait for 0.3.
- Pleats and layered garments drape no better than in 0.1. A pleat is drawn
  in 2D but is not folded and held in 3D, and cloth meets cloth only
  particle to particle. This is for 0.3 and later.
- The targets' trims and hard parts (a tie, a belt with its buckle, boots,
  binding along the edges) are left out of 0.2. They are wanted later, after
  0.3 (ROADMAP, "Trims and hard parts").
- Look at this again if users of 0.1 report problems in 3D that stop them
  from working.
