#!/usr/bin/env python3
"""Tests of scripts/docs/check-examples.py (FR-2611-anvl-docs-001).

The fixtures are markdown documents the tests write; the packages are the tarballs published in
site/assets/downloads (core and anvil.js), a fake `anvil-dump` that speaks the real dump's status and
error lines for a few documents, and a fake anvil.py package.
"""
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
SCRIPT = os.path.join(HERE, "check-examples.py")
DOWNLOADS = os.path.join(REPO, "site", "assets", "downloads")
CORE_TGZ = os.path.join(DOWNLOADS, "anvil-v0.13.1-rc-linux-x86_64.tar.gz")
JS_TGZ = os.path.join(DOWNLOADS, "anvil.js-v0.13.1-rc.tar.gz")

FAKE_DUMP = r'''#!/usr/bin/env python3
import os, re, sys
t = open(sys.argv[-1]).read()
print("anvil-dump 1")
print("mode document")
print("input-bytes %d" % len(t))
m = re.search(r'include "([^"]+)"', t)
if m and not os.path.exists(m.group(1)):
    print("status error"); print("dialect AML")
    print('error code=4204 name=ANVL_ERR_INCLUDE_FILE_NOT_FOUND category=4 line=1 column=1 message="x"')
elif "5." + ";" in t:
    print("status error"); print("dialect AML")
    print('error code=5009 name=ANVL_ERR_PARSER_INVALID_NUMBER category=5 line=2 column=6 message="x"')
elif "NATIVE_REJECTS" in t:
    print("status error"); print("dialect AML")
    print('error code=4053 name=ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER category=4 line=1 column=1 message="x"')
else:
    print("status ok"); print("dialect AML")
'''

FAKE_PY_INIT = 'def version():\n    return "fake-1"\n'

TMP = None
CORE_DIR = JS_DIR = DUMP = PY_DIR = None


