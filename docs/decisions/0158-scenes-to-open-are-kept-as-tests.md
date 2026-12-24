# 0158. Scenes to open are kept in the repository and played by a test

**Date:** 24 December 2026, for the owner to accept
**Issues/PRs:** none

## Context

A change that shows only on a special pattern is hard to try: the owner had to build the pattern first. The owner asked for a
project file or a sample with such a pull request, and that useful files are kept as test files.

## Decision

- A pull request whose effect needs a special pattern brings a sample or a scene. Scenes are project files in `tests/scenes/`.
- `tests/integration/SceneTests.cpp` opens every file there and plays one second of it through the session, as the window does.
  It fails when a file does not open, its pattern has errors, a panel gets no mesh, the cloth saved in it does not hang again,
  or the cloth breaks down or is thrown away.
- A scene holds no avatar.
- `.gitattributes` keeps git from changing the line ends of project files: with the ends git writes on Windows they do not open.

## Why

- Under `tests/`, not `docs/`: GitHub does not build a change that touches only `docs/`, so a scene there could break unseen.
- One place and no list to keep: a file put in the folder is tested.
- The test does not judge the drape. A scene is made to show something to the eye, and the solver is rated on plain set-ups
  with a known answer.
- The avatar is the user's input, and would make each file large.

## What we gave up

- Every scene adds to the time of the tests: one light scene takes about half a second. If the folder grows, tag the test `[slow]` or
  play fewer steps.
- An effect that only an avatar shows has no scene in the repository.
