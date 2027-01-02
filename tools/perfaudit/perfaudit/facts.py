"""What one source file says about its loops, calls, containers and structs.

Everything that can be decided inside one function is decided here; what needs the whole program (which function is called
from a loop, which one loops itself) is left to rules.py. What is handed on is plain data, so it can be kept in a cache.

The central idea is the *path*: a place in memory as a tuple, such as ("this", "m_panels", "[]", "at") for
`m_panels[i].at`. A local variable's first part carries where it is declared, "panel@1234". References are followed to what
they name. Two paths can touch the same memory when one is the beginning of the other. An index is not looked at.
"""
import re

from . import clang as k

NODE_MAPS = {"std::map", "std::multimap", "std::set", "std::multiset", "std::unordered_map", "std::unordered_multimap",
             "std::unordered_set", "std::unordered_multiset", "QMap", "QHash", "QSet", "QMultiMap", "QMultiHash"}
SEQUENCES = {"std::vector", "std::deque", "std::list", "std::forward_list", "QList", "QVector"}
STRINGS = {"std::basic_string", "QString", "QByteArray"}
VIEWS = {"std::span", "std::basic_string_view", "std::initializer_list"}
OWNING = NODE_MAPS | SEQUENCES | STRINGS

SEARCHES = {"find", "find_if", "find_if_not", "count", "count_if", "any_of", "all_of", "none_of", "contains", "search",
            "adjacent_find", "find_first_of", "find_last", "find_last_if", "min_element", "max_element", "minmax_element"}
PASSES = SEARCHES | {"for_each", "transform", "accumulate", "reduce", "copy", "copy_if", "remove", "remove_if", "replace",
                     "replace_if", "fill", "iota", "reverse", "unique", "equal", "mismatch", "inner_product",
                     "transform_reduce", "partial_sum", "exclusive_scan", "inclusive_scan", "partition", "stable_partition",
                     "fold_left", "min", "max", "minmax", "erase_if", "is_sorted", "generate", "rotate", "nth_element"}
SORTS = {"sort", "stable_sort", "partial_sort"}
CHANGING = SORTS | {"remove", "remove_if", "replace", "replace_if", "fill", "iota", "reverse", "unique", "partition",
                    "stable_partition", "erase_if", "generate", "rotate", "nth_element", "swap", "exchange", "move"}
# A call of these on something that may be changed changes nothing by itself.
ACCESSORS = {"begin", "end", "rbegin", "rend", "cbegin", "cend", "find", "at", "data", "front", "back", "get", "value",
             "lower_bound", "upper_bound", "equal_range", "operator[]", "operator*", "operator->", "operator()", "size",
             "empty", "count", "contains", "value_or", "operator bool"}
GROWS = {"push_back", "emplace_back", "append", "insert", "emplace", "push_front", "emplace_front", "operator+=", "try_emplace",
         "insert_or_assign", "prepend", "append_range"}
LOOKUPS = {"find", "contains", "count", "at", "operator[]", "value"}
SECOND_LOOKUPS = LOOKUPS | {"insert", "emplace", "try_emplace", "insert_or_assign", "erase"}
# Two calls with the same arguments are meant to give two different things.
NOT_REPEATABLE = re.compile(r"^(now|rand|random|time|elapsed|next|read|get(line|char)?|make_?\w*|create\w*|new\w*|clone|wait\w*|"
                            r"load|exchange|try_lock|operator.*)$")


def outer_type(text):
    """("std::vector", ["int", ...]) of a canonical type's text, without const and references."""
    text = re.sub(r"^(const |volatile )+", "", text.strip()).rstrip("&* ")
    text = re.sub(r" const$", "", text)
    text = re.sub(r"^(class|struct|enum) ", "", text)
    text = re.sub(r"\bstd::(__1|__cxx11|__debug)::", "std::", text)
    at = text.find("<")
    if at < 0:
        return text, []
    arguments, depth, begin = [], 0, at + 1
    for i in range(at, len(text)):
        if text[i] in "<(":
            depth += 1
        elif text[i] in ">)":
            depth -= 1
            if depth == 0:
                arguments.append(text[begin:i].strip())
                if i != len(text) - 1:
                    return text, []
        elif text[i] == "," and depth == 1:
            arguments.append(text[begin:i].strip())
            begin = i + 1
    return text[:at], arguments


def touches(a, b):
    """Whether what is at path a and what is at path b can share memory."""
    n = min(len(a), len(b))
    return a[:n] == b[:n]


def holds(a, b):
    """Whether b is a or a part of it, so that a change of a as a whole is a change of b."""
    return b[:len(a)] == a


def declared_at(path):
    at = path[0].rfind("@")
    return int(path[0][at + 1:]) if at >= 0 else -1


def shown(path):
    """A path as a person writes it."""
    out = re.sub(r"@\d+$", "", path[0])
    parts = path[1:]
    if out == "this" and parts:
        out, parts = parts[0], parts[1:]
    for part in parts:
        out += part if part == "[]" else "." + part
    return out


class Sources:
    """Which files are the project's own, and their text."""

    def __init__(self, is_ours):
        self.is_ours = is_ours
        self.names = {}
        self.texts = {}

    def name(self, handle):
        if handle not in self.names:
            path = k.text(k.lib().clang_getFileName(handle)).replace("\\", "/") if handle else ""
            self.names[handle] = self.is_ours(path) if path else None
        return self.names[handle]

    def text(self, handle, begin, end):
        if not handle:  # what the compiler wrote itself
            return ""
        if handle not in self.texts:
            path = k.text(k.lib().clang_getFileName(handle))
            with open(path, "rb") as file:
                self.texts[handle] = file.read()
        return re.sub(r"\s+", " ", self.texts[handle][begin:end].decode("utf-8", "replace")).strip()


def strip(cursor):
    while cursor.kind in (k.UNEXPOSED_EXPR, k.PAREN):
        inner = k.children(cursor)
        if len(inner) != 1:
            break
        cursor = inner[0]
    return cursor


def type_of(cursor):
    return k.lib().clang_getCanonicalType(k.lib().clang_getCursorType(cursor))


def without_reference(kind):
    return k.lib().clang_getPointeeType(kind) if kind.kind in (k.LVALUE_REF, k.RVALUE_REF) else kind


def qualified_name(cursor):
    parts = [k.spelling(cursor)]
    parent = k.lib().clang_getCursorSemanticParent(cursor)
    while parent.kind in k.RECORDS or parent.kind in (k.NAMESPACE, k.LINKAGE):
        name = k.spelling(parent)
        if name and not name.startswith("("):
            parts.append(name)
        parent = k.lib().clang_getCursorSemanticParent(parent)
    return "::".join(reversed(parts))


def template_or_self(cursor):
    template = k.lib().clang_getSpecializedCursorTemplate(cursor)
    return cursor if k.lib().clang_Cursor_isNull(template) else template


