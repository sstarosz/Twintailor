# 0076. A header declares what it only names

**Date:** 8 December 2026
**Issues/PRs:** none

## Context

A header included whatever gave it a name, so an include reached far past
those who needed it: everything above `session` read `sim/Cloth.h` through
`Session.h`, and a change of the cloth compiled all of it again.

## Decision

A header includes what it needs whole, and declares what it only names. The
exact rule is in [`architecture.md`](../architecture.md#inside-a-library).

For this, `PanelEdge` is with the other names in `core/Ids.h`, `Threading` has
a header of its own (`session/Threading.h`), and what the cloth tells is
`ClothNews`, beside `Simulation` instead of inside it, so that `Session.h` can
declare it.

## Why

A change of a header compiles fewer files again, and the includes of a header
say what it is made of.

## What we gave up

Short include lists in the sources: whoever calls a function includes the types
it is handed. A source may still use what its headers include, so
`misc-include-cleaner` stays off.

Left as they are, because moving a type was needed and not only declaring it:
`sim/Layout.h` and `sim/Mesh.h` include `core/Document.h` for `Arrangement` and
`Fabric`, and `render/SceneOf.h` includes `session/Drafting.h` for `ClothSpot`.
Look at these again if a change of those headers is slow to build.
