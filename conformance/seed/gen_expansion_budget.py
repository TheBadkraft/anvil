#!/usr/bin/env python3
"""Seeds conformance/cases/expansion-budget/ (FR-2611-anvl-js-v014-002 part c): the opt-in expansion budget,
anvil_load_options.max_expanded_nodes, and its error 4055 (ANVL_ERR_RESOLVER_EXPANSION_LIMIT).

An input named "<name>.limit-<N>.<ext>" is loaded with the budget N (anvil-dump --max-expanded N); every other input is
loaded as before. The dumps are native's (the update-conformance target), and say `limit max-expanded=N` when a budget was given.

The expanded size is what a walker visits when every `$` reference is replaced by a copy of the value it refers to (a
reference counts as its target; an unresolved one as one leaf) and every derived statement holds a copy of the fields it
inherits: one node per value, the field names and the statements not counted. The doubling and inherited-doubling documents
are sized here by a model of the document with plain Python integers (a recursive walk with memoisation, so it cannot
overflow and shares no code with native); the small cases carry hand-computed sizes. An "exact" case has the size as its
budget, an "over" case one less.

Deterministic; the output is committed and not regenerated at check time (like the other seed scripts).
Usage: gen_expansion_budget.py <repo-root> [--force]     Refuses to run over an existing cases/expansion-budget unless --force.
"""
import os, shutil, sys

args = [a for a in sys.argv[1:] if a != "--force"]
root = args[0]
out = os.path.join(root, "conformance", "cases", "expansion-budget")
if os.path.exists(out):
    if "--force" not in sys.argv:
        sys.exit("cases/expansion-budget exists; pass --force to wipe and regenerate")
    shutil.rmtree(out)
os.makedirs(out)
MAX = 2**64 - 1


def put(name, text, limit=None):
    if limit is not None:
        stem, ext = name.rsplit(".", 1)
        name = "%s.limit-%d.%s" % (stem, limit, ext)
    with open(os.path.join(out, name), "w", newline="\n") as f:
        f.write(text)


# A model of a document: a statement is (name, base or None, value); a value is ("leaf",), ("ref", name),
# ("list", [values]) or ("obj", [(field, value)]).
def size(stmts):
    by = {s[0]: s for s in stmts}
    memo = {}

    def members(name):  # the merged members: the base chain first, a field of the same name replaced by the nearer one
        _, base, val = by[name]
        inherited = members(base) if base else []
        names = {k for k, _ in val[1]}
        return [m for m in inherited if m[0] not in names] + val[1]

    def ev(v):
        if v[0] == "leaf":
            return 1
        if v[0] == "ref":
            return ev(("stmt", v[1])) if v[1] in by else 1
        if v[0] == "list":
            return 1 + sum(ev(x) for x in v[1])
        if v[0] == "obj":
            return 1 + sum(ev(x) for _, x in v[1])
        n = v[1]
        if n not in memo:
            s = by[n]
            memo[n] = ev(("obj", members(n))) if s[1] else ev(s[2])
        return memo[n]

    return sum(ev(("stmt", s[0])) for s in stmts)


def doubling(n):
    text = "#!aml\nw0 := { a := 1; };\n"
    stmts = [("w0", None, ("obj", [("a", ("leaf",))]))]
    for k in range(1, n + 1):
        text += "w%d := { and := [ $w%d, $w%d ]; };\n" % (k, k - 1, k - 1)
        stmts.append(("w%d" % k, None, ("obj", [("and", ("list", [("ref", "w%d" % (k - 1))] * 2))])))
    text += "where := $w%d;\n" % n
    stmts.append(("where", None, ("ref", "w%d" % n)))
    return text, size(stmts)


def inherited_doubling(n):
    text = "#!aml\nc0 := { v := 1; };\n"
    stmts = [("c0", None, ("obj", [("v", ("leaf",))]))]
    for k in range(1, n + 1):
        text += "c%d : c%d := { r%d := $c%d; };\n" % (k, k - 1, k, k - 1)
        stmts.append(("c%d" % k, "c%d" % (k - 1), ("obj", [("r%d" % k, ("ref", "c%d" % (k - 1)))])))
    return text, size(stmts)


for n in (10, 20, 30, 40):
    text, total = doubling(n)
    put("doubling_%d_exact.anvl" % n, text, total)
    put("doubling_%d_over.anvl" % n, text, total - 1)
    put("doubling_%d_tiny.anvl" % n, text, 100)
