"""What the facts of all files together say: how hot each function is, and the findings, the most promising first."""
import hashlib
import re

from .facts import NODE_MAPS, SEQUENCES, outer_type, short

# How much there usually is to win, before asking how often the code runs.
WEIGHTS = {
    "search-in-loop": 5, "walk-in-loop": 3, "all-pairs": 3, "shifting-in-loop": 5, "unchanging-call-in-loop": 5, "repeated-call": 4,
    "repeated-pass": 2, "repeated-lookup": 2, "list-read-once": 2, "container-made-in-loop": 3, "map-by-number": 3,
    "map-walked": 2, "list-of-lists": 2, "list-of-pointers": 2, "hot-and-cold-together": 3, "apart-but-used-together": 2,
    "padding": 1, "copy-returned": 3, "clang-tidy": 1,
}
DEEPEST = 5  # Deeper than this nothing is told apart.
HIGH, MEDIUM = 15, 8


def components(edges):
    """The strongly connected component of each node, so that recursion does not look like a loop."""
    index, low, on, stack, of = {}, {}, set(), [], {}
    for start in edges:
        if start in index:
            continue
        work = [(start, iter(edges[start]))]
        index[start] = low[start] = len(index)
        stack.append(start)
        on.add(start)
        while work:
            node, rest = work[-1]
            for other in rest:
                if other not in index:
                    index[other] = low[other] = len(index)
                    stack.append(other)
                    on.add(other)
                    work.append((other, iter(edges[other])))
                    break
                if other in on:
                    low[node] = min(low[node], index[other])
            else:
                work.pop()
                if work:
                    low[work[-1][0]] = min(low[work[-1][0]], low[node])
                if low[node] == index[node]:
                    while True:
                        member = stack.pop()
                        on.discard(member)
                        of[member] = node
                        if member == node:
                            break
    return of


class Program:
    def __init__(self, units, hot):
        self.functions, self.structs = {}, {}
        for unit in units:
            for function in unit["functions"]:
                self.functions.setdefault(function["usr"], function)
            for usr, struct in unit["structs"].items():
                self.structs.setdefault(usr, struct)
        self.hot = [(re.compile(pattern), heat) for pattern, heat in hot.items()]
        self.by_file = {}
        for function in self.functions.values():
            self.by_file.setdefault(function["file"], []).append(function)
        self.follow_calls()
        self.follow_fields()

    def follow_calls(self):
        calls = {u: [c for c in f["calls"] if c["usr"] in self.functions] for u, f in self.functions.items()}
        group = components({u: [c["usr"] for c in cs] for u, cs in calls.items()})
        # How many loops deep a call of it goes.
        self.nest = {u: max([l["depth"] for l in f["loops"] if not l["fixed"]], default=0) for u, f in self.functions.items()}
        # How many loops are around it, from wherever it is called; where that comes from.
        self.heat = {u: max([h for p, h in self.hot if p.search(f["name"])], default=0) for u, f in self.functions.items()}
        self.heated_by = {}
        self.searches = {u: set(f["searches"]) for u, f in self.functions.items()}
        self.walks = {u: set(f["walks"]) for u, f in self.functions.items()}
        changed = True
        while changed:
            changed = False
            for caller, cs in calls.items():
                for call in cs:
                    callee = call["usr"]
                    for parameter, mine in call["mine"]:
                        for kept in (self.searches, self.walks):
                            if parameter in kept[callee] and mine not in kept[caller]:
                                kept[caller].add(mine)
                                changed = True
                    if group[caller] == group[callee]:
                        continue
                    deep = min(DEEPEST, call["depth"] + self.nest[callee])
                    if deep > self.nest[caller]:
                        self.nest[caller] = deep
                        changed = True
                    heat = min(DEEPEST, self.heat[caller] + call["depth"])
                    if heat > self.heat[callee]:
                        self.heat[callee] = heat
                        self.heated_by[callee] = (caller, call["line"], call["depth"])
                        changed = True

    def follow_fields(self):
        """Which fields each function uses of the structs it is given, also through what it calls."""
        self.used = {u: {int(i): set(f) for i, f in fn["parameter_fields"].items()} for u, fn in self.functions.items()}
        changed = True
        while changed:
            changed = False
            for usr, function in self.functions.items():
                for mine, callee, theirs in function["forwards"]:
                    fields = self.used[callee].get(theirs, set()) if callee in self.functions else {"*"}
                    have = self.used[usr].setdefault(mine, set())
                    if not fields <= have:
                        have |= fields
                        changed = True

    def why_hot(self, usr):
        steps = []
        while usr in self.heated_by and len(steps) < 4:
            caller, line, depth = self.heated_by[usr]
            function = self.functions[caller]
            where = f"{function['name']} ({function['file']}:{line})"
            steps.append(f"in a loop of {where}" if depth else f"from {where}")
            usr = caller
        return ", ".join(steps)

    def function_at(self, file, line):
        inside = [f for f in self.by_file.get(file, []) if f["line"] <= line <= f["last"]]
        return max(inside, key=lambda f: f["line"]) if inside else None


