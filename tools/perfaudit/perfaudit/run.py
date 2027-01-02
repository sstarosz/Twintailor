"""The command line: which files are read, what is kept from the last run, and how the findings are written down."""
import argparse
import concurrent.futures
import fnmatch
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
import time
import traceback

from . import clang, facts, rules

HERE = os.path.dirname(os.path.abspath(__file__))
TIDY_CHECKS = ("-*,performance-*,-performance-enum-size,-performance-avoid-endl,-performance-no-int-to-ptr,"
               "readability-container-contains,readability-redundant-string-cstr,modernize-use-emplace")
# What is never worth reading in a command line for clang, as it only says where the output goes.
WARNING = re.compile(r"^(.*?):(\d+):\d+: (?:warning|error): (.*) \[([\w.,-]+)\]\s*$")


def split_command(command):
    if sys.platform != "win32":
        return shlex.split(command)
    import ctypes
    split = ctypes.windll.shell32.CommandLineToArgvW
    split.argtypes, split.restype = [ctypes.c_wchar_p, ctypes.POINTER(ctypes.c_int)], ctypes.POINTER(ctypes.c_wchar_p)
    count = ctypes.c_int()
    found = split(command, ctypes.byref(count))
    parts = [found[i] for i in range(count.value)]
    ctypes.windll.kernel32.LocalFree(ctypes.cast(found, ctypes.c_void_p))
    return parts


def same_case(path):
    return os.path.normcase(os.path.abspath(path)).replace("\\", "/")


class Project:
    """A folder of sources, its compile_commands.json and what .perfaudit.json says of it."""

    def __init__(self, root, database, config):
        self.root = os.path.abspath(root)
        self.database = database
        self.exclude = config.get("exclude", [])
        self.hot = config.get("hot", {})
        self.prefix = same_case(self.root).rstrip("/") + "/"

    def relative(self, path):
        """The path from the root with '/', or None for what is not the project's own."""
        full = same_case(path)
        if not full.startswith(self.prefix):
            return None
        name = os.path.abspath(path).replace("\\", "/")[len(self.prefix):]
        return None if any(fnmatch.fnmatch(name, pattern) for pattern in self.exclude) else name

    def units(self):
        """One command for each source file; of several build configurations the one that is optimised."""
        with open(self.database, encoding="utf-8") as file:
            entries = json.load(file)
        best = {}
        for entry in entries:
            path = os.path.join(entry["directory"], entry["file"])
            name = self.relative(path)
            if name is None or not os.path.exists(path):
                continue
            arguments = entry.get("arguments") or split_command(entry["command"])
            better = any(re.fullmatch(r"[-/]O[23sx]", a) for a in arguments)
            if name not in best or better and not best[name]["better"]:
                best[name] = {"name": name, "path": path, "directory": entry["directory"], "arguments": arguments, "better": better}
        return [best[name] for name in sorted(best)]


def for_libclang(unit):
    """The command line with clang in place of the compiler, which takes the same options."""
    compiler = re.sub(r"\.exe$", "", re.split(r"[\\/]", unit["arguments"][0])[-1].lower())
    name = "clang-cl" if compiler in ("cl", "clang-cl") else "clang" if compiler in ("gcc", "cc", "clang") else "clang++"
    return [name, "-ferror-limit=0", "-Wno-everything"] + unit["arguments"][1:] if name != "clang-cl" else \
        [name, "-w"] + [a for a in unit["arguments"][1:] if a not in ("/WX", "-WX")]


def read_unit(unit, root, exclude):
    project = Project(root, None, {"exclude": exclude})
    os.chdir(unit["directory"])
    try:
        found, problems = facts.read(for_libclang(unit), project.relative)
    except Exception as error:  # One file that the tool cannot take must not hide what is in the others.
        where = traceback.extract_tb(error.__traceback__)[-1]
        found, problems = None, [f"perfaudit itself failed: {error!r} at {os.path.basename(where.filename)}:{where.lineno}"]
    return {"facts": found, "problems": problems}


def tidy_unit(unit, root, exclude, program, database):
    project = Project(root, None, {"exclude": exclude})
    command = [program, "-p", os.path.dirname(database), "--quiet", "--config={}", "--checks=" + TIDY_CHECKS,
               "--header-filter=.*", unit["path"]]
    done = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace",
                          cwd=unit["directory"])
    warnings = []
    for line in done.stdout.splitlines():
        match = WARNING.match(line)
        if not match:
            continue
        name = project.relative(os.path.join(unit["directory"], match[1]))
        if name and "clang-diagnostic" not in match[4]:
            warnings.append({"file": name, "line": int(match[2]), "says": match[3], "check": match[4].split(",")[0]})
    failed = done.returncode != 0 and not warnings
    return {"warnings": warnings, "problems": [done.stderr.strip()[-400:] or "clang-tidy failed"] if failed else []}


