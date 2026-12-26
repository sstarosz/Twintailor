# 0121. Only pieces being sewn to each other are held up; all other cloth has its weight

**Date:** 22 December 2026
**Issues/PRs:** #497

## Context

While any seam was closing, all cloth that was not draped yet weighed 3 % of its weight. A loose sheet hung in the air
until the last seam of the scene was shut, or for three seconds if one could not close. The owner asked why cloth
loses its force while seams close, and why one has to wait for it.

## Decision

- Pieces that are sewn to each other are held up where they are arranged, as by hands, until their own threads are
  drawn in (0119: a third of a second at most). They do not fall at all meanwhile.
- Three kinds of them are bent slowly meanwhile, as by a damping of 1 second, where a fabric has 0.16 at most (added 24
  December 2026): narrow pieces, up to 8 cm wide, what is sewn to them, and what is sewn under a garment that has one. The hands let a
  piece bend, but not flap. Jerked along by their seams alone, a waistband and the loose shirt under it tipped the band over,
  and the skirt sewn to the band then slid up over it: the band was folded at 148 of 1280 places, now at 30. With the shirt alone
  kept calm, the School uniform's band still folded at 3 of 15 particle distances, with both at 1 of 47. The Pleated skirt
  has no shirt under it: with its band slowed alone, the skirt pulled the band over at 5 of 72, slowed too at 1. All other cloth is
  not slowed: a jacket's body and sleeve then went through each other at the armhole at 56 places, not 32 (mean of 40), and the
  walls of a box of card at 22 places on their way, not 6 (mean of 24). Nor is a piece that its seam gathers, as a ruffle, or
  folds: it has to turn as fast as the seam draws it in.
- Such a piece also loses the speed it has within 0.1 s. It has no weight, so nothing else slows it: a waistband drawn down to its
  skirt at 1 m a second went past the edge, which turned it over. A band 3 cm wide, drawn 8 to 16 cm to a sheet, turned over at 15 of
  21 starts, now at 3. Its seams shut as soon as before, because the seam draws it anew in every sub-step.
- From then on they have their weight, also when a seam elsewhere, or one of their own, stays open.
- All other cloth has its weight from the first moment.

## Tried and left

Full weight for everything from the first moment. Pieces fall 20 cm and more before their seams are shut: the T-shirt
of the T-shirt and trousers sample ended round the hips, and the trousers lay crumpled at the feet.

Held stiffer instead of slower, twenty times as stiff as the fabric: the waistband stood too, but cloth that has to gather
could not. A ruffle three times as long as its seam went through itself at half as many places again, a sheet rolled into
a loop did so too, and a collar stood 4 cm off the neck. A hundred times as stiff, a sleeve pushed up an arm went through
itself at 11 of 15 particle distances.

## What we gave up

For the third of a second in which a garment is sewn, its pieces are held by nothing that a person could point at.
