# 0123. A change of the solver is rated beside `main`, and each merge is kept

**Date:** 22 December 2026, with the owner
**Issues/PRs:** #497, #537

## Context

The physics tests (0117) were run by hand. Nothing showed whether the solver gets better over the weeks, and a change
could be merged with no word on what it made worse.

## Decision

- A change to the simulator comes with proof that the cloth is not worse: its rating beside that of `main`.
- GitHub makes it, on pull requests that change the solver and on request, never on all. It informs and blocks nothing:
  0117 holds, the tests rate and do not fail a build.
- Each merge to `main` is rated and its answers are kept on a branch of their own, `ratings`, beside a page with the
  trend of each test. GitHub shows that page as it is. GitHub Pages would need a setting and a public site, and
  what a workflow keeps is gone after 90 days. The films are 16 MB a run, too much for a branch, so only they go then.
- The time of a step is left out there, as the runners differ. It stays a measurement on the owner's machine.
- The program runs several set-ups at once itself (`--at-once`), and whoever is done takes the next. Split by test into
  jobs, "layers" alone would keep all the others waiting, each job would build or fetch the program, and the parts would
  have to be put together again.
- What is worse is decided by the rules in `physics.html`, which `rating.mjs` reads from there: the comment and the page
  cannot disagree. It is JavaScript for that reason, and Node.js is on GitHub's runners already.

## What follows

- When the score changes, the whole history is scored by the new one, as the answers are kept and not only the scores.
- A new set-up moves the line of its test. The points won and lost are over the set-ups both runs have.
