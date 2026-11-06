#!/usr/bin/env python3
"""Seeds conformance/cases/nesting_limit/ (BR-2611-anvl-parser-002): the reader refuses nesting deeper than 256 levels
(ANVIL_BUILDER_MAX_DEPTH) with error 4023 (ANVL_ERR_PARSER_NESTING_TOO_DEEP) at the opening bracket of level 257.
Level 1 is the outermost array, tuple or object. For each construct: depth 256 loads, depth 257 is refused.
  array, tuple, object (x := { a := ... }), block (x { a { ... } }), mixed (array, tuple, object in turn),
  and the fragment forms (.frag) of array, tuple, object and mixed.
Deterministic; the output is committed. Usage: gen_nesting_limit.py <repo-root> [--force]
"""
import os, shutil, sys
args = [a for a in sys.argv[1:] if a != "--force"]
out = os.path.join(args[0], "conformance", "cases", "nesting_limit")
if os.path.exists(out):
    if "--force" not in sys.argv:
        sys.exit("cases/nesting_limit exists; pass --force to wipe and regenerate")
    shutil.rmtree(out)
os.makedirs(out)

def build(kind, n, fragment):
    mix = [("[", "]"), ("(1,", ")"), ("{ a := ", "; }")]
    s = c = ""
    for i in range(n):
        if kind == "array": o, k = "[", "]"
        elif kind == "tuple": o, k = "(1,", ")"
        elif kind == "object": o, k = "{ a := ", "; }"
        elif kind == "block": o, k = ("{ b := 1;", " }") if i == n - 1 else ("{ a ", "; }")
        else: o, k = mix[i % 3]
        s += o; c = k + c
    core = "" if kind == "block" else "1"
    if fragment:
        return s + core + c
    return ("x " if kind == "block" else "x := ") + s + core + c + ";\n"

def put(name, text):
    with open(os.path.join(out, name), "w") as f:
        f.write(text)

for kind in ("array", "tuple", "object", "block", "mixed"):
    for n in (256, 257):
        put("%s_%d.anvl" % (kind, n), build(kind, n, False))
        if kind != "block":
            put("fragment_%s_%d.frag" % (kind, n), build(kind, n, True))
# the documents that crashed the reader (50000 levels)
put("array_50000.anvl", build("array", 50000, False))
put("object_50000.anvl", build("object", 50000, False))