class Cache:
    """Results by what they were made from: the source, its command, all headers of the project and this tool."""

    def __init__(self, folder, project, units):
        self.folder = folder
        os.makedirs(folder, exist_ok=True)
        for old in os.scandir(folder):  # nothing else ever takes away what older code left here
            if time.time() - old.stat().st_mtime > 7 * 24 * 3600:
                os.remove(old.path)
        common = hashlib.sha256()
        common.update(clang.text(clang.lib().clang_getClangVersion()).encode())
        common.update(json.dumps(project.exclude).encode())
        self.tool = {}  # what the result of each kind of reading also depends on
        for what, names in (("facts", ("clang.py", "facts.py", "run.py")), ("clang-tidy", ("run.py",))):
            self.tool[what] = b""
            for name in names:
                with open(os.path.join(HERE, name), "rb") as file:
                    self.tool[what] += hashlib.sha256(file.read()).digest()
        folders = sorted({unit["name"].split("/")[0] for unit in units})
        for folder_name in folders:
            for where, inner, files in os.walk(os.path.join(project.root, folder_name)):
                inner.sort()
                for name in sorted(files):
                    if name.endswith((".h", ".hpp", ".hh", ".hxx", ".inl", ".ipp")):
                        with open(os.path.join(where, name), "rb") as file:
                            common.update(name.encode() + file.read())
        self.common = common.digest()

    def path(self, unit, what):
        key = hashlib.sha256(self.common + self.tool[what] + what.encode() + json.dumps(unit["arguments"]).encode())
        with open(unit["path"], "rb") as file:
            key.update(file.read())
        return os.path.join(self.folder, key.hexdigest()[:32] + ".json")


def all_units(units, cache, jobs, what, work, *arguments):
    """work() of each unit, side by side, from the cache where it is there."""
    results, left = {}, []
    for unit in units:
        path = cache.path(unit, what)
        if os.path.exists(path):
            with open(path, encoding="utf-8") as file:
                results[unit["name"]] = json.load(file)
        else:
            left.append((unit, path))
    if left:
        print(f"perfaudit: {what}: reading {len(left)} of {len(units)} files", file=sys.stderr, flush=True)
    with concurrent.futures.ProcessPoolExecutor(max_workers=jobs) as pool:
        waiting = {pool.submit(work, unit, *arguments): (unit, path) for unit, path in left}
        for done in concurrent.futures.as_completed(waiting):
            unit, path = waiting[done]
            result = done.result()
            results[unit["name"]] = result
            if not result["problems"]:
                with open(path + ".part", "w", encoding="utf-8") as file:
                    json.dump(result, file)
                os.replace(path + ".part", path)
    return results


def guidance():
    """The sections of guide.md by rule."""
    with open(os.path.join(HERE, "guide.md"), encoding="utf-8") as file:
        parts = re.split(r"^## (\S+)\n", file.read(), flags=re.M)
    return {name: text.strip() for name, text in zip(parts[1::2], parts[2::2])}


def allowed(root, finding):
    """Whether the code says why it stays: `perfaudit: allow(rule) reason` on the line or in the comment right above it."""
    try:
        with open(os.path.join(root, finding["file"]), encoding="utf-8", errors="replace") as file:
            lines = file.read().splitlines()
    except OSError:
        return False
    at = finding["line"] - 1
    near = [lines[at]] if at < len(lines) else []
    while at > 0 and lines[at - 1].strip().startswith("//"):
        at -= 1
        near.append(lines[at])
    rule = re.escape(finding["rule"].split(":")[-1])
    return any(re.search(r"perfaudit: allow\(" + rule + r"\)\s+\w", line) for line in near)


def changed_files(root, base):
    def git(*arguments):
        return subprocess.run(["git", "-C", root, *arguments], capture_output=True, text=True, check=True).stdout.splitlines()
    top = git("rev-parse", "--show-toplevel")[0]
    names = git("diff", "--name-only", base) + git("ls-files", "--others", "--exclude-standard", "--full-name")
    return {os.path.relpath(os.path.join(top, n), root).replace("\\", "/") for n in names}