def load_module():
    spec = importlib.util.spec_from_file_location("check_examples", SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def setUpModule():
    global TMP, CORE_DIR, JS_DIR, DUMP, PY_DIR
    TMP = tempfile.mkdtemp(prefix="check-examples-test-")
    for name, tgz in (("core", CORE_TGZ), ("js", JS_TGZ)):
        dest = os.path.join(TMP, name)
        os.makedirs(dest)
        with tarfile.open(tgz) as t:
            t.extractall(dest)
        top = os.listdir(dest)
        assert len(top) == 1
        if name == "core":
            CORE_DIR = os.path.join(dest, top[0])
        else:
            JS_DIR = os.path.join(dest, top[0])
    DUMP = os.path.join(TMP, "fake-anvil-dump")
    with open(DUMP, "w") as f:
        f.write(FAKE_DUMP)
    os.chmod(DUMP, 0o755)
    PY_DIR = os.path.join(TMP, "py")
    os.makedirs(os.path.join(PY_DIR, "src", "anvil"))
    with open(os.path.join(PY_DIR, "src", "anvil", "__init__.py"), "w") as f:
        f.write(FAKE_PY_INIT)


def tearDownModule():
    shutil.rmtree(TMP, ignore_errors=True)


class Doc:
    """Builds a markdown file; block() returns the 1-based line number of the opening fence."""

    def __init__(self):
        self.lines = ["# fixture", ""]

    def block(self, lang, body, *markers, indent=""):
        for m in markers:
            self.lines.append("<!-- example: %s -->" % m)
        self.lines.append("")  # a blank line between marker and fence
        self.lines.append(indent + "```" + lang)
        line = len(self.lines)
        for b in body.split("\n"):
            self.lines.append(indent + b if b else "")
        self.lines.append(indent + "```")
        self.lines.append("")
        return line

    def prose(self, text):
        self.lines.extend([text, ""])

    def text(self):
        return "\n".join(self.lines) + "\n"


LINE = re.compile(r"^(PASS|FAIL|SKIP) (\S+):(\d+) (\S+)(?: - (.*))?$")


class Run:
    def __init__(self, proc, root):
        self.proc = proc
        self.root = root
        self.exit = proc.returncode
        self.out = proc.stdout
        self.results = {}
        for ln in proc.stdout.splitlines():
            m = LINE.match(ln)
            if m:
                self.results[(m.group(2), int(m.group(3)))] = (m.group(1), m.group(4), m.group(5) or "")

    def at(self, line, path="docs/t.md"):
        return self.results.get((path, line), ("MISSING", "", ""))


def run_check(doc, files=None, dump=True, js=True, core=True, py=None, net=None, strict=False, extra=(), env=None, java=None):
    root = tempfile.mkdtemp(prefix="root-", dir=TMP)
    os.makedirs(os.path.join(root, "docs"))
    for rel, text in (files or {"docs/t.md": doc.text() if doc else ""}).items():
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w") as f:
            f.write(text)
    args = [sys.executable, SCRIPT, "--root", root]
    if dump:
        args += ["--dump", DUMP]
    if js:
        args += ["--js", JS_DIR]
    if core:
        args += ["--core", CORE_DIR]
    if py:
        args += ["--py", py]
    if net:
        args += ["--net", net]
    if java:
        args += ["--java", java]
    if strict:
        args.append("--strict")
    args += list(extra)
    e = dict(os.environ)
    e.update(env or {})
    proc = subprocess.run(args, capture_output=True, text=True, timeout=300, env=e, cwd=root)
    return Run(proc, root)


class ExtractTests(unittest.TestCase):
    def setUp(self):
        self.ce = load_module()

    def extract(self, doc):
        return self.ce.extract_samples("docs/t.md", doc.text())

    def test_extract_finds_each_fence_with_file_line_and_language(self):
        d = Doc()
        a = d.block("anvl", "x := 1;")
        d.prose("between")
        b = d.block("js", "console.log(1);")
        s = self.extract(d)
        self.assertEqual(len(s), 2)
        self.assertEqual([(x.file, x.line, x.lang) for x in s], [("docs/t.md", a, "anvl"), ("docs/t.md", b, "js")])
        self.assertEqual(s[0].text, "x := 1;\n")

    def test_extract_unlabelled_fence_has_empty_language(self):
        d = Doc()
        d.block("", "x := 1;")
        s = self.extract(d)
        self.assertEqual(len(s), 1)
        self.assertEqual(s[0].lang, "")

    def test_extract_strips_the_fence_indent_from_the_text(self):
        d = Doc()
        d.block("js", "if (1) {\n  f();\n}", indent="   ")
        s = self.extract(d)
        self.assertEqual(len(s), 1)
        self.assertEqual(s[0].text, "if (1) {\n  f();\n}\n")

    def test_extract_attaches_markers_across_blank_lines(self):
        d = Doc()
        d.block("anvl", "x := 1;", "fragment")
        s = self.extract(d)
        self.assertEqual(len(s), 1)
        self.assertEqual(s[0].markers, [("fragment", [])])

    def test_extract_does_not_attach_a_marker_separated_by_prose(self):
        d = Doc()
        d.lines.append("<!-- example: fragment -->")
        d.prose("some prose")
        d.block("anvl", "x := 1;")
        s = self.extract(d)
        real = [x for x in s if x.lang == "anvl"]
        self.assertEqual(len(real), 1)
        self.assertEqual(real[0].markers, [])
        self.assertEqual(len([x for x in s if x.orphan]), 1)

    def test_extract_collects_several_markers_on_one_sample(self):
        d = Doc()
        d.block("js", "x();", "setup b", "uses a")
        s = self.extract(d)
        self.assertEqual(len(s), 1)
        self.assertEqual(s[0].markers, [("setup", ["b"]), ("uses", ["a"])])

    def test_extract_reports_an_orphan_marker(self):
        d = Doc()
        d.lines.append("<!-- example: fragment -->")
        d.prose("nothing follows but prose")
        s = self.extract(d)
        self.assertEqual(len(s), 1)
        self.assertTrue(s[0].orphan)
        self.assertEqual(s[0].line, 3)


class DocumentTests(unittest.TestCase):
    def test_valid_document_passes_in_native_and_anvil_js(self):
        d = Doc()
        n = d.block("anvl", "#!aml\nname := David;")
        r = run_check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_unmarked_invalid_document_fails_with_the_code(self):
        d = Doc()
        n = d.block("anvl", "#!aml\nx := 5.;")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("5009", st[2])

    def test_error_marker_passes_when_both_reject_with_that_code(self):
        d = Doc()
        n = d.block("anvl", "#!aml\nx := 5.;", "error 5009")
        r = run_check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_error_marker_fails_when_the_code_differs(self):
        d = Doc()
        n = d.block("anvl", "#!aml\nx := 5.;", "error 4052")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("5009", st[2])
        self.assertIn("4052", st[2])

    def test_error_marker_fails_when_the_document_is_valid(self):
        d = Doc()
        n = d.block("anvl", "#!aml\nx := 1;", "error 4052")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("accepted", st[2])

    def test_native_and_anvil_js_disagreeing_is_a_fail(self):
        d = Doc()
        n = d.block("anvl", "#!aml\nx := 1; // NATIVE_REJECTS")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("disagree", st[2])

    def test_setup_document_is_visible_to_a_uses_sample_as_a_file(self):
        d = Doc()
        a = d.block("anvl", "#!aml\nvin := 1;", "setup base.anvl")
        b = d.block("anvl", '#!aml\ninclude "base.anvl";\nother := 2;', "uses base.anvl")
        r = run_check(d)
        self.assertEqual(r.at(a)[0], "PASS", r.out)
        self.assertEqual(r.at(b)[0], "PASS", r.out)

    def test_include_without_setup_fails(self):
        d = Doc()
        n = d.block("anvl", '#!aml\ninclude "base.anvl";\nother := 2;')
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("4204", st[2])

    def test_fragment_marker_skips_with_reason(self):
        d = Doc()
        n = d.block("anvl", "this is not a document", "fragment prose, not a document")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("fragment", st[2])

    def test_fragment_marker_takes_a_reason_that_is_reported(self):
        d = Doc()
        n = d.block("js", "anvil.parse('x');", "fragment anvil-node is not part of this check")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("anvil-node is not part of this check", st[2])

    def test_unknown_marker_fails(self):
        d = Doc()
        n = d.block("anvl", "x := 1;", "frobnicate")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("marker", st[2])

    def test_orphan_marker_fails(self):
        d = Doc()
        d.lines.append("<!-- example: fragment -->")
        d.prose("no fence follows")
        r = run_check(d)
        self.assertEqual(r.at(3)[0], "FAIL", r.out)

    def test_documents_skip_without_dump_and_say_why(self):
        d = Doc()
        n = d.block("anvl", "#!aml\nx := 1;")
        r = run_check(d, dump=False)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("--dump", st[2])

    def test_documents_skip_without_js_and_say_why(self):
        d = Doc()
        n = d.block("anvl", "#!aml\nx := 1;")
        r = run_check(d, js=False)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("--js", st[2])

    def test_unlabelled_fence_is_checked_as_a_document(self):
        d = Doc()
        n = d.block("", "#!aml\nx := 5.;")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("5009", st[2])

    def test_aml_and_amp_labels_are_documents(self):
        d = Doc()
        a = d.block("aml", "#!aml\nx := 5.;")
        b = d.block("amp", "#!amp\nx := 1;")
        r = run_check(d)
        self.assertEqual(r.at(a)[0], "FAIL", r.out)
        self.assertEqual(r.at(b)[0], "PASS", r.out)


class JsTests(unittest.TestCase):
    def test_js_sample_passes_against_installed_anvil_js(self):
        d = Doc()
        n = d.block("js", "const anvl = require('anvil.js');\nif (!anvl.parse('#!aml\\nx := 1;\\n')) throw new Error('no');")
        r = run_check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_js_sample_that_throws_fails(self):
        d = Doc()
        n = d.block("js", "throw new Error('boom');")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("boom", st[2])

    def test_js_sample_runs_in_a_scratch_dir(self):
        d = Doc()
        n = d.block("js", "require('fs').writeFileSync('litter.txt', 'x');")
        r = run_check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(sorted(os.listdir(r.root)), ["docs"])

    def test_js_uses_prepends_the_setup_code(self):
        d = Doc()
        a = d.block("js", "const anvl = require('anvil.js');", "setup lib")
        b = d.block("js", "if (typeof anvl.parse !== 'function') throw new Error('x');", "uses lib")
        r = run_check(d)
        self.assertEqual(r.at(a)[0], "PASS", r.out)
        self.assertEqual(r.at(b)[0], "PASS", r.out)

    def test_js_uses_a_document_setup_gets_anvl_and_doc(self):
        d = Doc()
        a = d.block("anvl", "#!aml\nfoo := 7;", "setup one")
        b = d.block("js", "if (doc.get('foo').asInt() !== 7) throw new Error('wrong value');\nif (typeof anvl.parse !== 'function') throw new Error('no anvl');", "uses one")
        r = run_check(d)
        self.assertEqual(r.at(a)[0], "PASS", r.out)
        self.assertEqual(r.at(b)[0], "PASS", r.out + r.proc.stderr)

    def test_js_sample_that_contradicts_its_document_setup_fails(self):
        d = Doc()
        d.block("anvl", "#!aml\nfoo := 7;", "setup one")
        b = d.block("js", "if (doc.get('foo').asInt() !== 8) throw new Error('wrong value');", "uses one")
        r = run_check(d)
        st = r.at(b)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("wrong value", st[2])

    def test_alias_marker_makes_another_package_name_resolve_to_anvil_js(self):
        d = Doc()
        a = d.block("js", "const anvil = require('anvil-node');\nif (typeof anvil.parse !== 'function') throw new Error('no parse');", "alias anvil-node")
        b = d.block("js", "require('anvil-node');")
        r = run_check(d)
        self.assertEqual(r.at(a)[0], "PASS", r.out + r.proc.stderr)
        st = r.at(b)
        self.assertEqual(st[0], "FAIL", r.out)
        # the failure text is the last 300 characters of node's report, and the module name falls out of them when the scratch path is long:
        # what holds at any length is the error code of a module that cannot be resolved
        self.assertIn("MODULE_NOT_FOUND", st[2])

    def test_js_without_uses_does_not_see_earlier_samples(self):
        d = Doc()
        d.block("js", "const anvl = require('anvil.js');", "setup lib")
        b = d.block("js", "anvl.parse('x := 1;');")
        r = run_check(d)
        self.assertEqual(r.at(b)[0], "FAIL", r.out)

    def test_js_skips_without_package_and_says_why(self):
        d = Doc()
        n = d.block("js", "console.log(1);")
        r = run_check(d, js=False)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("--js", st[2])

    def test_output_marker_passes_when_stdout_matches(self):
        d = Doc()
        a = d.block("js", "console.log('a');\nconsole.log('b');")
        b = d.block("", "a\nb", "output")
        r = run_check(d)
        self.assertEqual(r.at(a)[0], "PASS", r.out)
        self.assertEqual(r.at(b)[0], "PASS", r.out)

    def test_output_marker_fails_when_stdout_differs(self):
        d = Doc()
        d.block("js", "console.log('a');")
        b = d.block("", "z", "output")
        r = run_check(d)
        st = r.at(b)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("output differs", st[2])

    def test_output_difference_names_the_first_differing_line_with_its_spaces(self):
        d = Doc()
        d.block("js", "console.log('a');\nconsole.log('    b');")
        b = d.block("", "a\n  b", "output")
        r = run_check(d)
        st = r.at(b)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("line 2", st[2])
        self.assertIn("'  b'", st[2])
        self.assertIn("'    b'", st[2])

    def test_output_marker_without_a_preceding_run_fails(self):
        d = Doc()
        b = d.block("", "a", "output")
        r = run_check(d)
        st = r.at(b)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("no preceding", st[2])


class CTests(unittest.TestCase):
    def test_c_program_compiles_links_and_runs(self):
        d = Doc()
        n = d.block("c", '#include "anvil_flat.h"\n#include <string.h>\nint main(void) {\n   const char *s = "#!aml\\nname := David;\\n";\n'
                         '   anvil_document doc = anvil_load_buffer(s, strlen(s));\n   if (!doc || anvil_has_errors(doc)) return 1;\n'
                         '   anvil_dispose(doc);\n   return 0;\n}')
        r = run_check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_c_statements_are_wrapped_in_main(self):
        d = Doc()
        n = d.block("c", 'const char *s = "#!aml\\nname := David;\\n";\nanvil_document doc = anvil_load_buffer(s, strlen(s));\n'
                         'printf("%d\\n", (int)anvil_has_errors(doc));')
        r = run_check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_c_compile_error_fails(self):
        d = Doc()
        n = d.block("c", "int x = no_such_function();")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("compile", st[2])

    def test_c_runtime_failure_fails(self):
        d = Doc()
        n = d.block("c", "int main(void) { return 3; }")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("exit", st[2])

    def test_c_function_only_sample_compiles_and_links(self):
        d = Doc()
        n = d.block("c", "void show(anvil_value v) {\n   char t[8] = {0};\n   anvil_value_get_text(v, t, sizeof(t));\n   puts(t);\n}")
        r = run_check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_c_uses_combines_setup_statements(self):
        d = Doc()
        a = d.block("c", 'const char *s = "#!aml\\nport := 8080;\\n";\nanvil_document doc = anvil_load_buffer(s, strlen(s));', "setup load")
        b = d.block("c", 'anvil_statement st = anvil_document_find_statement(doc, "port");\nif (!st) return 1;', "uses load")
        r = run_check(d)
        self.assertEqual(r.at(a)[0], "PASS", r.out)
        self.assertEqual(r.at(b)[0], "PASS", r.out)

    def test_c_output_marker_compares_stdout(self):
        d = Doc()
        d.block("c", 'printf("port = %d\\n", 8080);')
        ok = d.block("", "port = 8080", "output")
        d.block("c", 'printf("x\\n");')
        bad = d.block("", "y", "output")
        r = run_check(d)
        self.assertEqual(r.at(ok)[0], "PASS", r.out)
        self.assertEqual(r.at(bad)[0], "FAIL", r.out)

    def test_c_skips_without_core(self):
        d = Doc()
        n = d.block("c", "int x = 1;")
        r = run_check(d, core=False)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("--core", st[2])


class OtherLanguageTests(unittest.TestCase):
    def test_python_sample_passes_against_the_package(self):
        d = Doc()
        n = d.block("python", "import anvil\nassert anvil.version() == 'fake-1'")
        r = run_check(d, py=PY_DIR)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_python_sample_that_raises_fails(self):
        d = Doc()
        n = d.block("python", "import anvil\nraise RuntimeError('nope')")
        r = run_check(d, py=PY_DIR)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("nope", st[2])

    def test_python_skips_without_package_and_says_why(self):
        d = Doc()
        n = d.block("python", "import anvil")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("--py", st[2])

    def test_csharp_skips_without_package_and_says_why(self):
        d = Doc()
        n = d.block("csharp", "Console.WriteLine(1);")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("--net", st[2])

    def net_package(self, *dll_names):
        package = tempfile.mkdtemp(prefix="net-", dir=TMP)
        for name in dll_names:
            with open(os.path.join(package, name), "wb") as f:
                f.write(b"not an assembly")
        return package

    @unittest.skipUnless(shutil.which("dotnet"), "no dotnet SDK")
    def test_csharp_finds_the_renamed_assembly_Anvil_Net_Interop_dll(self):
        d = Doc()
        n = d.block("csharp", "Console.WriteLine(1);")
        r = run_check(d, net=self.net_package("Anvil.Net.Interop.dll"))
        self.assertNotIn("has no", r.at(n)[2], r.out)

    @unittest.skipUnless(shutil.which("dotnet"), "no dotnet SDK")
    def test_csharp_still_finds_the_old_assembly_Anvil_Net_dll_of_a_published_package(self):
        d = Doc()
        n = d.block("csharp", "Console.WriteLine(1);")
        r = run_check(d, net=self.net_package("Anvil.Net.dll"))
        self.assertNotIn("has no", r.at(n)[2], r.out)

    @unittest.skipUnless(shutil.which("dotnet"), "no dotnet SDK")
    def test_csharp_package_with_neither_assembly_fails_naming_both(self):
        d = Doc()
        n = d.block("csharp", "Console.WriteLine(1);")
        r = run_check(d, net=self.net_package("other.dll"))
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("Anvil.Net.Interop.dll", st[2])
        self.assertIn("Anvil.Net.dll", st[2])

    def test_shell_sample_is_skipped_as_not_executable(self):
        d = Doc()
        n = d.block("sh", "npm install ./x.tgz")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "SKIP", r.out)
        self.assertIn("not executable", st[2])


