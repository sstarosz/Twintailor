# 0032. A body is a surface, and there is one type for it

**Date:** 28 November 2026, with the owner
**Issues/PRs:** none

## Decision

- What the cloth rests on is a surface made ready to collide with (`sim::Body`,
  its `DistanceField`). There are no other kinds of body.
- A body's surface is `BodySurface` (`core/Avatar.h`): what an avatar's file
  gives, what the document's `Avatar` holds and what is drawn. The session shows
  the avatar's own, not a copy.
- Tests that need a body in memory make a rounded limb as a surface
  (`tests/support/Limb.h`).

## Why

The program only ever made bodies from avatars. Rounded limbs (`Capsule`) were
used by tests alone, yet the cloth's step carried a second way to meet a body
for them. A detailed avatar, tens of MB, was held twice.

## What we gave up

An exact and quick round body: the tests' ball has flat faces and its distances
come from a grid, so the cloth on it settles a little otherwise. A simple shape
to rest cloth on, should the artist want one, would be a new thing to design.
