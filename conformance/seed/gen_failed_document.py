#!/usr/bin/env python3
"""Seeds conformance/cases/failed-document/ (FR-2612-anvl-conformance-003): what a document that failed to load exposes.

Every input of the directory is run with `anvil-dump --failed-document` (and `--max-expanded N` when it is named
"<name>.limit-<N>.<ext>"): the dump prints the records of what the public API exposes (the root's statements, header
attributes and resolved includes, and the same for every document it reaches) and then the error records, see
conformance/FORMAT.md, "A failed document". The inputs cover each way a load fails: a syntax error mid-body, an unexpected
`}`, a NUL byte, an error in a nested statement, a duplicate name, a missing base, a nested base, a reference cycle, the
expansion budget, the include failures (missing, self, cycle, a failing child, a failing grandchild, a path over the limit,
an include after a statement), a header error after module attributes, and nesting deeper than 256.

The files are written here (not typed) because some need bytes an editor cannot hold (NUL) or are long (a path of 1100
characters, 257 levels). Deterministic; the output is committed and not regenerated at check time (like the other seed
scripts); the dumps are native's (the update-conformance target).
Usage: gen_failed_document.py <repo-root> [--force]    Refuses to run over an existing cases/failed-document unless --force.
"""
import os, shutil, sys

args = [a for a in sys.argv[1:] if a != "--force"]
out = os.path.join(args[0], "conformance", "cases", "failed-document")
if os.path.exists(out):
    if "--force" not in sys.argv:
        sys.exit("cases/failed-document exists; pass --force to wipe and regenerate")
    shutil.rmtree(out)
os.makedirs(out)


def put(name, text):
    with open(os.path.join(out, name), "wb") as f:
        f.write(text.encode("latin-1"))