class ReviewTests(unittest.TestCase):
    """Verification findings: language labels, fragment reasons, bad error markers, HTML pages."""

    def test_python3_and_py3_labels_are_python(self):
        d = Doc()
        a = d.block("python3", "import anvil\nassert anvil.version() == 'fake-1'")
        b = d.block("py3", "import anvil\nraise RuntimeError('nope')")
        r = run_check(d, py=PY_DIR)
        self.assertEqual(r.at(a)[0], "PASS", r.out)
        self.assertEqual(r.at(b)[0], "FAIL", r.out)

    def test_unsupported_executable_language_is_a_skip_that_strict_fails(self):
        for lang in ("ts", "typescript", "cpp", "c++", "jsx", "kotlin"):
            d = Doc()
            n = d.block(lang, "let x = 1;")
            loose = run_check(d)
            strict = run_check(d, strict=True)
            self.assertEqual(loose.at(n)[0], "SKIP", lang + loose.out)
            self.assertIn("unsupported executable language", loose.at(n)[2])
            self.assertEqual(loose.exit, 0, lang)
            self.assertEqual(strict.exit, 1, lang + strict.out)

    def test_json_and_text_stay_non_executable_under_strict(self):
        d = Doc()
        a = d.block("json", "{}")
        b = d.block("text", "plain")
        r = run_check(d, strict=True)
        self.assertEqual(r.at(a)[0], "SKIP", r.out)
        self.assertIn("not executable", r.at(a)[2])
        self.assertEqual(r.at(b)[0], "SKIP", r.out)
        self.assertEqual(r.exit, 0, r.out)

    def test_fragment_without_a_reason_fails(self):
        d = Doc()
        n = d.block("anvl", "x := 1;", "fragment")
        r = run_check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("reason", st[2])

    def test_summary_prints_the_fragment_count(self):
        d = Doc()
        d.block("anvl", "x", "fragment one")
        d.block("js", "y", "fragment two")
        d.block("anvl", "#!aml\nx := 1;")
        r = run_check(d)
        self.assertIn("(2 fragments)", r.out)

    def test_list_fragments_prints_file_line_and_reason(self):
        d = Doc()
        n = d.block("js", "y", "fragment needs the caller's buffer")
        r = run_check(d, extra=["--list-fragments"])
        self.assertIn("FRAGMENT docs/t.md:%d js - needs the caller's buffer" % n, r.out)

    def test_error_marker_on_a_non_document_fails(self):
        d = Doc()
        a = d.block("js", "throw new Error('x');", "error 4052")
        b = d.block("c", "int x = 1;", "error 4052")
        c = d.block("python", "raise RuntimeError('x')", "error 4052")
        r = run_check(d, py=PY_DIR)
        for n in (a, b, c):
            st = r.at(n)
            self.assertEqual(st[0], "FAIL", r.out)
            self.assertIn("documents", st[2])

    def test_html_pre_code_blocks_are_scanned_with_markers_and_entities(self):
        html = ("<html><body>\n"
                "<pre><code>#!aml\nx := 5.;</code></pre>\n"
                "<!-- example: error 5009 -->\n"
                "<pre><code>#!aml\nx := 5.;</code></pre>\n"
                "<pre><code class=\"language-js\">const a = 1 &lt; 2;\nif (!a) throw new Error('lt');</code></pre>\n"
                "<!-- example: lang sh -->\n"
                "<pre><code>npm install x &amp;&amp; echo ok</code></pre>\n"
                "<!-- example: fragment shown only -->\n"
                "<pre><code>&lt;script src=\"x.js\"&gt;&lt;/script&gt;</code></pre>\n"
                "</body></html>\n")
        r = run_check(None, files={"site/page.html": html})
        self.assertEqual(r.at(2, "site/page.html")[0], "FAIL", r.out)
        self.assertEqual(r.at(5, "site/page.html")[0], "PASS", r.out)
        self.assertEqual(r.at(7, "site/page.html")[0], "PASS", r.out)
        self.assertEqual(r.at(10, "site/page.html")[0], "SKIP", r.out)
        self.assertEqual(r.at(12, "site/page.html")[0], "SKIP", r.out)

    def test_default_scan_covers_html_pages_in_site_only(self):
        html = "<pre><code>#!aml\nx := 5.;</code></pre>\n"
        r = run_check(None, files={"site/a.html": html, "site/sub/b.html": html, "other/c.html": html})
        self.assertIn(("site/a.html", 1), r.results)
        self.assertNotIn(("site/sub/b.html", 1), r.results)
        self.assertNotIn(("other/c.html", 1), r.results)


