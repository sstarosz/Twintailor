# 0107. A fabric has weight, stiffness and friction in the units they are measured in

**Date:** 19 December 2026, with the owner
**Issues/PRs:** #498

## Context

All cloth weighed 200 g/m² and had one friction, and its stiffness followed from its thickness. The five
ready fabrics looked different and all fell as a cotton.

## Decision

- A fabric has a weight in g/m², a stiffness in µN·m (its bending rigidity) and a friction, beside its
  thickness. What each may be is in one table, `fabricNumbers`, which the file, the command and the window read.
- Each panel is worked out with its own fabric's numbers. Across a seam the stiffness is what two fabrics in
  a row are together; where two fabrics touch, the friction is halfway between theirs.
- Thickness no longer makes a fabric stiffer. A file without the new numbers gets the stiffness its thickness
  gave it before, so it falls as it did.
- A new pattern's Cotton Poplin keeps the numbers the program has always had, so no pattern falls differently.

## Why

- These are the numbers a textile laboratory gives, so a fabric can be copied from its data sheet.
- Measured, and what the ready fabrics start from: a cotton denim of 354 g/m², 0.80 mm and 0.273 gf·cm²/cm,
  27 µN·m (Kawabata system, [a study of denims](https://li05.tci-thaijo.org/index.php/Textile/article/download/1056/583/9138));
  a cotton single jersey of 0.0066 gf·cm²/cm, 0.65 µN·m
  ([a study of fabric hand](https://static.fibre2fashion.com/articleresources/PdfFiles/60/5963.pdf)), and one of
  145 g/m² and 0.68 mm, and a wool of 211 g/m² and 0.62 mm
  ([a thesis, table 3.1](https://etheses.whiterose.ac.uk/id/eprint/16070/1/Wang_Y_Design_PhD_2016.pdf)); a silk satin of
  70 g/m² and 0.18 mm ([a study of silks](https://iastatedigitalpress.com/itaa/article/3136/galley/3009/view)).
- Not found measured, and estimated: the stiffness of the wool and the silk, and all frictions. Laboratories
  measure friction against steel, which is lower than against a body.

## What follows

- Stretch, and a direction of the cloth (its grain), came next: [0108](0108-cloth-stretches-along-its-grain.md).
- The stiffness became two, along the warp and the weft: [0110](0110-cloth-bends-by-its-warp-and-its-weft.md).
- The cloth solver still keeps all layers as far apart as the thickest fabric.
