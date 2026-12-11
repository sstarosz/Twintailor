## What changes

<!-- One contained step. What it does and how to use it. -->
<!-- `Closes #N` for an issue this finishes; `Refs #N` for one it only moves forward, with what is still open on it. -->

## Limits

<!-- What it does not do yet; written down in docs/known-limits.md or ROADMAP.md too. -->

## Checked

- [ ] A test that fails without this change
- [ ] Builds without warnings
- [ ] The clang-tidy presets build (`x64-win-msvc2026-tidy` and `x64-win-msvc2026-analyze`) if a library changed
- [ ] Benchmarks run locally (`ctest --preset x64-win-msvc2026-benchmarks`) if `sim`, `session` or the drawing changed; numbers that moved, and why:
- [ ] Tried in the window (say what), or say what could not be tried
- [ ] `README.md`, `docs/` and `ROADMAP.md` are current
