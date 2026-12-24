# 0131. The cloth knows which garment is worn over which

**Date:** 23 December 2026

## Context

A shirt came through the jacket over it, and stayed there. The solver kept two pieces of cloth apart on whichever side of
each other they were. Once a corner was through, that was its side, and it was held there. What moved crossing cloth out
looked only at the crossing itself: it made the line where the two meet shorter. Where a sleeve lies half inside another
that line runs from end to end and has no shorter place to go.

Garments get there in several ways. A jacket is laid round the body, not round the shirt that hangs on it, and so starts
inside its sleeves. The body pushes the shirt out through the jacket. A shut seam of the shirt was drawn in anew while the
jacket was sewn, and let its cloth through.

## Decision

When cloth begins to be sewn, the solver works out for each two garments which is worn over the other. A garment is the
panels sewn together. The one laid outside where the two lie over each other is over the other; laid partly through each
other, the one put on later is. Cloth that goes on from a drape without being sewn, as in a project that is opened, is
asked the same at its first step. A panel that is activated and never hung before is put on: it is sewn, and the order
asked, also where its edges lie together already (added 24 December 2026; it was taken to be sewn and worn, and stayed
through what hung there). One that hung before goes on as it was. So which panels have hung is kept with
the drape: in the file, for undo, and when the pattern changes. From then on:

- **Which side a particle is on is known, not remembered.** Once a step each particle near another garment is looked at. Whether
  one of an outer garment is inside the inner one is told by the winding number: how much of all round it the inner
  garment's cloth covers. It has an answer in a sleeve half pulled through, where the nearest triangle's side has none.
- **What is on the wrong side goes back through**, and what it crosses does not hold it. The outer garment is moved. It gets
  no speed from it.
- **At a crossing of two garments the way out is the outer cloth's own way out**, and is taken six times as fast as where it is
  guessed. Where it is guessed, cloth is moved out less and less once no seam is drawn in, as something may hold it there
  for good. Where it is known it is not (added 23 December 2026): cloth drawn tight over a shoulder came through a
  little at a time, and stayed. Against cloth that stands still, as a frozen piece, the order is forgotten
  once moving the cloth out has not helped for up to a second: only one of the two can give, and a pin on the other side
  may hold that one there for good. Pushed out by any rule of the order it shook at some particle distances, at 100 cm a
  second and more. Until then the order holds: a sleeve sewn round a frozen one, laid partly through it, comes out.
- **Two garments beside each other have no order** (added 24 December 2026). Where the near sides of two garments face each other,
  neither is inside the other. A tube sewn above one that lay on an arm was taken to be worn over it, by its far side, and the
  lower one was pulled into it, right through its cloth. With more than 0.4 times as many particles that face the other's near
  side as lie over it, there is no order: 0.6 or more in that case, 0.15 at most in the samples.
- **A garment whose seams have met stays one piece** while another is sewn.

A hand that takes hold of cloth ends the order until cloth is sewn again or the pattern changes: it may lead cloth out from under other cloth.

## What follows

Places where cloth is through cloth, with 2 and 1 cm between particles:

| | before | now |
| --- | ---: | ---: |
| The set-ups of cloth sewn over cloth in the physics rating, all together | 952 | 33 |
| Garment through garment in the School uniform, mean of 8 particle distances: all sewn at once | 336 | 35 |
| The same, the jacket sewn over the draped shirt and skirt | 299 | 18 |

A shirt much wider than the jacket's sleeve over it is gathered inside. It crumples there, and can go through itself.

A step takes longer where garments are worn over each other. Over the first 2 s on the owner's computer: the School uniform
125 ms for 96, the T-shirt and trousers 16.4 for 13.0; the Fitted shirt and the Pleated skirt as before. The search for what
is on the wrong side is about 5 ms of the uniform's step: it looks first at the triangle that was nearest the step before,
sees cloth far off as one piece where that cannot change the answer, and shares the particles out in small lots. The rest is
in the parts that keep cloth from cloth.

A garment sewn over none, and cloth that is one garment, moves as before, but for its seams: they stay joined while another
is sewn.

## Tried and left

- The nearest triangle's side, or the nearest corner's or edge's, instead of the winding number: wrong at the armpit, where a sleeve
  is nearer to the shirt's body than to its sleeve.
- The inner garment ten times as heavy against the outer: as few crossings, but then a tight band would not draw in a
  loose shirt.
- The inner garment sewn first, the outer one waiting: no better on the School uniform and worse on the small set-ups.
- The inner cloth brought in little by little, held apart from itself: it did not crumple through itself, and did not go in.
- The order asked of the user (Worn > Order): it says the same as where the garment was laid.