class CommandLineTests(unittest.TestCase):
    def test_exit_is_nonzero_on_a_fail(self):
        d = Doc()
        d.block("js", "throw new Error('x');")
        r = run_check(d)
        self.assertEqual(r.exit, 1, r.out)

    def test_exit_is_zero_with_only_pass_and_skip(self):
        d = Doc()
        d.block("js", "console.log(1);")
        d.block("sh", "ls")
        r = run_check(d)
        self.assertEqual(r.exit, 0, r.out + r.proc.stderr)

    def test_strict_makes_a_missing_toolchain_skip_fail_the_run(self):
        d = Doc()
        d.block("python", "import anvil")
        loose = run_check(d)
        strict = run_check(d, strict=True)
        self.assertEqual(loose.exit, 0, loose.out)
        self.assertEqual(strict.exit, 1, strict.out)

    def test_strict_does_not_fail_on_marked_fragments_or_shell(self):
        d = Doc()
        d.block("anvl", "nothing", "fragment illustration only")
        d.block("sh", "ls")
        r = run_check(d, strict=True)
        self.assertEqual(r.exit, 0, r.out)

    def test_default_scan_covers_docs_and_site_docs(self):
        d = Doc()
        n = d.block("js", "console.log(1);")
        files = {"docs/a.md": d.text(), "docs/sub/b.md": d.text(), "site/assets/docs/a.md": d.text(), "other/c.md": d.text()}
        r = run_check(None, files=files)
        self.assertIn(("docs/a.md", n), r.results)
        self.assertIn(("docs/sub/b.md", n), r.results)
        self.assertIn(("site/assets/docs/a.md", n), r.results)
        self.assertNotIn(("other/c.md", n), r.results)

    def test_package_given_as_a_tarball_and_as_a_file_url(self):
        d = Doc()
        n = d.block("js", "require('anvil.js');")
        c = d.block("c", "int x = 1;")
        r = run_check(d, js=False, core=False, extra=["--js", JS_TGZ, "--core", "file://" + CORE_TGZ])
        self.assertEqual(r.at(n)[0], "PASS", r.out + r.proc.stderr)
        self.assertEqual(r.at(c)[0], "PASS", r.out + r.proc.stderr)

    def test_http_download_names_itself_because_the_site_refuses_python_urllib(self):
        import http.server
        import threading

        class H(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                if "urllib" in (self.headers.get("User-Agent") or ""):
                    self.send_response(403)
                    self.end_headers()
                    return
                with open(JS_TGZ, "rb") as f:
                    data = f.read()
                self.send_response(200)
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)

            def log_message(self, *a):
                pass

        srv = http.server.HTTPServer(("127.0.0.1", 0), H)
        t = threading.Thread(target=srv.serve_forever, daemon=True)
        t.start()
        try:
            d = Doc()
            n = d.block("js", "require('anvil.js');")
            r = run_check(d, js=False, extra=["--js", "http://127.0.0.1:%d/anvil.js-v0.13.1-rc.tar.gz" % srv.server_address[1]])
        finally:
            srv.shutdown()
        self.assertEqual(r.at(n)[0], "PASS", r.out + r.proc.stderr)

    def test_summary_line_counts_each_status(self):
        d = Doc()
        d.block("js", "console.log(1);")
        d.block("js", "throw new Error('x');")
        d.block("sh", "ls")
        r = run_check(d)
        self.assertIn("1 passed, 1 failed, 1 skipped", r.out)

    def test_scratch_is_removed_on_exit(self):
        d = Doc()
        d.block("js", "console.log(1);")
        tmp = tempfile.mkdtemp(prefix="tmpdir-", dir=TMP)
        r = run_check(d, env={"TMPDIR": tmp})
        self.assertEqual(r.exit, 0, r.out)
        self.assertEqual(os.listdir(tmp), [])