# ---- syntax error mid-body: what was parsed before it is exposed, the statement that failed and the rest are not
put("syntax_mid_body.anvl", "x := 1;\ny := { a := 1; };\nz := 3 3;\nw := 4;\n")
put("syntax_first_statement.anvl", "x := 3 3;\ny := 1;\n")
put("syntax_in_object.anvl", "a := 1;\nb := { x := 1; y := 2 z := 3; };\nc := 4;\n")
put("syntax_eof_in_array.anvl", "a := 1;\nb := [1, 2,")
put("syntax_eof_in_object.anvl", "a := 1;\nb := { x := 1;\n  y := { z := 2;")
put("syntax_statement_attributes.anvl", "a @[doc=\"first\", flag] := 1;\nb @[k=2] := { n @[deep] := 1; };\nc @[never] := 3 3;\nd := 4;\n")
put("syntax_values.anvl", "n := 42;\nf := 1.5;\ns := \"text\";\nt := true;\nz := null;\nl := [1, 2, 3];\nu := (1, 2);\nr := $n;\nk := 3 3;\n")
put("syntax_amp.amp", "#!amp\nx := 1;\ny := \"two\";\nz := [1, 2;\n")
put("syntax_error_in_second_document.anvl", "include \"syntax_mid_body.anvl\";\nq := 1;\nr := 2 2;\n")
# ---- an unexpected }
put("unexpected_brace.anvl", "a := 1;\nb := { x := 1; } };\nc := 2;\n")
put("unexpected_brace_first.anvl", "}\na := 1;\n")
put("unexpected_brace_after_statements.anvl", "a := 1;\nb := 2;\n}\nc := 3;\n")
# ---- a NUL byte
put("nul_between_statements.anvl", "a := 1;\nb := 2;\n\0\nc := 3;\n")
put("nul_in_a_name.anvl", "a := 1;\nb\0c := 2;\nd := 3;\n")
put("nul_first_byte.anvl", "\0a := 1;\n")
put("nul_in_a_comment.anvl", "a := 1;\nb := 2; // x\0y\nc := 3 3;\n")
put("nul_in_a_string_is_data.anvl", "a := \"x\0y\";\nb := 2 2;\n")
# ---- resolve: unresolved references stay unresolved; the failures of the resolver leave the whole body
put("resolve_missing_base.anvl", "a := $nothere;\nb := 1;\nc : nobase := { q := 1; };\nd := 2;\n")
put("resolve_duplicate_name.anvl", "a := 1;\nb := 2;\na := 3;\nc := 4;\n")
put("resolve_reference_cycle.anvl", "a := { x := $c; };\nb : a := { y := 1; };\nc := { z := $b; };\nd := 4;\n")
put("resolve_cycle_with_resolved_reference.anvl", "ok := 7;\nr := $ok;\ngone := $nothere;\na := { x := $c; };\nb : a := { y := 1; };\nc := { z := $b; };\n")
put("resolve_inherit_from_non_object.anvl", "a := 1;\nb : a := { q := 1; };\nc := 3;\n")
put("resolve_error_in_second_document.anvl", "include \"resolve_duplicate_name.anvl\";\nq := 1;\n")
# ---- a base nested inside a statement (4022): parse phase, so the statement that holds it is not captured
put("nested_base.anvl", "a := { f := 1; };\nx := {\n  f := 1;\n  b : a := { c := 1; };\n};\ny := 2;\n")
put("nested_base_first.anvl", "x := {\n  b : a := { c := 1; };\n};\ny := 2;\n")
# ---- the expansion budget (4055): the whole body is captured
put("budget_doubling.limit-100.anvl", "w0 := { a := 1; };\nw1 := { and := [ $w0, $w0 ]; };\nw2 := { and := [ $w1, $w1 ]; };\nw3 := { and := [ $w2, $w2 ]; };\nw4 := { and := [ $w3, $w3 ]; };\nw5 := { and := [ $w4, $w4 ]; };\nw6 := { and := [ $w5, $w5 ]; };\nw7 := { and := [ $w6, $w6 ]; };\nw8 := { and := [ $w7, $w7 ]; };\nw9 := { and := [ $w8, $w8 ]; };\nlast := 1;\n")
put("budget_forward_reference.limit-4.anvl", "b := $a;\na := [1];\nc := 2;\n")
put("budget_exact_loads.limit-5.anvl", "b := $a;\na := [1];\nc := 2;\n")
put("budget_cycle_wins.limit-1.anvl", "a := { x := $c; };\nb : a := { y := 1; };\nc := { z := $b; };\n")
# ---- includes
put("leaf.anvl", "k := 1;\nl := \"two\";\n")
put("child_syntax_error.anvl", "p := 1;\nq := { r := 1 s := 2; };\nt := 3;\n")
put("child_syntax_error_first.anvl", "q := 1 1;\np := 1;\n")
put("child_with_module_attributes.anvl", "@[owner=\"me\", flag]\nm := 1;\nn := 2 2;\n")
put("child_duplicate_name.anvl", "d := 1;\nd := 2;\n")
put("include_missing.anvl", "include \"leaf.anvl\";\ninclude \"nope.anvl\";\nx := 1;\n")
put("include_missing_first.anvl", "include \"nope.anvl\";\ninclude \"leaf.anvl\";\nx := 1;\n")
put("include_self.anvl", "include \"include_self.anvl\";\nx := 1;\n")
put("include_cycle_a.anvl", "include \"include_cycle_b.anvl\";\nxa := 1;\n")
put("include_cycle_b.anvl", "include \"include_cycle_a.anvl\";\nxb := 1;\n")
put("include_failing_child.anvl", "include \"leaf.anvl\";\ninclude \"child_syntax_error.anvl\";\nx := 1;\n")
put("include_failing_child_first.anvl", "include \"child_syntax_error_first.anvl\";\ninclude \"leaf.anvl\";\nx := 1;\n")
put("include_failing_child_attributes.anvl", "include \"child_with_module_attributes.anvl\";\nx := 1;\n")
put("include_duplicate_in_child.anvl", "include \"leaf.anvl\";\ninclude \"child_duplicate_name.anvl\";\nx := 1;\n")
put("include_middle.anvl", "include \"child_syntax_error.anvl\";\nm := 1;\n")
put("include_failing_grandchild.anvl", "include \"include_middle.anvl\";\nx := 1;\n")
put("include_failing_grandchild_after_leaf.anvl", "include \"leaf.anvl\";\ninclude \"include_middle.anvl\";\nx := 1;\n")
put("include_path_too_long.anvl", "include \"" + "b" * 1100 + ".anvl\";\nx := 1;\n")
put("include_path_too_long_after_leaf.anvl", "include \"leaf.anvl\";\ninclude \"" + "b" * 1100 + ".anvl\";\nx := 1;\n")
put("include_after_statement.anvl", "x := 1;\ninclude \"leaf.anvl\";\ny := 2;\n")
# ---- the header: module attributes captured before the error are exposed, the body is not reached
put("header_duplicate_attribute.anvl", "@[a=1, a=2]\nx := 1;\n")
put("header_attribute_after_attribute.anvl", "@[a=1]\n@[b]\n@[null]\nx := 1;\n")
put("header_empty_attribute_block.anvl", "@[k=\"v\"]\n@[]\nx := 1;\n")
put("header_include_after_attribute.anvl", "@[a]\ninclude \"leaf.anvl\";\n")
put("header_unknown_dialect.anvl", "#!bogus\n@[a]\nx := 1;\n")
put("header_two_shebangs.anvl", "#!aml\n#!amp\nx := 1;\n")
# ---- nesting deeper than 256 (4023): the statements before the one that is too deep are captured
put("nesting_too_deep.anvl", "a := 1;\nb := { c := 2; };\nd := " + "[" * 257 + "1" + "]" * 257 + ";\ne := 5;\n")
put("nesting_exactly_256.anvl", "a := 1;\nd := " + "[" * 256 + "1" + "]" * 256 + ";\ne := 5 5;\n")
