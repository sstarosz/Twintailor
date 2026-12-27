# Issues and pull requests

What is planned is in GitHub's milestones and issues; what is done is in [`CHANGELOG.md`](../CHANGELOG.md).

## Issues

- A limit, a doubt or an improvement that is not part of the request is not left in the chat or in a comment. It is drafted in
  `scratch/<topic>-issues.md` (not in git): one `## Title` for each, a `**Labels:** a, b` line, then **What**, **Why** and
  **Done when**. The report points to it.
- The owner decides what is filed. Then `python scratch/make_issues.py <file> --create` files it; without `--create` it only shows it.
- An issue has the code of its [module](architecture.md#modules) as a label and a line in that module's meta issue. One for a new
  feature says who would use it and when.
- A cleanup that is small, in code you already changed and covered by tests, is done now.

## Pull requests

    gh pr create --milestone 0.3 --label Enhancement --label SEAM --label V3D ...

- It targets `main`, never another pull request's branch. Several small issues go in one, one commit each.
- **Labels**: its kind (`Bug`, `Enhancement`, `Documentation`), `Performance` where it applies, and the code of each
  [module](architecture.md#modules) it changes. `Core`, `Sim`, `Session`, `Render`, `Qt`, `Tests` and `UI/UX` are for old issues only.
- **Milestone**: that of the issues it closes; if that is not clear, ask.
- The description follows the template. `Closes #N` for an issue it finishes, `Refs #N` for one it only moves forward.
- Neither it nor a commit has paths of the owner's machine, a "Requested by" line or links to claude.ai sessions.
- A limit that users must know is also in [known limits](known-limits.md).

### A scene to open

Where the effect is seen only on a special pattern, the owner gets that pattern ready to open. A new feature is shown in a
sample (File > Samples) where one fits. Anything else, such as a mended fault, gets a project file in `tests/scenes/`, named after what is
seen (`cloth-in-a-heap.twintail`): a few panels, no avatar. Where only an avatar shows it, the file is handed over and not kept.

The description says which file to open, what to press, and what is seen on `main` and on the branch. `SceneTests` opens and plays
every file there, but does not say that the drape is right: a fault of the solver also gets a test of its own or a set-up in the
[physics rating](cloth-physics.md). A scene that no longer shows anything is deleted.

### Pictures

A change of what the window shows has pictures, before and after. `twintailor_window_shots <folder>` makes them off screen; add a
scene to it where it does not look yet. They go on the `pictures` branch, in a folder named after the pull request, and are linked as
`https://github.com/sstarosz/Twintailor/blob/pictures/432/after-dart-inside.png?raw=true`.

- A picture that compares things says on itself what is what: a label over each column and beside each row, "Before" and "After".
- New set-ups of the physics rating have a picture each, from its page, with what should happen and what happens today.
- A new feature also has its picture in `CHANGELOG.md`, with the same kind of link, as its text becomes that of the release.