def element_struct(kind):
    """The struct that a container, a span, an array or a pointer holds, as a cursor; None if it holds something else."""
    lib = k.lib()
    kind = without_reference(kind)
    if kind.kind == k.CONSTANT_ARRAY:
        element = lib.clang_getCanonicalType(lib.clang_getArrayElementType(kind))
    elif lib.clang_Type_getNumTemplateArguments(kind) > 0:
        element = lib.clang_getCanonicalType(lib.clang_Type_getTemplateArgumentAsType(kind, 0))
    else:
        return None
    if element.kind != k.RECORD:
        return None
    return lib.clang_getTypeDeclaration(element)


class FunctionReader:
    def __init__(self, unit, cursor):
        self.unit = unit
        self.sources = unit.sources
        self.lib = k.lib()
        self.file, self.line, self.last, self.begin, self.end = k.extent(cursor)
        self.block = ()
        self.blocks_made = 0
        self.loop_stack = []
        self.loops = []
        self.calls = []
        self.writes = []  # (path, offset)
        self.named = []  # (path, offset) of everything that is read or written
        self.aliases = {}
        self.bindings = []  # (begin, end, path) of each `auto& [a, b] = path`
        self.exits = []  # (block, end) of each break and return
        self.skips = []  # where each continue is
        self.made_from = []  # (root of a variable, what its first value is made from)
        self.lambdas = {}  # path of a variable that holds a lambda -> what calling it writes
        self.lambda_loops = {}  # the same -> the loops in it
        self.locals = {}
        self.uses = {}  # root of a local -> [(what, loop, offset)]
        self.subscripts = []
        self.fields = []  # (struct, field or "*" for all of it, loop)
        self.parameter_fields = {}  # parameter index, -1 for this -> set of fields, "*" for all
        self.forwards = []  # (parameter index, callee, its parameter index)
        self.passes_on = []  # (struct, callee, its parameter index, loop)
        self.searches = set()  # the parameters, -1 for this, in which it looks for one item
        self.walks = set()  # those it goes through at all
        self.copies_out = None
        self.cursor = cursor
        self.parameters = {}
        self.returns = []
        self.from_memory = set()

    # ---- what an expression names

    def root(self, cursor):
        _, _, _, begin, _ = k.extent(cursor)
        file, _, _ = k.position(self.lib.clang_getCursorLocation(cursor))
        return k.spelling(cursor) + "@" + str(begin if file == self.file else -1)

    def path(self, cursor):
        cursor = strip(cursor)
        kind = cursor.kind
        if kind == k.DECL_REF:
            target = self.lib.clang_getCursorReferenced(cursor)
            if target.kind not in (k.VAR, k.PARAM, k.UNEXPOSED_DECL):  # the last is a name of `auto [a, b]`
                return None
            root = (self.root(target),)
            if target.kind == k.UNEXPOSED_DECL:
                at = declared_at(root)
                for begin, end, whole in self.bindings:
                    if begin <= at < end:
                        return whole + (k.spelling(target),)
            return self.aliases.get(root[0], root)
        if kind == k.THIS:
            return ("this",)
        if kind == k.MEMBER_REF:
            target = self.lib.clang_getCursorReferenced(cursor)
            if target.kind not in (k.FIELD, k.VAR):
                return None
            inner = [c for c in k.children(cursor) if c.kind >= 100]
            base = self.path(inner[0]) if inner else ("this",)
            return base + (k.spelling(cursor),) if base else None
        if kind == k.SUBSCRIPT:
            base = self.path(k.children(cursor)[0])
            return base + ("[]",) if base else None
        if kind == k.UNARY:
            inner = k.children(cursor)
            if inner and self.lib.clang_getCursorUnaryOperatorKind(cursor) in (5, 6):
                return self.path(inner[0])
            return None
        if kind == k.CALL:
            name, target = self.callee(cursor)
            arguments = self.arguments(cursor)
            if name == "operator[]" and arguments:
                base = self.path(arguments[0])
                return base + ("[]",) if base else None
            if name in ("operator*", "operator->") and len(arguments) == 1:
                return self.path(arguments[0])
            if name in ("move", "forward", "as_const") and len(arguments) == 1:
                return self.path(arguments[0])
            owner = self.object(cursor)
            if owner and name in ("at", "front", "back"):
                return owner + ("[]",)
            if owner and name in ("get", "value"):
                return owner
            if owner and target is not None and target.kind == k.METHOD and not arguments:
                if name in ("begin", "end", "cbegin", "cend", "data", "rbegin", "rend"):
                    return owner + ("[]",)
                if self.lib.clang_CXXMethod_isConst(target):
                    return owner + (name + "()",)
            if target is not None and target.kind == k.CONSTRUCTOR and len(arguments) == 1:
                return None
        return None

    def callee(self, cursor):
        target = self.lib.clang_getCursorReferenced(cursor)
        if self.lib.clang_Cursor_isNull(target) or target.kind not in k.FUNCTIONS:
            target = None
        name = k.spelling(target) if target is not None else k.spelling(cursor)
        if name in ("operator()", ""):
            inner = k.children(cursor)
            if inner:
                file, _, _, begin, end = k.extent(inner[0])
                written = self.sources.text(file, begin, end)
                if re.fullmatch(r"std::(ranges::)?\w+", written):
                    name = written.rsplit("::", 1)[1]
        return name, target

    def arguments(self, cursor):
        count = self.lib.clang_Cursor_getNumArguments(cursor)
        found = [self.lib.clang_Cursor_getArgument(cursor, i) for i in range(max(0, count))]
        # std::ranges::find is an object that is called, and clang counts it as the first argument.
        if found and strip(found[0]).kind == k.DECL_REF and k.spelling(self.lib.clang_getCursorReferenced(cursor)) == "operator()":
            if re.fullmatch(r"(std::)?(ranges|views)::(\w+::)*\w+", self.text(found[0])):
                return found[1:]
        return found

    def member_of(self, cursor):
        """The MEMBER_REF that names the method of a call, or None."""
        inner = k.children(cursor)
        if inner:
            first = strip(inner[0])
            if first.kind == k.MEMBER_REF:
                return first
        return None

    def object(self, cursor):
        """The path of x in x.f(), ("this",) for a call of one's own method."""
        member = self.member_of(cursor)
        if member is None:
            return None
        inner = [c for c in k.children(member) if c.kind >= 100]
        return self.path(inner[0]) if inner else ("this",)

    def text(self, cursor):
        file, _, _, begin, end = k.extent(cursor)
        return self.sources.text(file, begin, end)

    def reads(self, cursor, found=None):
        """The paths an expression depends on: also a reference itself, which is another one in each turn of a loop."""
        found = set() if found is None else found
        path = self.path(cursor)
        inner = strip(cursor)
        if inner.kind == k.DECL_REF and path:
            found.add((self.root(self.lib.clang_getCursorReferenced(inner)),))
        if path:
            found.add(path)
        if inner.kind == k.CALL and not path:
            owner = self.object(inner)
            if owner:
                found.add(owner)
        for child in k.children(inner):
            if child.kind >= 100:
                self.reads(child, found)
        return found

    def container(self, cursor):
        """(path, canonical type) of what is gone over in `cursor`, seen through views such as std::views::reverse(x)."""
        inner = strip(cursor)
        path = self.path(inner)
        return path, without_reference(type_of(inner))

    # ---- walking

    def new_block(self):
        self.blocks_made += 1
        return self.block + (self.blocks_made,)

    def inside(self, block, cursors, what=None):
        before, self.block = self.block, block
        for cursor in cursors:
            self.walk(cursor)
        self.block = before

    def write(self, path, cursor):
        if path:
            self.writes.append((path, k.extent(cursor)[3]))

    def use(self, path, what, cursor):
        if path and path[0] in self.locals and len(path) == 1:
            self.uses.setdefault(path[0], []).append((what, self.loop_stack[-1] if self.loop_stack else -1,
                                                      k.extent(cursor)[3]))

    def depth(self):
        return sum(1 for i in self.loop_stack if not self.loops[i]["fixed"])

    def open_loop(self, cursor, how, key, kind=None, fixed=False, over=None):
        _, line, last, begin, end = k.extent(cursor)
        text = k.type_text(kind) if kind is not None else ""
        struct = element_struct(kind) if kind is not None else None
        self.loops.append({
            "how": how, "key": key, "type": text, "line": line, "last": last, "begin": begin, "end": end,
            "parent": self.loop_stack[-1] if self.loop_stack else -1, "block": self.block,
            "same": (key, self.text(over) if key and "[]" in key and over is not None else ""),
            "reads": self.reads(over) if over is not None else {key} if key else set(),
            "depth": self.depth() + (0 if fixed else 1), "fixed": fixed,
            "struct": k.usr(template_or_self(struct)) if struct is not None else ""})
        return len(self.loops) - 1

    def walk(self, cursor, bare=True):
        """`bare` is False when a parent has already said how the thing named here is used, None when it is only the
        beginning of a longer name, as `a` in `a.b`."""
        kind = cursor.kind
        handler = self.HANDLERS.get(kind)
        if handler:
            handler(self, cursor)
            return
        if kind in (k.DECL_REF, k.MEMBER_REF, k.THIS, k.SUBSCRIPT):
            self.name_used(cursor, bare)
            return
        for child in k.children(cursor):
            if child.kind in k.RECORDS:
                continue
            self.walk(child, bare if kind in (k.UNEXPOSED_EXPR, k.PAREN) else True)

    def name_used(self, cursor, bare):
        path = self.path(cursor)
        if path and bare is not None:
            self.named.append((path, k.extent(cursor)[3]))
        if path and bare:
            self.use(path, "other", cursor)
            self.struct_used(cursor, path, "*")
        if cursor.kind == k.MEMBER_REF:
            target = self.lib.clang_getCursorReferenced(cursor)
            inner = [c for c in k.children(cursor) if c.kind >= 100]
            base = self.path(inner[0]) if inner else ("this",)
            if target.kind == k.FIELD and base:
                self.field_used(base, k.usr(self.lib.clang_getCursorSemanticParent(target)), k.spelling(target))
            for child in inner:
                self.walk(child, bare=None)
        elif cursor.kind == k.SUBSCRIPT:
            array, index = k.children(cursor)[:2]
            self.subscripted(cursor, array, index)
            self.walk(array, bare=None)
            self.walk(index)

    def parameter(self, path):
        """The index of the parameter that a path is all of, -1 for this; None if it is none."""
        if len(path) != 1:
            return None
        return -1 if path[0] == "this" else self.parameters.get(path[0])

    def field_used(self, base, struct, field):
        if base[-1] == "[]":
            self.fields.append((struct, field, self.loop_stack[-1] if self.loop_stack else -1))
        index = self.parameter(base)
        if index is not None:
            self.parameter_fields.setdefault(index, set()).add(field)

    def struct_used(self, cursor, path, field):
        """All of a struct is read or written at once."""
        kind = without_reference(type_of(strip(cursor)))
        if kind.kind == k.POINTER:
            kind = self.lib.clang_getCanonicalType(self.lib.clang_getPointeeType(kind))
        if kind.kind != k.RECORD:
            return
        if path[-1] == "[]":
            usr = k.usr(self.lib.clang_getTypeDeclaration(kind))
            self.fields.append((usr, field, self.loop_stack[-1] if self.loop_stack else -1))
        index = self.parameter(path)
        if index is not None:
            self.parameter_fields.setdefault(index, set()).add(field)

    def subscripted(self, cursor, array, index):
        base = self.path(array)
        if base and self.loop_stack:
            where = self.reads(index)
            jumps = any("[]" in p or p[0] in self.from_memory for p in where)
            self.subscripts.append((base, self.text(index), self.loop_stack[-1], jumps, k.extent(cursor)[1]))

    def on_variable(self, cursor):
        kind = type_of(cursor)
        inner = [c for c in k.children(cursor) if c.kind >= 100]
        root = self.root(cursor)
        plain = without_reference(kind)
        text = k.type_text(plain)
        initial = inner[-1] if inner else None
        if k.spelling(cursor).startswith("[") and initial is not None and (whole := self.path(initial)):
            _, _, _, begin, end = k.extent(cursor)
            self.bindings.append((begin, end, whole))
        seen = self.path(initial) if initial is not None else None
        if initial is not None and seen and "[]" in seen:
            self.from_memory.add(root)
        # An iterator or a pointer is taken for what it points at, so that a change through it is seen as a change of that.
        name, arguments = outer_type(text)
        points = kind.kind == k.POINTER or "iterator" in name.lower()
        if seen and (kind.kind in (k.LVALUE_REF, k.RVALUE_REF) or points):
            self.aliases[root] = seen
            for child in inner:
                self.walk(child, bare=False)
            return
        if initial is not None:
            self.made_from.append((root, self.reads(initial)))
        before, loops_before = len(self.writes), len(self.loops)
        for child in inner:
            self.walk(child)
        if initial is not None and any(c.kind == k.LAMBDA for c in self.within(initial)):
            self.lambdas[root] = [w for w, _ in self.writes[before:]]
            # Not those over what the lambda is given or makes, which is another thing in each call.
            _, _, _, begin, end = k.extent(initial)
            self.lambda_loops[root] = [i for i in range(loops_before, len(self.loops))
                                       if not any(begin <= declared_at(r) < end for r in self.loops[i]["reads"])]
        if cursor.kind == k.VAR and name in OWNING and kind.kind not in (k.LVALUE_REF, k.RVALUE_REF):
            made = "empty"
            if initial is not None:
                call = strip(initial)
                made = "value"
                if call.kind == k.CALL:
                    callee, target = self.callee(call)
                    if target is not None and target.kind == k.CONSTRUCTOR:
                        made = "sized" if self.arguments(call) else "empty"
            static = self.lib.clang_Cursor_getStorageClass(cursor) == 3
            self.locals[root] = {"name": k.spelling(cursor), "type": text, "line": k.extent(cursor)[1], "made": made,
                                 "loop": self.loop_stack[-1] if self.loop_stack else -1, "depth": self.depth(),
                                 "static": static, "block": self.block}

    def within(self, cursor):
        """A cursor and the few around it that only wrap one thing."""
        found = [cursor]
        while True:
            inner = k.children(found[-1])
            if len(inner) != 1 and found[-1].kind != k.CALL or not inner:
                return found
            found.append(inner[-1])

    def on_if(self, cursor):
        inner = k.children(cursor)
        while inner and inner[0].kind in (k.VAR, k.DECL_STMT) and len(inner) > 2:
            self.walk(inner.pop(0))
        if not inner:
            return
        self.walk(inner[0])
        for branch in inner[1:]:
            self.inside(self.new_block(), [branch])

    def on_switch(self, cursor):
        inner = k.children(cursor)
        for child in inner[:-1]:
            self.walk(child)
        before = self.block
        outer = self.block
        for child in k.children(inner[-1]) if inner else []:
            if child.kind in (k.CASE, k.DEFAULT):
                self.block = outer
                self.block = self.new_block()
            self.walk(child)
        self.block = before

    def on_conditional(self, cursor):
        inner = k.children(cursor)
        self.walk(inner[0])
        for branch in inner[1:]:
            self.inside(self.new_block(), [branch])

    def on_binary(self, cursor):
        inner = k.children(cursor)
        operator = self.lib.clang_getCursorBinaryOperatorKind(cursor)
        if operator in (k.LOGICAL_AND, k.LOGICAL_OR) and len(inner) == 2:
            self.walk(inner[0])
            self.inside(self.new_block(), [inner[1]])
            return
        if operator == k.ASSIGN or cursor.kind == k.COMPOUND_ASSIGN:
            self.walk(inner[1])
            self.write(self.path(inner[0]), cursor)
            self.walk(inner[0])
            return
        for child in inner:
            self.walk(child)

    def on_unary(self, cursor):
        inner = k.children(cursor)
        operator = self.lib.clang_getCursorUnaryOperatorKind(cursor)
        if inner and operator in k.CHANGES_BY_ONE + (k.ADDRESS_OF,):
            constant = self.lib.clang_isConstQualifiedType(type_of(inner[0]))
            if not (operator == k.ADDRESS_OF and constant):
                self.write(self.path(inner[0]), cursor)
        for child in inner:
            self.walk(child)

    def on_return(self, cursor):
        self.exits.append((self.block, k.extent(cursor)[4]))
        inner = k.children(cursor)
        given = strip(inner[0]) if inner else None
        if given is not None and given.kind == k.CALL and len(self.arguments(given)) == 1 and self.path(given) is None:
            _, target = self.callee(given)
            if target is not None and target.kind == k.CONSTRUCTOR:  # the copy that is given back
                given = self.arguments(given)[0]
        self.returns.append(self.path(given) if given is not None else None)
        if self.loop_stack and self.loops[self.loop_stack[-1]]["key"]:
            self.note_search(self.loops[self.loop_stack[-1]]["key"])
        for child in inner:
            self.walk(child)

    def on_break(self, cursor):
        self.exits.append((self.block, k.extent(cursor)[4]))

    def on_continue(self, cursor):
        self.skips.append(k.extent(cursor)[4])

    def only_once(self, call):
        """Whether the loop around a call is always left after it."""
        loop = self.loops[call["loop"]]
        return any(len(loop["block"]) < len(block) and call["block"][:len(block)] == block and call["begin"] < end
                   for block, end in self.exits)

    def note_search(self, path):
        whose = self.parameter((path[0],))
        if whose is not None:
            self.searches.add(whose)

    def note_walk(self, path):
        whose = self.parameter((path[0],))
        if whose is not None:
            self.walks.add(whose)

    def on_lambda(self, cursor):
        block = self.new_block()
        for child in k.children(cursor):
            if child.kind == k.COMPOUND:
                self.inside(block, [child])

    def body(self, loop, block, cursors):
        self.loop_stack.append(loop)
        self.inside(block, cursors)
        self.loop_stack.pop()

    def on_range_for(self, cursor):
        inner = k.children(cursor)
        body = inner[-1]
        expressions = [c for c in inner[:-1] if c.kind >= 100 and c.kind < 200]
        variables = [c for c in inner[:-1] if c.kind == k.VAR]
        for child in inner[:-1]:
            if child.kind == k.DECL_STMT:
                self.walk(child)
        over = expressions[-1] if expressions else None
        path = kind = None
        if over is not None:
            path, kind = self.container(over)
            self.walk(over, bare=False)
            self.use(path, "loop", over)
            if path:
                self.note_walk(path)
        name = outer_type(k.type_text(kind))[0] if kind is not None else ""
        fixed = kind is not None and (kind.kind == k.CONSTANT_ARRAY or name in ("std::array", "std::initializer_list"))
        block = self.new_block()
        loop = self.open_loop(cursor, "for", path, kind, fixed, over)
        if variables:
            variable = variables[-1]
            root = self.root(variable)
            if path:
                if type_of(variable).kind in (k.LVALUE_REF, k.RVALUE_REF):
                    self.aliases[root] = path + ("[]",)
                    if k.spelling(variable).startswith("["):
                        _, _, _, begin, end = k.extent(variable)
                        self.bindings.append((begin, end, path + ("[]",)))
                self.from_memory.add(root)
        self.body(loop, block, [body])

    def on_for(self, cursor):
        inner = k.children(cursor)
        body, header = inner[-1], inner[:-1]
        block = self.new_block()
        # The counter is declared before the loop begins.
        for child in header[:1]:
            if child.kind == k.DECL_STMT:
                self.walk(child)
                header = header[1:]
        path, kind, fixed, over = self.bound(header, inner)
        loop = self.open_loop(cursor, "for", path, kind, fixed, over)
        if path and not fixed and kind is not None:
            self.note_walk(path)
        self.body(loop, block, header + [body])

    def bound(self, header, all_of_it):
        """What a counting loop goes over: the v of `i < v.size()`, or the n of `i < n`."""
        for part in all_of_it[:-1]:
            for call in self.calls_in(part):
                name, _ = self.callee(call)
                if name in ("size", "end", "cend", "ssize", "count", "length"):
                    owner = self.object(call)
                    if owner is None and self.arguments(call):
                        owner = self.path(self.arguments(call)[0])
                    if owner:
                        member = self.member_of(call)
                        base = [c for c in k.children(member) if c.kind >= 100] if member is not None else []
                        kind = without_reference(type_of(strip(base[0]))) if base else None
                        text = outer_type(k.type_text(kind))[0] if kind is not None else ""
                        return owner, kind, text == "std::array", call
        for part in header:
            test = strip(part)
            if test.kind == k.BINARY:
                sides = k.children(test)
                if len(sides) == 2:
                    limit = strip(sides[1])
                    if limit.kind == k.INTEGER:
                        return None, None, True, None
                    path = self.path(limit)
                    if path:
                        constant = limit.kind == k.DECL_REF and self.is_constexpr(limit)
                        return path, None, constant, limit
        return None, None, False, None

    def is_constexpr(self, cursor):
        target = self.lib.clang_getCursorReferenced(cursor)
        file, _, _, begin, end = k.extent(target)
        return self.sources.name(file) is not None and "constexpr" in self.sources.text(file, max(0, begin - 12), end)

    def calls_in(self, cursor):
        found = [cursor] if cursor.kind == k.CALL else []
        for child in k.children(cursor):
            if child.kind != k.LAMBDA:
                found += self.calls_in(child)
        return found

    def on_while(self, cursor):
        inner = k.children(cursor)
        block = self.new_block()
        loop = self.open_loop(cursor, "while", None)
        self.body(loop, block, inner)

    def on_call(self, cursor):
        name, target = self.callee(cursor)
        arguments = self.arguments(cursor)
        member = self.member_of(cursor)
        owner = self.object(cursor)
        usr, constant, result, parameters, is_std = "", True, "", [], False
        method = target is not None and target.kind == k.METHOD
        if target is not None:
            usr = k.usr(template_or_self(target))
            is_std = usr.startswith("c:@N@std@") or usr.startswith("c:@FT@") and "@N@std@" in usr
            function = self.lib.clang_getCursorType(target)
            result = k.type_text(self.lib.clang_getCanonicalType(self.lib.clang_getResultType(function)))
            parameters = [self.lib.clang_getCanonicalType(self.lib.clang_getArgType(function, i))
                          for i in range(max(0, self.lib.clang_getNumArgTypes(function)))]
            if "views::" in self.text(cursor).split("(")[0]:  # A view does nothing until it is gone through.
                name = "view"
            constant = not method or bool(self.lib.clang_CXXMethod_isConst(target)
                                          or self.lib.clang_CXXMethod_isStatic(target))
        elif member is None:
            inner = k.children(cursor)
            is_std = bool(inner) and self.text(inner[0]).startswith("std::")
        elif name in ACCESSORS:
            constant = True
        else:
            constant = name in SEARCHES
        is_operator = name.startswith("operator") and member is None and method  # not std::ranges::find, see arguments()
        if target is not None and target.kind == k.CONSTRUCTOR:
            # A copy of something, or a temporary: what it is made from is read.
            for argument in arguments:
                self.walk(argument)
            return
        begin = k.extent(cursor)[3]

        # What the call changes.
        if is_operator and arguments:
            owner = self.path(arguments[0])
            if owner and owner[0] in self.lambdas and name == "operator()":
                self.writes += [(w, begin) for w in self.lambdas[owner[0]]]
        known = target is None or is_std or usr.startswith("c:@S@Q")  # the project may well have a find() that changes things
        if not constant and not (known and name in ACCESSORS):
            self.write(owner, cursor)
        shift = 1 if is_operator else 0
        for i, argument in enumerate(arguments[shift:]):
            kind = parameters[i] if i < len(parameters) else None
            if is_std:
                changes = name in CHANGING and i == 0
            elif kind is None:
                changes = target is None or i >= len(parameters)
            else:
                changes = (kind.kind in (k.LVALUE_REF, k.RVALUE_REF, k.POINTER)
                           and not self.lib.clang_isConstQualifiedType(self.lib.clang_getPointeeType(kind)))
            if changes:
                path = self.path(argument)
                if path and is_std and path[-1] == "[]":
                    path = path[:-1]
                self.write(path, cursor)

        # How what is named in it is used.
        if owner:
            if name in GROWS:
                self.use(owner, "grow", cursor)
            elif name in ("size", "empty", "reserve", "begin", "end", "cbegin", "cend", "clear"):
                self.use(owner, name, cursor)
            elif name == "operator[]":
                self.use(owner, "index", cursor)
            else:
                self.use(owner, "other", cursor)
            if name == "operator[]" and len(arguments) == 2:
                self.subscripted(cursor, arguments[0], arguments[1])
        loop = self.loop_stack[-1] if self.loop_stack else -1

        # A pass of the standard library is a loop over its range.
        passes = (name in PASSES or name in SORTS) and (is_std or target is None) and member is None and arguments
        opened = None
        if passes:
            first = strip(arguments[0])
            path, kind = self.container(arguments[0])
            if path and path[-1] == "[]" and first.kind == k.CALL:  # v.begin()
                path = path[:-1]
                base = self.member_of(first)
                inner = [c for c in k.children(base) if c.kind >= 100] if base is not None else []
                kind = without_reference(type_of(strip(inner[0]))) if inner else None
            text = outer_type(k.type_text(kind))[0] if kind is not None else ""
            fixed = name in ("min", "max", "minmax") and len(arguments) > 1 or text in ("std::array", "std::initializer_list")
            if not fixed or name not in ("min", "max", "minmax"):
                opened = self.open_loop(cursor, "std::" + name, path, kind, fixed, arguments[0])
                if path:
                    self.use(path, "sort" if name in SORTS else "loop", cursor)
                    if not fixed:
                        self.note_walk(path)
                    if name in SEARCHES and not fixed:
                        self.note_search(path)

        kind = without_reference(type_of(strip(self.owner_cursor(cursor, member, arguments, is_operator)))) \
            if owner and (member is not None or is_operator) and self.owner_cursor(cursor, member, arguments, is_operator) \
            is not None else None
        owner_type = k.type_text(kind) if kind is not None else ""
        self.calls.append({
            "name": name, "usr": usr, "std": is_std, "line": k.extent(cursor)[1], "begin": begin, "end": k.extent(cursor)[4],
            "text": self.text(cursor), "block": self.block, "loop": loop, "depth": self.depth(), "owner": owner,
            "owner_type": owner_type, "result": result, "reads": self.reads(cursor), "pass": opened is not None,
            "arguments": [self.path(a) for a in arguments[shift:]],
            "argument_reads": [self.reads(a) for a in arguments[shift:]],
            "owner_reads": self.reads(base) if (base := self.owner_cursor(cursor, member, arguments, is_operator)) is not None
            else {("this",)},
            "first": self.text(arguments[shift]) if len(arguments) > shift else ""})
        index = len(self.calls) - 1

        # Structs handed to another function are followed there.
        ours = target is not None and not is_std
        if owner and member is not None and ours:
            self.handed_on(owner, self.owner_cursor(cursor, member, arguments, is_operator), usr, -1)
        if member is not None:
            for child in k.children(member):
                if child.kind >= 100:
                    self.walk(child, bare=False)
        elif not arguments or not k.children(cursor):
            pass
        for i, argument in enumerate(arguments):
            path = self.path(argument)
            if i < shift:
                self.walk(argument, bare=False)
                continue
            inner = strip(argument)
            if inner.kind == k.LAMBDA or any(c.kind == k.LAMBDA for c in self.within(argument)):
                if opened is not None:
                    self.loop_stack.append(opened)
                self.walk(argument)
                if opened is not None:
                    self.loop_stack.pop()
                continue
            if path and ours:
                self.handed_on(path, argument, usr, i - shift)
                self.use(path, "other", argument)
                self.walk(argument, bare=False)
            else:
                self.walk(argument, bare=not (passes and path))
        return index

    def owner_cursor(self, _cursor, member, arguments, is_operator):
        if member is not None:
            inner = [c for c in k.children(member) if c.kind >= 100]
            return inner[0] if inner else None
        return arguments[0] if is_operator and arguments else None

    def handed_on(self, path, cursor, usr, index):
        mine = self.parameter(path)
        if mine is not None:
            self.forwards.append((mine, usr, index))
        if path[-1] == "[]" and cursor is not None:
            kind = without_reference(type_of(strip(cursor)))
            if kind.kind == k.RECORD:
                struct = k.usr(self.lib.clang_getTypeDeclaration(kind))
                self.passes_on.append((struct, usr, index, self.loop_stack[-1] if self.loop_stack else -1))

    HANDLERS = {k.VAR: on_variable, k.IF: on_if, k.SWITCH: on_switch, k.CONDITIONAL: on_conditional, k.BINARY: on_binary,
                k.COMPOUND_ASSIGN: on_binary, k.UNARY: on_unary, k.RETURN: on_return, k.BREAK: on_break,
                k.CONTINUE: on_continue,
                k.LAMBDA: on_lambda, k.FOR_RANGE: on_range_for, k.FOR: on_for, k.WHILE: on_while, k.DO: on_while,
                k.CALL: on_call}

    # ---- what was seen, made into facts

    def read(self):
        index = 0
        body = []
        for child in k.children(self.cursor):
            if child.kind == k.PARAM:
                self.parameters[self.root(child)] = index
                index += 1
            elif child.kind == k.COMPOUND or child.kind >= 100 and child.kind < 200:
                body.append(child)
        for child in body:
            self.walk(child)
        result = type_of(self.cursor)
        result = self.lib.clang_getCanonicalType(self.lib.clang_getResultType(result))
        name, _ = outer_type(k.type_text(result))
        if (len(self.returns) == 1 and self.returns[0] and self.returns[0][0] == "this" and len(self.returns[0]) > 1
                and name in OWNING and result.kind == k.RECORD and not self.returns[0][-1].endswith("()")):
            self.copies_out = [shown(self.returns[0]), k.type_text(result)]
        return {
            "usr": k.usr(self.cursor), "name": qualified_name(self.cursor), "file": self.sources.name(self.file),
            "line": self.line, "last": self.last,
            "loops": [{"how": l["how"], "over": shown(l["key"]) if l["key"] else "", "type": l["type"], "line": l["line"],
                       "last": l["last"], "depth": l["depth"], "fixed": l["fixed"], "struct": l["struct"],
                       "parent": l["parent"]} for l in self.loops],
            "calls": self.calls_out(),
            "searches": sorted(self.searches),
            "walks": sorted(self.walks),
            "found": self.found(),
            "fields": sorted({(s, f, l) for s, f, l in self.fields if s}),
            "passes_on": sorted({p for p in self.passes_on if p[0]}),
            "parameter_fields": {str(i): sorted(f) for i, f in self.parameter_fields.items()},
            "forwards": sorted(set(self.forwards)),
            "copies_out": self.copies_out,
        }

    def calls_out(self):
        """Each call of the project's own code once for each depth, with what of it stays the same in the loops around it."""
        out = {}
        for call in self.calls:
            if call["std"] or not call["usr"]:
                continue
            outer = self.outermost_same(call)
            if outer is not None and self.only_once(call):
                outer = None
            places = [call["owner"]] + call["arguments"]
            reads = [call["owner_reads"]] + call["argument_reads"]
            same = [i - 1 for i, p in enumerate(places) if p and outer is not None and self.stays(reads[i], outer)]
            mine = [(i - 1, self.parameter((p[0],))) for i, p in enumerate(places)
                    if p and self.parameter((p[0],)) is not None]
            still = [i for i in same if self.clean(reads[i + 1], self.loops[outer]["begin"], self.loops[outer]["end"] + 1)]
            key = (call["usr"], call["depth"])
            if key not in out or len(same) > len(out[key]["same"]):
                out[key] = {"usr": call["usr"], "name": call["name"], "line": call["line"], "depth": call["depth"],
                            "same": same, "still": still, "mine": mine, "text": short(call["text"])}
        return list(out.values())

    def changed_in(self, path, loop):
        loop = self.loops[loop]
        return any(loop["begin"] <= at <= loop["end"] and holds(w, path) for w, at in self.writes)

    def stays(self, reads, loop):
        """Whether an expression names the same thing in every turn of a loop."""
        return all(declared_at(r) < self.loops[loop]["begin"] and not self.changed_in(r, loop) for r in reads)

    def outermost_same(self, call):
        """The loop around a call."""
        loop = call["loop"]
        while loop >= 0 and self.loops[loop]["fixed"]:
            loop = self.loops[loop]["parent"]
        return loop if loop >= 0 else None

    def found(self):
        found = []
        found += self.repeated_calls()
        found += self.unchanging_calls()
        found += self.repeated_lookups()
        found += self.repeated_passes()
        found += self.searches_in_loops()
        found += self.lambdas_in_loops()
        found += self.numbered_maps()
        found += self.shifting()
        found += self.containers_made_in_loops()
        found += self.containers_used_once()
        found += self.indexed_together()
        return found

    def clean(self, reads, begin, end):
        """Whether nothing that is read changes between two places."""
        return not any(begin <= at < end and any(touches(w, r) for r in reads) for w, at in self.writes)

    def repeated_calls(self):
        groups = {}
        for call in self.calls:
            if call["result"] in ("void", "") or call["pass"] or NOT_REPEATABLE.match(call["name"]) or call["std"]:
                continue
            if "unique_ptr" in call["result"] or "[" == call["text"][:1]:
                continue
            groups.setdefault((call["usr"], call["text"]), []).append(call)
        out = []
        for (usr, text), calls in groups.items():
            runs = [calls[0]]
            for call in calls[1:]:
                first = runs[0]
                if (call["block"][:len(first["block"])] == first["block"] and call["begin"] >= first["end"]
                        and self.clean(first["reads"], first["begin"], call["begin"])):
                    runs.append(call)
            if len(runs) > 1:
                out.append({"rule": "repeated-call", "line": runs[0]["line"], "depth": runs[0]["depth"], "key": text[:120],
                            "callee": usr, "text": short(text), "also": [c["line"] for c in runs[1:]]})
        return out

    def unchanging_calls(self):
        out = []
        for call in self.calls:
            loop = self.outermost_same(call)
            if loop is None or call["result"] in ("void", "") or NOT_REPEATABLE.match(call["name"]) or self.only_once(call):
                continue
            if call["std"] and not call["pass"]:
                continue
            if "unique_ptr" in call["result"]:
                continue
            reads = [r for r in call["reads"] if not call["begin"] <= declared_at(r) < call["end"]]
            best = None
            while loop >= 0:
                around = self.loops[loop]
                if (not reads or any(declared_at(r) >= around["begin"] for r in reads)
                        or not self.clean(reads, around["begin"], around["end"] + 1)):
                    break
                if not around["fixed"]:
                    best = around
                loop = around["parent"]
            if best:
                out.append({"rule": "unchanging-call-in-loop", "line": call["line"], "depth": call["depth"],
                            "key": call["text"][:120], "callee": "" if call["pass"] else call["usr"],
                            "text": short(call["text"]), "loop": best["line"], "over": shown(best["key"]) if best["key"] else "",
                            "also": []})
        return out

    def repeated_lookups(self):
        groups = {}
        for call in self.calls:
            if call["owner"] and call["first"] and call["name"] in SECOND_LOOKUPS \
                    and outer_type(call["owner_type"])[0] in NODE_MAPS:
                groups.setdefault((call["owner"], call["first"]), []).append(call)
        out = []
        for (owner, key), calls in groups.items():
            first = calls[0]
            if first["name"] not in LOOKUPS:
                continue
            reads = [owner] + [r for r in first["reads"] if not touches(r, owner)]
            runs = [first] + [c for c in calls[1:] if c["block"][:len(first["block"])] == first["block"]
                              and not any(first["begin"] <= at < c["begin"] and any(holds(w, r) for r in reads)
                                          for w, at in self.writes)]
            if len(runs) > 1:
                out.append({"rule": "repeated-lookup", "line": first["line"], "depth": first["depth"],
                            "key": shown(owner) + "|" + key[:80], "text": shown(owner), "what": short(key),
                            "type": short(first["owner_type"]), "also": [c["line"] for c in runs[1:]]})
        return out

    def repeated_passes(self):
        groups = {}
        for loop in self.loops:
            if loop["key"] and not loop["fixed"]:
                groups.setdefault((loop["same"], loop["parent"], loop["block"]), []).append(loop)
        out = []
        for ((key, _), _, _), loops in groups.items():
            first = loops[0]
            run = [first]
            for loop in loops[1:]:
                if loop["begin"] >= first["end"] and not any(
                        first["begin"] <= at < loop["begin"] and holds(w, key) for w, at in self.writes) \
                        and not self.needs(loop, first):
                    run.append(loop)
            if len(run) < 2:
                continue
            changed = any(first["begin"] <= at < run[-1]["begin"] and holds(key, w) and len(w) > len(key) for w, at in self.writes)
            out.append({"rule": "repeated-pass", "line": first["line"], "depth": first["depth"] - 1, "key": shown(key),
                        "text": shown(key), "passes": len(run), "number": not first["type"], "changed": changed,
                        "also": [f["line"] for f in run[1:]], "hows": [f["how"] for f in run]})
        for loop in self.loops:
            if not loop["key"] or loop["fixed"] or not loop["type"]:
                continue
            parent = loop["parent"]
            while parent >= 0:
                if self.loops[parent]["same"] == loop["same"]:
                    out.append({"rule": "all-pairs", "line": loop["line"], "depth": self.loops[parent]["depth"] - 1,
                                "key": shown(loop["key"]), "text": shown(loop["key"]), "loop": self.loops[parent]["line"],
                                "how": loop["how"], "also": []})
                    break
                parent = self.loops[parent]["parent"]
        return out

    def needs(self, later, earlier, but=None):
        """Whether a later loop needs an earlier one to be done: for a sum or a list it makes, or because the earlier one
        decides whether the later one is reached at all."""
        if any(earlier["begin"] <= at < later["begin"] for at in self.skips + [end for _, end in self.exits]):
            return True
        made = {w for w, at in self.writes if earlier["begin"] <= at <= earlier["end"] and w != but
                and not earlier["begin"] <= declared_at(w) <= earlier["end"] and not self.item_by_item(w, earlier, later)}
        for root, reads in self.made_from:
            if earlier["end"] <= declared_at((root,)) < later["begin"] and any(touches(w, r) for r in reads for w in made):
                made.add((root,))
        return any(later["begin"] <= at <= later["end"] and any(touches(w, n) for w in made) for n, at in self.named)

    def item_by_item(self, path, earlier, later):
        """Whether both loops use only the item at their own counter, as in `a[i] = ...` and then `b[i] = a[i]`."""
        if "[]" not in path:
            return False
        base = path[:path.index("[]")]
        if base in (earlier["key"], later["key"]):
            return True
        loops = [i for i, loop in enumerate(self.loops) if loop is earlier or loop is later]
        here = [(index, loop, jumps) for b, index, loop, jumps, _ in self.subscripts
                if b == base and any(self.is_in(loop, i) for i in loops)]
        return bool(here) and all(loop in loops and not jumps and re.fullmatch(r"\w+", index) for index, loop, jumps in here)

    def is_in(self, loop, outer):
        while loop >= 0 and loop != outer:
            loop = self.loops[loop]["parent"]
        return loop == outer

    def searches_in_loops(self):
        out = []
        for loop in self.loops:
            name = loop["how"].removeprefix("std::")
            if name not in SEARCHES or name == loop["how"] or loop["fixed"] or not loop["key"]:
                continue
            parent = loop["parent"]
            while parent >= 0 and self.loops[parent]["fixed"]:
                parent = self.loops[parent]["parent"]
            if parent < 0 or self.loops[parent]["key"] == loop["key"]:
                continue
            if self.stays(loop["reads"], parent):
                out.append({"rule": "search-in-loop", "line": loop["line"], "depth": self.loops[parent]["depth"],
                            "key": shown(loop["key"]), "text": shown(loop["key"]), "how": loop["how"],
                            "loop": self.loops[parent]["line"], "also": []})
        return out

    def lambdas_in_loops(self):
        """Calls in a loop of a lambda of this function that goes through the same data each time."""
        out = {}
        for call in self.calls:
            around = self.outermost_same(call)
            if call["name"] != "operator()" or not call["owner"] or around is None or self.only_once(call):
                continue
            for i in self.lambda_loops.get(call["owner"][0], []):
                loop = self.loops[i]
                name = loop["how"].removeprefix("std::")
                if loop["fixed"] or not loop["type"] or not loop["key"] or not self.stays(loop["reads"], around) \
                        or not self.clean(loop["reads"], self.loops[around]["begin"], self.loops[around]["end"] + 1):
                    continue
                rule = "search-in-loop" if name in SEARCHES and name != loop["how"] else "walk-in-loop"
                out.setdefault((rule, call["line"], loop["key"]), {
                    "rule": rule, "line": call["line"], "depth": call["depth"], "key": f"{shown(call['owner'])}|{shown(loop['key'])}",
                    "text": shown(loop["key"]), "how": f"{shown(call['owner'])}() (line {loop['line']})",
                    "loop": self.loops[around]["line"], "also": []})
        return list(out.values())

    def numbered_maps(self):
        """Lookups by a whole number, in a loop, in a map."""
        out = {}
        for call in self.calls:
            kind, arguments = outer_type(call["owner_type"])
            if call["depth"] < 1 or kind not in NODE_MAPS or call["name"] not in SECOND_LOOKUPS or not call["owner"]:
                continue
            if arguments and re.fullmatch(r"(unsigned |signed )?(int|long|short|long long|char|unsigned)", arguments[0]):
                out.setdefault(call["owner"], {
                    "rule": "map-by-number", "line": call["line"], "depth": call["depth"], "key": shown(call["owner"]),
                    "text": shown(call["owner"]), "type": short(call["owner_type"]), "also": []})
        return list(out.values())

    def shifting(self):
        out = []
        for call in self.calls:
            if call["depth"] < 1 or outer_type(call["owner_type"])[0] not in ("std::vector", "QList", "QVector",
                                                                             "std::basic_string"):
                continue
            if call["name"] not in ("erase", "insert", "pop_front", "removeFirst", "removeAt", "push_front", "prepend",
                                    "takeFirst"):
                continue
            if re.search(r"(\.|->)c?end\(\)", call["first"]) or self.only_once(call):
                continue
            if call["name"] == "erase" and re.match(r"(std::)?(ranges::)?(remove|unique)", call["first"]):
                continue
            loop = self.outermost_same(call)
            if loop is None or declared_at(call["owner"]) >= self.loops[loop]["begin"]:
                continue
            out.append({"rule": "shifting-in-loop", "line": call["line"], "depth": call["depth"], "key": short(call["text"]),
                        "text": shown(call["owner"]), "what": call["name"], "loop": self.loops[loop]["line"], "also": []})
        return out

    def containers_made_in_loops(self):
        out = []
        for root, local in self.locals.items():
            uses = [u for u, _, _ in self.uses.get(root, [])]
            grown = "grow" in uses or local["made"] == "sized"
            if local["depth"] < 1 or local["static"] or local["made"] == "value" or not grown or local["type"].startswith("const "):
                continue
            # What is handed to someone who keeps it cannot be used again.
            if self.is_kept(root):
                continue
            out.append({"rule": "container-made-in-loop", "line": local["line"], "depth": local["depth"], "key": local["name"],
                        "text": local["name"], "type": short(local["type"]), "loop": self.loops[local["loop"]]["line"], "also": []})
        return out

    def is_kept(self, root):
        for call in self.calls:
            if call["name"] in ("move", "swap", "exchange") and any(a and a[0] == root for a in call["arguments"]):
                return True
            if call["name"] in GROWS | {"operator="} and any(a == (root,) for a in call["arguments"]):
                return True
        return any(r and r[0] == root for r in self.returns)

    def containers_used_once(self):
        out = []
        for root, local in self.locals.items():
            uses = self.uses.get(root, [])
            whats = [u for u, _, _ in uses]
            kind, arguments = outer_type(local["type"])
            if kind not in SEQUENCES or local["made"] == "value" or self.is_kept(root):
                continue
            rest = [u for u in whats if u not in ("grow", "reserve", "empty", "begin", "end", "cbegin", "cend")]
            if rest != ["loop"] or "grow" not in whats:
                continue
            filled = [l for u, l, _ in uses if u == "grow"]
            if any(l < 0 or l == local["loop"] for l in filled):
                continue
            used = next(at for u, _, at in uses if u == "loop")
            reader = next((l for l in self.loops if l["key"] == (root,)), None)
            if reader is None or any(u == "grow" and at > used for u, _, at in uses):
                continue
            filler = self.loops[max(filled, key=lambda i: self.loops[i]["end"])]
            while filler["parent"] >= 0 and filler["parent"] != local["loop"]:
                filler = self.loops[filler["parent"]]
            if reader["parent"] != local["loop"] or reader["block"] != local["block"] or self.needs(reader, filler, but=(root,)) \
                    or any(filler["end"] < at < reader["begin"] for _, at in self.writes):
                continue
            out.append({"rule": "list-read-once", "line": local["line"], "depth": local["depth"], "key": local["name"],
                        "text": local["name"], "type": short(local["type"]), "also": [reader["line"]]})
        return out

    def indexed_together(self):
        groups = {}
        for base, index, loop, jumps, line in self.subscripts:
            if jumps:
                groups.setdefault((index, loop), {}).setdefault(base, line)
        out, seen = [], set()
        for (index, loop), bases in groups.items():
            names = sorted({shown(b) for b in bases})
            if len(names) < 3 or self.loops[loop]["fixed"] and self.loops[loop]["parent"] < 0 or tuple(names) in seen:
                continue
            seen.add(tuple(names))
            out.append({"rule": "apart-but-used-together", "line": min(bases.values()), "depth": self.loops[loop]["depth"],
                        "key": ",".join(names), "text": ", ".join(names), "what": short(index), "also": []})
        return out


