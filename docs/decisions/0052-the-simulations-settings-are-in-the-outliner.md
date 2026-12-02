# 0052. The simulation's settings are in the Outliner, not in the View menu

**Date:** 2 December 2026, with the owner
**Issues/PRs:** #251

## Context

The ground could be switched off from the View menu. The View menu is for what
is drawn; a setting that changes how the cloth behaves does not belong in it,
and the next ones (gravity, the fabric, collision with itself) would have
nowhere to go.

## Decision

- The Outliner's first row is **Simulation**. Choosing it shows the simulation's
  settings in the Attribute Editor, as choosing a panel shows the panel's. Today
  it holds the **Ground**.
- The View menu holds only what is seen. **Floor grid** draws or hides the grid
  of the floor and changes nothing in the simulation. It is not saved.
- The ground is still saved with the scene (`ground off`), is no undo step, and
  pauses the cloth when it is switched, as hiding the body does.

## Why

The docks show and fine-tune; the viewport and menus say what is seen. Putting
the simulation in the tree gives every later setting a place, and a file can
hold them together.

## What we gave up

The body's eye in the Outliner also takes the body out of the simulation, which
is the same mixing. It stays as it is until the body's collision becomes a
setting of the simulation, in a pull request of its own.