def loop_depth(function, loop):
    return function["loops"][loop]["depth"] if loop >= 0 else 0


def findings_of(program):
    out = []

    def add(rule, function, item, says, extra=0, file=None, callee=None):
        usr = function["usr"] if function else None
        runs = (program.heat.get(usr, 0) if usr else 0) + item.get("depth", 0)
        out.append({
            "rule": rule, "file": file or function["file"], "line": item["line"],
            "function": function["name"] if function else "", "key": item["key"], "says": says,
            "calls": f"{callee['name']} ({callee['file']}:{callee['line']})" if callee else "",
            "also": sorted(set(item.get("also", []))), "loops_around": runs,
            "hot": program.why_hot(usr) if usr else "", "score": WEIGHTS[rule.split(":")[0]] * (1 + min(DEEPEST, runs) + extra)})

    for function in program.functions.values():
        for item in function["found"]:
            rule = item["rule"]
            deep, callee = 0, None
            if rule in ("repeated-call", "unchanging-call-in-loop") and item["callee"]:
                deep = program.nest.get(item["callee"], 0)
                if deep < 1:
                    continue
                callee = program.functions[item["callee"]]
                item = {**item, "text": f"{item['text']}` (`{callee['name']}`, {callee['file']}:{callee['line']}, "
                                        f"goes {deep} loop{'s' if deep > 1 else ''} deep)"}
            else:
                item = {**item, "text": item["text"] + "`"}
            add(rule, function, item, SAYS[rule](item), deep, callee=callee)
        # A call in a loop of something that goes through what stays the same is a loop in a loop too.
        reported = {f["callee"] for f in function["found"] if f["rule"] == "unchanging-call-in-loop"}
        for call in function["calls"]:
            if call["depth"] == 0 or call["usr"] not in program.functions or call["usr"] in reported:
                continue
            callee, same = program.functions[call["usr"]], set(call["same"])
            if program.walks[call["usr"]] & set(call["still"]) and not program.searches[call["usr"]] & same:
                add("walk-in-loop", function, {"line": call["line"], "depth": call["depth"], "key": call["name"]},
                    f"`{call['text']}` is called in a loop, and `{callee['name']}` ({callee['file']}:{callee['line']}) goes "
                    f"through all of the same data each time.", callee=callee)
            elif program.searches[call["usr"]] & same:
                add("search-in-loop", function, {"line": call["line"], "depth": call["depth"], "key": call["name"]},
                    f"`{call['text']}` is called in a loop, and `{callee['name']}` ({callee['file']}:{callee['line']}) goes "
                    f"through the same items one by one each time.", callee=callee)
        if function["copies_out"]:
            name, kind = function["copies_out"]
            add("copy-returned", function, {"line": function["line"], "depth": 0, "key": name},
                f"Each call copies all of `{name}` (`{short(kind)}`), as it is returned by value.")
    containers(program, add)
    layout(program, add)
    return out


