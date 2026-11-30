# 0045. Claude opens pull requests, the owner merges

**Date:** 30 November 2026, with the owner

## Context

Claude asked before every commit and pull request. Each step waited for an
answer that was nearly always yes.

## Decision

- When a step is built and tested, Claude commits, pushes its branch and opens
  the pull request without asking.
- Claude never merges. Nothing reaches `main` but by the owner's merge.
- What else reaches outside or cannot be taken back is still asked for: filing
  issues, new benchmark baselines, tags and releases, a force push.

## Why

A pull request changes nothing until it is merged, and it is where the owner
reads and tries a change.

## What we gave up

A look at a change before it is on GitHub.