def grouped(findings):
    """Findings with the same cause together: one function that searches, called in many loops, is mended in one place."""
    groups = {}
    for finding in findings:
        key = (finding["rule"], finding["calls"]) if finding["calls"] else finding["id"]
        groups.setdefault(key, []).append(finding)
    return sorted(groups.values(), key=lambda g: (-g[0]["score"] * (1 + 0.1 * min(10, len(g))), g[0]["file"], g[0]["line"]))


def the_first(groups, top, each):
    """The first `top`, with no more than `each` of one rule, so that the most common one does not hide the others."""
    out, count = [], {}
    for group in groups:
        rule = group[0]["rule"]
        count[rule] = count.get(rule, 0) + 1
        if group[0]["priority"] != "low" and count[rule] <= each and len(out) < top:
            out.append(group)
    return out


def written_group(group):
    first = group[0]
    places = list(dict.fromkeys(f"{f['file']}:{f['line']}" for f in group))
    out = [f"### [{first['priority']}] {first['rule']}: `{first['calls'].split(' (')[0]}`, at {len(places)} places",
           f"All of these call `{first['calls'].replace(' (', '` (', 1)}. Look first at whether it can be mended there, once for all.",
           "The one with the most loops around it: " + first["says"]]
    out += [f"- {f['file']}:{f['line']} in `{f['function']}`, {f['loops_around']} loops around it ({f['id']})" for f in group[:8]]
    if len(group) > 8:
        out.append(f"- and {len(group) - 8} more, in report.json")
    return out + [""]


def written(groups, hidden, guide, notes, total):
    counts = {p: sum(f["priority"] == p for f in total) for p in ("high", "medium", "low")}
    out = ["# Performance audit", "",
           f"{len(total)} places to look at: {counts['high']} high, {counts['medium']} medium, {counts['low']} low. These are leads "
           "from reading the code, not measurements. Priority is what there usually is to win, times how many loops are around it.",
           ""]
    out += [f"> {note}" for note in notes] + ([""] if notes else [])
    for group in groups:
        if len(group) > 1:
            out += written_group(group)
            continue
        finding = group[0]
        where = f"{finding['file']}:{finding['line']}"
        out.append(f"### [{finding['priority']}] {finding['rule']} at {where} ({finding['id']})")
        out.append(finding["says"] + (f" Lines: {', '.join(map(str, [finding['line']] + finding['also']))}." if finding["also"] else ""))
        inside = f"In `{finding['function']}`" if finding["function"] else "In all code"
        out.append(f"{inside}, {finding['loops_around']} loop{'s' if finding['loops_around'] != 1 else ''} around it"
                   f"{' (reached ' + finding['hot'] + ')' if finding['hot'] else ''}.")
        out.append("")
    if hidden:
        out += [f"{hidden} more are not shown; `--rule NAME` shows those of one rule, `--top N --each N` more, `--all` all.", ""]
    names = list(dict.fromkeys(g[0]["rule"].split(":")[0] for g in groups))
    if names:
        out += ["# What to do about them", "", guide["how-to-work"], ""]
        for name in names:
            out += [f"## {name}", "", guide[name], ""]
    return "\n".join(out)


def find_database(root):
    found = []
    for folder in ("", "build", "out", "cmake-build-release", "cmake-build-debug"):
        top = os.path.join(root, folder)
        for where, inner, files in os.walk(top):
            if where[len(top):].count(os.sep) >= (0 if not folder else 3):
                inner.clear()
            if "compile_commands.json" in files:
                found.append(os.path.join(where, "compile_commands.json"))
    return max(found, key=os.path.getmtime) if found else None


