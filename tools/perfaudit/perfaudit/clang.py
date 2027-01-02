"""The few functions of libclang that the analyser needs, called straight from the library that comes with LLVM.

No Python package is needed, so the version of libclang is always the one that is installed.
"""
import ctypes as c
import os
import shutil
import sys
from functools import lru_cache


class String(c.Structure):
    _fields_ = [("data", c.c_void_p), ("flags", c.c_uint)]


class Cursor(c.Structure):
    _fields_ = [("kind", c.c_int), ("xdata", c.c_int), ("data", c.c_void_p * 3)]


class Type(c.Structure):
    _fields_ = [("kind", c.c_int), ("data", c.c_void_p * 2)]


class Location(c.Structure):
    _fields_ = [("ptr", c.c_void_p * 2), ("data", c.c_uint)]


class Range(c.Structure):
    _fields_ = [("ptr", c.c_void_p * 2), ("begin", c.c_uint), ("end", c.c_uint)]


# Cursor kinds (clang-c/Index.h). They are part of libclang's stable interface, but for those of statements added late.
UNEXPOSED_DECL, STRUCT, CLASS, FIELD, FUNCTION, VAR, PARAM = 1, 2, 4, 6, 8, 9, 10
METHOD, NAMESPACE, LINKAGE, CONSTRUCTOR, DESTRUCTOR, CONVERSION = 21, 22, 23, 24, 25, 26
FUNCTION_TEMPLATE, CLASS_TEMPLATE, CLASS_PARTIAL = 30, 31, 32
UNEXPOSED_EXPR, DECL_REF, MEMBER_REF, CALL = 100, 101, 102, 103
INTEGER, PAREN, UNARY, SUBSCRIPT, BINARY, COMPOUND_ASSIGN, CONDITIONAL = 106, 111, 112, 113, 114, 115, 116
THIS, LAMBDA = 132, 144
COMPOUND, CASE, DEFAULT, IF, SWITCH, WHILE, DO, FOR, RETURN, FOR_RANGE, DECL_STMT = (
    202, 203, 204, 205, 206, 207, 208, 209, 214, 225, 231)
CONTINUE, BREAK = 212, 213
FUNCTIONS = {FUNCTION, METHOD, CONSTRUCTOR, DESTRUCTOR, CONVERSION, FUNCTION_TEMPLATE}
RECORDS = {STRUCT, CLASS, CLASS_TEMPLATE, CLASS_PARTIAL}

# Type kinds.
POINTER, RECORD, LVALUE_REF, RVALUE_REF, CONSTANT_ARRAY = 101, 105, 103, 104, 112

# Operators.
LOGICAL_AND, LOGICAL_OR, ASSIGN = 20, 21, 22
CHANGES_BY_ONE, ADDRESS_OF = (1, 2, 3, 4), 5

VISITOR = c.CFUNCTYPE(c.c_int, Cursor, Cursor, c.c_void_p)

_SIGNATURES = {
    "clang_createIndex": (c.c_void_p, [c.c_int, c.c_int]),
    "clang_disposeTranslationUnit": (None, [c.c_void_p]),
    "clang_parseTranslationUnit2FullArgv": (
        c.c_int, [c.c_void_p, c.c_char_p, c.POINTER(c.c_char_p), c.c_int, c.c_void_p, c.c_uint, c.c_uint,
                  c.POINTER(c.c_void_p)]),
    "clang_getTranslationUnitCursor": (Cursor, [c.c_void_p]),
    "clang_visitChildren": (c.c_uint, [Cursor, VISITOR, c.c_void_p]),
    "clang_getCString": (c.c_char_p, [String]),
    "clang_disposeString": (None, [String]),
    "clang_getCursorSpelling": (String, [Cursor]),
    "clang_getCursorUSR": (String, [Cursor]),
    "clang_getCursorReferenced": (Cursor, [Cursor]),
    "clang_getSpecializedCursorTemplate": (Cursor, [Cursor]),
    "clang_getCursorBinaryOperatorKind": (c.c_int, [Cursor]),
    "clang_getCursorUnaryOperatorKind": (c.c_int, [Cursor]),
    "clang_getCursorSemanticParent": (Cursor, [Cursor]),
    "clang_getCursorType": (Type, [Cursor]),
    "clang_getCursorExtent": (Range, [Cursor]),
    "clang_getCursorLocation": (Location, [Cursor]),
    "clang_getRangeStart": (Location, [Range]),
    "clang_getRangeEnd": (Location, [Range]),
    "clang_getFileLocation": (None, [Location, c.POINTER(c.c_void_p), c.POINTER(c.c_uint), c.POINTER(c.c_uint),
                                     c.POINTER(c.c_uint)]),
    "clang_getFileName": (String, [c.c_void_p]),
    "clang_Location_isInSystemHeader": (c.c_int, [Location]),
    "clang_isCursorDefinition": (c.c_uint, [Cursor]),
    "clang_Cursor_isNull": (c.c_int, [Cursor]),
    "clang_Cursor_getNumArguments": (c.c_int, [Cursor]),
    "clang_Cursor_getArgument": (Cursor, [Cursor, c.c_uint]),
    "clang_Cursor_getStorageClass": (c.c_int, [Cursor]),
    "clang_Cursor_isAnonymous": (c.c_uint, [Cursor]),
    "clang_CXXMethod_isConst": (c.c_uint, [Cursor]),
    "clang_CXXMethod_isStatic": (c.c_uint, [Cursor]),
    "clang_CXXMethod_isVirtual": (c.c_uint, [Cursor]),
    "clang_getCanonicalType": (Type, [Type]),
    "clang_getPointeeType": (Type, [Type]),
    "clang_getTypeSpelling": (String, [Type]),
    "clang_getTypeDeclaration": (Cursor, [Type]),
    "clang_isConstQualifiedType": (c.c_uint, [Type]),
    "clang_getNumArgTypes": (c.c_int, [Type]),
    "clang_getArgType": (Type, [Type, c.c_uint]),
    "clang_getResultType": (Type, [Type]),
    "clang_getArrayElementType": (Type, [Type]),
    "clang_getArraySize": (c.c_longlong, [Type]),
    "clang_Type_getSizeOf": (c.c_longlong, [Type]),
    "clang_Type_getAlignOf": (c.c_longlong, [Type]),
    "clang_Type_getNumTemplateArguments": (c.c_int, [Type]),
    "clang_Type_getTemplateArgumentAsType": (Type, [Type, c.c_uint]),
    "clang_Cursor_getOffsetOfField": (c.c_longlong, [Cursor]),
    "clang_getNumDiagnostics": (c.c_uint, [c.c_void_p]),
    "clang_getDiagnostic": (c.c_void_p, [c.c_void_p, c.c_uint]),
    "clang_getDiagnosticSeverity": (c.c_int, [c.c_void_p]),
    "clang_formatDiagnostic": (String, [c.c_void_p, c.c_uint]),
    "clang_disposeDiagnostic": (None, [c.c_void_p]),
    "clang_getClangVersion": (String, []),
}


