# Pull requests and follow-ups

## Follow-ups: limits and improvements become issues

GitHub is the list of follow-up tasks
([decision 0020](decisions/0020-github-issues-are-the-follow-ups.md)). A
`scratch/*-issues.md` file is only a draft until its sections are filed
(`scratch/` is not in git).

Do not leave a limit, a doubt or a worthwhile improvement only in the chat or
in a code comment. When a change shows one that is not part of the request (a
cleanup around the code you touched, something you could not check, a limit
of what you built), keep the change small and note it for later:

1. Write it in `scratch/<topic>-issues.md` (for example
   `scratch/cloth-tab-issues.md`). Start the file with a few lines on where
   the issues were found, then one `## Title` section per issue, sections
   separated by `---`, each with a `**Labels:** a, b` line (labels the repo
   has: see `gh label list`; unknown ones are left out), then **What**,
   **Why** or **Idea**, and **Done when** (a test or a check that tells it is
   finished).
2. Say which cleanups you did not do, and why, in your report, and point to
   the file.
3. Check what would be made with
   `python scratch/make_issues.py scratch/<topic>-issues.md`. Only the owner
   decides to create them: add `--create` when asked to. It writes
   `**Issue:** #N` under each title it files, never files a section twice,
   links a title that is already on GitHub instead of making it again, and
   moves a file whose sections are all filed to `scratch/filed/`.
4. What is open and what is done is read from GitHub, not from the files:
   `python scratch/make_issues.py --status`.
5. A pull request that finishes an issue says `Closes #N`; one that only
   moves it forward says `Refs #N` and what is still open on it.
6. A new issue gets the code of its module as a label, and a line in the list of
   that module's meta issue ([modules](modules.md)). An issue for a new feature
   says who would use it and when.
7. A limit users must know is also written in
   [`known-limits.md`](known-limits.md)
   or `ROADMAP.md`; the issue is for the work to remove it.
7. A cleanup that is small, inside the code you already changed and covered
   by tests is done now, not noted.

## Pull requests: labels and a milestone

Every pull request is opened with labels and a milestone, and its description
follows `.github/pull_request_template.md`:

    gh pr create --milestone 0.3 --label Enhancement --label SEAM --label V3D ...

- **Labels** are the repo's own (`gh label list`). Start from the labels of
  the issues it closes, then make them true of the change: its kind (`Bug`,
  `Enhancement`, `Documentation`), `Performance` where it applies, and the code
  of each module it changes (`SEAM`, `SOL`; [modules](modules.md)). The library
  labels (`Core`, `Sim`, `Session`, `Render`, `Qt`), `Tests` and `UI/UX` are for
  old issues only. A new label is made only with a new module.
- **Milestone** is that of the issues it closes or moves forward (`0.2`,
  `0.3`, `0.x`); with no issue, the one `ROADMAP.md` puts the work in. If that
  is not clear, ask.
- Check with `gh pr view <number> --json labels,milestone`, and say in the
  report what was set.
- A pull request that makes a new choice adds its record to
  [`decisions/`](decisions/README.md); one that changes a rule changes
  [`architecture.md`](architecture.md).

## Pull requests: a scene to open

Where the effect of a pull request is seen only on a special pattern, the owner
gets that pattern ready to open, and never has to build it
([decision 0158](decisions/0158-scenes-to-open-are-kept-as-tests.md)):

- A new feature is shown in a sample (File > Samples), new or changed, where one
  fits.
- Anything else, such as a fault that is fixed, gets a scene: a project file in
  `tests/scenes/`, named after what is seen (`cloth-in-a-heap.twintail`).

The pull request says which file to open, what to press, and what is seen on
`main` and on the branch.

A scene is as small as shows the effect, a few panels, and holds no avatar.
Where only an avatar shows it, the file is handed over beside the pull request
and not kept. The test `scenes:` (`tests/integration/SceneTests.cpp`) finds every
file in the folder by itself, opens it and plays one second of it. It says that
the file still opens and its cloth is not lost, not that the drape is right:
a fault of the solver also gets a test of its own beside the solver, or a set-up
in the [physics rating](cloth-physics.md). A scene that no longer shows anything
is deleted.

## Pull requests: pictures of what the window shows

A pull request that changes what the window shows carries pictures: before
and after, or one picture when something is new. They are made off screen by
`twintailor_window_shots <folder>` (`tests/probes`), which saves a picture of
each card on the table as it opens and with its first number pulled far; add
a scene to it when the change is somewhere it does not look yet. The pictures
go on the `pictures` branch, one folder per pull request (`432/before-....png`,
`432/after-....png`), not on the pull request's own branch, and the body shows
them with links like
`https://github.com/sstarosz/Twintailor/blob/pictures/432/after-dart-inside.png?raw=true`.

A picture that compares things says on itself what is what: a label over each
column and beside each row, such as the fabric, and "Before" and "After".

A pull request that adds set-ups to the [physics rating](cloth-physics.md) has a
picture of each, with its name, what should happen and what the solver does
today. They are taken from the rating's page.

A new feature also has its picture in `CHANGELOG.md`, beside the line that tells
of it, with the same kind of link: the changelog's section becomes the text of
the GitHub release, where a path inside the repository does not work. A short GIF
is better where the feature is a movement; nothing makes one by itself yet.
