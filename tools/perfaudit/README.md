# perfaudit: finds slow patterns in C++ code

It reads C++ with clang, looks for work that is done more often than needed and for data that lies badly in memory, puts the most
promising places first, and says what to do about each. It is written for AI agents, and reads as well for people. It knows no
processor and no compiler: what it looks for is slow everywhere. It changes no code.

It needs Python 3.10 or newer, LLVM (`libclang` and `clang-tidy`; nothing from PyPI), and a `compile_commands.json`, which CMake
writes with `CMAKE_EXPORT_COMPILE_COMMANDS=ON`. It works on any C++ project that has one.

## Use

    python tools/perfaudit/audit.py                        # the 20 most promising places, with guidance
    python tools/perfaudit/audit.py --changed main         # only in files changed since main: for one's own change
    python tools/perfaudit/audit.py libs/sim --top 40      # only in these folders or files
    python tools/perfaudit/audit.py --rule walk-in-loop    # one rule
    python tools/perfaudit/audit.py --new-since old.json   # what was not in an earlier report.json
    python tools/perfaudit/audit.py --explain rules        # the rules; --explain RULE for its guidance

All findings are in `out/perfaudit/report.json`, what was printed in `report.md` beside it. What has not changed is not read
again; a changed header makes it read all files anew.

## For an agent: a round of optimising

1. Run it. Take the first finding that the code and its callers show to matter: many items, or run often.
2. Measure that place before the change, with the project's benchmark or a profiler, in an optimised build.
3. Change one thing as the guidance says. Run the tests, and measure again. Not clearly faster: take it back.
4. A finding that is wrong or not worth it gets its reason in the code, and is not reported again:
   `// perfaudit: allow(rule-name) the reason`.
5. Run it again with `--new-since` and the earlier report, to see that the change brought in nothing new.

## What it finds

| | Rules |
| --- | --- |
| Work done twice | `unchanging-call-in-loop`, `repeated-call`, `repeated-lookup`, `copy-returned` |
| The same data gone through again | `repeated-pass`, `walk-in-loop`, `all-pairs`, `list-read-once` |
| The wrong data structure | `search-in-loop`, `shifting-in-loop`, `map-by-number`, `map-walked`, `list-of-lists`, `list-of-pointers` |
| What should lie together or apart | `hot-and-cold-together`, `apart-but-used-together`, `padding` |
| Memory asked for again and again | `container-made-in-loop` |
| Needless copies and other small things | clang-tidy's `performance-*` checks, ranked with the rest |

It follows calls through all files: a search hidden in a function is found at the loop that calls it, and a function called
from three loops deep counts as hot.

## Settings

`.perfaudit.json` in the root of the project:

    { "exclude": ["tests/*"], "hot": { "::Solver::step$": 2 } }

`exclude` leaves files out. `hot` says what the tool cannot see: functions that run again and again from outside (each frame,
each step), by a regular expression on their full name, and for how many loops that counts.

## Limits

- It does not run the code. It cannot know that a list has three items, so many findings are true but not worth a change.
- It does not follow function pointers, `std::function`, virtual calls to what overrides them, signals, or threads.
- A change through a global or through a second pointer to the same object is not seen, so check that before keeping a result.
- Code in templates is read as written: what depends on a template parameter is often unknown to it.
- A better algorithm is beyond it. It shows where time may go, not that a grid would save asking at all.

## How it is made

`clang.py` calls libclang. `facts.py` reads one file into plain facts. `rules.py` puts the facts of all files together and ranks
them. `guide.md` holds the guidance. `run.py` is the command line. A new rule needs a weight in `rules.py`, a section in `guide.md`
and lines in `tests/cases/` that it must find, marked `// finds: rule`; whatever is not marked must not be found.

    python tools/perfaudit/tests/test_perfaudit.py