SAYS = {
    "repeated-call": lambda i: f"`{i['text']} is worked out {len(i['also']) + 1} times with the same input.",
    "unchanging-call-in-loop": lambda i: f"`{i['text']} gives the same answer in every turn of the loop at line {i['loop']}.",
    "repeated-lookup": lambda i: f"`{i['what']}` is looked up {len(i['also']) + 1} times in `{i['text']} ({i['type']}).",
    "repeated-pass": lambda i: f"`{i['text']} is {'the end of' if i['number'] else 'gone through'} {i['passes']} "
                               f"{'loops' if i['number'] else 'times'}, one {'loop' if i['number'] else 'pass'} after the other"
                               f"{', and its items change in between' if i['changed'] else ''}.",
    "all-pairs": lambda i: f"`{i['text']} is gone through ({i['how']}) inside a loop over itself (line {i['loop']}).",
    "search-in-loop": lambda i: f"`{i['how']}` goes through `{i['text']} for each turn of the loop at line {i['loop']}.",
    "walk-in-loop": lambda i: f"`{i['how']}` goes through all of `{i['text']} for each turn of the loop at line {i['loop']}.",
    "shifting-in-loop": lambda i: f"`{i['what']}` moves what follows in `{i['text']} for each turn of the loop at line {i['loop']}.",
    "container-made-in-loop": lambda i: f"`{i['text']} (`{i['type']}`) is made and filled anew, and allocates, in each turn of the "
                                        f"loop at line {i['loop']}.",
    "list-read-once": lambda i: f"`{i['text']} (`{i['type']}`) is filled by one loop only to be read by the next.",
    "map-by-number": lambda i: f"`{i['text']} (`{i['type']}`) is looked up by a whole number in a loop.",
    "apart-but-used-together": lambda i: f"`{i['text']} are all read at `[{i['what']}]`, which jumps about in memory: each is a "
                                         f"place of its own to fetch.",
}


def containers(program, add):
    """Containers that are walked in a hot place and whose items lie scattered in memory."""
    best = {}
    for function in program.functions.values():
        for loop in function["loops"]:
            kind, arguments = outer_type(loop["type"])
            runs = program.heat[function["usr"]] + loop["depth"]
            if loop["fixed"] or runs < 2 or not loop["over"]:
                continue
            inner = outer_type(arguments[0])[0] if arguments else ""
            if kind in NODE_MAPS | {"std::list", "std::forward_list"}:
                rule, says = "map-walked", "is gone through item by item, and each item is a memory block of its own"
            elif kind in SEQUENCES and inner in SEQUENCES:
                rule, says = "list-of-lists", "is gone through, and each inner list is a memory block of its own"
            elif kind in SEQUENCES and inner in ("std::unique_ptr", "std::shared_ptr"):
                rule, says = "list-of-pointers", "is gone through, and each item is a memory block of its own"
            else:
                continue
            key = (rule, loop["over"].split(".")[-1], loop["type"])
            best.setdefault(key, []).append((runs, loop, function, says))
    for (rule, name, kind), places in best.items():
        runs, loop, function, says = max(places, key=lambda p: p[0])
        where = sorted({f"{f['file']}:{l['line']}" for _, l, f, _ in places} - {f"{function['file']}:{loop['line']}"})
        more = f" Also at {', '.join(where[:4])}{f' and {len(where) - 4} more' if len(where) > 4 else ''}." if where else ""
        add(rule, function, {"line": loop["line"], "depth": loop["depth"], "key": name},
            f"`{loop['over']}` (`{short(kind)}`) {says}.{more}")


