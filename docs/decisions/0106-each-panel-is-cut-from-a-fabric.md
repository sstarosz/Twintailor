# 0106. Each panel is cut from a fabric of the pattern's list

**Date:** 19 December 2026, with the owner
**Issues/PRs:** #498

## Context

A pattern had one fabric, its thickness, for every panel. A navy skirt with one red pleat, or a thin
shirt over thicker trousers, could not be made.

## Decision

- A pattern has a list of fabrics, never empty. A fabric has a name, the colours of its front and back
  (its look) and its thickness (its physics). The two groups stay apart in the Attribute Editor, and
  weight, stiffness, stretch and friction join the second.
- A panel names its fabric, or none. With none it is cut from what the panel it follows or was split
  from is cut from, else from the first in the list.
- The ready fabrics are specific cloths with their real names, such as Cotton Poplin. One that is
  added is copied into the pattern. Groups of them come when there are more.
- A panel has its fabric's colour in 3D and on the table. What a panel is, chosen or an instance, is
  said on the table by its outline alone. Pale colours are darkened there.

## Why

- "Cotton" alone has no single weight or stiffness, so it could not have honest numbers.
- A copy in the file opens the same on another computer, and a later version of the program that
  changes a ready fabric changes no pattern.
- A fill tinted violet or amber would not be the fabric's colour. The table's lines, names and lengths
  are light, and cannot be read on a white cloth.

## What follows

- The cloth solver still takes one thickness, the thickest panel's, for the whole garment.
- The file's version is 5. A file with the one thickness opens with it as its only fabric's.