text, total = doubling(40)
put("doubling_40_zero.anvl", text, 0)    # 0 is no limit
put("doubling_40_no_option.anvl", text)  # no option: loads as it always did
for n in (61, 100, 300):  # the size is above 2**64 - 1: it saturates, and a saturated size is over every limit
    text, total = doubling(n)
    assert total > MAX
    put("doubling_%d_saturated.anvl" % n, text, MAX)
for n in (10, 30):
    text, total = inherited_doubling(n)
    put("inherited_doubling_%d_exact.anvl" % n, text, total)
    put("inherited_doubling_%d_over.anvl" % n, text, total - 1)
text, total = inherited_doubling(62)
assert total == MAX - 1
put("inherited_doubling_62_largest.anvl", text, MAX)  # 2**64 - 2 nodes: still within the largest limit
text, total = inherited_doubling(63)
assert total > MAX
put("inherited_doubling_63_saturated.anvl", text, MAX)

small = {
    "scalars": ("#!aml\na := 1;\nb := \"s\";\nc := null;\nd := true;\n", 4),
    "containers": ("#!aml\na := [1, 2, 3];\nb := (1, 2);\nc := { x := 1; y := [1, 2]; };\nd { x := 1; };\n", 4 + 3 + 5 + 2),
    "reference_is_its_target": ("#!aml\na := [1, 2];\nb := $a;\nc := [ $a, $a, 7 ];\n", 3 + 3 + 8),
    "reference_chain": ("#!aml\na := { x := 1; };\nb := $a;\nc := $b;\n", 2 * 3),
    "forward_reference": ("#!aml\nb := $a;\na := [1];\n", 4),
    "unresolved_is_one_leaf": ("#!aml\nb := $missing;\na := [ $nope, $nope ];\n", 1 + 3),
    "chain_cycle_unresolved": ("#!aml\na := $b;\nb := $a;\n", 2),
    "inherited_fields": ("#!aml\nbase := { x := 1; y := [1, 2]; };\nd : base := { z := 3; };\n", 5 + 6),
    "override_counts_once": ("#!aml\nbase := { x := 1; y := [1, 2]; };\nd : base := { x := 9; };\n", 5 + 5),
    "base_chain": ("#!aml\na := { v := 1; };\nb : a := { w := 2; };\nc : b := { z := 3; };\n", 2 + 3 + 4),
    "inherited_reference": ("#!aml\nt := [1, 2];\nbase := { r := $t; };\nd : base := { z := 1; };\n", 3 + 4 + 5),
}
for name, (text, expanded) in small.items():
    put("%s_exact.anvl" % name, text, expanded)
    put("%s_over.anvl" % name, text, expanded - 1)

# The position: the first statement, documents in load order, that takes the running total over the limit.
put("position_second_statement.anvl", "#!aml\na := 1;\nb := [1, 2, 3];\nc := 1;\n", 3)
put("position_last_statement.anvl", "#!aml\na := 1;\nb := [1, 2, 3];\nc := 1;\n", 5)
put("position_column.anvl", "#!aml\na := 1;\n  b := [1, 2, 3, 4];\n", 2)
put("position_derived.anvl", "#!aml\nbase := { x := 1; };\nd : base := { y := 2; };\n", 3)
# Across includes: the root first, then the included documents; the error is in the document that holds the statement.
put("include_child.anvl", "#!aml\nc := [1, 2, 3];\nd := [4, 5, 6];\n")
put("include_root_exact.anvl", "#!aml\ninclude \"include_child.anvl\";\nr := $c;\n", 4 + 4 + 4)
put("include_root_over.anvl", "#!aml\ninclude \"include_child.anvl\";\nr := $c;\n", 4 + 4 + 4 - 1)
put("include_child_over.anvl", "#!aml\ninclude \"include_child.anvl\";\nr := [1, 2, 3, 4, 5];\n", 9)

# Order: a reference cycle is 4054 whatever the limit.
put("cycle_wins_self.anvl", "#!aml\nloop := { x := $loop; };\n", 1)
put("cycle_wins_after_doubling.anvl", doubling(20)[0] + "loop := { x := $loop; };\n", 1)
put("cycle_wins_before_doubling.anvl", "#!aml\nloop := { x := $loop; };\n" + doubling(20)[0][len("#!aml\n"):], 1)
put("cycle_wins_inherited.anvl", "#!aml\nb := { x := $d; };\nd : b := { y := 1; };\n", 1)
put("cycle_absent_is_the_limit.anvl", doubling(20)[0], 1)
