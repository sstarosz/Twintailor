# 0124. Set-ups for the next milestone have a score of their own

**Date:** 22 December 2026, with the owner
**Issues/PRs:** #497

## Context

"Cloth on a body" scored 73. Its four set-ups with an arm that rises scored 8, all others about 99. They ask what a
moving avatar will need, and the program has none yet, so they hid how cloth does on a body that stands still.

## Decision

- The rating has a group "Next milestone" with its own score. Its set-ups run and are shown, and count in no other
  score and not in the verdict.
- A list in `physics.html` says which set-ups are in it, by test and name. The kept runs hold names only, so this
  groups the whole history the same way.
- This is score 2.1. 2.0 and 1.0 stay as they were and count every set-up.

## What follows

- On GitHub, "Cloth on a body" goes from 73 to 99 and all set-ups from 89 to 91 over the whole history. The cloth
  did not change.
- When the milestone begins, its lines come out of the list, and the scores fall by what is still wrong.