def layout(program, add):
    uses = {}  # struct -> [(loops around, fields, function, line)]
    for usr, function in program.functions.items():
        together = {}
        for struct, field, loop in function["fields"]:
            together.setdefault((struct, loop), set()).add(field)
        for struct, callee, index, loop in function["passes_on"]:
            fields = program.used[callee].get(index, set()) if callee in program.functions else {"*"}
            together.setdefault((struct, loop), set()).update(fields)
        for (struct, loop), fields in together.items():
            if loop >= 0 and struct in program.structs:
                runs = program.heat[usr] + loop_depth(function, loop)
                uses.setdefault(struct, []).append((runs, fields, function, function["loops"][loop]["line"]))
    for usr, places in uses.items():
        struct = program.structs[usr]
        size, fields = struct["size"], struct["fields"]
        if size <= 0 or not fields:
            continue
        runs, _, function, line = max(places, key=lambda p: p[0])
        smallest = sum(f["size"] for f in fields)
        align = max(1, struct["align"])
        smallest = (smallest + align - 1) // align * align
        plain = not struct["virtual"] and fields[0]["offset"] == 0
        if plain and runs >= 2 and size - smallest >= 8 and (size - smallest) * 8 >= size:
            order = ", ".join(f["name"] for f in sorted(fields, key=lambda f: -f["align"]))
            add("padding", None, {"line": struct["line"], "depth": runs, "key": struct["name"]},
                f"`{struct['name']}` takes {size} bytes and could take {smallest}, with the largest fields first: {order}.",
                file=struct["file"])
        hottest = [p for p in places if p[0] >= max(2, runs - 1)]
        hot = set().union(*[p[1] for p in hottest]) if hottest else {"*"}
        names = {f["name"] for f in fields}
        if "*" in hot or size < 64 or not hot & names:
            continue
        cold = [f for f in fields if f["name"] not in hot]
        rest = sum(f["size"] for f in cold)
        if rest < 32 or rest * 2 < size:
            continue
        where = sorted({f"{p[2]['file']}:{p[3]}" for p in hottest})
        add("hot-and-cold-together", None, {"line": struct["line"], "depth": runs, "key": struct["name"]},
            f"The hottest loops over `{struct['name']}` ({size} bytes) use only {', '.join(f'`{n}`' for n in sorted(hot & names))} "
            f"({sum(f['size'] for f in fields if f['name'] in hot)} bytes), and fetch the rest with it: "
            f"{', '.join(f['name'] for f in cold[:8])}{' ...' if len(cold) > 8 else ''}. Loops: {', '.join(where[:5])}"
            f"{' ...' if len(where) > 5 else ''}.", file=struct["file"])


def from_tidy(program, warnings):
    out = []
    for warning in warnings:
        function = program.function_at(warning["file"], warning["line"])
        runs, hot, name = 0, "", ""
        if function:
            inside = [l["depth"] for l in function["loops"] if l["line"] <= warning["line"] <= l["last"] and not l["fixed"]]
            runs = program.heat[function["usr"]] + max(inside, default=0)
            hot, name = program.why_hot(function["usr"]), function["name"]
        out.append({"rule": "clang-tidy:" + warning["check"], "file": warning["file"], "line": warning["line"], "function": name,
                    "key": warning["says"], "calls": "", "says": warning["says"][:1].upper() + warning["says"][1:] + ".", "also": [],
                    "loops_around": runs, "hot": hot, "score": WEIGHTS["clang-tidy"] * (1 + min(DEEPEST, runs)) * 2})
    return out


def ranked(findings):
    seen, out = {}, []
    for finding in sorted(findings, key=lambda f: (-f["score"], f["file"], f["line"])):
        finding["priority"] = "high" if finding["score"] >= HIGH else "medium" if finding["score"] >= MEDIUM else "low"
        # The line is left out, so that a finding keeps its id when the code above it changes.
        text = "|".join((finding["rule"], finding["file"], finding["function"], finding["key"]))
        number = seen[text] = seen.get(text, 0) + 1
        finding["id"] = hashlib.sha1(f"{text}|{number}".encode()).hexdigest()[:8]
        out.append(finding)
    return out