def jdk_home():
    """The JDK the tests use: JAVA_HOME if it has a javac, else the one on PATH; None when there is none."""
    home = os.environ.get("JAVA_HOME")
    if home and os.path.exists(os.path.join(home, "bin", "javac")):
        return home
    javac = shutil.which("javac")
    return os.path.dirname(os.path.dirname(os.path.realpath(javac))) if javac else None


FAKE_JAVA_SRC = """package dev.badkraft.anvil;
public final class Fake { public static String version() { return "fake-java-1"; } }
"""
REAL_JAR = os.environ.get("ANVL_JAVA_JAR")  # the anvl-java-binding jar: the tests that need the real library run when it is set


class JavaTests(unittest.TestCase):
    """Java samples (FR-2611-anvl-java-008): compiled with javac and run with java against the jar under --java."""

    @classmethod
    def setUpClass(cls):
        home = jdk_home()
        if home is None:
            raise unittest.SkipTest("no JDK (javac) on this machine")
        cls.home = home
        cls.dir = tempfile.mkdtemp(prefix="java-fixture-", dir=TMP)
        src = os.path.join(cls.dir, "src", "dev", "badkraft", "anvil")
        os.makedirs(src)
        with open(os.path.join(src, "Fake.java"), "w") as f:
            f.write(FAKE_JAVA_SRC)
        classes = os.path.join(cls.dir, "classes")
        os.makedirs(classes)
        subprocess.run([os.path.join(home, "bin", "javac"), "-d", classes, os.path.join(src, "Fake.java")], check=True)
        cls.jar = os.path.join(cls.dir, "jars", "fake.jar")
        os.makedirs(os.path.dirname(cls.jar))
        with zipfile.ZipFile(cls.jar, "w") as z:
            z.write(os.path.join(classes, "dev", "badkraft", "anvil", "Fake.class"), "dev/badkraft/anvil/Fake.class")

    def check(self, d, **kw):
        kw.setdefault("java", self.jar)
        env = dict(kw.pop("env", {}))
        env.setdefault("JAVA_HOME", self.home)
        return run_check(d, env=env, **kw)

    def test_a_full_program_compiles_and_runs_against_the_jar(self):
        d = Doc()
        n = d.block("java", "import dev.badkraft.anvil.Fake;\npublic class Hello {\n    public static void main(String[] args) {\n        System.out.println(Fake.version());\n    }\n}")
        o = d.block("text", "fake-java-1", "output")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_a_fragment_of_statements_is_wrapped_in_a_main_and_runs(self):
        d = Doc()
        n = d.block("java", "import java.util.List;\nList<String> xs = List.of(\"a\", \"b\");\nSystem.out.println(xs.size() + dev.badkraft.anvil.Fake.version());")
        o = d.block("text", "2fake-java-1", "output")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_a_sample_that_does_not_compile_fails_with_javac_s_message(self):
        d = Doc()
        n = d.block("java", "int x = \"not an int\";")
        r = self.check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("compile", st[2])
        self.assertIn("incompatible types", st[2])
        self.assertEqual(r.exit, 1)

    def test_a_sample_that_throws_fails_with_the_exception(self):
        d = Doc()
        n = d.block("java", "throw new IllegalStateException(\"boom here\");")
        r = self.check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("boom here", st[2])

    def test_without_java_the_sample_is_skipped_naming_the_flag_and_strict_fails(self):
        d = Doc()
        n = d.block("java", "System.out.println(1);")
        loose = self.check(d, java="")
        strict = self.check(d, java="", strict=True)
        self.assertEqual(loose.at(n)[0], "SKIP", loose.out)
        self.assertIn("--java", loose.at(n)[2])
        self.assertEqual(loose.exit, 0)
        self.assertEqual(strict.exit, 1, strict.out)

    def test_without_a_javac_the_sample_is_skipped_naming_the_jdk(self):
        d = Doc()
        n = d.block("java", "System.out.println(1);")
        nowhere = os.path.join(self.dir, "no-such-jdk")
        loose = self.check(d, extra=["--jdk", nowhere], env={"PATH": "/nonexistent"})
        strict = self.check(d, extra=["--jdk", nowhere], env={"PATH": "/nonexistent"}, strict=True)
        self.assertEqual(loose.at(n)[0], "SKIP", loose.out)
        self.assertIn("javac", loose.at(n)[2])
        self.assertEqual(strict.exit, 1, strict.out)

    def test_type_declarations_in_a_fragment_become_members_so_modifiers_are_legal(self):
        d = Doc()
        n = d.block("java", "public record Point(int x, int y) {}\n\nstatic interface Shape { int area(); }\n\nPoint p = new Point(2, 3);\nShape s = () -> p.x() * p.y();\nSystem.out.println(s.area());")
        o = d.block("text", "6", "output")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_method_declarations_in_a_fragment_become_static_methods_and_blocks_stay_statements(self):
        d = Doc()
        n = d.block("java", "static int twice(int x) {\n    return x * 2;\n}\n\nRunnable r = () -> {\n    System.out.println(twice(4));\n};\nr.run();\nfor (int i = 0; i < 2; i++) {\n    System.out.println(i);\n}\ntry (java.io.StringReader in = new java.io.StringReader(\"x\")) {\n    System.out.println((char) in.read());\n}")
        o = d.block("text", "8\n0\n1\nx", "output")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_a_setup_sample_is_prepended_to_the_samples_that_use_it(self):
        d = Doc()
        a = d.block("java", "import java.util.Locale;\nstatic String shout(String s) {\n    return s.toUpperCase(Locale.ROOT) + \"!\";\n}", "setup shout")
        b = d.block("java", "System.out.println(shout(\"hi\"));", "uses shout")
        o = d.block("text", "HI!", "output")
        r = self.check(d)
        self.assertEqual(r.at(a)[0], "PASS", r.out)
        self.assertEqual(r.at(b)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_a_brace_in_a_string_or_comment_does_not_end_a_declaration(self):
        d = Doc()
        n = d.block("java", "static String open() {\n    // a { in a comment\n    return \"{\";\n}\n\nSystem.out.println(open());")
        o = d.block("text", "{", "output")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def hello(self, d):
        return d.block("java", "System.out.println(dev.badkraft.anvil.Fake.version());")

    def test_java_may_be_a_directory_holding_the_jar(self):
        d = Doc()
        n = self.hello(d)
        r = self.check(d, java=os.path.dirname(self.jar))
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_java_may_be_a_tarball_holding_the_jar(self):
        tgz = os.path.join(self.dir, "pkg.tar.gz")
        with tarfile.open(tgz, "w:gz") as t:
            t.add(self.jar, "pkg/lib/fake.jar")
        d = Doc()
        n = self.hello(d)
        r = self.check(d, java=tgz)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_a_directory_without_a_jar_fails_each_sample_naming_the_flag(self):
        empty = os.path.join(self.dir, "empty")
        os.makedirs(empty, exist_ok=True)
        d = Doc()
        n = self.hello(d)
        r = self.check(d, java=empty)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("--java", st[2])
        self.assertIn("no jar", st[2])

    def test_a_directory_with_a_sources_jar_beside_the_jar_uses_the_jar(self):
        both = os.path.join(self.dir, "both")
        os.makedirs(both, exist_ok=True)
        shutil.copy(self.jar, os.path.join(both, "lib-1.0.jar"))
        shutil.copy(self.jar, os.path.join(both, "lib-1.0-sources.jar"))
        d = Doc()
        n = self.hello(d)
        r = self.check(d, java=both)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_a_directory_with_two_jars_is_ambiguous_and_fails(self):
        two = os.path.join(self.dir, "two")
        os.makedirs(two, exist_ok=True)
        shutil.copy(self.jar, os.path.join(two, "a.jar"))
        shutil.copy(self.jar, os.path.join(two, "b.jar"))
        d = Doc()
        n = self.hello(d)
        r = self.check(d, java=two)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("more than one jar", st[2])

    def test_jdk_names_the_toolchain_without_java_home_or_path(self):
        d = Doc()
        n = self.hello(d)
        r = run_check(d, java=self.jar, extra=["--jdk", self.home], env={"JAVA_HOME": "", "PATH": "/nonexistent"})
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_a_file_the_jvm_writes_to_its_temp_directory_goes_with_the_scratch_dir(self):
        tmp = tempfile.mkdtemp(prefix="tmpdir-", dir=TMP)
        d = Doc()
        n = d.block("java", "Files.createTempFile(\"probe\", \".x\");")
        r = self.check(d, env={"TMPDIR": tmp})
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(os.listdir(tmp), [])

    @unittest.skipUnless(REAL_JAR, "set ANVL_JAVA_JAR to the anvl-java-binding jar")
    def test_the_real_binding_reads_a_document_a_setup_sample_wrote(self):
        d = Doc()
        d.block("anvl", "port := 8080;\nname := \"demo\";", "setup config.anvl")
        n = d.block("java", "try (AnvilDocument doc = AnvilDocument.load(\"config.anvl\")) {\n    System.out.println(doc.findValue(\"port\").asInt() + \" \" + doc.findValue(\"name\").asString());\n}", "uses config.anvl")
        o = d.block("text", "8080 demo", "output")
        r = self.check(d, java=REAL_JAR)
        self.assertEqual(r.at(n)[0], "PASS", r.out + r.proc.stderr)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    @unittest.skipUnless(REAL_JAR, "set ANVL_JAVA_JAR to the anvl-java-binding jar")
    def test_the_real_binding_writes_a_document_and_the_output_block_compares_it(self):
        d = Doc()
        n = d.block("java", "try (AnvilWriter w = AnvilWriter.create(AnvilDialect.AML)) {\n    System.out.println(w.statement(\"n\").value(7L).finish());\n}")
        o = d.block("text", "#!aml\n\nn := 7;", "output")
        r = self.check(d, java=REAL_JAR)
        self.assertEqual(r.at(n)[0], "PASS", r.out + r.proc.stderr)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_user_home_is_a_directory_of_the_sample_not_the_real_home(self):
        d = Doc()
        n = d.block("java", "String home = System.getProperty(\"user.home\");\nif (!home.startsWith(System.getProperty(\"user.dir\"))) throw new IllegalStateException(\"user.home is \" + home);")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)

    def test_each_sample_has_its_own_temp_directory(self):
        d = Doc()
        a = d.block("java", "Files.writeString(Path.of(System.getProperty(\"java.io.tmpdir\"), \"leftover.txt\"), \"x\");")
        b = d.block("java", "if (Files.exists(Path.of(System.getProperty(\"java.io.tmpdir\"), \"leftover.txt\"))) throw new IllegalStateException(\"shared tmpdir\");")
        r = self.check(d)
        self.assertEqual(r.at(a)[0], "PASS", r.out)
        self.assertEqual(r.at(b)[0], "PASS", r.out)

    def test_a_compile_failure_shows_the_first_error_in_full_even_with_many(self):
        d = Doc()
        n = d.block("java", "\n".join("int bad%s = \"text number %s\";" % (w, w) for w in ("first", "second", "third", "fourth", "fifth")))
        r = self.check(d)
        st = r.at(n)
        self.assertEqual(st[0], "FAIL", r.out)
        self.assertIn("badfirst", st[2])
        self.assertIn("incompatible types", st[2])

    def test_a_compile_error_in_a_fragment_is_reported_at_its_line_in_the_doc(self):
        d = Doc()
        n = d.block("java", "import java.util.List;\nint ok = 1;\nSystem.out.println(ok);\nint bad = \"x\";")
        st = self.check(d).at(n)
        self.assertEqual(st[0], "FAIL")
        self.assertIn("first error at docs/t.md:%d" % (n + 4), st[2])

    def test_a_compile_error_in_a_full_program_is_reported_at_its_line_in_the_doc(self):
        d = Doc()
        n = d.block("java", "public class Hello {\n    public static void main(String[] args) {\n        int bad = \"x\";\n    }\n}")
        st = self.check(d).at(n)
        self.assertEqual(st[0], "FAIL")
        self.assertIn("first error at docs/t.md:%d" % (n + 3), st[2])

    def test_a_compile_error_after_a_setup_sample_is_reported_in_the_sample_not_the_setup(self):
        d = Doc()
        d.block("java", "int base = 1;\nint more = 2;", "setup two")
        n = d.block("java", "int bad = \"x\";", "uses two")
        st = self.check(d).at(n)
        self.assertEqual(st[0], "FAIL")
        self.assertIn("first error at docs/t.md:%d" % (n + 1), st[2])

    def test_an_annotation_line_before_a_declaration_stays_with_it(self):
        d = Doc()
        n = d.block("java", "@FunctionalInterface\ninterface Op { int apply(int x); }\n\n@SuppressWarnings(\"unused\")\nint twice(int x) { return x * 2; }\n\nOp o = x -> twice(x);\nSystem.out.println(o.apply(4));")
        o = d.block("text", "8", "output")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_text_blocks_are_skipped_by_the_declaration_and_brace_scanner(self):
        d = Doc()
        n = d.block("java", "String t = \"\"\"\nclass Fake {\nstatic int broken() {\n\"\"\";\nSystem.out.println(t.length() > 0);\n\nstatic String brace() {\n    return \"\"\"\n    }\n    \"\"\";\n}\nSystem.out.println(brace().length());")
        o = d.block("text", "true\n2", "output")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_main_in_a_comment_or_a_string_does_not_make_a_full_program(self):
        d = Doc()
        n = d.block("java", "// public static void main(String[] a) is not needed here\nString s = \"void main(\";\nSystem.out.println(s.length());")
        o = d.block("text", "10", "output")
        r = self.check(d)
        self.assertEqual(r.at(n)[0], "PASS", r.out)
        self.assertEqual(r.at(o)[0], "PASS", r.out)

    def test_a_fragment_that_declares_class_sample_is_rejected_with_a_clear_message(self):
        d = Doc()
        n = d.block("java", "class Sample {}\nSystem.out.println(1);")
        st = self.check(d).at(n)
        self.assertEqual(st[0], "FAIL")
        self.assertIn("generated class Sample", st[2])


if __name__ == "__main__":
    unittest.main()