def main(arguments=None):
    parser = argparse.ArgumentParser(prog="perfaudit", description="Finds slow patterns in C++ code and says what to do about them.")
    parser.add_argument("only", nargs="*", help="show only findings in these files or folders (all files are still read)")
    parser.add_argument("--root", default=".", help="the folder of the project (default: here)")
    parser.add_argument("--build", help="compile_commands.json or its folder (default: the newest one under build/ or out/)")
    parser.add_argument("--config", help="default: .perfaudit.json in the root")
    parser.add_argument("--changed", nargs="?", const="HEAD", metavar="BASE", help="only files changed since a commit (default HEAD)")
    parser.add_argument("--new-since", metavar="REPORT", help="only what is not in this earlier report.json")
    parser.add_argument("--rule", action="append", help="only this rule; may be given more than once")
    parser.add_argument("--top", type=int, default=20, help="how many to show (default 20)")
    parser.add_argument("--each", type=int, default=4, help="how many of one rule at most, unless --rule is given (default 4)")
    parser.add_argument("--all", action="store_true", help="show all, also those of low priority")
    parser.add_argument("--json", action="store_true", help="print JSON instead of text")
    parser.add_argument("--no-tidy", action="store_true", help="leave clang-tidy out, which takes most of the time")
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    parser.add_argument("--out", help="where report.md, report.json and the cache go (default: out/perfaudit in the root)")
    parser.add_argument("--explain", metavar="RULE", help="print the guidance for a rule (or 'rules' for their names) and stop")
    options = parser.parse_args(arguments)

    guide = guidance()
    if options.explain:
        names = [n for n in guide if n != "how-to-work"]
        if options.explain != "rules" and options.explain not in guide:
            parser.error(f"no such rule. There are: {', '.join(names)}")
        print("\n".join(names) if options.explain == "rules" else guide[options.explain])
        return 0

    root = os.path.abspath(options.root)
    config_path = options.config or os.path.join(root, ".perfaudit.json")
    config = {}
    if options.config or os.path.exists(config_path):
        with open(config_path, encoding="utf-8") as file:
            config = json.load(file)
    database = options.build or find_database(root)
    if database and os.path.isdir(database):
        database = os.path.join(database, "compile_commands.json")
    if not database or not os.path.exists(database):
        parser.error("no compile_commands.json. Configure with CMAKE_EXPORT_COMPILE_COMMANDS=ON, or say where it is with --build.")
    database = os.path.abspath(database)
    out = os.path.abspath(options.out or os.path.join(root, "out", "perfaudit"))

    project = Project(root, database, config)
    units = project.units()
    if not units:
        parser.error(f"{database} names no file of {root} that is there and not excluded.")
    cache = Cache(os.path.join(out, "cache"), project, units)
    read = all_units(units, cache, options.jobs, "facts", read_unit, root, project.exclude)
    notes = []
    for name, result in read.items():
        if result["problems"]:
            notes.append(f"{name} was read with {len(result['problems'])} errors, so findings in it may be missing. "
                         f"The first: {result['problems'][0]}")
    program = rules.Program([r["facts"] for r in read.values() if r["facts"]], project.hot)
    found = rules.findings_of(program)
    if not options.no_tidy:
        tidy = clang.find_llvm_program("clang-tidy")
        if tidy:
            checked = all_units(units, cache, options.jobs, "clang-tidy", tidy_unit, root, project.exclude, tidy, database)
            warnings = {(w["file"], w["line"], w["check"], w["says"]): w for r in checked.values() for w in r["warnings"]}
            found += rules.from_tidy(program, warnings.values())
            notes += [f"clang-tidy could not read {name}: {r['problems'][0]}" for name, r in checked.items() if r["problems"]]
        else:
            notes.append("clang-tidy was not found, so needless copies and other small things were not looked for.")
    found = [f for f in rules.ranked(found) if not allowed(root, f)]

    with open(os.path.join(out, "report.json.part"), "w", encoding="utf-8") as file:
        json.dump({"findings": found, "notes": notes}, file, indent=1)
    earlier = set()
    if options.new_since:  # It may be the very file that is written below.
        with open(options.new_since, encoding="utf-8") as file:
            earlier = {f["id"] for f in json.load(file)["findings"]}
    os.replace(os.path.join(out, "report.json.part"), os.path.join(out, "report.json"))

    shown = [f for f in found if f["id"] not in earlier]
    if options.changed:
        names = changed_files(root, options.changed)
        shown = [f for f in shown if f["file"] in names]
    if options.only:
        places = [os.path.relpath(os.path.abspath(p), root).replace("\\", "/") for p in options.only]
        shown = [f for f in shown if any(f["file"] == p or f["file"].startswith(p + "/") or p == "." for p in places)]
    if options.rule:
        shown = [f for f in shown if f["rule"] in options.rule or f["rule"].split(":")[0] in options.rule]
    total = shown
    groups = grouped(shown)
    if not options.all:
        groups = the_first(groups, options.top, options.top if options.rule else options.each)
    shown = [f for g in groups for f in g]
    report = written(groups, len(total) - len(shown), guide, notes, total)
    with open(os.path.join(out, "report.md"), "w", encoding="utf-8", newline="\n") as file:
        file.write(report)
    if options.json:
        print(json.dumps({"findings": shown, "notes": notes}, indent=1))
    else:
        sys.stdout.reconfigure(encoding="utf-8")
        print(report)
    return 0