def short(text, most=90):
    text = re.sub(r"\b(class|struct) ", "", text)
    text = re.sub(r", std::(allocator|less|hash|equal_to|char_traits)<(?:[^<>]|<(?:[^<>]|<[^<>]*>)*>)*>", "", text)
    return text if len(text) <= most else text[:most - 3] + "..."


class UnitReader:
    def __init__(self, sources):
        self.sources = sources
        self.functions = {}
        self.structs = {}
        self.members = {}

    def read(self, unit):
        self.declarations(k.lib().clang_getTranslationUnitCursor(unit))
        return {"functions": list(self.functions.values()), "structs": self.structs, "members": self.members}

    def declarations(self, parent):
        for cursor in k.children(parent):
            file, _, _ = k.position(k.lib().clang_getCursorLocation(cursor))
            if not file or self.sources.name(file) is None:
                continue
            if cursor.kind in k.RECORDS:
                if k.lib().clang_isCursorDefinition(cursor):
                    self.record(cursor)
                    self.declarations(cursor)
            elif cursor.kind in k.FUNCTIONS:
                if k.lib().clang_isCursorDefinition(cursor):
                    facts = FunctionReader(self, cursor).read()
                    self.functions[facts["usr"]] = facts
            elif cursor.kind in (k.NAMESPACE, k.LINKAGE):
                self.declarations(cursor)

    def record(self, cursor):
        lib = k.lib()
        file, line, _, _, _ = k.extent(cursor)
        kind = lib.clang_getCursorType(cursor)
        size = lib.clang_Type_getSizeOf(kind)
        fields, is_virtual = [], False
        for child in k.children(cursor):
            if child.kind == k.FIELD:
                of = lib.clang_getCanonicalType(lib.clang_getCursorType(child))
                text = k.type_text(of)
                field = {"name": k.spelling(child), "type": text, "line": k.extent(child)[1],
                         "offset": lib.clang_Cursor_getOffsetOfField(child) // 8, "size": lib.clang_Type_getSizeOf(of),
                         "align": lib.clang_Type_getAlignOf(of)}
                fields.append(field)
                if outer_type(text)[0] in OWNING:
                    self.members[k.usr(child)] = {"name": qualified_name(child), "type": text, "line": field["line"],
                                                  "file": self.sources.name(file)}
            elif child.kind in (k.METHOD, k.DESTRUCTOR) and lib.clang_CXXMethod_isVirtual(child):
                is_virtual = True
        self.structs[k.usr(cursor)] = {"name": qualified_name(cursor), "file": self.sources.name(file), "line": line,
                                       "size": size, "align": lib.clang_Type_getAlignOf(kind), "fields": fields,
                                       "virtual": is_virtual}


def read(arguments, is_ours):
    """The facts of one unit, given its whole command line, and the errors clang had with it."""
    unit = k.parse(arguments)
    if unit is None:
        return None, ["libclang could not read it at all"]
    problems = [e for e in k.errors(unit) if "unknown argument ignored" not in e]
    facts = UnitReader(Sources(is_ours)).read(unit)
    k.lib().clang_disposeTranslationUnit(unit)
    return facts, problems
