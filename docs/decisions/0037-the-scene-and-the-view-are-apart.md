# 0037. The 3D view's scene is kept apart from how it is seen

**Date:** 29 November 2026, with the owner
**Issues/PRs:** none

## Context

A `render::Scene` held the camera's matrix, the light and the gizmo beside the
cloth and the body. The window copied the whole scene for every picture to put
those in, and the renderer sent all of the cloth to the graphics card again,
also when only the camera had moved. The camera's directions were worked out
in four places.

## Decision

- A `Scene` is what there is to see: the surfaces, the lines and the
  background.
- A `View` (`OrbitCamera::view`) is how a picture of one size sees it. Drawing,
  picking and the gizmo all read it.
- What is drawn in front of everything, the gizmo, is a list of surfaces handed
  to the renderer beside the scene.
- `Renderer::draw(scene, view, overlay)` takes the scene as a
  `std::shared_ptr<const Scene>`, sends it to the card once and keeps it there
  while it is the one drawn. A scene is not changed after it has been drawn.

## Why

An unchanged cloth costs nothing to send again: with 150,000 particles and
their triangles drawn, a picture that differs only in the camera took 12 ms
instead of 25 (in a picture of 64 x 64 pixels, on the owner's machine). There is
one place that says how space lands in a picture.

## What we gave up

Whoever draws keeps a scene in a `shared_ptr` and makes another to change
anything in it. A change made to a scene that was drawn is not seen, and
nothing says so.
