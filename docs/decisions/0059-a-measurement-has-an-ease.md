# 0059. A measurement has an ease

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #250

## Context

A garment is seldom the size of the body: a stocking is tighter, a jacket looser. With a measurement
used in a formula as it was measured, every formula had to add the room itself (`calf * (1 - negative_ease)`),
and a parameter for the ease was needed beside each measurement.

## Decision

- A measurement has an **ease**: a number of cm to add (negative: to take away), or a share of its length
  (`-3 %`). Formulas that use the measurement get its length with the ease (`Measurement::eased`); the
  tape on the body and the stored `length` stay what was measured, so measuring again changes the length
  and keeps the ease.
- It is typed in a box beside the measurement's length under Parameters: `2 cm`, `-3 %`, nothing. The list
  shows what the length comes to. One undo step; the outlines follow where a formula uses it.
- It is saved on a line of its own after the measurement (`ease <id> <number> <share>`), written only when
  there is one, so a file without it opens as before.
- A name must be one a formula can use (letters, digits, underscores). Formulas hold the measurement and
  not its name, so a rename shows in every formula and layer at once.

## Why

It is one number of the measurement, found where the measurement is, instead of a formula repeated in every
layer that uses it. A stocking sample says `calf` where it means the calf with its room.

## What we gave up

- One ease, not one per garment: a second garment on the same body with another ease needs another
  measurement or a formula.
- An ease cannot be a formula or a parameter yet.