def find_llvm_program(name):
    """A program of LLVM: on the path, or where the installer puts it."""
    found = shutil.which(name)
    if found:
        return found
    for folder in (r"C:\Program Files\LLVM\bin",):
        path = os.path.join(folder, name + ".exe")
        if os.path.exists(path):
            return path
    return None


def find_library():
    if os.environ.get("PERFAUDIT_LIBCLANG"):
        return os.environ["PERFAUDIT_LIBCLANG"]
    clang = find_llvm_program("clang")
    folders = []
    if clang:
        here = os.path.dirname(os.path.realpath(clang))
        folders = [here, os.path.join(here, "..", "lib")]
    if sys.platform != "win32":
        import glob
        folders += sorted(glob.glob("/usr/lib/llvm-*/lib"), key=lambda p: int("".join(filter(str.isdigit, p)) or 0),
                          reverse=True)
    for folder in folders:
        for name in ("libclang.dll", "libclang.so", "libclang.so.1", "libclang.dylib"):
            path = os.path.join(folder, name)
            if os.path.exists(path):
                return os.path.realpath(path)
    return None


@lru_cache(None)
def lib():
    path = find_library()
    if not path:
        raise SystemExit("perfaudit: libclang was not found. Install LLVM (20 or newer), or set PERFAUDIT_LIBCLANG to "
                         "libclang.dll or libclang.so.")
    library = c.CDLL(path)
    for name, (result, arguments) in _SIGNATURES.items():
        function = getattr(library, name)
        function.restype = result
        function.argtypes = arguments
    return library


def text(string):
    raw = lib().clang_getCString(string)
    value = raw.decode("utf-8", "replace") if raw else ""
    lib().clang_disposeString(string)
    return value


def children(cursor):
    result = []

    def visit(child, _parent, _data):
        copy = Cursor()
        c.pointer(copy)[0] = child
        result.append(copy)
        return 1

    lib().clang_visitChildren(cursor, VISITOR(visit), None)
    return result


def spelling(cursor):
    return text(lib().clang_getCursorSpelling(cursor))


def usr(cursor):
    return text(lib().clang_getCursorUSR(cursor))


def type_text(kind):
    return text(lib().clang_getTypeSpelling(kind))


def position(location):
    """(file handle, line, offset) of a location; the file handle is the same for the same file in one unit."""
    file, line, column, offset = c.c_void_p(), c.c_uint(), c.c_uint(), c.c_uint()
    lib().clang_getFileLocation(location, c.byref(file), c.byref(line), c.byref(column), c.byref(offset))
    return file.value, line.value, offset.value


def extent(cursor):
    found = lib().clang_getCursorExtent(cursor)
    file, line, begin = position(lib().clang_getRangeStart(found))
    _, last, end = position(lib().clang_getRangeEnd(found))
    return file, line, last, begin, end


def parse(arguments):
    """A translation unit from the whole command line, the compiler's name first. None if it cannot be read at all."""
    index = lib().clang_createIndex(0, 0)
    argv = (c.c_char_p * len(arguments))(*[a.encode("utf-8") for a in arguments])
    unit = c.c_void_p()
    failed = lib().clang_parseTranslationUnit2FullArgv(index, None, argv, len(arguments), None, 0, 0, c.byref(unit))
    return None if failed else unit


def errors(unit):
    found = []
    for i in range(lib().clang_getNumDiagnostics(unit)):
        diagnostic = lib().clang_getDiagnostic(unit, i)
        if lib().clang_getDiagnosticSeverity(diagnostic) >= 3:
            found.append(text(lib().clang_formatDiagnostic(diagnostic, 1)))
        lib().clang_disposeDiagnostic(diagnostic)
    return found
