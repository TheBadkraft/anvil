#!/usr/bin/env python3
"""Tests for check-tdd. Fixture repos are tiny git repos with scripted commits, built in a temp dir.

Run (under the cap, STANDARDS section 8):
  systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 -p RuntimeMaxSec=600 -- \
      taskset -c 6-7 python3 scripts/tdd/test_check_tdd.py
"""
import contextlib
import importlib.util
import io
import itertools
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("check_tdd", os.path.join(HERE, "check-tdd.py"))
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)

TESTJS = "const test = require('node:test');\nconst assert = require('assert');\nconst lib = require('../src/lib.js');\n"


def case(name, body):
    return "test(%r, () => { %s });\n" % (name, body)


class Fixture:
    """A scratch git repo with a node:test project; commit() scripts history."""

    def __init__(self):
        self.dir = tempfile.mkdtemp(prefix="ctdd-fx-")
        self.run("init", "-q", "-b", "main")
        self.run("config", "user.email", "t@example.org")
        self.run("config", "user.name", "t")
        self.run("config", "commit.gpgsign", "false")
        self.n = 0

    def run(self, *a):
        return subprocess.run(["git", "-C", self.dir, *a], check=True, capture_output=True, text=True).stdout

    def commit(self, subject, files, body=""):
        for path, content in files.items():
            full = os.path.join(self.dir, path)
            if content is None:
                os.remove(full)
                continue
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, "wb" if isinstance(content, bytes) else "w") as f:
                f.write(content)
        self.run("add", "-A")
        self.run("commit", "-q", "--allow-empty", "-m", subject + ("\n\n" + body if body else ""))
        return self.run("rev-parse", "HEAD").strip()

    def base(self):
        return self.commit("init", {
            "package.json": json.dumps({"name": "fx", "scripts": {"test": "node --test test/*.test.js"}}),
            "src/lib.js": "exports.add = (a, b) => a + b;\n",
            "test/lib.test.js": TESTJS + case("add", "assert.strictEqual(lib.add(1, 2), 3);"),
        })

    def cleanup(self):
        shutil.rmtree(self.dir, ignore_errors=True)


class Base(unittest.TestCase):
    def setUp(self):
        self.fx = Fixture()
        self.cache = tempfile.mkdtemp(prefix="ctdd-cache-")
        self.addCleanup(self.fx.cleanup)
        self.addCleanup(shutil.rmtree, self.cache, True)

    def check(self, base, *extra):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = ct.main([self.fx.dir, base + "..HEAD", "--json", "--cache", self.cache, *extra])
        data = json.loads(out.getvalue()) if out.getvalue().strip() else {"commits": [], "summary": {}}
        return rc, data["commits"], data["summary"]

    def last(self, base, *extra):
        rc, commits, summary = self.check(base, *extra)
        self.assertTrue(commits, "no commits reported (rc=%s)" % rc)
        return rc, commits[-1]

    def assertFails(self, base, text, *extra):
        rc, rec = self.last(base, *extra)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertEqual(rc, 1)
        self.assertIn(text, " | ".join(rec["reasons"]))
        return rec

    def assertPasses(self, base, *extra):
        rc, rec = self.last(base, *extra)
        self.assertEqual(rec["status"], "PASS", rec)
        self.assertEqual(rc, 0)
        return rec


MUL = TESTJS + case("add", "assert.strictEqual(lib.add(1, 2), 3);")


class RedRules(Base):
    def test_red_on_assertion_passes(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. mul", {
            "src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = () => 0;\n",
            "test/mul.test.js": TESTJS + case("mul", "assert.strictEqual(lib.mul(2, 3), 6);")})
        self.assertPasses(b)

    def test_red_with_type_error_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. mul", {"test/mul.test.js": TESTJS + case("mul", "assert.strictEqual(lib.mul(2, 3), 6);")})
        self.assertFails(b, "do not fail on an assertion")

    def test_red_with_missing_module_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. mul", {"test/mul.test.js": "require('../src/nothere.js');\n"})
        self.assertFails(b, "do not fail on an assertion")

    def test_red_with_thrown_error_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. x", {"test/x.test.js": TESTJS + case("x", "throw new Error('boom');")})
        self.assertFails(b, "do not fail on an assertion")

    def test_red_where_nothing_fails_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. x", {"test/x.test.js": TESTJS + case("x", "assert.ok(true);")})
        self.assertFails(b, "no test newly fails")

    def test_red_that_breaks_a_passing_test_on_assertion_passes(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. add changes", {"test/lib.test.js": TESTJS + case("add", "assert.strictEqual(lib.add(1, 2), 4);")})
        self.assertPasses(b)

    def test_red_without_test_change_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. x", {"src/lib.js": "exports.add = () => 0;\n"})
        self.assertFails(b, "changes no test file")


def red_then(fx, extra_tests=None):
    """base + a RED that adds mul/sub tests failing on assertions, with stubs."""
    b = fx.base()
    fx.commit("T-1: RED. mul and sub", {
        "src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = () => 0;\nexports.sub = () => 0;\n",
        "test/ops.test.js": TESTJS + case("mul", "assert.strictEqual(lib.mul(2, 3), 6);") + case("sub", "assert.strictEqual(lib.sub(5, 3), 2);")})
    return b


FULL = "exports.add = (a, b) => a + b;\nexports.mul = (a, b) => a * b;\nexports.sub = (a, b) => a - b;\n"
MUL_ONLY = "exports.add = (a, b) => a + b;\nexports.mul = (a, b) => a * b;\nexports.sub = () => 0;\n"


class GreenRules(Base):
    def test_green_flipping_the_named_test_passes(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": MUL_ONLY})
        rec = self.assertPasses(b)
        self.assertEqual(rec["data"]["flipped"], 1)

    def test_green_flipping_more_than_named_is_a_batch(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": FULL})
        rec = self.assertFails(b, "batch: 1 test(s) flipped beyond the named")
        self.assertEqual(rec["data"]["flipped_beyond_named"], 1)

    def test_green_naming_a_file_covers_its_tests(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. ops [tests: test/ops.test.js]", {"src/lib.js": FULL})
        self.assertPasses(b)

    def test_green_naming_a_test_that_did_not_flip_fails(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul, sub]", {"src/lib.js": MUL_ONLY})
        self.assertFails(b, "named test(s) did not flip: sub")

    def test_green_without_tests_named_fails(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul", {"src/lib.js": MUL_ONLY})
        self.assertFails(b, "no [tests: ...] named")

    def test_green_without_tests_named_is_a_note_when_lenient(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul", {"src/lib.js": MUL_ONLY})
        rec = self.assertPasses(b, "--lenient-tests")
        self.assertIn("no [tests: ...] named", " ".join(rec["notes"]))

    def test_lenient_green_still_fails_over_the_batch_limit(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. all", {"src/lib.js": FULL})
        self.assertFails(b, "batch: 2 tests flipped at once", "--lenient-tests", "--batch-limit", "1")

    def test_green_that_breaks_a_passing_test_fails(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": "exports.add = () => 0;\nexports.mul = (a, b) => a * b;\nexports.sub = () => 0;\n"})
        self.assertFails(b, "passed at the parent fail")

    def test_green_that_flips_nothing_fails(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. nothing [tests: mul]", {"src/other.js": "module.exports = 1;\n"})
        self.assertFails(b, "no test that failed at the parent passes")

    def test_green_that_edits_an_open_reds_test_file_fails(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {
            "src/lib.js": MUL_ONLY,
            "test/ops.test.js": TESTJS + case("mul", "assert.strictEqual(lib.mul(2, 3), 6);") + case("sub", "assert.ok(true);")})
        self.assertFails(b, "test file(s) of an open RED changed: test/ops.test.js")

    def test_red_closes_once_its_tests_pass(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. all [tests: test/ops.test.js]", {"src/lib.js": FULL})
        self.fx.commit("T-1: GREEN. add a case [tests: test/lib.test.js > add]", {
            "test/ops.test.js": TESTJS + case("mul", "assert.strictEqual(lib.mul(2, 3), 6);") + case("sub", "assert.strictEqual(lib.sub(5, 3), 2);") + case("extra", "assert.ok(true);"),
            "test/lib.test.js": TESTJS + case("add", "assert.strictEqual(lib.add(1, 2), 4);")})
        rc, commits, _ = self.check(b)
        self.assertEqual(len(commits), 3)
        # the last commit flips nothing, but it must not be blamed for the closed RED's file
        self.assertEqual([c for c in commits[-1]["reasons"] if "open RED" in c], [])
        self.assertEqual(commits[-1]["kind"], "GREEN")


class SizeAndInputs(Base):
    def test_green_with_a_large_product_diff_is_a_batch(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": MUL_ONLY + "".join("// pad %d\n" % i for i in range(40))})
        self.assertFails(b, "product diff of", "--max-green-lines", "30")

    def test_green_within_the_size_limit_passes(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": MUL_ONLY + "".join("// pad %d\n" % i for i in range(40))})
        self.assertPasses(b, "--max-green-lines", "400")

    def test_red_that_only_moves_a_vendored_pin_counts_as_changing_the_tests(self):
        b = self.fx.commit("init", {
            "package.json": json.dumps({"name": "fx", "scripts": {"test": "node --test test/*.test.js"}}),
            "src/lib.js": "exports.add = (a, b) => a + b;\n",
            "vendor/anvil/corpus.txt": "a\n",
            "test/lib.test.js": TESTJS + case("corpus", "assert.strictEqual(require('fs').readFileSync(require('path').join(__dirname, '../vendor/anvil/corpus.txt'), 'utf8'), 'a\\n');")})
        self.fx.commit("T-1: RED. the corpus moves", {"vendor/anvil/corpus.txt": "b\n"})
        rec = self.assertPasses(b)
        self.assertIn("vendored", " ".join(rec["notes"]))


class CompatSuite(Base):
    def compat_repo(self):
        compat = ("const { spawnSync } = require('node:child_process');\n"
                  "const r = spawnSync(process.execPath, ['--test', '--test-reporter=tap', 'test/compat/x.test.js'], { encoding: 'utf8' });\n"
                  "process.exit(r.status === 0 ? 0 : 1);\n")
        return self.fx.commit("init", {
            "package.json": json.dumps({"name": "fx", "scripts": {"test": "node --test test/*.test.js", "compat": "node scripts/compat.js"}}),
            "scripts/compat.js": compat,
            "src/lib.js": "exports.add = (a, b) => a + b;\n",
            "test/compat/x.test.js": "const test = require('node:test'); test('x', () => {});\n",
            "test/lib.test.js": TESTJS + case("add", "assert.strictEqual(lib.add(1, 2), 3);")})

    def test_a_red_in_the_compat_suite_is_seen(self):
        b = self.compat_repo()
        self.fx.commit("T-1: RED. x", {"test/compat/x.test.js": "const test = require('node:test'); test('x', () => { require('../src/lib.js').nope(); });\n"})
        self.assertFails(b, "do not fail on an assertion")

    def test_a_compat_assertion_failure_is_a_genuine_red(self):
        b = self.compat_repo()
        self.fx.commit("T-1: RED. x", {"test/compat/x.test.js": "const test = require('node:test'); test('x', () => { require('assert').strictEqual(1, 2); });\n"})
        self.assertPasses(b)

    def test_no_compat_is_refused_when_the_repo_has_a_compat_script(self):
        b = self.compat_repo()
        self.fx.commit("T-1: RED. x", {"test/compat/x.test.js": "const test = require('node:test'); test('x', () => { require('assert').strictEqual(1, 2); });\n"})
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check(b, "--no-compat")
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("--no-compat", err.getvalue())

    def test_a_compat_run_with_no_events_is_a_setup_error(self):
        b = self.fx.commit("init", {
            "package.json": json.dumps({"name": "fx", "scripts": {"test": "node --test test/*.test.js", "compat": "node scripts/compat.js"}}),
            "scripts/compat.js": "process.exit(0);\n", "src/lib.js": "exports.add = (a, b) => a + b;\n",
            "test/lib.test.js": TESTJS + case("add", "assert.strictEqual(lib.add(1, 2), 3);")})
        self.fx.commit("T-1: REFACTOR. x", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check(b)
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("compat", err.getvalue())


class PerfRules(Base):
    def gate(self, text):
        return {"bench/gate.json": text}

    def test_perf_with_a_fail_to_pass_gate_passes(self):
        b = self.fx.base()
        files = {"src/lib.js": "exports.add = (a, b) => (a + b);\n"}
        files.update(self.gate('{"before": "fail", "after": "pass"}'))
        self.fx.commit("T-1: PERF. add [gate: bench/gate.json]", files)
        self.assertPasses(b)

    def test_perf_gate_text_form_passes(self):
        b = self.fx.base()
        files = {"src/lib.js": "exports.add = (a, b) => (a + b);\n"}
        files.update(self.gate("add warm: fail -> pass (1.04x -> 0.98x)\n"))
        self.fx.commit("T-1: PERF. add [gate: bench/gate.json]", files)
        self.assertPasses(b)

    def test_perf_without_a_gate_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: PERF. add", {"src/lib.js": "exports.add = (a, b) => (a + b);\n"})
        self.assertFails(b, "no [gate: path] named")

    def test_perf_with_a_missing_gate_file_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: PERF. add [gate: bench/nope.json]", {"src/lib.js": "exports.add = (a, b) => (a + b);\n"})
        self.assertFails(b, "bench/nope.json not found")

    def test_perf_with_a_pass_to_pass_gate_fails(self):
        b = self.fx.base()
        files = {"src/lib.js": "exports.add = (a, b) => (a + b);\n"}
        files.update(self.gate('{"before": "pass", "after": "pass"}'))
        self.fx.commit("T-1: PERF. add [gate: bench/gate.json]", files)
        self.assertFails(b, "does not say fail -> pass")

    def test_perf_that_changes_a_test_fails(self):
        b = self.fx.base()
        files = {"test/lib.test.js": TESTJS + case("add", "assert.strictEqual(lib.add(1, 2), 3);") + case("n", "assert.ok(1);")}
        files.update(self.gate('{"before": "fail", "after": "pass"}'))
        self.fx.commit("T-1: PERF. add [gate: bench/gate.json]", files)
        self.assertFails(b, "test file(s) changed")

    def test_perf_that_breaks_the_suite_fails(self):
        b = self.fx.base()
        files = {"src/lib.js": "exports.add = () => 0;\n"}
        files.update(self.gate('{"before": "fail", "after": "pass"}'))
        self.fx.commit("T-1: PERF. add [gate: bench/gate.json]", files)
        self.assertFails(b, "suite not green at the commit")


class RefactorRules(Base):
    def test_refactor_keeping_the_suite_green_passes(self):
        b = self.fx.base()
        self.fx.commit("T-1: REFACTOR. add", {"src/lib.js": "const add = (a, b) => a + b;\nexports.add = add;\n"})
        self.assertPasses(b)

    def test_refactor_changing_a_test_file_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: REFACTOR. add", {"test/lib.test.js": TESTJS + case("add", "assert.strictEqual(lib.add(1, 2), 3);") + "\n"})
        self.assertFails(b, "test file(s) changed")

    def test_refactor_breaking_a_test_fails(self):
        b = self.fx.base()
        self.fx.commit("T-1: REFACTOR. add", {"src/lib.js": "exports.add = () => 0;\n"})
        self.assertFails(b, "suite not green")


class UntaggedAndMisc(Base):
    def test_untagged_commit_touching_product_code_fails(self):
        b = self.fx.base()
        self.fx.commit("speed up add", {"src/lib.js": "exports.add = (a, b) => a + b + 0;\n"})
        self.assertFails(b, "touches product code without a RED/GREEN/PERF/REFACTOR tag")

    def test_untagged_commit_touching_only_docs_passes(self):
        b = self.fx.base()
        self.fx.commit("notes", {"README.md": "hi\n", "scripts/x.js": "1;\n"})
        self.assertPasses(b)

    def test_merge_commits_are_skipped_in_the_branch_walk(self):
        b = self.fx.base()
        self.fx.run("checkout", "-q", "-b", "feat")
        self.fx.commit("T-1: RED. mul", {
            "src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = () => 0;\n",
            "test/mul.test.js": TESTJS + case("mul", "assert.strictEqual(lib.mul(2, 3), 6);")})
        self.fx.run("checkout", "-q", "main")
        self.fx.run("merge", "-q", "--no-ff", "-m", "Merge feat", "feat")
        rc, commits, _ = self.check(b)
        self.assertEqual([c["kind"] for c in commits], ["RED"])
        self.assertEqual(rc, 0)
        rc, commits, _ = self.check(b, "--first-parent")
        self.assertEqual([c["kind"] for c in commits], ["MERGE"])

    def test_exit_code_is_nonzero_on_any_fail_and_results_are_cached(self):
        b = self.fx.base()
        counter = os.path.join(self.cache, "count")
        self.fx.commit("T-1: RED. x", {"test/x.test.js": "require('fs').appendFileSync(%r, 'x');\n" % counter + TESTJS + case("x", "assert.ok(true);")})
        def runs():
            return open(counter).read().count("x") if os.path.exists(counter) else 0
        rc1, _, s1 = self.check(b)
        runs1 = runs()
        rc2, _, s2 = self.check(b)
        runs2 = runs()
        self.assertEqual(rc1, 1)
        self.assertEqual(rc2, 1)
        self.assertEqual(runs1, 1)  # the test file only exists at the head commit: one run
        self.assertEqual(runs2, 1)  # the second check came from the cache
        self.assertEqual(s2.get("suite_runs"), 0)

    def test_budget_stops_with_exit_3_and_resumes(self):
        b = self.fx.base()
        self.fx.commit("T-1: REFACTOR. a", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})
        rc, commits, s = self.check(b, "--budget", "-1")
        self.assertEqual(rc, 3)
        self.assertTrue(s["incomplete"])
        rc, commits, s = self.check(b)
        self.assertEqual(rc, 0)

    def test_bad_range_is_a_usage_error(self):
        self.fx.base()
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(ct.main([self.fx.dir, "nope"]), 2)
            self.assertEqual(ct.main([self.fx.dir, "nope..HEAD"]), 2)


def brief(tests):
    """{id: pass|skip|<failure kind>}"""
    return {t: (r.get("k") if r["s"] == "fail" else r["s"]) for t, r in tests.items()}


class NodeParser(unittest.TestCase):
    def ev(self, r, name, nesting, file="/w/test/a.test.js", **kw):
        d = {"r": r, "name": name, "nesting": nesting, "file": file}
        d.update(kw)
        return json.dumps(d)

    def test_children_come_before_their_suite_and_get_a_path(self):
        lines = [self.ev("pass", "one", 1), self.ev("fail", "two", 1, failureType="testCodeFailure", code="ERR_ASSERTION", errName="AssertionError", message="m"),
                 self.ev("fail", "suite", 0, failureType="subtestsFailed", message="1 subtests failed")]
        t = ct.parse_node_events(lines, root="/w")
        self.assertEqual(brief(t), {"test/a.test.js > suite > one": "pass", "test/a.test.js > suite > two": "assertion"})

    def test_error_kinds(self):
        lines = [self.ev("fail", "t", 0, failureType="testCodeFailure", code=None, errName="TypeError", message="x is not a function"),
                 self.ev("fail", "u", 0, failureType="testCodeFailure", code="ERR_ASSERTION", errName="AssertionError", message="m"),
                 self.ev("fail", "test/b.test.js", 0, file="/w/test/b.test.js", failureType="testCodeFailure", errName="String", message="test failed")]
        t = ct.parse_node_events(lines, root="/w")
        self.assertEqual(brief(t), {"test/a.test.js > t": "error", "test/a.test.js > u": "assertion", "test/b.test.js": "crash"})

    def test_skips_noise_and_duplicate_names(self):
        lines = ["TAP noise", self.ev("pass", "d", 0), self.ev("skip", "d", 0), "{broken"]
        t = ct.parse_node_events(lines, root="/w")
        self.assertEqual(brief(t), {"test/a.test.js > d": "pass", "test/a.test.js > d #2": "skip"})


class NativeParser(unittest.TestCase):
    OUT = ("\n\x1b[1m[TEST]\x1b[0m alpha\n  ok one\n  \x1b[2m-- passed\x1b[0m\n"
           "\n[TEST] beta\n  FAIL two\n  -- FAILED (1 assertion)\n"
           "\n[TEST] gamma\n  -- skipped\n")

    def test_passed_failed_skipped(self):
        t = ct.parse_testbit(self.OUT, "header", 1)
        self.assertEqual(brief(t), {"header::alpha": "pass", "header::beta": "assertion", "header::gamma": "skip"})

    def test_a_test_with_no_outcome_is_a_crash(self):
        t = ct.parse_testbit("[TEST] alpha\n  ok\n-- passed\n[TEST] beta\n  ok x\n", "s", -11)
        self.assertEqual(brief(t), {"s::alpha": "pass", "s::beta": "crash"})

    def test_no_output_and_failure_is_a_build_error(self):
        t = ct.parse_testbit("gcc: error: x.c: No such file\nmake: *** [Makefile:1] Error 1\n", "s", 2)
        self.assertEqual(brief(t), {"s::<build>": "build"})

    def test_no_output_and_success_is_empty(self):
        self.assertEqual(ct.parse_testbit("", "s", 0), {})


class TestsTag(unittest.TestCase):
    def test_brackets_inside_names(self):
        msg = "T-1: GREEN. x [tests: a @[schema] b, c @[types]: d] tail\n\nbody"
        self.assertEqual(ct.parse_tests_tag(msg), ["a @[schema] b", "c @[types]: d"])

    def test_plain_and_repeated_and_absent(self):
        self.assertEqual(ct.parse_tests_tag("x [tests: a, b]"), ["a", "b"])
        self.assertEqual(ct.parse_tests_tag("x [tests: a]\n\n[tests: b]"), ["a", "b"])
        self.assertEqual(ct.parse_tests_tag("no tag [here]"), [])

    def test_unbalanced_tag_takes_the_rest(self):
        self.assertEqual(ct.parse_tests_tag("x [tests: a @[schema b"), ["a @[schema b"])


class GreenWithBrackets(Base):
    def test_green_naming_a_test_with_brackets_passes(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. brackets", {
            "src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = () => 0;\n",
            "test/mul.test.js": TESTJS + case("doc without @[schema] sets 11", "assert.strictEqual(lib.mul(2, 3), 6);")
            + case("doc with @[types] ok", "assert.strictEqual(lib.mul(2, 4), 8);")})
        self.fx.commit("T-1: GREEN. mul [tests: doc without @[schema] sets 11, doc with @[types] ok]",
                       {"src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = (a, b) => a * b;\n"})
        rc, commits, _ = self.check(b)
        self.assertEqual([c["status"] for c in commits], ["PASS", "PASS"], commits)


class NativeSetup(Base):
    def test_testbit_resolution_order(self):
        d = tempfile.mkdtemp(prefix="ctdd-tb-")
        self.addCleanup(shutil.rmtree, d, True)
        repo = os.path.join(d, "wt", "repo")
        os.makedirs(repo)
        fb = os.path.join(d, "fallback")
        os.makedirs(fb)
        given = os.path.join(d, "given")
        os.makedirs(given)
        self.assertEqual(ct.resolve_testbit(repo, given, [fb]), given)
        self.assertEqual(ct.resolve_testbit(repo, None, [fb]), fb)
        sib = os.path.join(d, "wt", "testbit")
        os.makedirs(sib)
        self.assertEqual(ct.resolve_testbit(repo, None, [fb]), sib)
        self.assertIsNone(ct.resolve_testbit(repo, os.path.join(d, "nope"), [fb]))
        shutil.rmtree(sib)
        shutil.rmtree(fb)
        self.assertIsNone(ct.resolve_testbit(repo, None, [fb]))

    def test_missing_testbit_is_a_loud_error_not_a_result(self):
        d = tempfile.mkdtemp(prefix="ctdd-nat-")
        self.addCleanup(shutil.rmtree, d, True)
        repo = os.path.join(d, "r")
        fx = Fixture()
        self.addCleanup(fx.cleanup)
        fx.commit("init", {"test/unit/test_a.c": "int main(void){return 0;}\n"})
        err = io.StringIO()
        with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
            rc = ct.main([fx.dir, "HEAD~0..HEAD", "--adapter", "native", "--testbit", os.path.join(d, "none"), "--cache", self.cache])
        self.assertEqual(rc, 2)
        self.assertIn("testbit not found", err.getvalue())

    def test_make_command_carries_testbit_and_vars(self):
        class O: testbit = "/tb"; make_var = ["BUILD_NUM=500", "X=1"]
        cmd = ct.native_make_cmd("/u", "header", O)
        self.assertEqual(cmd[:4], ["make", "-C", "/u", "test_header"])
        self.assertEqual(cmd[4:], ["TESTBIT=/tb", "BUILD_NUM=500", "X=1"])

    def test_cache_key_covers_testbit_and_vars(self):
        class A: testbit = "/tb"; make_var = []; no_compat = False
        class B: testbit = "/other"; make_var = []; no_compat = False
        class C: testbit = "/tb"; make_var = ["BUILD_NUM=5"]; no_compat = False
        k = {ct.cache_key("native", "abc", o) for o in (A, B, C)}
        self.assertEqual(len(k), 3)
        self.assertTrue(all("abc" in x for x in k))
        self.assertNotEqual(ct.cache_key("native", "abc", A), ct.cache_key("node", "abc", A))


class AdapterPaths(unittest.TestCase):
    def test_python_adapter_classifies_scripts_and_hooks(self):
        a = ct.PythonAdapter()
        tests = ["scripts/tdd/test_x.py", ".claude/hooks/test_h.py", "scripts/a/b/test_z.py"]
        product = ["scripts/tdd/x.py", "scripts/tdd/x.js", ".claude/hooks/h.py", "scripts/a/b/c.py"]
        neither = ["scripts/check.sh", "docs/a.md", "src/a.c", ".claude/settings.json", "scripts/data.json"]
        got = {p: (a.is_test(p), a.is_product(p)) for p in tests + product + neither}
        want = {p: (True, False) for p in tests}
        want.update({p: (False, True) for p in product})
        want.update({p: (False, False) for p in neither})
        self.assertEqual(got, want)

    def test_node_and_native_keep_their_prefixes(self):
        n, c = ct.NodeAdapter(), ct.NativeAdapter()
        self.assertEqual([n.is_product("src/a.js"), n.is_product("js/a.js"), n.is_test("test/a.js"), n.is_input("vendor/anvil"), n.is_product("docs/a.md")],
                         [True, True, True, True, False])
        self.assertEqual([c.is_product("src/a.c"), c.is_product("include/a.h"), c.is_test("test/unit/a.c"), c.is_input("vendor/anvil"), c.is_product("scripts/a.py")],
                         [True, True, True, False, False])


class PickAdapter(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(prefix="ctdd-pick-")
        self.addCleanup(shutil.rmtree, self.d, True)
        os.makedirs(os.path.join(self.d, "test", "unit"))

    def test_scripts_only_range_picks_python(self):
        self.assertEqual(ct.pick_adapter(self.d, "auto", ["scripts/tdd/x.py", ".claude/hooks/h.py", "docs/changelog.md"]).name, "python")

    def test_a_range_touching_native_code_stays_native(self):
        self.assertEqual(ct.pick_adapter(self.d, "auto", ["src/a.c", "scripts/x.py"]).name, "native")
        self.assertEqual(ct.pick_adapter(self.d, "auto", None).name, "native")

    def test_a_node_repo_keeps_node(self):
        with open(os.path.join(self.d, "package.json"), "w") as f:
            f.write("{}")
        self.assertEqual(ct.pick_adapter(self.d, "auto", ["scripts/x.js"]).name, "node")

    def test_an_explicit_name_that_matches_the_detection_is_accepted(self):
        self.assertEqual(ct.pick_adapter(self.d, "native", ["src/a.c"]).name, "native")

    def test_an_explicit_name_that_contradicts_the_detection_is_refused(self):
        with self.assertRaises(SystemExit) as cm:
            ct.pick_adapter(self.d, "python", ["src/a.c"])
        self.assertIn("contradicts", str(cm.exception))

    def test_an_explicit_name_is_accepted_when_nothing_can_be_detected(self):
        os.rmdir(os.path.join(self.d, "test", "unit"))
        self.assertEqual(ct.pick_adapter(self.d, "python", ["src/a.c"]).name, "python")


PYTEST = "import unittest\nimport lib\n\n\nclass T(unittest.TestCase):\n"


def pycase(name, body):
    return "    def test_%s(self):\n        %s\n" % (name, body)


class PyBase(Base):
    def py_base(self):
        return self.fx.commit("init", {
            "scripts/lib.py": "def add(a, b):\n    return a + b\n",
            "scripts/test_lib.py": PYTEST + pycase("add", "self.assertEqual(lib.add(1, 2), 3)")})

    def check_py(self, base, *extra):
        return self.check(base, "--adapter", "python", *extra)

    def last_py(self, base, *extra):
        rc, commits, _ = self.check_py(base, *extra)
        self.assertTrue(commits, "no commits reported (rc=%s)" % rc)
        return rc, commits[-1]


STUB_MUL = "def add(a, b):\n    return a + b\n\n\ndef mul(a, b):\n    return 0\n"
REAL_MUL = "def add(a, b):\n    return a + b\n\n\ndef mul(a, b):\n    return a * b\n"


class PythonSuite(PyBase):
    def test_a_green_that_edits_an_unrelated_test_file_is_still_allowed_here(self):
        # measured: 3 of 105 tagged GREENs of the native history change a test file, so only the gradle adapter forbids it
        b = self.py_base()
        self.fx.commit("T-1: RED. mul", {"scripts/lib.py": STUB_MUL, "scripts/test_mul.py": PYTEST + pycase("mul", "self.assertEqual(lib.mul(2, 3), 6)")})
        self.fx.commit("T-1: GREEN. mul [tests: test_mul]", {"scripts/lib.py": REAL_MUL, "scripts/test_lib.py": PYTEST + pycase("add", "self.assertEqual(lib.add(1, 2), 3)  # same")})
        rc, rec = self.last_py(b)
        self.assertEqual((rec["status"], rc), ("PASS", 0), rec)

    def skip_base(self):
        return self.fx.commit("init", {
            "scripts/lib.py": "def ready():\n    return True\n\n\ndef add(a, b):\n    return a + b\n\n\ndef mul(a, b):\n    return 0\n",
            "scripts/test_lib.py": PYTEST + pycase("add", "if not lib.ready():\n            self.skipTest('off')\n        self.assertEqual(lib.add(1, 2), 3)")})

    def test_a_green_that_turns_a_passing_test_into_a_skipped_one_fails(self):
        b = self.skip_base()
        self.fx.commit("T-1: RED. mul", {"scripts/test_mul.py": PYTEST + pycase("mul", "self.assertEqual(lib.mul(2, 3), 6)")})
        self.fx.commit("T-1: GREEN. mul [tests: test_mul]", {"scripts/lib.py": "def ready():\n    return False\n\n\ndef add(a, b):\n    return a + b\n\n\ndef mul(a, b):\n    return a * b\n"})
        rc, rec = self.last_py(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("are skipped", " | ".join(rec["reasons"]))

    def test_a_refactor_that_turns_a_passing_test_into_a_skipped_one_fails(self):
        b = self.skip_base()
        self.fx.commit("T-1: REFACTOR. off", {"scripts/lib.py": "def ready():\n    return False\n\n\ndef add(a, b):\n    return a + b\n\n\ndef mul(a, b):\n    return 0\n"})
        rc, rec = self.last_py(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("skipped", " | ".join(rec["reasons"]))

    def test_red_on_an_assertion_passes(self):
        b = self.py_base()
        self.fx.commit("T-1: RED. mul", {"scripts/lib.py": STUB_MUL, "scripts/test_mul.py": PYTEST + pycase("mul", "self.assertEqual(lib.mul(2, 3), 6)")})
        rc, rec = self.last_py(b)
        self.assertEqual((rec["status"], rc), ("PASS", 0), rec)
        self.assertEqual(rec["data"]["newly_failing"], 1)

    def test_red_on_an_attribute_error_fails(self):
        b = self.py_base()
        self.fx.commit("T-1: RED. mul", {"scripts/test_mul.py": PYTEST + pycase("mul", "self.assertEqual(lib.mul(2, 3), 6)")})
        rc, rec = self.last_py(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion", " ".join(rec["reasons"]))

    def test_red_with_an_import_error_fails(self):
        b = self.py_base()
        self.fx.commit("T-1: RED. mul", {"scripts/test_mul.py": "import nothere\n"})
        rc, rec = self.last_py(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion", " ".join(rec["reasons"]))

    def test_red_with_a_syntax_error_fails(self):
        b = self.py_base()
        self.fx.commit("T-1: RED. mul", {"scripts/test_mul.py": "def (:\n"})
        rc, rec = self.last_py(b)
        self.assertEqual(rec["status"], "FAIL", rec)

    def test_green_flipping_the_named_test_passes(self):
        b = self.py_base()
        self.fx.commit("T-1: RED. mul", {"scripts/lib.py": STUB_MUL, "scripts/test_mul.py": PYTEST + pycase("mul", "self.assertEqual(lib.mul(2, 3), 6)")})
        self.fx.commit("T-1: GREEN. mul [tests: test_mul]", {"scripts/lib.py": REAL_MUL})
        rc, rec = self.last_py(b)
        self.assertEqual((rec["status"], rc), ("PASS", 0), rec)
        self.assertEqual(rec["data"]["flipped"], 1)

    def test_a_hook_test_is_discovered(self):
        b = self.py_base()
        self.fx.commit("T-1: RED. hook", {".claude/hooks/h.py": "def f():\n    return 0\n",
                                         ".claude/hooks/test_h.py": "import unittest\nimport h\n\n\nclass H(unittest.TestCase):\n" + pycase("f", "self.assertEqual(h.f(), 1)")})
        rc, rec = self.last_py(b)
        self.assertEqual((rec["status"], rec["data"]["newly_failing"]), ("PASS", 1), rec)

    def test_untagged_product_change_fails_and_docs_pass(self):
        b = self.py_base()
        self.fx.commit("tidy", {"scripts/lib.py": "def add(a, b):\n    return b + a\n"})
        self.fx.commit("notes", {"docs/x.md": "x\n", "scripts/run.sh": "true\n"})
        rc, commits, _ = self.check_py(b)
        self.assertEqual([c["status"] for c in commits], ["FAIL", "PASS"], commits)

    def test_auto_picks_python_for_a_scripts_only_range(self):
        b = self.py_base()
        self.fx.commit("T-1: RED. mul", {"scripts/lib.py": STUB_MUL, "scripts/test_mul.py": PYTEST + pycase("mul", "self.assertEqual(lib.mul(2, 3), 6)")})
        rc, commits, s = self.check(b)
        self.assertEqual((s.get("adapter"), [c["status"] for c in commits]), ("python", ["PASS"]), commits)


class AccidentClass(Base):
    """A careless but honest run must not produce a wrong PASS."""

    def test_a_contradicting_adapter_is_exit_2_not_a_verdict(self):
        b = self.fx.base()
        self.fx.commit("speed up add", {"src/lib.js": "exports.add = (a, b) => b + a;\n"})
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check(b, "--adapter", "python")
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("contradicts", err.getvalue())

    def test_first_parent_is_recorded_in_the_options(self):
        b = self.fx.base()
        head = self.fx.commit("T-1: REFACTOR. add", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})
        self.check(b, "--first-parent")
        common = self.fx.run("rev-parse", "--path-format=absolute", "--git-common-dir").strip()
        with open(os.path.join(common, "check-tdd", "pass", head + ".json")) as f:
            self.assertIs(json.load(f)["options"].get("first_parent"), True)

    def many_red(self, n):
        cases = "".join(case("t%d" % i, "assert.strictEqual(lib.mul(2, 3), 6);") for i in range(n))
        b = self.fx.base()
        self.fx.commit("T-1: RED. many", {"src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = () => 0;\n", "test/many.test.js": TESTJS + cases})
        return b

    def test_naming_a_test_file_still_counts_every_flipped_test_against_the_batch_limit(self):
        b = self.many_red(11)
        self.fx.commit("T-1: GREEN. mul [tests: test/many.test.js]", {"src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = (a, b) => a * b;\n"})
        self.assertFails(b, "batch: 11 tests flipped at once")

    def test_ten_flips_named_by_file_are_within_the_limit(self):
        b = self.many_red(10)
        self.fx.commit("T-1: GREEN. mul [tests: test/many.test.js]", {"src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = (a, b) => a * b;\n"})
        self.assertPasses(b)

    def test_a_red_that_renames_a_test_still_failing_from_an_open_red_weakens_it(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: RED. rename", {"test/ops.test.js": TESTJS + case("mul2", "assert.strictEqual(lib.mul(2, 3), 6);") + case("sub", "assert.strictEqual(lib.sub(5, 3), 2);")})
        self.assertFails(b, "weakens an open RED")

    def test_a_red_that_removes_a_failing_test_of_an_open_red_weakens_it(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: RED. drop", {"test/ops.test.js": TESTJS + case("sub", "assert.strictEqual(lib.sub(5, 3), 2);"), "test/extra.test.js": TESTJS + case("extra", "assert.strictEqual(lib.mul(1, 1), 2);")})
        self.assertFails(b, "weakens an open RED")

    def test_a_red_that_turns_a_failing_test_of_an_open_red_into_one_that_passes_weakens_it(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: RED. neutered", {
            "test/ops.test.js": TESTJS + case("mul", "assert.ok(true);") + case("sub", "assert.strictEqual(lib.sub(5, 3), 2);"),
            "test/extra.test.js": TESTJS + case("extra", "assert.strictEqual(lib.mul(1, 1), 2);")})
        rec = self.assertFails(b, "weakens an open RED")
        self.assertIn("pass", " ".join(rec["reasons"]))

    def test_a_red_that_changes_the_expectation_of_a_failing_test_of_an_open_red_is_allowed(self):
        # Documented, on purpose: the test still exists and still fails, and the checker sees outcomes, not intent.
        # A RED may correct a wrong expectation; the test diff is what the reviewer reads.
        b = red_then(self.fx)
        self.fx.commit("T-1: RED. corrected", {
            "test/ops.test.js": TESTJS + case("mul", "assert.strictEqual(lib.mul(2, 3), 7);") + case("sub", "assert.strictEqual(lib.sub(5, 3), 2);"),
            "test/extra.test.js": TESTJS + case("extra", "assert.strictEqual(lib.mul(1, 1), 2);")})
        self.assertPasses(b)

    def test_a_red_that_adds_a_failing_test_beside_an_open_red_is_fine(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: RED. more", {"test/extra.test.js": TESTJS + case("extra", "assert.strictEqual(lib.mul(1, 1), 2);")})
        self.assertPasses(b)


class ExactTestNames(Base):
    def test_a_substring_does_not_name_a_test(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mu]", {"src/lib.js": MUL_ONLY})
        self.assertFails(b, "named test(s) did not flip: mu")

    def test_the_basename_of_a_test_file_is_not_its_path(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. ops [tests: ops.test.js]", {"src/lib.js": FULL})
        self.assertFails(b, "named test(s) did not flip: ops.test.js")

    def test_a_full_test_id_names_a_test(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: test/ops.test.js > mul]", {"src/lib.js": MUL_ONLY})
        self.assertPasses(b)

    def test_a_test_name_with_commas_is_one_name(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. long names", {
            "src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = () => 0;\n",
            "test/ops.test.js": TESTJS + case("mul, then add, twice", "assert.strictEqual(lib.mul(2, 3), 6);") + case("plain", "assert.strictEqual(lib.mul(1, 3), 3);")})
        self.fx.commit("T-1: GREEN. mul [tests: mul, then add, twice, plain]", {"src/lib.js": "exports.add = (a, b) => a + b;\nexports.mul = (a, b) => a * b;\n"})
        rc, rec = self.last(b)
        self.assertEqual((rec["status"], rec["data"]["flipped"]), ("PASS", 2), rec)

    def test_a_comma_name_that_matches_no_test_is_reported_whole(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul, nothing, here]", {"src/lib.js": MUL_ONLY})
        self.assertFails(b, "named test(s) did not flip: nothing, here")

    def test_a_tag_in_the_body_counts_once(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul", {"src/lib.js": MUL_ONLY}, body="[tests: mul]\n[tests: mul]")
        rc, rec = self.last(b)
        self.assertEqual((rec["status"], rec["data"]["flipped"]), ("PASS", 1), rec)


class TestSetRules(Base):
    def test_an_untagged_commit_that_edits_a_test_fails(self):
        b = self.fx.base()
        self.fx.commit("tidy the tests", {"test/lib.test.js": TESTJS + case("add", "assert.ok(true);")})
        self.assertFails(b, "touches test files without a RED tag")

    def test_an_untagged_commit_that_deletes_a_test_fails(self):
        b = self.fx.base()
        self.fx.commit("drop a test", {"test/lib.test.js": None})
        self.assertFails(b, "touches test files without a RED tag")

    def test_a_green_that_deletes_a_failing_test_reduces_the_test_set(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": MUL_ONLY, "test/ops.test.js": None})
        self.assertFails(b, "reduces the test set")

    def test_a_red_that_replaces_tests_is_a_note(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. replace add", {"test/lib.test.js": TESTJS + case("add2", "assert.strictEqual(lib.add(2, 2), 5);")})
        rec = self.assertPasses(b)
        self.assertIn("replaces", " ".join(rec["notes"]))


class SetupErrors(Base):
    def test_a_missing_vendor_pin_is_a_setup_error_not_a_verdict(self):
        b = self.fx.base()
        self.fx.run("update-index", "--add", "--cacheinfo", "160000,%s,vendor/anvil" % ("a" * 40))
        self.fx.run("commit", "-q", "-m", "T-1: REFACTOR. pin")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check(b)
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("vendor/anvil", err.getvalue())

    def test_the_missing_pin_message_says_how_to_find_a_pin_source(self):
        b = self.fx.base()
        self.fx.run("update-index", "--add", "--cacheinfo", "160000,%s,vendor/anvil" % ("a" * 40))
        self.fx.run("commit", "-q", "-m", "T-1: REFACTOR. pin")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            self.check(b)
        self.assertIn(".git/modules", err.getvalue())
        self.assertIn("../anvil", err.getvalue())


class PassRecordOptions(Base):
    def good_chain(self):
        b = self.fx.base()
        return b, self.fx.commit("T-1: REFACTOR. add", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})

    def record(self, head):
        common = self.fx.run("rev-parse", "--path-format=absolute", "--git-common-dir").strip()
        path = os.path.join(common, "check-tdd", "pass", head + ".json")
        return json.load(open(path)) if os.path.exists(path) else None

    def test_the_record_carries_the_options_of_the_run(self):
        b, head = self.good_chain()
        self.check(b, "--lenient-tests", "--batch-limit", "30", "--max-green-lines", "400")
        rec = self.record(head)
        self.assertEqual(rec and rec.get("options"), {"lenient_tests": True, "batch_limit": 30, "max_green_lines": 400, "max_enabling_lines": 30, "no_compat": False, "first_parent": False})

    def test_a_failing_run_removes_the_pass_record_of_that_head(self):
        b = red_then(self.fx)
        head = self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": MUL_ONLY + "".join("// pad %d\n" % i for i in range(40))})
        rc, _, _ = self.check(b)
        self.assertEqual((rc, self.record(head) is not None), (0, True))
        rc, _, _ = self.check(b, "--max-green-lines", "10")
        self.assertEqual((rc, self.record(head)), (1, None))


class CacheSourceHash(unittest.TestCase):
    class O:
        testbit = ""
        make_var = []
        no_compat = False

    def test_the_key_follows_the_runner_and_reporter_sources(self):
        d = tempfile.mkdtemp(prefix="ctdd-src-")
        self.addCleanup(shutil.rmtree, d, True)
        for f in ("python-runner.py", "node-reporter.js"):
            shutil.copy(os.path.join(HERE, f), d)
        old = ct.HERE
        ct.HERE = d
        self.addCleanup(setattr, ct, "HERE", old)
        keys = [ct.cache_key("python", "abc", self.O)]
        for f in ("python-runner.py", "node-reporter.js"):
            with open(os.path.join(d, f), "a") as fh:
                fh.write("\n// changed\n")
            keys.append(ct.cache_key("python", "abc", self.O))
        self.assertEqual(len(set(keys)), 3, keys)


class Signals(Base):
    def slow_repo(self):
        b = self.fx.commit("init", {
            "package.json": json.dumps({"name": "fx", "scripts": {"test": "node --test test/*.test.js"}}),
            "src/lib.js": "exports.add = (a, b) => a + b;\n",
            "test/slow.test.js": "const test = require('node:test');\ntest('slow', async () => { await new Promise((r) => setTimeout(r, 60000)); });\n"})
        self.fx.commit("T-1: REFACTOR. x", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})
        return b

    def leftovers(self, priv):
        mine = [n for n in os.listdir(priv) if n.startswith("check-tdd-")]
        procs = subprocess.run(["pgrep", "-f", priv], capture_output=True, text=True).stdout.split()
        return mine, [p for p in procs if p != str(os.getpid())]

    def run_and_signal(self, sig):
        import time as _time
        b = self.slow_repo()
        priv = tempfile.mkdtemp(prefix="ctdd-priv-")
        self.addCleanup(shutil.rmtree, priv, True)
        p = subprocess.Popen([sys.executable, os.path.join(HERE, "check-tdd.py"), self.fx.dir, b + "..HEAD", "--cache", self.cache],
                             env=dict(os.environ, TMPDIR=priv), stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        deadline = _time.time() + 40
        while _time.time() < deadline and not [n for n in os.listdir(priv) if n.startswith("check-tdd-")]:
            _time.sleep(0.2)
        while _time.time() < deadline and not subprocess.run(["pgrep", "-f", priv + ".*slow.test.js"], capture_output=True, text=True).stdout.split():
            _time.sleep(0.2)
        p.send_signal(sig)
        try:
            p.wait(timeout=20)
        except subprocess.TimeoutExpired:
            p.kill()
            self.fail("the checker did not stop on the signal")
        finally:
            p.stdout.close()
            p.stderr.close()
        _time.sleep(0.5)
        return self.leftovers(priv)

    def test_sigterm_removes_the_scratch_clone_and_stops_the_suite(self):
        self.assertEqual(self.run_and_signal(signal.SIGTERM), ([], []))

    def test_sigint_removes_the_scratch_clone_and_stops_the_suite(self):
        self.assertEqual(self.run_and_signal(signal.SIGINT), ([], []))


class CacheIdentity(Base):
    def refactor_chain(self, fx=None, n=3):
        fx = fx or self.fx
        b = fx.base()
        for i in range(n):
            fx.commit("T-1: REFACTOR. step %d" % i, {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f; // %d\n" % i})
        return b

    def test_a_fresh_cache_reports_no_hits_and_counts_in_run_reuse_apart(self):
        b = self.refactor_chain()
        rc, commits, s = self.check(b)
        self.assertEqual((s["suite_runs"], s["cache_hits"], s.get("reused")), (4, 0, 2), s)

    def test_a_second_run_reads_every_result_from_the_cache_and_runs_nothing(self):
        b = self.refactor_chain()
        self.check(b)
        rc, commits, s = self.check(b)
        self.assertEqual((s["suite_runs"], s["cache_hits"], s.get("reused")), (0, 4, 2), s)

    def test_the_default_cache_directory_is_neither_read_nor_created_when_cache_is_given(self):
        b = self.refactor_chain(n=1)
        tmp = tempfile.mkdtemp(prefix="ctdd-tmp-")
        self.addCleanup(shutil.rmtree, tmp, True)
        old = tempfile.tempdir
        tempfile.tempdir = tmp
        try:
            self.check(b)
        finally:
            tempfile.tempdir = old
        self.assertEqual([n for n in os.listdir(tmp) if n.startswith("check-tdd-cache")], [])
        self.assertTrue([n for n in os.listdir(self.cache) if n.endswith(".json")])

    def test_two_repos_with_the_same_shas_do_not_share_results(self):
        env = {"GIT_AUTHOR_DATE": "2026-01-01T00:00:00Z", "GIT_COMMITTER_DATE": "2026-01-01T00:00:00Z"}
        old = {k: os.environ.get(k) for k in env}
        os.environ.update(env)
        try:
            b1 = self.refactor_chain()
            other = Fixture()
            self.addCleanup(other.cleanup)
            b2 = self.refactor_chain(other)
        finally:
            for k, v in old.items():
                if v is None:
                    os.environ.pop(k, None)
                else:
                    os.environ[k] = v
        self.assertEqual((b1, self.fx.run("rev-parse", "HEAD")), (b2, other.run("rev-parse", "HEAD")))
        self.check(b1)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            ct.main([other.dir, b2 + "..HEAD", "--json", "--cache", self.cache])
        s = json.loads(out.getvalue())["summary"]
        self.assertEqual((s["suite_runs"], s["cache_hits"]), (4, 0), s)

    def test_cache_key_covers_the_repo_identity(self):
        class A: testbit = ""; make_var = []; no_compat = False
        self.assertNotEqual(ct.cache_key("node", "abc", A, "repo-one"), ct.cache_key("node", "abc", A, "repo-two"))

    def test_a_result_of_a_suite_that_did_not_run_is_not_cached(self):
        b = self.fx.commit("init", {"package.json": json.dumps({"name": "fx", "scripts": {}}), "src/lib.js": "exports.add = (a, b) => a + b;\n"})
        self.fx.commit("T-1: REFACTOR. x", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})
        rc, commits, s = self.check(b)
        self.assertEqual(commits[-1]["status"], "FAIL")
        self.assertEqual([n for n in os.listdir(self.cache) if n.endswith(".json")], [])


class PassRecords(Base):
    def record_path(self, sha):
        common = self.fx.run("rev-parse", "--path-format=absolute", "--git-common-dir").strip()
        return os.path.join(common, "check-tdd", "pass", sha + ".json")

    def has_pass(self, sha):
        with contextlib.redirect_stdout(io.StringIO()):
            return ct.main(["--has-pass", self.fx.dir, sha])

    def two_good_commits(self):
        b = self.fx.base()
        self.fx.commit("T-1: REFACTOR. add", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})
        return b, self.fx.commit("notes", {"README.md": "x\n"})

    def test_a_complete_passing_run_writes_a_record(self):
        b, head = self.two_good_commits()
        rc, _, _ = self.check(b)
        self.assertEqual(rc, 0)
        path = self.record_path(head)
        self.assertTrue(os.path.exists(path), path)
        with open(path) as f:
            rec = json.load(f)
        self.assertEqual((rec["head"], rec["base"], rec["range"], rec["adapter"], rec["commits"], rec["result"]),
                         (head, b, b + "..HEAD", "node", 2, "pass"))
        for key in ("checker_version", "checker_commit", "date"):
            self.assertTrue(rec.get(key), key)

    def test_has_pass_answers_from_the_record_alone(self):
        b, head = self.two_good_commits()
        self.assertEqual(self.has_pass(head), 1)
        self.check(b)
        self.assertEqual(self.has_pass(head), 0)
        self.assertEqual(self.has_pass(head[:8]), 0)
        self.assertEqual(self.has_pass(b), 1)
        self.assertEqual(self.has_pass("nosuchref"), 1)

    def test_a_failing_run_writes_no_record(self):
        b = self.fx.base()
        head = self.fx.commit("speed up add", {"src/lib.js": "exports.add = (a, b) => b + a;\n"})
        rc, _, _ = self.check(b)
        self.assertEqual(rc, 1)
        self.assertFalse(os.path.exists(self.record_path(head)))
        self.assertEqual(self.has_pass(head), 1)

    def test_an_incomplete_run_writes_no_record(self):
        b, head = self.two_good_commits()
        rc, _, _ = self.check(b, "--budget", "-1")
        self.assertEqual(rc, 3)
        self.assertFalse(os.path.exists(self.record_path(head)))


class GateRecord(unittest.TestCase):
    def test_forms(self):
        self.assertEqual(ct.read_gate('{"before": "fail", "after": "pass"}'), "fail->pass")
        self.assertEqual(ct.read_gate('{"parent": "FAIL", "commit": "PASS"}'), "fail->pass")
        self.assertEqual(ct.read_gate("x warm: fail -> pass"), "fail->pass")
        self.assertEqual(ct.read_gate("gate: FAILED => PASSED"), "fail->pass")
        self.assertNotEqual(ct.read_gate("pass -> pass"), "fail->pass")
        self.assertNotEqual(ct.read_gate('{"before": "pass", "after": "fail"}'), "fail->pass")



# ---------------------------------------------------------------------------------------------
# the python package adapter (anvil.py shape: src/ product, tests/ pytest, vendor/anvil native pin)
# ---------------------------------------------------------------------------------------------
def pytest_python():
    """A python that has pytest: CHECK_TDD_PYTHON, else this interpreter. None when neither does."""
    for cand in (os.environ.get("CHECK_TDD_PYTHON"), sys.executable):
        if cand and ct.has_pytest(cand):
            return cand
    return None


PYPROJECT = '[tool.pytest.ini_options]\npythonpath = ["src"]\ntestpaths = ["tests"]\n'
CALC = "def add(a, b):\n    return a + b\n"
CALC_STUB = CALC + "\n\ndef mul(a, b):\n    return 0\n"
CALC_REAL = CALC + "\n\ndef mul(a, b):\n    return a * b\n"
PT = "import pytest\nimport calc\n\n\n"
GIT_ID = ["-c", "user.email=t@example.org", "-c", "user.name=t", "-c", "commit.gpgsign=false"]


def ptest(name, body):
    return "def test_%s():\n    %s\n" % (name, body)


class PkgBase(Base):
    def setUp(self):
        super().setUp()
        self.py = pytest_python()
        if not self.py:
            self.fail("no python with pytest, so the pypackage adapter is not being tested: set CHECK_TDD_PYTHON to one (a skip would hide it)")

    def pk_base(self):
        return self.fx.commit("init", {"pyproject.toml": PYPROJECT, "src/calc.py": CALC,
                                       "tests/test_calc.py": PT + ptest("add", "assert calc.add(1, 2) == 3")})

    def check_pk(self, base, *extra):
        return self.check(base, "--adapter", "pypackage", "--python", self.py, *extra)

    def last_pk(self, base, *extra):
        rc, commits, summary = self.check_pk(base, *extra)
        self.assertTrue(commits, "no commits reported (rc=%s)" % rc)
        return rc, commits[-1]

    def red_mul(self, test=None):
        return self.fx.commit("T-1: RED. mul", {"src/calc.py": CALC_STUB,
                              "tests/test_mul.py": test or PT + ptest("mul", "assert calc.mul(2, 3) == 6")})


class PackageSetup(PkgBase):
    def test_a_python_without_pytest_is_a_usage_error(self):
        b = self.pk_base()
        self.fx.commit("T-1: REFACTOR. x", {"scripts/x.py": "x = 1\n"})
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check(b, "--adapter", "pypackage", "--python", "/nonexistent/python")
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("pytest", err.getvalue())


class PackageCacheKey(unittest.TestCase):
    class O:
        testbit = ""
        make_var = []
        no_compat = False
        python = "/a/python"

    def test_the_key_follows_the_python(self):
        k1 = ct.cache_key("pypackage", "abc", self.O)
        other = type("O2", (self.O,), {"python": "/b/python"})
        self.assertNotEqual(k1, ct.cache_key("pypackage", "abc", other))

    def test_the_key_follows_the_pytest_plugin_source(self):
        d = tempfile.mkdtemp(prefix="ctdd-plug-")
        self.addCleanup(shutil.rmtree, d, True)
        shutil.copy(os.path.join(HERE, "ctdd_pytest_plugin.py"), d)
        old = ct.HERE
        ct.HERE = d
        self.addCleanup(setattr, ct, "HERE", old)
        before = ct.cache_key("pypackage", "abc", self.O)
        with open(os.path.join(d, "ctdd_pytest_plugin.py"), "a") as f:
            f.write("\n# changed\n")
        self.assertNotEqual(before, ct.cache_key("pypackage", "abc", self.O))


class PytestParser(unittest.TestCase):
    def ev(self, *events):
        return [json.dumps(e) for e in events]

    def test_pass_assertion_error_and_skip(self):
        t = ct.parse_pytest_events(self.ev(
            {"id": "tests/t.py::a", "s": "start"}, {"id": "tests/t.py::a", "s": "pass"},
            {"id": "tests/t.py::b", "s": "start"}, {"id": "tests/t.py::b", "s": "fail", "k": "assertion", "m": "AssertionError: x"},
            {"id": "tests/t.py::c", "s": "start"}, {"id": "tests/t.py::c", "s": "fail", "k": "error", "m": "KeyError: 'k'"},
            {"id": "tests/t.py::d", "s": "start"}, {"id": "tests/t.py::d", "s": "skip"}), 1)
        self.assertEqual(brief(t), {"tests/t.py::a": "pass", "tests/t.py::b": "assertion", "tests/t.py::c": "error", "tests/t.py::d": "skip"})
        self.assertEqual(t["tests/t.py::c"]["m"], "KeyError: 'k'")

    def test_a_teardown_failure_after_a_pass_makes_the_test_fail(self):
        t = ct.parse_pytest_events(self.ev({"id": "t::a", "s": "start"}, {"id": "t::a", "s": "pass"},
                                           {"id": "t::a", "s": "fail", "k": "error", "m": "teardown"}), 1)
        self.assertEqual(brief(t), {"t::a": "error"})

    def test_a_pass_after_a_failure_does_not_hide_it(self):
        t = ct.parse_pytest_events(self.ev({"id": "t::a", "s": "fail", "k": "assertion", "m": ""}, {"id": "t::a", "s": "pass"}), 1)
        self.assertEqual(brief(t), {"t::a": "assertion"})

    def test_a_started_test_with_no_outcome_crashed(self):
        t = ct.parse_pytest_events(self.ev({"id": "t::a", "s": "start"}, {"id": "t::a", "s": "pass"}, {"id": "t::b", "s": "start"}), -11)
        self.assertEqual(brief(t), {"t::a": "pass", "t::b": "crash"})
        self.assertIn("-11", t["t::b"]["m"])

    def test_a_collection_error_is_a_crash_of_the_file(self):
        t = ct.parse_pytest_events(self.ev({"id": "tests/t.py", "s": "fail", "k": "crash", "m": "ImportError: x"}), 2)
        self.assertEqual(brief(t), {"tests/t.py": "crash"})

    def test_noise_lines_and_bad_json_are_ignored(self):
        t = ct.parse_pytest_events(["", "plain text", "{not json", json.dumps({"id": "t::a", "s": "pass"})], 0)
        self.assertEqual(brief(t), {"t::a": "pass"})


class PackageNames(unittest.TestCase):
    def test_a_parametrised_id_is_named_by_its_function_its_class_or_its_parameters(self):
        tid = "tests/test_a.py::TestX.test_f[1.5-a]"
        names = ct.test_names(tid)
        for n in ("tests/test_a.py", tid, "TestX.test_f[1.5-a]", "test_f[1.5-a]", "TestX.test_f", "test_f"):
            self.assertIn(n, names)
        self.assertNotIn("test_f[1", names)
        self.assertNotIn("5-a]", names)

    def test_a_plain_function_keeps_the_names_it_had(self):
        names = ct.test_names("tests/test_a.py::test_f")
        self.assertEqual({"tests/test_a.py", "tests/test_a.py::test_f", "test_f"}, names)

    def test_a_parameter_with_a_dot_does_not_change_the_function_name(self):
        names = ct.test_names("tests/test_a.py::test_f[a.b]")
        self.assertIn("test_f", names)
        self.assertNotIn("b]", names)

    def test_ids_of_the_other_adapters_get_no_new_names(self):
        self.assertEqual(ct.test_names("suite::name [x]"), {"suite::name [x]", "suite", "name [x]", "name [x]"})
        self.assertEqual(ct.test_names("test/a.test.js > s > t"), {"test/a.test.js > s > t", "test/a.test.js", "t"})


class PackageAdapterPaths(unittest.TestCase):
    def test_classifies_src_tests_and_the_vendored_pin(self):
        a = ct.PyPackageAdapter()
        want = {"src/anvil/document.py": (False, True, False), "tests/test_a.py": (True, False, False),
                "tests/conformance/reader_run.py": (True, False, False), "tests/native_fixtures.py": (True, False, False),
                "vendor/anvil": (False, True, True), "scripts/fuzz.py": (False, False, False), "bench/harness.py": (False, False, False),
                "docs/x.md": (False, False, False), "pyproject.toml": (False, False, False), "test/unit/x.c": (False, False, False)}
        self.assertEqual({p: (a.is_test(p), a.is_product(p), a.is_input(p)) for p in want}, want)


class PickPackageAdapter(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(prefix="ctdd-pickpkg-")
        self.addCleanup(shutil.rmtree, self.d, True)
        for sub in ("src", "tests"):
            os.makedirs(os.path.join(self.d, sub))
        with open(os.path.join(self.d, "pyproject.toml"), "w") as f:
            f.write(PYPROJECT)

    def picked(self, changed):
        try:
            return ct.pick_adapter(self.d, "auto", changed).name
        except SystemExit as e:
            return str(e)

    def test_a_pyproject_repo_with_tests_picks_the_package_adapter(self):
        for changed in (["src/a.py"], ["tests/t.py"], ["scripts/fuzz.py"], ["scripts/tdd/x.py", ".claude/hooks/h.py"], None):
            self.assertEqual(self.picked(changed), "pypackage", changed)

    def test_the_node_and_native_choices_do_not_change(self):
        os.makedirs(os.path.join(self.d, "test", "unit"))
        os.remove(os.path.join(self.d, "pyproject.toml"))
        self.assertEqual(ct.pick_adapter(self.d, "auto", ["scripts/x.py"]).name, "python")
        self.assertEqual(ct.pick_adapter(self.d, "auto", ["src/a.c"]).name, "native")
        with open(os.path.join(self.d, "package.json"), "w") as f:
            f.write("{}")
        with open(os.path.join(self.d, "pyproject.toml"), "w") as f:
            f.write(PYPROJECT)
        self.assertEqual(ct.pick_adapter(self.d, "auto", ["scripts/x.js"]).name, "node")

    def test_a_native_repo_that_also_has_a_pyproject_stays_native(self):
        os.makedirs(os.path.join(self.d, "test", "unit"))
        self.assertEqual(ct.pick_adapter(self.d, "auto", ["src/a.c"]).name, "native")

    def test_detection_reads_the_tree_of_the_head_commit(self):
        fx = Fixture()
        self.addCleanup(fx.cleanup)
        h = fx.commit("init", {"pyproject.toml": PYPROJECT, "src/a.py": "", "tests/test_a.py": ""})
        self.assertEqual(ct.detect_adapter(fx.dir, ["scripts/x.py"], h), "pypackage")

    def test_an_explicit_python_name_is_refused_for_a_package_repo(self):
        with self.assertRaises(SystemExit) as cm:
            ct.pick_adapter(self.d, "python", ["scripts/x.py"])
        self.assertIn("contradicts", str(cm.exception))


def vendor_repo(versions):
    """A tiny native-like repo: `make so-release` writes lib/release/libanvil.so holding the version. Returns (dir, [shas])."""
    d = tempfile.mkdtemp(prefix="ctdd-vendor-")
    subprocess.run(["git", "-C", d, "init", "-q", "-b", "main"], check=True)
    shas = []
    for v in versions:
        with open(os.path.join(d, "Makefile"), "w") as f:
            f.write("so-release:\n\tmkdir -p lib/release\n\techo %s > lib/release/libanvil.so\n" % v)
        subprocess.run(["git", "-C", d, "add", "-A"], check=True)
        subprocess.run(["git", "-C", d, *GIT_ID, "commit", "-q", "-m", v], check=True)
        shas.append(subprocess.run(["git", "-C", d, "rev-parse", "HEAD"], check=True, capture_output=True, text=True).stdout.strip())
    return d, shas


class PackageSuite(PkgBase):
    def skip_base(self):
        calc = CALC + "\n\ndef ready():\n    return True\n\n\ndef mul(a, b):\n    return 0\n"
        return self.fx.commit("init", {"pyproject.toml": PYPROJECT, "src/calc.py": calc,
                                       "tests/test_calc.py": PT + "def test_add():\n    if not calc.ready():\n        pytest.skip('off')\n    assert calc.add(1, 2) == 3\n"})

    def test_a_green_that_turns_a_passing_test_into_a_skipped_one_fails(self):
        b = self.skip_base()
        self.fx.commit("T-1: RED. mul", {"tests/test_mul.py": PT + ptest("mul", "assert calc.mul(2, 3) == 6")})
        real = CALC + "\n\ndef ready():\n    return False\n\n\ndef mul(a, b):\n    return a * b\n"
        self.fx.commit("T-1: GREEN. mul [tests: test_mul]", {"src/calc.py": real})
        rc, rec = self.last_pk(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("are skipped", " | ".join(rec["reasons"]))

    def test_a_red_that_asserts_is_a_genuine_red(self):
        b = self.pk_base()
        self.red_mul()
        rc, rec = self.last_pk(b)
        self.assertEqual((rec["status"], rc, rec["data"]["newly_failing"]), ("PASS", 0, 1), rec)

    def test_a_red_that_errors_instead_of_asserting_fails(self):
        b = self.pk_base()
        self.fx.commit("T-1: RED. mul", {"tests/test_mul.py": PT + ptest("mul", "assert calc.nope(2, 3) == 6")})
        rc, rec = self.last_pk(b)
        self.assertEqual((rec["status"], rc), ("FAIL", 1), rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_red_whose_test_file_does_not_import_fails(self):
        b = self.pk_base()
        self.fx.commit("T-1: RED. mul", {"tests/test_mul.py": "import nothing_here\n\n\n" + ptest("mul", "assert 1 == 2")})
        rc, rec = self.last_pk(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (crash)", " | ".join(rec["reasons"]))

    def test_a_red_with_a_failing_fixture_fails_as_an_error(self):
        b = self.pk_base()
        t = PT + "@pytest.fixture\ndef boom():\n    raise ValueError('setup')\n\n\ndef test_mul(boom):\n    assert calc.add(1, 1) == 2\n"
        self.fx.commit("T-1: RED. mul", {"tests/test_mul.py": t})
        rc, rec = self.last_pk(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_green_flips_its_named_test(self):
        b = self.pk_base()
        self.red_mul()
        self.fx.commit("T-1: GREEN. mul [tests: test_mul]", {"src/calc.py": CALC_REAL})
        rc, rec = self.last_pk(b)
        self.assertEqual((rec["status"], rc, rec["data"]["flipped"]), ("PASS", 0, 1), rec)

    def test_a_green_that_names_the_full_id_passes(self):
        b = self.pk_base()
        self.red_mul()
        self.fx.commit("T-1: GREEN. mul [tests: tests/test_mul.py::test_mul]", {"src/calc.py": CALC_REAL})
        rc, rec = self.last_pk(b)
        self.assertEqual((rec["status"], rc), ("PASS", 0), rec)

    def test_a_green_that_edits_a_test_of_an_open_red_fails(self):
        b = self.pk_base()
        self.red_mul()
        self.fx.commit("T-1: GREEN. mul [tests: test_mul]", {"src/calc.py": CALC_REAL,
                       "tests/test_mul.py": PT + ptest("mul", "assert calc.mul(2, 3) == 6 or True")})
        rc, rec = self.last_pk(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("test file(s) of an open RED changed: tests/test_mul.py", " | ".join(rec["reasons"]))

    def test_a_green_that_flips_more_than_ten_is_over_batch(self):
        b = self.pk_base()
        many = PT + "".join(ptest("m%d" % i, "assert calc.mul(%d, 2) == %d" % (i, 2 * i)) for i in range(1, 12))
        self.red_mul(many)
        self.fx.commit("T-1: GREEN. mul [tests: tests/test_mul.py]", {"src/calc.py": CALC_REAL})
        rc, rec = self.last_pk(b)
        self.assertEqual((rec["status"], rec["data"]["flipped"]), ("FAIL", 11), rec)
        self.assertIn("11 tests flipped at once (limit 10)", " | ".join(rec["reasons"]))

    def test_an_untagged_commit_that_touches_tests_fails(self):
        b = self.pk_base()
        self.fx.commit("more tests", {"tests/test_more.py": PT + ptest("more", "assert calc.add(2, 2) == 4")})
        rc, rec = self.last_pk(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("touches test files without a RED tag", " | ".join(rec["reasons"]))

    def test_an_untagged_commit_that_touches_src_fails_and_scripts_and_docs_pass(self):
        b = self.pk_base()
        self.fx.commit("tidy", {"src/calc.py": "def add(a, b):\n    return b + a\n"})
        self.fx.commit("notes", {"docs/x.md": "x\n", "scripts/tool.py": "print(1)\n", "bench/b.py": "print(2)\n"})
        rc, commits, _ = self.check_pk(b)
        self.assertEqual([c["status"] for c in commits], ["FAIL", "PASS"], commits)

    def test_auto_picks_the_package_adapter_for_a_scripts_only_range(self):
        b = self.pk_base()
        self.fx.commit("T-1: REFACTOR. scripts", {"scripts/tool.py": "print(1)\n"})
        rc, commits, s = self.check(b, "--python", self.py)
        self.assertEqual((s.get("adapter"), [c["status"] for c in commits]), ("pypackage", ["PASS"]), commits)


PARAM_RED = (PT + "@pytest.mark.parametrize('a,b,want', [(2, 3, 6), (1, 5, 5), (0, 9, 0)])\n"
             "def test_mul(a, b, want):\n    assert calc.mul(a, b) == want\n\n\n"
             "class TestMore:\n    @pytest.mark.parametrize('a', [1.5, 2])\n    def test_twice(self, a):\n        assert calc.mul(a, 2) == a * 2\n")


class PackageParametrised(PkgBase):
    """The stub mul returns 0: of the five cases four fail on an assertion and (0, 9, 0) passes."""

    def setUp(self):
        super().setUp()
        self.b = self.pk_base()
        self.fx.commit("T-1: RED. mul", {"src/calc.py": CALC_STUB, "tests/test_mul.py": PARAM_RED})

    def green(self, names):
        self.fx.commit("T-1: GREEN. mul [tests: %s]" % names, {"src/calc.py": CALC_REAL})
        return self.last_pk(self.b)[1]

    def test_the_red_sees_each_parameter_as_a_test(self):
        rc, commits, _ = self.check_pk(self.b)
        self.assertEqual((commits[-1]["status"], commits[-1]["data"]["newly_failing"]), ("PASS", 4), commits[-1])

    def test_the_function_name_names_all_its_parameters(self):
        rec = self.green("test_mul, test_twice")
        self.assertEqual((rec["status"], rec["data"]["flipped"]), ("PASS", 4), rec)

    def test_the_class_and_function_name_names_the_parameters_of_a_method(self):
        rec = self.green("test_mul, TestMore.test_twice")
        self.assertEqual(rec["status"], "PASS", rec)

    def test_one_parameter_id_names_only_that_case(self):
        rec = self.green("test_mul[2-3-6], test_mul[1-5-5], TestMore.test_twice[1.5], TestMore.test_twice[2]")
        self.assertEqual(rec["status"], "PASS", rec)

    def test_naming_one_parameter_leaves_the_others_as_a_batch(self):
        rec = self.green("test_mul[2-3-6], TestMore.test_twice")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("flipped beyond the named", " | ".join(rec["reasons"]))

    def test_a_parameter_id_that_does_not_exist_is_reported_as_not_flipped(self):
        rec = self.green("test_mul[9-9-9], test_mul, TestMore.test_twice")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("named test(s) did not flip: test_mul[9-9-9]", " | ".join(rec["reasons"]))


class PackageNativeLib(PkgBase):
    """vendor/anvil is built with `make so-release` (anvil.py's documented build) at the parent and at the commit."""

    def setUp(self):
        super().setUp()
        self.vdir, self.vs = vendor_repo(["v1", "v2"])
        self.addCleanup(shutil.rmtree, self.vdir, True)
        mods = os.path.join(self.fx.dir, ".git", "modules", "vendor")
        os.makedirs(mods)
        subprocess.run(["git", "clone", "-q", "--bare", self.vdir, os.path.join(mods, "anvil")], check=True)

    def pin(self, sha, subject):
        """Commit a new vendor/anvil gitlink (fx.commit's `add -A` would drop it: the directory is not in the work tree)."""
        self.fx.run("update-index", "--add", "--cacheinfo", "160000,%s,vendor/anvil" % sha)
        self.fx.run("commit", "-q", "-m", subject)

    def add_test(self, subject, name, version):
        path = os.path.join(self.fx.dir, "tests", "test_lib.py")
        with open(path, "w") as f:
            f.write("import pathlib\n\n\ndef test_%s():\n    assert pathlib.Path('vendor/anvil/lib/release/libanvil.so').read_text().strip() == '%s'\n" % (name, version))
        self.fx.run("add", "tests/test_lib.py")
        self.fx.run("commit", "-q", "-m", subject)

    def test_the_library_is_built_at_the_parent_and_at_the_commit(self):
        self.pk_base()
        self.pin(self.vs[0], "pin v1")
        b = self.fx.run("rev-parse", "HEAD").strip()
        self.add_test("T-1: RED. lib is v2", "lib_is_v2", "v2")
        self.pin(self.vs[1], "T-1: GREEN. pin v2 [tests: test_lib_is_v2]")
        rc, commits, _ = self.check_pk(b)
        self.assertEqual([(c["status"], c["kind"]) for c in commits], [("PASS", "RED"), ("PASS", "GREEN")], commits)
        self.assertEqual(commits[-1]["data"]["flipped"], 1, commits[-1])

    def test_a_pin_that_will_not_build_is_a_setup_error_not_a_verdict(self):
        b = self.pk_base()
        with open(os.path.join(self.vdir, "Makefile"), "w") as f:
            f.write("so-release:\n\tfalse\n")
        subprocess.run(["git", "-C", self.vdir, *GIT_ID, "commit", "-q", "-am", "broken"], check=True)
        bad = subprocess.run(["git", "-C", self.vdir, "rev-parse", "HEAD"], check=True, capture_output=True, text=True).stdout.strip()
        subprocess.run(["git", "-C", os.path.join(self.fx.dir, ".git", "modules", "vendor", "anvil"), "fetch", "-q", self.vdir, "main"], check=True)
        self.pin(bad, "T-1: REFACTOR. pin broken")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check_pk(b)
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("vendor/anvil", err.getvalue())
        self.assertIn("so-release", err.getvalue())

    def test_a_repo_without_a_pin_runs_without_a_build(self):
        b = self.pk_base()
        self.red_mul()
        rc, rec = self.last_pk(b)
        self.assertEqual(rec["status"], "PASS", rec)


class PackageEmptySuite(PkgBase):
    def test_a_suite_that_collects_nothing_is_not_a_run(self):
        b = self.pk_base()
        self.fx.commit("T-1: REFACTOR. empty", {"tests/test_calc.py": None})
        rc, rec = self.last_pk(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("did not run", " | ".join(rec["reasons"]))


class PackageFailureKinds(PkgBase):
    """pytest's own ways to say a test failed (`pytest.raises` that does not raise, `pytest.fail`) are what unittest's assertRaises
    and self.fail are to the tooling adapter: an expectation that does not hold, so a genuine RED. Everything else stays an error."""

    def test_a_pytest_raises_that_does_not_raise_is_a_genuine_red(self):
        b = self.pk_base()
        self.red_mul(PT + "def test_mul():\n    with pytest.raises(ValueError):\n        calc.mul(2, 3)\n")
        rc, rec = self.last_pk(b)
        self.assertEqual((rec["status"], rec["data"]["newly_failing"]), ("PASS", 1), rec)

    def test_a_pytest_fail_in_the_test_body_is_a_genuine_red(self):
        b = self.pk_base()
        self.red_mul(PT + "def test_mul():\n    if calc.mul(2, 3) != 6:\n        pytest.fail('mul gives %s' % calc.mul(2, 3))\n")
        rc, rec = self.last_pk(b)
        self.assertEqual((rec["status"], rec["data"]["newly_failing"]), ("PASS", 1), rec)

    def test_a_pytest_raises_that_catches_the_wrong_exception_is_still_an_error(self):
        b = self.pk_base()
        self.red_mul(PT + "def test_mul():\n    with pytest.raises(ValueError):\n        calc.nope(2, 3)\n")
        rc, rec = self.last_pk(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))


class PackageOutputAndPlugin(PkgBase):
    """Bytes the suite prints that are not text, a checker that fails for its own reasons, and the plugin cases that only the
    parser units covered: a strict XPASS, a teardown error and a crash of the process."""
    BAD = b"caf\xe9 \xff\xfe\n"
    CONFTEST = "import os\n\n\ndef pytest_sessionfinish(session, exitstatus):\n    os.write(1, %r)\n" % BAD

    def bad_output_repo(self):
        b = self.pk_base()
        self.fx.commit("T-1: RED. mul", {"src/calc.py": CALC_STUB, "tests/conftest.py": self.CONFTEST,
                                         "tests/test_mul.py": PT + ptest("mul", "assert calc.mul(2, 3) == 6")})
        return b

    def test_run_suite_decodes_bytes_that_are_not_utf8(self):
        try:
            p = ct.run_suite([sys.executable, "-c", "import os; os.write(1, %r); os.write(2, %r)" % (self.BAD, self.BAD)],
                             capture_output=True, text=True)
        except UnicodeError as e:
            self.fail("run_suite raised %r" % e)
        self.assertIn("caf", p.stdout)
        self.assertIn("caf", p.stderr)

    def test_a_suite_that_prints_bytes_that_are_not_utf8_is_judged_normally(self):
        b = self.bad_output_repo()
        try:
            rc, rec = self.last_pk(b)
        except Exception as e:
            self.fail("the checker raised %r" % e)
        self.assertEqual((rec["status"], rc), ("PASS", 0), rec)

    def test_the_same_in_the_c_locale_without_utf8_mode(self):
        b = self.bad_output_repo()
        env = dict(os.environ, LC_ALL="C", LANG="C", PYTHONUTF8="0", PYTHONCOERCECLOCALE="0")
        p = subprocess.run([sys.executable, os.path.join(HERE, "check-tdd.py"), self.fx.dir, b + "..HEAD", "--json", "--cache", self.cache,
                            "--adapter", "pypackage", "--python", self.py], capture_output=True, text=True, env=env)
        self.assertEqual(p.returncode, 0, p.stderr[-400:])
        self.assertEqual(json.loads(p.stdout)["commits"][-1]["status"], "PASS")

    def test_a_failure_of_the_checker_itself_is_exit_2_not_the_fail_code(self):
        b = self.pk_base()
        self.red_mul()
        err = io.StringIO()
        try:
            with mock.patch.object(ct, "run_suite", side_effect=OSError("no such program")), contextlib.redirect_stderr(err):
                rc, commits, _ = self.check_pk(b)
        except Exception as e:
            self.fail("the checker raised %r" % e)
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("no such program", err.getvalue())

    def test_an_unset_python_fails_the_package_tests_loudly_and_names_the_variable(self):
        case = PackageSuite("test_a_red_that_asserts_is_a_genuine_red")
        result = unittest.TestResult()
        env = {k: v for k, v in os.environ.items() if k != "CHECK_TDD_PYTHON"}
        with mock.patch.dict(os.environ, env, clear=True), mock.patch.object(sys, "executable", "/nonexistent/python"):
            case.run(result)
        self.assertEqual((len(result.skipped), len(result.failures), len(result.errors)), (0, 1, 0), result.errors)
        self.assertIn("CHECK_TDD_PYTHON", result.failures[0][1])

    def red_with(self, test, extra=None):
        b = self.pk_base()
        files = {"src/calc.py": CALC_STUB, "tests/test_mul.py": test}
        files.update(extra or {})
        self.fx.commit("T-1: RED. mul", files)
        return self.last_pk(b)[1]

    def test_a_strict_xpass_is_an_error(self):
        rec = self.red_with(PT + "@pytest.mark.xfail(strict=True)\ndef test_mul():\n    assert calc.mul(2, 3) == 0\n")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_teardown_error_after_a_pass_is_an_error(self):
        rec = self.red_with(PT + "@pytest.fixture\ndef res():\n    yield 1\n    raise ValueError('teardown')\n\n\n"
                            "def test_mul(res):\n    assert calc.add(1, 1) == 2\n")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_segfault_in_a_test_is_a_crash(self):
        rec = self.red_with(PT + "import ctypes\n\n\ndef test_mul():\n    ctypes.string_at(0)\n")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (crash)", " | ".join(rec["reasons"]))
        self.assertIn("-11", " | ".join(rec["reasons"]))


# ---------------------------------------------------------------------------------------------
# gradle adapter (FR-2611-anvl-java-006)
# ---------------------------------------------------------------------------------------------
def find_gradle():
    """A gradle binary that needs no network: CHECK_TDD_GRADLE, else a distribution the wrapper already unpacked in ~/.gradle."""
    import glob
    cands = [os.environ.get("CHECK_TDD_GRADLE")] + sorted(glob.glob(os.path.expanduser("~/.gradle/wrapper/dists/gradle-*-bin/*/gradle-*/bin/gradle")), reverse=True)
    for c in cands:
        if c and os.access(c, os.X_OK):
            return c
    return None


GRADLE_BUILD = ('plugins { `java-library` }\njava { toolchain { languageVersion.set(JavaLanguageVersion.of(25)) } }\nrepositories { mavenCentral() }\n'
                'dependencies {\n  testImplementation(platform("org.junit:junit-bom:5.9.2"))\n  testImplementation("org.junit.jupiter:junit-jupiter-api")\n  testImplementation("org.junit.jupiter:junit-jupiter-params")\n'
                '  testRuntimeOnly("org.junit.jupiter:junit-jupiter-engine")\n  testRuntimeOnly("org.junit.platform:junit-platform-launcher")\n}\n'
                'tasks.test { useJUnitPlatform() }\n')
CALC_J = "package fx;\npublic class Calc {\n  public static int add(int a, int b) { return a + b; }\n}\n"
CALC_J_STUB = ("package fx;\npublic class Calc {\n  public static int add(int a, int b) { return a + b; }\n"
               "  public static int mul(int a, int b) { return 0; }\n}\n")
CALC_J_REAL = CALC_J_STUB.replace("return 0;", "return a * b;")
JT = "package fx;\nimport org.junit.jupiter.api.*;\nimport static org.junit.jupiter.api.Assertions.*;\n"


def jtest(cls, *methods):
    """A test class: (name, body) is a @Test method; ("@", text) is raw member text."""
    return JT + "class %s {\n%s}\n" % (cls, "".join("  %s\n" % b if n == "@" else "  @Test void %s() { %s }\n" % (n, b) for n, b in methods))


MUL_RED = {"src/main/java/fx/Calc.java": CALC_J_STUB, "src/test/java/fx/MulTest.java": jtest("MulTest", ("mul", "assertEquals(6, Calc.mul(2, 3));"))}


class GrBase(Base):
    def setUp(self):
        super().setUp()
        self.gradle = find_gradle()
        if not self.gradle:
            self.fail("no gradle found, so the gradle adapter is not being tested: set CHECK_TDD_GRADLE to a gradle binary (a skip would hide it)")

    def gr_base(self):
        return self.fx.commit("init", {"settings.gradle.kts": 'rootProject.name = "fx"\n', "build.gradle.kts": GRADLE_BUILD,
                                       "src/main/java/fx/Calc.java": CALC_J,
                                       "src/test/java/fx/CalcTest.java": jtest("CalcTest", ("add", "assertEquals(3, Calc.add(1, 2));"))})

    def check_gr(self, base, *extra):
        return self.check(base, "--adapter", "gradle", "--gradle", self.gradle, "--gradle-arg=--offline", *extra)

    def last_gr(self, base, *extra):
        rc, commits, _ = self.check_gr(base, *extra)
        self.assertTrue(commits, "no commits reported (rc=%s)" % rc)
        return rc, commits[-1]

    def red_with(self, body, stub=True):
        b = self.gr_base()
        files = {"src/test/java/fx/MulTest.java": jtest("MulTest", ("mul", body))}
        if stub:
            files["src/main/java/fx/Calc.java"] = CALC_J_STUB
        self.fx.commit("T-1: RED. mul", files)
        return self.last_gr(b)[1]


class JunitXmlParser(unittest.TestCase):
    def parse(self, body):
        return ct.parse_junit_xml(['<testsuite name="fx.T" tests="1">%s</testsuite>' % body])

    def test_a_passing_case(self):
        self.assertEqual(self.parse('<testcase name="a()" classname="fx.T" time="0.1"/>'), {"fx.T::a()": {"s": "pass"}})

    def test_a_failure_element_is_an_assertion_and_an_error_element_is_not(self):
        t = self.parse('<testcase name="a()" classname="fx.T"><failure message="expected: 1" type="org.opentest4j.AssertionFailedError">x</failure></testcase>'
                       '<testcase name="b()" classname="fx.T"><error message="boom" type="java.lang.IllegalStateException">x</error></testcase>')
        self.assertEqual((t.get("fx.T::a()", {}).get("s"), t.get("fx.T::a()", {}).get("k")), ("fail", "assertion"))
        self.assertEqual((t.get("fx.T::b()", {}).get("s"), t.get("fx.T::b()", {}).get("k")), ("fail", "error"))

    def test_the_type_decides_when_a_failure_element_names_a_plain_exception(self):
        t = self.parse('<testcase name="a()" classname="fx.T"><failure message="m" type="java.lang.NullPointerException">x</failure></testcase>')
        self.assertEqual(t.get("fx.T::a()", {}).get("k"), "error")

    def test_assertion_error_and_junit_subclasses_are_assertions(self):
        for ty in ("java.lang.AssertionError", "org.opentest4j.AssertionFailedError", "org.opentest4j.MultipleFailuresError",
                   "org.junit.ComparisonFailure", "junit.framework.AssertionFailedError", "org.junit.ComparisonFailure"):
            t = self.parse('<testcase name="a()" classname="fx.T"><failure message="m" type="%s">x</failure></testcase>' % ty)
            self.assertEqual(t.get("fx.T::a()", {}).get("k"), "assertion", ty)

    def test_a_failure_of_an_unknown_type_is_an_error_not_an_assertion(self):
        # Gradle writes every failed test as <failure>, never <error>: only the type says what it is
        for ty in ("fx.MulTest$MyEx", "dev.badkraft.anvil.AnvilWriterException", "dev.badkraft.anvil.AnvilNativeCallException",
                   "org.junit.jupiter.api.extension.ParameterResolutionException", "org.junit.platform.commons.PreconditionViolationException",
                   "java.lang.IllegalStateException", ""):
            t = self.parse('<testcase name="a()" classname="fx.T"><failure message="m" type="%s">x</failure></testcase>' % ty)
            self.assertEqual(t.get("fx.T::a()", {}).get("k"), "error", ty)

    def test_known_assertion_types_and_assertion_suffixes_are_assertions(self):
        for ty in ("org.assertj.core.error.AssertJMultipleFailuresError", "org.hamcrest.MatcherAssert$AssertionError", "com.acme.CustomAssertionError",
                   "com.acme.MismatchAssertionFailedError", "org.junit.ComparisonFailure", "org.opentest4j.MultipleFailuresError"):
            t = self.parse('<testcase name="a()" classname="fx.T"><failure message="m" type="%s">x</failure></testcase>' % ty)
            self.assertEqual(t.get("fx.T::a()", {}).get("k"), "assertion", ty)

    def test_a_skipped_case_is_a_skip_never_a_pass(self):
        self.assertEqual(self.parse('<testcase name="a()" classname="fx.T"><skipped/></testcase>'), {"fx.T::a()": {"s": "skip"}})

    def test_a_failure_wins_over_a_repeated_pass(self):
        t = self.parse('<testcase name="a()" classname="fx.T"/><testcase name="a()" classname="fx.T"><error type="java.io.IOException"/></testcase>')
        self.assertEqual(t.get("fx.T::a()", {}).get("s"), "fail")
        t = self.parse('<testcase name="a()" classname="fx.T"><error type="java.io.IOException"/></testcase><testcase name="a()" classname="fx.T"/>')
        self.assertEqual(t.get("fx.T::a()", {}).get("s"), "fail")

    def test_malformed_xml_is_skipped_not_fatal(self):
        self.assertEqual(ct.parse_junit_xml(["<testsuite", '<testsuite><testcase name="a()" classname="fx.T"/></testsuite>']),
                         {"fx.T::a()": {"s": "pass"}})

    def test_the_message_names_the_type_once(self):
        both = self.parse('<testcase name="a()" classname="fx.T"><failure message="org.opentest4j.AssertionFailedError: expected: 1" type="org.opentest4j.AssertionFailedError"/></testcase>')
        self.assertEqual(both["fx.T::a()"]["m"], "org.opentest4j.AssertionFailedError: expected: 1")
        bare = self.parse('<testcase name="a()" classname="fx.T"><error message="boom" type="java.lang.IllegalStateException"/></testcase>')
        self.assertEqual(bare["fx.T::a()"]["m"], "java.lang.IllegalStateException: boom")



class GradleAdapterPaths(unittest.TestCase):
    def test_classifies_main_test_and_the_vendored_pin(self):
        a = ct.GradleAdapter()
        want = {"src/main/java/a/B.java": (False, True, False), "src/test/java/a/BTest.java": (True, False, False),
                "src/test/resources/x.aml": (True, False, False), "vendor/anvil": (False, True, True),
                "build.gradle.kts": (False, False, False), "docs/x.md": (False, False, False),
                "src/harness/java/a/Run.java": (False, True, False), "src/testFixtures/java/a/F.java": (False, True, False),
                "src/test/java/a/Support.java": (True, False, False), "src/main/resources/x": (False, True, False), "README.md": (False, False, False)}
        self.assertEqual({p: (a.is_test(p), a.is_product(p), a.is_input(p)) for p in want}, want)

    def test_a_display_named_test_may_be_called_by_its_simple_class(self):
        # parameterised, dynamic and @DisplayName tests are reported by display name: the method is not in the XML
        for tid in ("fx.MulTest::case 2, 6", "fx.MulTest::[1] 2, 6", "dev.badkraft.anvil.VtableDriftTests::Error declares the members of anvil_error_i",
                    "dev.badkraft.anvil.ErrorSourceTests::a_missing_include_names_the_document_that_holds_it(Path)"):
            simple = tid.split("::")[0].rsplit(".", 1)[-1]
            n = ct.test_names(tid)
            self.assertIn(simple, n, tid)
            self.assertIn(tid.split("::")[0], n, tid)
            self.assertIn(tid, n, tid)

    def test_two_display_names_are_joined_back_when_they_hold_a_comma(self):
        tests = {"fx.MulTest::[1] 2, 6": {"s": "pass"}, "fx.MulTest::[2] 3, 9": {"s": "pass"}}
        self.assertEqual(ct.join_names(["[1] 2", "6", "MulTest"], tests), ["[1] 2, 6", "MulTest"])

    def test_the_names_a_test_may_be_called_by(self):
        n = ct.test_names("dev.x.FooTest::bar()")
        for want in ("dev.x.FooTest::bar()", "dev.x.FooTest", "FooTest", "bar()", "bar", "FooTest::bar()"):
            self.assertIn(want, n)
        self.assertNotIn("Foo", n)


class PickGradleAdapter(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(prefix="ctdd-pickgr-")
        self.addCleanup(shutil.rmtree, self.d, True)

    def touch(self, *paths):
        for p in paths:
            full = os.path.join(self.d, p)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            open(full, "w").close()

    def picked(self, changed, name="auto"):
        try:
            return ct.pick_adapter(self.d, name, changed).name
        except SystemExit as e:
            return str(e)

    def test_a_build_file_with_src_test_picks_gradle(self):
        for build in ("build.gradle.kts", "build.gradle"):
            shutil.rmtree(self.d)
            os.makedirs(self.d)
            self.touch(build, "src/test/java/T.java")
            self.assertEqual(self.picked(["src/main/java/A.java"]), "gradle", build)
            self.assertEqual(self.picked(None), "gradle", build)

    def test_a_build_file_without_src_test_picks_nothing(self):
        self.touch("build.gradle.kts", "src/main/java/A.java")
        self.assertIn("cannot pick", self.picked(None))

    def test_src_test_without_a_build_file_picks_nothing(self):
        self.touch("src/test/java/T.java")
        self.assertIn("cannot pick", self.picked(None))

    def test_a_package_json_repo_stays_node_and_a_test_unit_repo_stays_native(self):
        self.touch("build.gradle.kts", "src/test/java/T.java", "package.json")
        self.assertEqual(self.picked(None), "node")
        os.remove(os.path.join(self.d, "package.json"))
        os.remove(os.path.join(self.d, "build.gradle.kts"))
        self.touch("test/unit/x.c")
        self.assertEqual(self.picked(["src/a.c"]), "native")

    def test_detection_reads_the_tree_of_the_head_commit(self):
        fx = Fixture()
        self.addCleanup(fx.cleanup)
        h = fx.commit("init", {"build.gradle": "", "src/test/java/T.java": ""})
        self.assertEqual(ct.detect_adapter(fx.dir, ["x"], h), "gradle")

    def test_an_explicit_node_name_is_refused_for_a_gradle_repo(self):
        self.touch("build.gradle.kts", "src/test/java/T.java")
        self.assertIn("contradicts", self.picked(None, "node"))


class GradleCacheKey(unittest.TestCase):
    class O:
        gradle = "/a/gradle"
        gradle_arg = []
        gradle_task = "test"

    def test_the_binary_the_arguments_and_the_task_are_in_the_key(self):
        k = ct.cache_key("gradle", "abc", self.O)
        for attr, val in (("gradle", "/b/gradle"), ("gradle_arg", ["--offline"]), ("gradle_task", "integrationTest")):
            o = type("O2", (self.O,), {attr: val})
            self.assertNotEqual(k, ct.cache_key("gradle", "abc", o), attr)


    def test_the_toolchain_environment_is_in_the_key(self):
        env = {k: v for k, v in os.environ.items() if k not in ("JAVA_HOME", "GRADLE_OPTS", "GRADLE_USER_HOME")}
        with mock.patch.dict(os.environ, env, clear=True):
            k = ct.cache_key("gradle", "abc", self.O)
            for var in ("JAVA_HOME", "GRADLE_OPTS", "GRADLE_USER_HOME"):
                with mock.patch.dict(os.environ, {var: "/x/" + var}):
                    self.assertNotEqual(k, ct.cache_key("gradle", "abc", self.O), var)


class GradleRunOutcomes(unittest.TestCase):
    """What a gradle run that did not end in test reports is worth: a compile failure is deterministic and is cached as a build
    failure; a killed process or a network failure says nothing about the commit and is not cached (ran False)."""

    class O:
        gradle = None
        gradle_arg = []
        gradle_task = "test"
        run_timeout = 60

    def run_script(self, script):
        d = tempfile.mkdtemp(prefix="ctdd-fakegr-")
        self.addCleanup(shutil.rmtree, d, True)
        fake = os.path.join(d, "gradle")
        with open(fake, "w") as f:
            f.write("#!/bin/sh\n" + script + "\n")
        os.chmod(fake, 0o755)
        work = os.path.join(d, "work")
        os.makedirs(work)
        o = type("O2", (self.O,), {"gradle": fake})
        return ct.GradleAdapter().run(work, o)

    def test_a_compile_failure_is_a_cached_build_failure(self):
        res = self.run_script("echo 'error: cannot find symbol' >&2; exit 1")
        self.assertEqual((res["ran"], res["tests"].get("<build>", {}).get("k")), (True, "build"), res)

    def test_a_killed_gradle_is_not_a_verdict(self):
        for script in ("exit 137", "kill -9 $$", "exit 143"):
            res = self.run_script(script)
            self.assertEqual((res["ran"], res["tests"]), (False, {}), (script, res))

    def test_a_daemon_that_disappeared_is_not_a_verdict(self):
        # the OOM killer takes the Gradle daemon mid-test: rc 1 and this text, and nothing about the commit
        for text in ("Gradle build daemon disappeared unexpectedly (it may have been killed or may have crashed)",
                     "FAILURE: Build failed with an exception.\n* What went wrong:\nGradle build daemon disappeared unexpectedly (it may have been killed or may have crashed)"):
            res = self.run_script("printf '%s\\n' '" + text + "' >&2; exit 1")
            self.assertEqual((res["ran"], res["tests"]), (False, {}), (text, res))

    def test_a_network_failure_is_not_a_verdict(self):
        for text in ("java.net.UnknownHostException: services.gradle.org", "Could not GET 'https://repo.maven.apache.org/x'. Connection refused",
                     "Read timed out"):
            res = self.run_script("echo '%s' >&2; exit 1" % text)
            self.assertEqual((res["ran"], res["tests"]), (False, {}), (text, res))


class GradleSetup(GrBase):
    def test_a_missing_gradle_binary_is_a_setup_error(self):
        b = self.gr_base()
        self.fx.commit("T-1: REFACTOR. x", {"src/main/java/fx/Calc.java": CALC_J + "// c\n"})
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check(b, "--adapter", "gradle", "--gradle", "/nonexistent/gradle")
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("gradle", err.getvalue())

    def test_the_repos_wrapper_is_used_when_it_has_one(self):
        self.fx.commit("wrapper", {"gradlew": '#!/bin/sh\nexec %s "$@"\n' % self.gradle})
        b = self.gr_base()
        self.fx.commit("T-1: REFACTOR. x", {"src/main/java/fx/Calc.java": CALC_J + "// c\n"})
        rc, commits, _ = self.check(b, "--adapter", "gradle", "--gradle", "/nonexistent/gradle", "--gradle-arg=--offline")
        self.assertEqual((rc, [c["status"] for c in commits]), (0, ["PASS"]), commits)  # --gradle does not exist: only the wrapper can have run the suite


class GradleSuite(GrBase):
    def test_a_green_may_name_a_parameterised_test_by_its_class(self):
        b = self.gr_base()
        param = ("package fx;\nimport org.junit.jupiter.params.ParameterizedTest;\nimport org.junit.jupiter.params.provider.CsvSource;\n"
                 "import static org.junit.jupiter.api.Assertions.*;\nclass MulTest {\n  @ParameterizedTest @CsvSource({\"2,3,6\", \"3,3,9\"})\n"
                 "  void mul(int a, int b, int e) { assertEquals(e, Calc.mul(a, b)); }\n}\n")
        self.fx.commit("T-1: RED. mul", {"src/main/java/fx/Calc.java": CALC_J_STUB, "src/test/java/fx/MulTest.java": param})
        self.fx.commit("T-1: GREEN. mul [tests: MulTest]", {"src/main/java/fx/Calc.java": CALC_J_REAL})
        rc, rec = self.last_gr(b)
        self.assertEqual((rec["status"], rec["data"]["flipped"]), ("PASS", 2), rec)

    def test_a_green_that_edits_an_unrelated_test_file_fails(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", MUL_RED)
        weak = jtest("CalcTest", ("add", "assertEquals(3, 3);"))
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": CALC_J_REAL, "src/test/java/fx/CalcTest.java": weak})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("GREEN changes test file(s): src/test/java/fx/CalcTest.java", " | ".join(rec["reasons"]))

    def test_a_green_that_adds_a_test_support_file_fails_too(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", MUL_RED)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": CALC_J_REAL, "src/test/java/fx/Support.java": "package fx;\nclass Support {}\n"})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("GREEN changes test file(s)", " | ".join(rec["reasons"]))

    def test_the_gradle_adapter_is_strict_about_test_files_in_a_green_and_the_others_are_not(self):
        self.assertEqual({n: getattr(a, "strict_green_tests", None) for n, a in ((n, c()) for n, c in ct.ADAPTERS.items())},
                         {"node": False, "native": False, "python": False, "pypackage": False, "gradle": True, "dotnet": True})

    CALC_READY = ("package fx;\npublic class Calc {\n  public static boolean enabled() { return %s; }\n"
                  "  public static int add(int a, int b) { return a + b; }\n  public static int mul(int a, int b) { return %s; }\n}\n")
    ADD_ASSUMING = jtest("CalcTest", ("add", "Assumptions.assumeTrue(Calc.enabled()); assertEquals(3, Calc.add(1, 2));"))

    def skip_base(self):
        return self.fx.commit("init", {"settings.gradle.kts": 'rootProject.name = "fx"\n', "build.gradle.kts": GRADLE_BUILD,
                                       "src/main/java/fx/Calc.java": self.CALC_READY % ("true", "0"),
                                       "src/test/java/fx/CalcTest.java": self.ADD_ASSUMING})

    def test_a_green_that_turns_a_passing_test_into_a_skipped_one_fails(self):
        b = self.skip_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": jtest("MulTest", ("mul", "assertEquals(6, Calc.mul(2, 3));"))})
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": self.CALC_READY % ("false", "a * b")})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("are skipped", " | ".join(rec["reasons"]))
        self.assertEqual(rec["data"]["regressed"], 1, rec)

    def test_a_green_that_keeps_the_other_tests_running_still_passes(self):
        b = self.skip_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": jtest("MulTest", ("mul", "assertEquals(6, Calc.mul(2, 3));"))})
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": self.CALC_READY % ("true", "a * b")})
        rc, rec = self.last_gr(b)
        self.assertEqual((rec["status"], rc), ("PASS", 0), rec)

    def test_a_red_that_asserts_is_a_genuine_red(self):
        rec = self.red_with("assertEquals(6, Calc.mul(2, 3));")
        self.assertEqual((rec["status"], rec["data"]["newly_failing"]), ("PASS", 1), rec)

    def test_a_red_that_throws_an_exception_is_not_a_red(self):
        rec = self.red_with("throw new IllegalStateException(\"boom\");")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_red_that_dereferences_null_is_not_a_red(self):
        rec = self.red_with("String s = null; s.length();")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("(error)", " | ".join(rec["reasons"]))

    def test_a_red_that_does_not_compile_is_not_a_red(self):
        rec = self.red_with("assertEquals(6, Calc.nope(2, 3));", stub=False)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (build)", " | ".join(rec["reasons"]))

    def test_a_red_with_a_missing_class_is_not_a_red(self):
        rec = self.red_with("assertEquals(6, new Missing().mul(2, 3));")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("(build)", " | ".join(rec["reasons"]))

    def test_a_custom_runtime_exception_is_not_a_red(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": jtest(
            "MulTest", ("@", "static class MyEx extends RuntimeException {}"), ("mul", "throw new MyEx();"))})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_custom_checked_exception_is_not_a_red(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": jtest(
            "MulTest", ("@", "static class MyChecked extends Exception {}"), ("@", "@Test void mul() throws Exception { throw new MyChecked(); }"))})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_junit_infrastructure_exception_is_not_a_red(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": jtest("MulTest", ("@", "@Test void mul(int unresolved) { }"))})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_plain_assertion_error_is_an_assertion(self):
        rec = self.red_with("throw new AssertionError(\"no\");")
        self.assertEqual(rec["status"], "PASS", rec)

    def test_an_assertall_failure_is_an_assertion(self):
        rec = self.red_with("assertAll(() -> assertEquals(6, Calc.mul(2, 3)), () -> assertEquals(1, Calc.mul(1, 2)));")
        self.assertEqual(rec["status"], "PASS", rec)

    def test_a_failing_beforeall_is_an_error(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": jtest(
            "MulTest", ("@", "@BeforeAll static void up() { throw new IllegalStateException(\"setup\"); }"), ("mul", "assertEquals(0, Calc.add(0, 0));"))})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def conf_base(self):
        build = GRADLE_BUILD + ('tasks.register<Test>("conformance") {\n  useJUnitPlatform()\n  testClassesDirs = sourceSets.test.get().output.classesDirs\n'
                                '  classpath = sourceSets.test.get().runtimeClasspath\n  filter { includeTestsMatching("fx.ConfTest"); isFailOnNoMatchingTests = false }\n}\n'
                                'tasks.test { filter { excludeTestsMatching("fx.ConfTest") }; finalizedBy("conformance") }\n')
        return self.fx.commit("init", {"settings.gradle.kts": 'rootProject.name = "fx"\n', "build.gradle.kts": build,
                                       "src/main/java/fx/Calc.java": CALC_J_STUB,
                                       "src/test/java/fx/CalcTest.java": jtest("CalcTest", ("add", "assertEquals(3, Calc.add(1, 2));"))})

    def test_the_results_of_every_test_task_are_read(self):
        b = self.conf_base()
        self.fx.commit("T-1: RED. conf", {"src/test/java/fx/ConfTest.java": jtest("ConfTest", ("mul", "assertEquals(6, Calc.mul(2, 3));"))})
        rc, rec = self.last_gr(b)
        self.assertEqual((rec["status"], rec["data"]["newly_failing"]), ("PASS", 1), rec)

    def test_an_error_in_another_test_task_is_not_a_red(self):
        b = self.conf_base()
        self.fx.commit("T-1: RED. conf", {"src/test/java/fx/ConfTest.java": jtest("ConfTest", ("mul", "throw new IllegalStateException(\"x\");"))})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_harness_source_set_is_product_in_a_red(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": jtest("MulTest", ("mul", "fail();")), "src/harness/notes.txt": "stub\n"})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "PASS", rec)
        self.assertIn("product code changed (1 lines)", " | ".join(rec["notes"]))

    def test_a_green_that_changes_a_harness_source_set_counts_it_as_product_diff(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", MUL_RED)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": CALC_J_REAL, "src/harness/run.txt": "".join("line %d\n" % i for i in range(20))})
        rc, rec = self.last_gr(b, "--max-green-lines", "10")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("product diff of", " | ".join(rec["reasons"]))
        self.assertNotIn("open RED changed", " | ".join(rec["reasons"]))

    def test_a_green_that_changes_a_harness_file_of_an_open_red_is_allowed(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", dict(MUL_RED, **{"src/harness/run.txt": "stub\n"}))
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": CALC_J_REAL, "src/harness/run.txt": "real\n"})
        rc, rec = self.last_gr(b)
        self.assertEqual((rec["status"], rc), ("PASS", 0), rec)

    def test_a_green_flips_its_named_test(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", MUL_RED)
        self.fx.commit("T-1: GREEN. mul [tests: MulTest::mul()]", {"src/main/java/fx/Calc.java": CALC_J_REAL})
        rc, rec = self.last_gr(b)
        self.assertEqual((rec["status"], rc, rec["data"]["flipped"]), ("PASS", 0, 1), rec)

    def test_a_green_may_name_the_method_or_the_class(self):
        for name in ("mul", "MulTest", "fx.MulTest"):
            self.fx.cleanup()
            self.fx = Fixture()
            b = self.gr_base()
            self.fx.commit("T-1: RED. mul", MUL_RED)
            self.fx.commit("T-1: GREEN. mul [tests: %s]" % name, {"src/main/java/fx/Calc.java": CALC_J_REAL})
            rc, rec = self.last_gr(b)
            self.assertEqual((rec["status"], rc), ("PASS", 0), (name, rec))

    def test_a_green_that_breaks_a_passing_test_fails(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", MUL_RED)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": CALC_J_REAL.replace("a + b", "a - b")})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("passed at the parent fail", " | ".join(rec["reasons"]))

    def test_a_green_that_leaves_the_tests_not_compiling_fails(self):
        b = self.gr_base()
        self.fx.commit("T-1: RED. mul", MUL_RED)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": CALC_J_REAL.replace("mul", "times")})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)

    def enabled_base(self):
        return self.fx.commit("init", {"settings.gradle.kts": 'rootProject.name = "fx"\n', "build.gradle.kts": GRADLE_BUILD,
                                       "src/main/java/fx/Calc.java": self.CALC_READY % ("true", "0"),
                                       "src/test/java/fx/CalcTest.java": jtest("CalcTest", ("add", "assertEquals(3, Calc.add(1, 2));"))})

    ASSUMING_MUL = jtest("MulTest", ("mul", "Assumptions.assumeTrue(Calc.enabled()); assertEquals(6, Calc.mul(2, 3));"))

    def test_a_skipped_test_is_not_a_pass_so_a_green_cannot_flip_to_it(self):
        # the GREEN touches only product code: enabled() turns false, the RED's test is skipped by its own assumption.
        # Under the mutation "a skipped test counts as a pass" it would flip and this GREEN would pass.
        b = self.enabled_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": self.ASSUMING_MUL})
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/main/java/fx/Calc.java": self.CALC_READY % ("false", "0")})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        reasons = " | ".join(rec["reasons"])
        self.assertIn("named test(s) did not flip", reasons)
        self.assertIn("no test that failed at the parent passes now", reasons)
        self.assertEqual(rec["data"]["flipped"], 0, rec)

    def test_a_red_whose_only_new_test_is_skipped_has_no_newly_failing_test_and_reports_the_skip(self):
        b = self.enabled_base()
        skipped = jtest("MulTest", ("mul", "Assumptions.assumeTrue(false); fail();"))
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": skipped})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("no test newly fails", " | ".join(rec["reasons"]))
        self.assertEqual(rec["data"].get("skipped"), 1, rec)
        self.assertIn("1 test(s) skipped", " | ".join(rec["notes"] + rec["reasons"]))

    def test_a_disabled_test_is_reported_as_skipped_too(self):
        b = self.enabled_base()
        self.fx.commit("T-1: RED. mul", {"src/test/java/fx/MulTest.java": jtest("MulTest", ("mul", "fail();")).replace("@Test", "@Test @Disabled")})
        rc, rec = self.last_gr(b)
        self.assertEqual(rec["data"].get("skipped"), 1, rec)

    def test_the_users_checkout_is_untouched(self):
        self.red_with("assertEquals(6, Calc.mul(2, 3));")
        self.assertFalse(os.path.exists(os.path.join(self.fx.dir, "build")))
        self.assertFalse(os.path.exists(os.path.join(self.fx.dir, ".gradle")))

    def test_a_second_run_is_served_from_the_cache(self):
        b = self.gr_base()
        self.fx.commit("T-1: REFACTOR. x", {"src/main/java/fx/Calc.java": CALC_J + "// c\n"})
        _, _, s1 = self.check_gr(b)
        _, _, s2 = self.check_gr(b)
        self.assertEqual((s1["suite_runs"] > 0, s2["suite_runs"], s2["cache_hits"] > 0), (True, 0, True), (s1, s2))


INFLATE_STUB = "exports.add = (a, b) => a + b;\nexports.inflate = () => 0;\n"
INFLATE_REAL = "exports.add = (a, b) => a + b;\nexports.inflate = (n) => n * 2;\n"
ROW_A_WRONG = case("row_a", "assert.throws(() => lib.inflate(-1));")
ROW_B_WRONG = case("row_b", "assert.throws(() => lib.inflate(-2));")
ROW_C = case("row_c", "assert.strictEqual(lib.inflate(2), 4);")
ROW_A_RIGHT = case("row_a", "assert.strictEqual(lib.inflate(-1), -2);")
ROW_B_RIGHT = case("row_b", "assert.strictEqual(lib.inflate(-2), -4);")
ROWS = "test/rows.test.js"
CORRECT_BODY = "Reason: the repo owner ruled that a negative inflate value is valid."


def rows_then(fx):
    """The BlockWork shape: a RED whose rows a and b are wrong (they expect a throw) and c is right; a GREEN flips c.
    Rows a and b stay pending in the open RED."""
    b = fx.base()
    fx.commit("T-1: RED. inflate rows", {"src/lib.js": INFLATE_STUB, ROWS: TESTJS + ROW_A_WRONG + ROW_B_WRONG + ROW_C})
    fx.commit("T-1: GREEN. inflate [tests: row_c]", {"src/lib.js": INFLATE_REAL})
    return b


class CorrectionParse(unittest.TestCase):
    def test_names_and_reason(self):
        c = ct.parse_correction("T-1: RED. fix [corrects: a, b @[x]]\n\nReason: owner ruled\n")
        self.assertEqual((c["names"], c["reason"]), (["a", "b @[x]"], "owner ruled"))

    def test_no_tag_no_names(self):
        c = ct.parse_correction("T-1: RED. x [tests: a]\n\nReason: nothing\n")
        self.assertEqual(c["names"], [])

    def test_a_tag_in_earlier_prose_is_not_read(self):
        c = ct.parse_correction("T-1: RED. x\n\nprose [corrects: a] more\n\nReason: r\n")
        self.assertEqual(c["names"], [])

    def test_the_subject_and_the_trailer_paragraphs_are_read(self):
        c = ct.parse_correction("T-1: RED. x [corrects: a]\n\nprose\n\nReason: r\n\nCo-Authored-By: A <a@b.c>\n")
        self.assertEqual((c["names"], c["reason"]), (["a"], "r"))

    def test_tag_without_reason(self):
        c = ct.parse_correction("T-1: RED. x [corrects: a]\n\nsome words, no label\n")
        self.assertEqual((c["names"], c["reason"]), (["a"], ""))


class CorrectionDotnet(unittest.TestCase):
    """judge() on the dotnet adapter's ids: a correction names a test as Class.Method, as `[tests: ...]` does."""

    def judge(self, names, adapter="dotnet"):
        parent = {"ran": True, "tests": {"Fx.T::Add": {"s": "fail", "k": "assertion"}, "Fx.T::Sub": {"s": "pass"}}}
        cur = {"ran": True, "tests": {"Fx.T::Add": {"s": "pass"}, "Fx.T::Sub": {"s": "pass"}}}
        facts = {"sha": "b" * 40, "test_files": ["test/T.cs"], "input_files": [], "product_files": [], "product_lines": 0, "adapter": adapter,
                 "correction": {"names": names, "reason": "the owner ruled"}, "added_files": set(), "named": []}
        state = {"open_reds": [{"sha": "a" * 40, "files": {"test/T.cs"}, "pending": {"Fx.T::Add"}}]}
        return ct.judge("RED", parent, cur, facts, state, type("O", (), {"lenient_tests": False, "batch_limit": 10, "max_green_lines": 150}))

    def test_a_class_dot_method_name_corrects_a_dotnet_test(self):
        reasons, notes, data = self.judge(["T.Add"])
        self.assertEqual(reasons, [])
        self.assertEqual(data.get("corrected"), ["Fx.T::Add"])

    def test_the_dotnet_alias_is_for_the_dotnet_adapter_only(self):
        reasons, _, _ = self.judge(["T.Add"], adapter="gradle")
        self.assertIn("not a pending test", " ".join(reasons))


class CorrectingRed(Base):
    def correct(self, rows=(ROW_A_RIGHT, ROW_B_RIGHT, ROW_C), tag="[corrects: row_a, row_b]", body=CORRECT_BODY, kind="RED", extra=None):
        files = {ROWS: TESTJS + "".join(rows)}
        files.update(extra or {})
        return self.fx.commit("T-1: %s. fix the rows %s" % (kind, tag), files, body)

    def test_the_correction_passes_and_is_reported(self):
        b = rows_then(self.fx)
        self.correct()
        rec = self.assertPasses(b)
        self.assertEqual(rec["kind"], "RED")
        self.assertEqual(len(rec["data"].get("corrected", [])), 2)
        notes = " ".join(rec["notes"])
        self.assertIn("corrects 2", notes)
        self.assertIn("row_a", notes)
        self.assertIn("row_b", notes)
        self.assertIn("owner ruled", notes)

    def test_without_the_trailer_it_fails_as_before(self):
        b = rows_then(self.fx)
        self.correct(tag="", body="")
        self.assertFails(b, "RED weakens an open RED")

    def test_a_wrong_name_fails(self):
        b = rows_then(self.fx)
        self.correct(tag="[corrects: row_a, row_zz]")
        self.assertFails(b, "not a pending test of an open RED: row_zz")

    def test_naming_a_passing_test_that_is_not_pending_fails(self):
        b = rows_then(self.fx)
        self.correct(tag="[corrects: row_a, row_b, row_c]")
        self.assertFails(b, "not a pending test of an open RED: row_c")

    def test_a_correction_without_a_reason_fails(self):
        b = rows_then(self.fx)
        self.correct(body="the owner said so")
        self.assertFails(b, "[corrects: ...] needs a Reason:")

    def test_a_pending_test_that_is_not_named_still_weakens(self):
        b = rows_then(self.fx)
        self.correct(tag="[corrects: row_a]")
        rec = self.assertFails(b, "RED weakens an open RED")
        self.assertIn("row_b", " ".join(rec["reasons"]))
        self.assertNotIn("row_a", " ".join(rec["reasons"]))

    def test_a_named_test_may_be_removed(self):
        b = rows_then(self.fx)
        self.correct(rows=(ROW_B_RIGHT, ROW_C), tag="[corrects: row_a, row_b]")
        self.assertPasses(b)

    def test_a_named_test_may_be_renamed(self):
        b = rows_then(self.fx)
        renamed = case("row_a_negative", "assert.strictEqual(lib.inflate(-1), -2);")
        self.correct(rows=(renamed, ROW_B_RIGHT, ROW_C))
        self.assertPasses(b)

    def test_a_named_test_that_still_fails_is_not_a_correction(self):
        b = rows_then(self.fx)
        still_wrong = case("row_a", "assert.strictEqual(lib.inflate(-1), 99);")
        self.correct(rows=(still_wrong, ROW_B_RIGHT, ROW_C))
        rec = self.assertFails(b, "still fail")
        self.assertIn("row_a", " ".join(rec["reasons"]))
        self.assertNotIn("row_b", " ".join(rec["reasons"]))

    def test_a_named_test_that_is_unchanged_and_still_failing_is_not_a_correction(self):
        b = rows_then(self.fx)
        self.correct(rows=(ROW_A_WRONG, ROW_B_RIGHT, ROW_C))
        self.assertFails(b, "still fail")

    def test_a_correcting_red_may_add_new_failing_tests(self):
        b = rows_then(self.fx)
        self.correct(extra={"test/new.test.js": TESTJS + case("new", "assert.strictEqual(lib.inflate(1), 3);")})
        rec = self.assertPasses(b)
        self.assertEqual(rec["data"]["newly_failing"], 1)

    def test_a_correcting_red_still_needs_assertion_failures_for_new_tests(self):
        b = rows_then(self.fx)
        self.correct(extra={"test/new.test.js": TESTJS + case("new", "lib.nothere();")})
        self.assertFails(b, "do not fail on an assertion")

    def test_a_red_that_corrects_nothing_keeps_the_old_rule(self):
        b = rows_then(self.fx)
        self.fx.commit("T-1: RED. no change that fails", {ROWS: TESTJS + ROW_A_WRONG + ROW_B_WRONG + ROW_C + case("x", "assert.ok(true);")})
        self.assertFails(b, "no test newly fails")

    def test_a_green_may_not_correct(self):
        b = rows_then(self.fx)
        self.fx.commit("T-1: GREEN. x [corrects: row_a] [tests: row_a]", {"src/lib.js": INFLATE_REAL + "// n\n"}, CORRECT_BODY)
        self.assertFails(b, "[corrects: ...] is only for a RED")

    def test_a_refactor_may_not_correct(self):
        b = rows_then(self.fx)
        self.fx.commit("T-1: REFACTOR. x [corrects: row_a]", {"src/lib.js": INFLATE_REAL + "// n\n"}, CORRECT_BODY)
        self.assertFails(b, "[corrects: ...] is only for a RED")

    def test_a_correction_may_not_weaken_a_passing_test_in_another_file(self):
        b = rows_then(self.fx)
        self.fx.commit("T-1: RED. fix a [corrects: row_a]", {"test/lib.test.js": TESTJS + case("add", "assert.ok(true);")}, CORRECT_BODY)
        self.assertFails(b, "may change only the test files of the pending tests it corrects")

    def test_a_correction_may_not_edit_another_file_of_the_same_open_red(self):
        b = self.fx.base()
        other = case("d", "assert.strictEqual(lib.add(1, 2), 3);") + case("e", "assert.strictEqual(lib.inflate(1), 999);")
        self.fx.commit("T-1: RED. rows and other", {"src/lib.js": INFLATE_STUB, ROWS: TESTJS + ROW_A_WRONG + ROW_B_WRONG + ROW_C,
                                                     "test/other.test.js": TESTJS + other})
        self.fx.commit("T-1: GREEN. inflate [tests: row_c]", {"src/lib.js": INFLATE_REAL})
        weakened = case("d", "assert.ok(true);") + case("e", "assert.strictEqual(lib.inflate(1), 999);")
        self.correct(rows=(ROW_A_RIGHT, ROW_B_WRONG, ROW_C), tag="[corrects: row_a]", extra={"test/other.test.js": TESTJS + weakened})
        rec = self.assertFails(b, "may change only the test files")
        self.assertIn("test/other.test.js", " ".join(rec["reasons"]))

    def test_a_correction_may_not_delete_passing_tests(self):
        b = rows_then(self.fx)
        self.fx.commit("T-1: RED. drop the rows [corrects: row_a, row_b]", {ROWS: None}, CORRECT_BODY)
        self.assertFails(b, "may not remove or fail a passing test")

    def test_a_correction_may_not_make_a_passing_test_fail(self):
        b = rows_then(self.fx)
        broken = case("row_c", "assert.strictEqual(lib.inflate(2), 5);")
        self.correct(rows=(ROW_A_RIGHT, ROW_B_RIGHT, broken))
        self.assertFails(b, "may not remove or fail a passing test")

    def test_a_correction_may_add_a_new_test_file(self):
        b = rows_then(self.fx)
        self.correct(extra={"test/new.test.js": TESTJS + case("new", "assert.strictEqual(lib.inflate(1), 3);")})
        self.assertPasses(b)

    def test_a_file_name_corrects_nothing_when_it_covers_several_tests(self):
        b = rows_then(self.fx)
        self.correct(tag="[corrects: test/rows.test.js]")
        self.assertFails(b, "names 2 pending tests: name each test")

    def test_a_tag_in_earlier_prose_is_not_a_correction(self):
        b = rows_then(self.fx)
        body = "We would write [corrects: row_a, row_b] here, but this is prose.\n\n" + CORRECT_BODY
        self.correct(tag="", body=body)
        self.assertFails(b, "RED weakens an open RED")

    def test_a_reason_in_earlier_prose_does_not_count(self):
        b = rows_then(self.fx)
        body = "Reason: said once, long ago.\n\nMore prose.\n\nOther words.\n\nCo-Authored-By: A <a@example.org>"
        self.correct(body=body)
        self.assertFails(b, "needs a Reason:")

    def test_the_trailer_paragraph_before_an_attribution_line_counts(self):
        b = rows_then(self.fx)
        self.correct(body="Prose.\n\n" + CORRECT_BODY + "\n\nCo-Authored-By: A <a@example.org>")
        self.assertPasses(b)

    def test_the_pass_record_lists_the_corrections(self):
        b = rows_then(self.fx)
        head = self.correct()
        rc, _, _ = self.check(b)
        self.assertEqual(rc, 0)
        common = self.fx.run("rev-parse", "--path-format=absolute", "--git-common-dir").strip()
        with open(os.path.join(common, "check-tdd", "pass", head + ".json")) as f:
            rec = json.load(f)
        self.assertEqual(len(rec.get("corrections", [])), 1)
        c = rec["corrections"][0]
        self.assertEqual(c["sha"], head[:7])
        self.assertEqual(len(c["tests"]), 2)
        self.assertIn("owner ruled", c["reason"])

    def test_a_record_without_corrections_has_an_empty_list(self):
        b = self.fx.base()
        self.fx.commit("T-1: REFACTOR. add", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})
        head = self.fx.run("rev-parse", "HEAD").strip()
        self.check(b)
        common = self.fx.run("rev-parse", "--path-format=absolute", "--git-common-dir").strip()
        with open(os.path.join(common, "check-tdd", "pass", head + ".json")) as f:
            self.assertEqual(json.load(f).get("corrections"), [])


class EnablingParse(unittest.TestCase):
    def test_the_enabling_tag_and_reason_are_read_from_the_subject_and_the_trailer(self):
        e = ct.parse_enabling("T-1: GREEN. switch on [enabling] [tests: a]\n\nprose\n\nReason: one real component\n\nCo-Authored-By: A <a@b.c>\n")
        self.assertEqual((e["declared"], e["reason"]), (True, "one real component"))
        e = ct.parse_enabling("T-1: GREEN. switch on [tests: a]\n\nprose\n\nReason: r\n[enabling]\n")
        self.assertEqual((e["declared"], e["reason"]), (True, "r"))

    def test_an_enabling_tag_in_earlier_prose_is_not_read(self):
        e = ct.parse_enabling("T-1: GREEN. switch on [tests: a]\n\nWe would write [enabling] here, but this is prose.\n\nMore.\n\nReason: r\n")
        self.assertEqual((e["declared"], e["reason"]), (False, "r"))
        self.assertEqual(ct.parse_enabling("T-1: GREEN. x [tests: a]\n")["declared"], False)


ENABLING_REASON = "BWS switches the real component on behind its seam; every test document holds every value kind."


class EnablingOpts:
    lenient_tests = False
    batch_limit = 10
    max_green_lines = 150
    max_enabling_lines = 30


def enabling_ids(adapter, n, status):
    """n test ids in the shape of one adapter, all of one file or class, each with the given outcome record."""
    shapes = {"node": "test/rows.test.js > row_%d", "python": "scripts/x/test_rows.py::Rows.test_row_%d",
              "gradle": "com.acme.RowsTest::row_%d()", "dotnet": "Fx.RowsTests::Row%d"}
    return {shapes[adapter] % i: dict(status) for i in range(n)}


def enabling_judge(kind="GREEN", adapter="node", flips=12, lines=20, declared=True, reason=ENABLING_REASON, named=None,
                   test_files=(), regress=False, pending_all=True, opts=EnablingOpts, extra=None):
    """judge() on synthetic ids: `flips` pending tests of an open RED go fail -> pass, one other test stays green."""
    failing = {"s": "fail", "k": "assertion"}
    rows = enabling_ids(adapter, flips, failing)
    keep = {"other.test > keeps": {"s": "pass"}}
    parent = {"ran": True, "tests": dict(rows, **keep)}
    cur = {"ran": True, "tests": dict({t: {"s": "pass"} for t in rows}, **keep)}
    if regress:
        cur["tests"]["other.test > keeps"] = {"s": "fail", "k": "assertion"}
    pending = set(rows) if pending_all else set(sorted(rows)[1:])
    state = {"open_reds": [{"sha": "a" * 40, "files": {"test/rows.test.js"}, "pending": pending}]}
    cover = {"node": "test/rows.test.js", "python": "scripts/x/test_rows.py", "gradle": "RowsTest", "dotnet": "RowsTests"}[adapter]
    facts = {"sha": "b" * 40, "test_files": list(test_files), "input_files": [], "product_files": ["src/lib.js"], "product_lines": lines,
             "adapter": adapter, "named": [cover] if named is None else named, "added_files": set(), "strict_green": False,
             "gate": {"path": None, "exists": False, "verdict": None}, "correction": {"names": [], "reason": ""}, "enabling": {"declared": declared, "reason": reason}}
    facts.update(extra or {})
    return ct.judge(kind, parent, cur, facts, state, opts)


class EnablingJudge(unittest.TestCase):
    def test_an_enabling_green_may_flip_more_than_the_batch_limit(self):
        reasons, notes, data = enabling_judge()
        self.assertEqual(reasons, [])
        self.assertEqual(data["flipped"], 12)
        self.assertEqual(data.get("enabling"), {"flipped": 12, "changed_lines": 20, "reason": ENABLING_REASON})
        text = " ".join(notes)
        self.assertIn("enabling", text)
        self.assertIn("12", text)
        self.assertIn("BWS switches the real component", text)

    def test_an_ordinary_green_keeps_the_batch_limit_and_the_150_line_limit(self):
        reasons, _, _ = enabling_judge(declared=False)
        self.assertIn("batch: 12 tests flipped at once (limit 10)", " ".join(reasons))
        reasons, _, _ = enabling_judge(declared=False, flips=3, lines=150)
        self.assertEqual(reasons, [])
        reasons, _, _ = enabling_judge(declared=False, flips=3, lines=151)
        self.assertIn("product diff of 151 lines (limit 150)", " ".join(reasons))

    def test_enabling_is_only_for_a_green(self):
        for kind in ("RED", "REFACTOR", "PERF"):
            reasons, _, _ = enabling_judge(kind=kind)
            self.assertIn("[enabling] is only for a GREEN commit (a %s may not be enabling)" % kind, " ".join(reasons), kind)

    def test_an_enabling_green_needs_a_reason(self):
        reasons, _, _ = enabling_judge(reason="")
        self.assertIn("[enabling] needs a Reason: line in the commit body", " ".join(reasons))

    def test_an_enabling_green_has_its_own_diff_limit(self):
        reasons, _, _ = enabling_judge(lines=30)
        self.assertEqual(reasons, [])
        reasons, _, _ = enabling_judge(lines=31)
        self.assertIn("enabling: changed lines 31 (limit 30; every non-test file counts, long lines count per 120 chars) for 12 flipped test(s)", " ".join(reasons))
        reasons, _, _ = enabling_judge(lines=100)
        self.assertIn("limit 30", " ".join(reasons))  # the 150 of an ordinary GREEN is not the enabling limit
        looser = type("O", (EnablingOpts,), {"max_enabling_lines": 50})
        self.assertEqual(enabling_judge(lines=50, opts=looser)[0], [])
        self.assertIn("limit 50", " ".join(enabling_judge(lines=51, opts=looser)[0]))

    def test_every_flipped_test_must_have_been_pending_in_an_open_red(self):
        reasons, _, _ = enabling_judge(pending_all=False)
        self.assertIn("enabling: 1 flipped test(s) were not pending in an open RED", " ".join(reasons))

    def test_a_test_that_passed_at_the_parent_may_not_fail(self):
        reasons, _, _ = enabling_judge(regress=True)
        self.assertIn("1 test(s) that passed at the parent fail", " ".join(reasons))

    def test_an_enabling_green_changes_no_test_file(self):
        reasons, _, _ = enabling_judge(test_files=["test/new.test.js"])
        self.assertIn("an enabling GREEN changes no test file: test/new.test.js", " ".join(reasons))

    def test_an_enabling_green_names_a_file_or_a_class_for_every_adapter_form(self):
        forms = {"node": ["test/rows.test.js"], "python": ["scripts/x/test_rows.py"],
                 "gradle": ["RowsTest", "com.acme.RowsTest"], "dotnet": ["RowsTests", "Fx.RowsTests"]}
        for adapter, names in forms.items():
            for name in names:  # a file or a class name covers all twelve tests
                reasons, _, data = enabling_judge(adapter=adapter, named=[name])
                self.assertEqual(reasons, [], (adapter, name))
                self.assertEqual(data["flipped"], 12)
        singles = {"node": "test/rows.test.js > row_3", "python": "scripts/x/test_rows.py::Rows.test_row_3",
                   "gradle": "RowsTest::row_3()", "dotnet": "RowsTests.Row3"}
        for adapter, name in singles.items():  # the form of one test still names one test
            reasons, _, _ = enabling_judge(adapter=adapter, named=[name])
            self.assertIn("batch: 11 test(s) flipped beyond the named", " ".join(reasons), adapter)

    def test_the_named_tests_must_cover_every_flipped_test(self):
        reasons, _, _ = enabling_judge(named=[])
        self.assertIn("no [tests: ...] named", " ".join(reasons))
        reasons, _, _ = enabling_judge(named=["row_1", "row_2"])
        self.assertIn("batch: 10 test(s) flipped beyond the named", " ".join(reasons))
        reasons, _, _ = enabling_judge(named=["test/rows.test.js", "row_nothere"])
        self.assertIn("named test(s) did not flip: row_nothere", " ".join(reasons))


ROWS_N = 12
ROW_ASSERTS = "".join(case("row_%d" % i, "assert.strictEqual(lib.inflate(%d), %d);" % (i, 2 * i)) for i in range(1, ROWS_N + 1))
ENABLE_BODY = "Reason: " + ENABLING_REASON


class EnablingGreen(Base):
    def rows_red(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. inflate rows", {"src/lib.js": INFLATE_STUB, ROWS: TESTJS + ROW_ASSERTS})
        return b

    def enable(self, tag="[enabling] [tests: test/rows.test.js]", body=ENABLE_BODY, product=INFLATE_REAL):
        return self.fx.commit("T-1: GREEN. switch inflate on %s" % tag, {"src/lib.js": product}, body)

    def test_an_enabling_green_flips_twelve_pending_tests_with_a_small_diff(self):
        b = self.rows_red()
        self.enable()
        rec = self.assertPasses(b)
        self.assertEqual(rec["data"]["flipped"], ROWS_N)
        self.assertEqual(rec["data"].get("enabling", {}).get("flipped"), ROWS_N)
        notes = " ".join(rec["notes"])
        self.assertIn("enabling", notes)
        self.assertIn("every test document holds every value kind", notes)

    def test_without_the_enabling_tag_the_same_green_is_a_batch(self):
        b = self.rows_red()
        self.enable(tag="[tests: test/rows.test.js]")
        self.assertFails(b, "batch: 12 tests flipped at once (limit 10)")

    def test_an_enabling_tag_in_earlier_prose_does_not_declare_it(self):
        b = self.rows_red()
        self.enable(tag="[tests: test/rows.test.js]", body="We would write [enabling] here, but this is prose.\n\n" + ENABLE_BODY)
        self.assertFails(b, "batch: 12 tests flipped at once (limit 10)")

    def test_the_option_sets_the_enabling_line_limit(self):
        b = self.rows_red()
        self.enable(product=INFLATE_REAL + "".join("// pad %d\n" % i for i in range(5)))
        self.assertPasses(b)
        self.assertFails(b, "enabling: changed lines", "--max-enabling-lines", "4")

    def test_the_pass_record_lists_the_enabling_commits(self):
        b = self.rows_red()
        head = self.enable()
        rc, _, _ = self.check(b)
        self.assertEqual(rc, 0)
        common = self.fx.run("rev-parse", "--path-format=absolute", "--git-common-dir").strip()
        with open(os.path.join(common, "check-tdd", "pass", head + ".json")) as f:
            rec = json.load(f)
        self.assertEqual(len(rec.get("enabling", [])), 1)
        e = rec["enabling"][0]
        self.assertEqual((e["sha"], e["flipped"]), (head[:7], ROWS_N))
        self.assertIn("every test document holds every value kind", e["reason"])
        self.assertEqual(rec["options"].get("max_enabling_lines"), 30)

    def test_a_record_without_enabling_commits_has_an_empty_list(self):
        b = self.fx.base()
        self.fx.commit("T-1: REFACTOR. add", {"src/lib.js": "const f = (a, b) => a + b;\nexports.add = f;\n"})
        head = self.fx.run("rev-parse", "HEAD").strip()
        self.check(b)
        common = self.fx.run("rev-parse", "--path-format=absolute", "--git-common-dir").strip()
        with open(os.path.join(common, "check-tdd", "pass", head + ".json")) as f:
            self.assertEqual(json.load(f).get("enabling"), [])


class EnablingCounting(Base):
    """commit_facts(): what an enabling GREEN's size is made of. Every non-test file counts, whatever the adapter calls product."""
    ENABLING = "T-1: GREEN. switch on [enabling] [tests: x]"

    def facts(self, adapter, subject, files, body=ENABLE_BODY):
        base = self.fx.base()
        sha = self.fx.commit(subject, files, body)
        return ct.commit_facts(self.fx.dir, ct.ADAPTERS[adapter](), sha, base)

    def test_a_file_outside_the_product_paths_counts_on_node(self):
        f = self.facts("node", self.ENABLING, {"lib/impl.js": "".join("exports.f%d = %d;\n" % (i, i) for i in range(400))})
        self.assertEqual(f["product_lines"], 0)  # the ordinary count is unchanged
        self.assertEqual(f["enabling_lines"], 400)

    def test_a_file_outside_the_product_paths_counts_on_python(self):
        f = self.facts("python", self.ENABLING, {"tools2/impl.py": "".join("f%d = %d\n" % (i, i) for i in range(400))})
        self.assertEqual(f["product_lines"], 0)
        self.assertEqual(f["enabling_lines"], 400)

    def test_config_build_and_doc_files_count(self):
        f = self.facts("node", self.ENABLING, {"docs/guide.md": "a\nb\nc\n", "build/app.csproj": "<x/>\n", "build.gradle": "x\ny\n",
                                               "package.json": json.dumps({"name": "fx", "scripts": {"test": "node --test test/*.test.js"}, "version": "2"})})
        self.assertEqual(f["enabling_lines"], 3 + 1 + 2 + 2)  # package.json: one line replaced by one line (an add plus a delete)

    def test_test_files_do_not_count_here(self):
        f = self.facts("node", self.ENABLING, {"test/new.test.js": TESTJS + ROW_ASSERTS, "src/lib.js": "exports.add = (a, b) => a + b;\n// x\n"})
        self.assertEqual(f["enabling_lines"], 1)

    def test_a_long_line_counts_per_120_characters(self):
        f = self.facts("node", self.ENABLING, {"src/lib.js": "exports.add = (a, b) => a + b;\n" + "0;" * 40000 + "\n"})
        self.assertEqual(f["enabling_lines"], 667)  # 80000 characters: ceil(80000 / 120)

    def test_the_long_line_boundary_is_120_characters(self):
        f = self.facts("node", self.ENABLING, {"lib/a.txt": "x" * 120 + "\n" + "y" * 121 + "\n" + "\n"})
        self.assertEqual(f["enabling_lines"], 1 + 2 + 1)  # 120 characters is one line, 121 is two, an empty line is one

    def test_a_binary_change_is_listed(self):
        f = self.facts("node", self.ENABLING, {"src/blob.bin": b"\0\1\2" * 700000})
        self.assertEqual(f["binary_files"], ["src/blob.bin"])
        self.assertEqual(f["gitlinks"], [])

    def test_a_gitlink_change_is_listed(self):
        base = self.fx.base()
        with open(os.path.join(self.fx.dir, "src", "lib.js"), "a") as fh:
            fh.write("// n\n")
        self.fx.run("add", "src/lib.js")
        self.fx.run("update-index", "--add", "--cacheinfo", "160000,%s,vendor/anvil" % base)
        self.fx.run("commit", "-q", "-m", self.ENABLING + "\n\n" + ENABLE_BODY)
        f = ct.commit_facts(self.fx.dir, ct.ADAPTERS["node"](), self.fx.run("rev-parse", "HEAD").strip(), base)
        self.assertEqual(f["gitlinks"], ["vendor/anvil"])
        self.assertEqual(f["binary_files"], [])

    def test_a_rename_counts_as_an_add_and_a_delete(self):
        base = self.fx.commit("seed", {"lib/a.js": "a\nb\nc\nd\ne\n"})
        self.fx.run("mv", "lib/a.js", "lib/b.js")
        self.fx.run("commit", "-q", "-m", self.ENABLING + "\n\n" + ENABLE_BODY)
        f = ct.commit_facts(self.fx.dir, ct.ADAPTERS["node"](), self.fx.run("rev-parse", "HEAD").strip(), base)
        self.assertEqual(f["enabling_lines"], 10)

    def test_an_undeclared_commit_does_not_pay_for_the_count(self):
        f = self.facts("node", "T-1: GREEN. plain [tests: x]", {"lib/impl.js": "a\n" * 400}, body="")
        self.assertEqual((f["enabling_lines"], f["binary_files"], f["gitlinks"]), (0, [], []))

    def test_a_bare_cr_is_a_line_break_and_each_piece_counts(self):
        f = self.facts("node", self.ENABLING, {"lib/impl.js": "\r".join(["exports.f = 1;"] + ["0;"] * 400) + "\n"})
        self.assertEqual(f["enabling_lines"], 401)

    def test_crlf_lines_count_once_each(self):
        f = self.facts("node", self.ENABLING, {"lib/impl.js": "a;\r\nb;\r\nc;\r\n"})
        self.assertEqual(f["enabling_lines"], 3)

    def test_a_forged_header_after_a_cr_does_not_switch_the_count_off(self):
        pieces = ["exports.f = 1;", "diff --git a/test/x b/test/x", "--- a/test/x", "+++ b/test/x", "@@ -1 +1 @@"] + ["0;"] * 400
        f = self.facts("node", self.ENABLING, {"lib/impl.js": "\r".join(pieces) + "\n"})
        self.assertEqual(f["enabling_lines"], 405)


class OrdinaryGreenWeight(Base):
    """BR-2612-anvl-tooling-010: an ordinary GREEN's product size is weighed as an enabling GREEN's is: each changed line weighs
    max(1, ceil(characters / 120)) and a bare CR is a line break (a CRLF is one). The replaced base line (one deleted line) is part of every count."""

    def product(self, content):
        base = self.fx.base()
        sha = self.fx.commit("T-1: GREEN. x [tests: x]", {"src/lib.js": content})
        return ct.commit_facts(self.fx.dir, ct.ADAPTERS["node"](), sha, base)["product_lines"]

    def test_statements_separated_by_a_bare_cr_each_count(self):
        self.assertEqual(self.product("\r".join(["exports.f = 1;"] + ["0;"] * 399) + "\n"), 1 + 400)

    def test_160_cr_separated_lines_count_160(self):
        self.assertEqual(self.product("\r".join(["// line %d" % i for i in range(160)]) + "\n"), 1 + 160)

    def test_statements_on_one_long_lf_line_weigh_per_120_characters(self):
        text = "exports.f = 1;" + "0;" * 399  # 812 characters
        self.assertEqual(len(text), 812)
        self.assertEqual(self.product(text + "\n"), 1 + 7)

    def test_the_same_statements_on_400_lf_lines_weigh_400(self):
        self.assertEqual(self.product("exports.f = 1;\n" + "0;\n" * 399), 1 + 400)

    def test_a_crlf_ends_one_line_not_two(self):
        self.assertEqual(self.product("a;\r\nb;\r\nc;\r\n"), 1 + 3)

    def test_a_line_of_exactly_120_characters_weighs_one(self):
        self.assertEqual(self.product("x" * 120 + "\n" + "y" * 121 + "\n"), 1 + 1 + 2)

    def test_a_forged_header_after_a_cr_does_not_hide_product_lines(self):
        pieces = ["exports.f = 1;", "diff --git a/test/x b/test/x", "--- a/test/x", "+++ b/test/x", "@@ -1 +1 @@"] + ["0;"] * 400
        self.assertEqual(self.product("\r".join(pieces) + "\n"), 1 + 405)

    def test_a_binary_product_file_counts_nothing_but_a_lone_one_counts_one(self):
        base = self.fx.base()
        sha = self.fx.commit("T-1: GREEN. x [tests: x]", {"src/blob.bin": b"\0\1\2" * 700000})
        f = ct.commit_facts(self.fx.dir, ct.ADAPTERS["node"](), sha, base)
        self.assertEqual((f["product_files"], f["product_lines"]), (["src/blob.bin"], 1))

    def test_only_product_files_count_in_the_ordinary_size(self):
        base = self.fx.base()
        sha = self.fx.commit("T-1: GREEN. x [tests: x]", {"src/lib.js": "exports.add = (a, b) => a + b;\n// x\n", "docs/big.md": "a\n" * 400})
        f = ct.commit_facts(self.fx.dir, ct.ADAPTERS["node"](), sha, base)
        self.assertEqual(f["product_lines"], 1)

    def test_an_enabling_green_counts_the_same_bytes(self):
        base = self.fx.base()
        sha = self.fx.commit("T-1: GREEN. x [enabling] [tests: x]", {"src/lib.js": "\r".join(["exports.f = 1;"] + ["0;"] * 399) + "\n"}, ENABLE_BODY)
        f = ct.commit_facts(self.fx.dir, ct.ADAPTERS["node"](), sha, base)
        self.assertEqual((f["product_lines"], f["enabling_lines"]), (401, 401))

    def test_a_cr_separated_green_over_the_limit_fails_the_batch_rule(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": MUL_ONLY + "\r".join("// pad %d" % i for i in range(400)) + "\n"})
        self.assertFails(b, "batch: product diff of")

    def test_a_cr_separated_green_within_the_limit_passes(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": MUL_ONLY + "\r".join("// pad %d" % i for i in range(100)) + "\n"})
        self.assertPasses(b)

    def test_long_lines_count_against_the_limit(self):
        b = red_then(self.fx)
        self.fx.commit("T-1: GREEN. mul [tests: mul]", {"src/lib.js": MUL_ONLY + "// " + "x" * 120 * 160 + "\n"})
        self.assertFails(b, "batch: product diff of")


class EnablingCountingJudge(unittest.TestCase):
    def test_the_message_names_the_rule_that_fired(self):
        reasons, _, _ = enabling_judge(extra={"enabling_lines": 31})
        self.assertIn("enabling: changed lines 31 (limit 30; every non-test file counts, long lines count per 120 chars) for 12 flipped test(s)", " ".join(reasons))

    def test_the_limit_is_on_changed_lines_and_the_note_states_the_rule(self):
        reasons, notes, data = enabling_judge(lines=500, extra={"enabling_lines": 30})
        self.assertEqual(reasons, [])
        self.assertEqual(data["enabling"], {"flipped": 12, "changed_lines": 30, "reason": ENABLING_REASON})
        self.assertIn("changed lines 30 (limit 30; every non-test file counts, long lines count per 120 chars)", " ".join(notes))

    def test_a_binary_change_is_refused(self):
        reasons, _, _ = enabling_judge(extra={"enabling_lines": 1, "binary_files": ["src/blob.bin", "img/a.png"]})
        self.assertIn("enabling: a binary change is refused in an enabling GREEN: src/blob.bin, img/a.png", " ".join(reasons))

    def test_a_gitlink_change_is_refused(self):
        reasons, _, _ = enabling_judge(extra={"enabling_lines": 2, "gitlinks": ["vendor/anvil"]})
        self.assertIn("enabling: a gitlink (submodule pin) change is refused in an enabling GREEN: vendor/anvil (a pin bump is an ordinary GREEN)", " ".join(reasons))

    def test_an_ordinary_green_may_change_binaries_and_pins(self):
        reasons, _, _ = enabling_judge(declared=False, flips=3, lines=20, extra={"binary_files": ["src/blob.bin"], "gitlinks": ["vendor/anvil"], "enabling_lines": 500})
        self.assertEqual(reasons, [])


class EnablingAttacks(Base):
    def test_a_400_line_change_outside_the_product_paths_is_not_free(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. inflate rows", {"src/lib.js": "exports.add = (a, b) => a + b;\nexports.inflate = (n) => require('../lib/impl.js').inflate(n);\n",
                                                  "lib/impl.js": "exports.inflate = () => 0;\n", ROWS: TESTJS + ROW_ASSERTS})
        self.fx.commit("T-1: GREEN. switch inflate on [enabling] [tests: test/rows.test.js]",
                       {"lib/impl.js": "exports.inflate = (n) => n * 2;\n" + "".join("// pad %d\n" % i for i in range(400))}, ENABLE_BODY)
        rec = self.assertFails(b, "enabling: changed lines 402 (limit 30; every non-test file counts, long lines count per 120 chars)")
        self.assertEqual(rec["data"]["flipped"], ROWS_N)

    def test_a_400_statement_change_separated_by_bare_crs_is_not_free(self):
        b = self.fx.base()
        self.fx.commit("T-1: RED. inflate rows", {"src/lib.js": "exports.add = (a, b) => a + b;\nexports.inflate = (n) => require('../lib/impl.js').inflate(n);\n",
                                                  "lib/impl.js": "exports.inflate = () => 0;\n", ROWS: TESTJS + ROW_ASSERTS})
        self.fx.commit("T-1: GREEN. switch inflate on [enabling] [tests: test/rows.test.js]",
                       {"lib/impl.js": "\r".join(["exports.inflate = (n) => n * 2;"] + ["0;"] * 400) + "\n"}, ENABLE_BODY)
        rec = self.assertFails(b, "enabling: changed lines 402 (limit 30; every non-test file counts, long lines count per 120 chars)")
        self.assertEqual(rec["data"]["flipped"], ROWS_N)


# ---------------------------------------------------------------------------------------------
# dotnet adapter (FR-2612-anvl-001)
# ---------------------------------------------------------------------------------------------
TRX_NS = "http://microsoft.com/schemas/VisualStudio/TeamTest/2010"
XUNIT_EXECUTOR = "executor://xunit/VsTestRunner2/netcoreapp"


TRX_IDS = itertools.count(1)
# xunit trims its own frames: the first frame of a real assertion is in test code (and has a path, from the PDB of a Debug build)
TEST_FRAME = "   at Fx.Tests.T.A() in /w/test/Fx.Tests/T.cs:line 7\n   at System.Reflection.MethodBaseInvoker.InvokeWithNoArgs(Object obj, BindingFlags invokeAttr)"


def trx_result(cls, method, outcome, display=None, message=None, stack=None, executor=XUNIT_EXECUTOR):
    """One result and its definition, as the VSTest TRX logger writes them: -> (result xml, definition xml)."""
    n = next(TRX_IDS)
    stack = TEST_FRAME if stack is None else stack
    eid = "e%d" % n
    display = display or "%s.%s" % (cls, method)
    err = ""
    if message is not None:
        err = "<Output><ErrorInfo><Message>%s</Message><StackTrace>%s</StackTrace></ErrorInfo></Output>" % (message, stack)
    res = '<UnitTestResult executionId="%s" testName="%s" outcome="%s">%s</UnitTestResult>' % (eid, display, outcome, err)
    defn = ('<UnitTest name="%s" id="t%d"><Execution id="%s" /><TestMethod className="%s" name="%s" adapterTypeName="%s" /></UnitTest>'
            % (display, n, eid, cls, method, executor))
    return res, defn


def trx_doc(*results, bom=False):
    """A TRX file of (result, definition) pairs."""
    res = "".join(r for r, _ in results)
    defs = "".join(d for _, d in results)
    return ('\ufeff' if bom else "") + ('<?xml version="1.0" encoding="utf-8"?><TestRun id="x" xmlns="%s"><Results>%s</Results>'
                                        '<TestDefinitions>%s</TestDefinitions><ResultSummary outcome="Completed"/></TestRun>' % (TRX_NS, res, defs))


class TrxParser(unittest.TestCase):
    def parse(self, *results, **kw):
        return ct.parse_trx([trx_doc(*results, **kw)], "/w")

    def test_a_passed_result_is_a_pass_named_by_its_class_and_its_method(self):
        self.assertEqual(self.parse(trx_result("Fx.CalcTests", "Add", "Passed")), {"Fx.CalcTests::Add": {"s": "pass"}})

    def test_a_not_executed_result_is_a_skip_never_a_pass(self):
        self.assertEqual(self.parse(trx_result("Fx.CalcTests", "Add", "NotExecuted", message="no")), {"Fx.CalcTests::Add": {"s": "skip"}})

    def test_a_failed_result_is_a_failure_that_keeps_its_message(self):
        t = self.parse(trx_result("Fx.CalcTests", "Add", "Failed", message="Assert.Equal() Failure"))
        self.assertEqual((t.get("Fx.CalcTests::Add", {}).get("s"), t.get("Fx.CalcTests::Add", {}).get("m")), ("fail", "Assert.Equal() Failure"))

    def test_a_theory_row_is_named_by_its_display_name_under_its_class(self):
        t = self.parse(trx_result("Fx.MulTests", "Mul", "Passed", display="Fx.MulTests.Mul(a: 2, b: 3, e: 6)"),
                       trx_result("Fx.MulTests", "Mul", "Passed", display="Fx.MulTests.Mul(a: 3, b: 3, e: 9)"))
        self.assertEqual(sorted(t), ["Fx.MulTests::Mul(a: 2, b: 3, e: 6)", "Fx.MulTests::Mul(a: 3, b: 3, e: 9)"])

    def test_a_fact_with_a_display_name_is_named_by_it_under_its_class(self):
        t = self.parse(trx_result("Fx.CalcTests", "Add", "Passed", display="adds two numbers"))
        self.assertEqual(sorted(t), ["Fx.CalcTests::adds two numbers"])

    def test_every_other_outcome_is_a_skip_or_a_failure_never_a_pass(self):
        for outcome, want in (("Inconclusive", "skip"), ("Pending", "skip"), ("NotRunnable", "skip"), ("Timeout", "fail"), ("Aborted", "fail"),
                              ("Error", "fail"), ("Disconnected", "fail"), ("Weird", "fail")):
            t = self.parse(trx_result("Fx.T", "A", outcome, message="m"))
            self.assertEqual(t.get("Fx.T::A", {}).get("s"), want, outcome)

    def test_only_a_failed_outcome_can_be_an_assertion_every_other_outcome_is_an_error_whatever_its_message(self):
        # an empty message or one that names no type reads as an elided assertion exception, but only for a Failed result
        for outcome in ("Timeout", "Aborted", "Error", "Disconnected", "Weird", "PassedButRunAborted"):
            for message in (None, "", "m", "Assert.Equal() Failure: Values differ", "Xunit.Sdk.EqualException : Values differ"):
                t = self.parse(trx_result("Fx.T", "A", outcome, message=message))
                self.assertEqual((t.get("Fx.T::A", {}).get("s"), t.get("Fx.T::A", {}).get("k")), ("fail", "error"), (outcome, message))
        t = self.parse(trx_result("Fx.T", "A", "Failed", message="Assert.Equal() Failure"))
        self.assertEqual(t.get("Fx.T::A", {}).get("k"), "assertion")

    def test_a_failure_wins_over_a_repeated_pass_of_the_same_name(self):
        for order in (("Passed", "Failed"), ("Failed", "Passed")):
            t = self.parse(*[trx_result("Fx.T", "A", o, message="m") for o in order])
            self.assertEqual(t.get("Fx.T::A", {}).get("s"), "fail", order)

    def test_a_byte_order_mark_and_the_namespace_are_read_and_malformed_xml_is_skipped(self):
        one = trx_result("Fx.T", "A", "Passed")
        self.assertEqual(ct.parse_trx(["<TestRun", trx_doc(one, bom=True)]), {"Fx.T::A": {"s": "pass"}})
        self.assertEqual(ct.parse_trx([trx_doc(one, bom=True).encode("utf-8")]), {"Fx.T::A": {"s": "pass"}})

    def test_a_data_driven_parent_is_not_a_test_its_rows_are(self):
        row = '<UnitTestResult executionId="r1" testName="Add (1,2)" outcome="Failed"><Output><ErrorInfo><Message>Assert.AreEqual failed.</Message></ErrorInfo></Output></UnitTestResult>'
        parent = ('<UnitTestResult executionId="p1" testName="Add" outcome="Failed" resultType="DataDrivenTest"><InnerResults>%s</InnerResults></UnitTestResult>' % row)
        defn = '<UnitTest name="Add" id="t1"><Execution id="p1" /><TestMethod className="Fx.CalcTests" name="Add" adapterTypeName="executor://mstestadapter/v2" /></UnitTest>'
        t = self.parse((parent, defn))
        self.assertEqual(sorted(t), ["Fx.CalcTests::Add (1,2)"])
        self.assertEqual(t["Fx.CalcTests::Add (1,2)"]["s"], "fail")


class TrxKinds(unittest.TestCase):
    """What the TRX says about a failure. xunit and NUnit write `Type : message` for an exception and leave the type out for their own
    assertion exceptions (Xunit.Sdk.*, NUnit's AssertionException): the type is named, or it is an elided assertion. Only a known
    assertion type, by exact name, is an assertion."""

    def kind(self, message, stack=TEST_FRAME, root="/w"):
        return ct.trx_kind(message, stack, root)

    def test_an_assertion_exception_whose_type_xunit_leaves_out_is_an_assertion(self):
        for msg in ("Assert.Equal() Failure: Values differ\nExpected: 6\nActual:   0", "Assert.True() Failure\nExpected: True\nActual:   False",
                    "explicit", "Assert.Collection() Failure: Item comparison failure\nError:      Assert.Equal() Failure: Values differ",
                    "  Expected: 6\n  But was:  0", "Assert.AreEqual failed. Expected:<6>. Actual:<0>."):
            self.assertEqual(self.kind(msg), "assertion", msg)

    def test_a_custom_exception_is_an_error(self):
        for msg in ("MyEx : Exception of type 'MyEx' was thrown.", "Fx.StubException : not yet", "Fx.Calc+MyEx : x"):
            self.assertEqual(self.kind(msg), "error", msg)

    def test_the_exceptions_a_stub_throws_are_errors(self):
        for msg in ("System.ArgumentOutOfRangeException : Specified argument was out of the range of valid values. (Parameter 'x')",
                    "System.NotImplementedException : The method or operation is not implemented.", "System.InvalidOperationException : boom",
                    "System.NullReferenceException : Object reference not set to an instance of an object.", "System.DivideByZeroException : x",
                    "System.Exception : "):
            self.assertEqual(self.kind(msg), "error", msg)

    def test_a_known_assertion_type_named_in_the_message_is_an_assertion(self):
        for ty in ("Xunit.Sdk.EqualException", "Xunit.Sdk.TrueException", "Xunit.Sdk.XunitException", "Xunit.Sdk.ThrowsException",
                   "NUnit.Framework.AssertionException", "Microsoft.VisualStudio.TestTools.UnitTesting.AssertFailedException"):
            self.assertEqual(self.kind("%s : Values differ" % ty), "assertion", ty)

    def test_a_name_that_only_looks_like_an_assertion_type_is_an_error(self):
        for ty in ("Fx.AssertionException", "Fx.CustomAssertFailedException", "MyXunit.Sdk.FakeException", "NUnit.Framework.Other.AssertionException",
                   "Xunit.Sdk", "Xunit.Sdk.TestTimeoutException"):
            self.assertEqual(self.kind("%s : x" % ty), "error", ty)

    def test_what_xunit_reports_without_a_type_and_is_not_an_assertion_is_an_error(self):
        for msg in ("Test execution timed out after 100 milliseconds", "Class fixture type 'Fx.Db' threw in its constructor.",
                    "Collection fixture type 'Fx.Db' threw in its constructor.",
                    "The following constructor parameters did not have matching fixture data: Db db",
                    "A test class may only define a single public constructor."):
            self.assertEqual(self.kind(msg), "error", msg)

    def test_a_cleanup_failure_is_an_error_whatever_follows_its_prefix(self):
        # xunit writes `[Test Class Cleanup Failure (Ns.Cls)]: Type : message` when a fixture's Dispose throws: the type is not at the start
        for msg in ("[Test Class Cleanup Failure (Fx.Tests.X)]: System.Exception : ", "[Test Collection Cleanup Failure (c)]: System.InvalidOperationException : boom",
                    "[Test Assembly Cleanup Failure (a)]: System.Exception : x", "[Test Class Cleanup Failure (Fx.Tests.X)]: Assert.True() Failure\nExpected: True",
                    "[Test Class Cleanup Failure (Fx.Tests.X)]: "):
            self.assertEqual(self.kind(msg), "error", msg)

    def test_a_named_type_must_sit_directly_in_xunit_sdk_and_end_in_exception(self):
        for ty in ("Xunit.Sdk.Sub.FooException", "Xunit.Sdk.Foo", "Xunit.Sdk.Sub.Foo"):
            self.assertEqual(self.kind("%s : x" % ty), "error", ty)
        self.assertEqual(self.kind("Xunit.Sdk.FooException : x"), "assertion")

    PRODUCT_FRAME = "   at Fx.Calc.Mul(Int32 a, Int32 b) in /w/src/Fx/Calc.cs:line 8\n" + TEST_FRAME
    NO_PATH = "   at System.Reflection.MethodBaseInvoker.InvokeWithNoArgs(Object obj, BindingFlags invokeAttr)\n   at Fx.Tests.T.A()"

    def test_an_elided_failure_thrown_from_product_code_is_a_stub_faking_an_assertion_and_an_error(self):
        # xunit elides the type of every Xunit.Sdk exception, a stub's too: only the first frame with a path tells
        for root in ("src", "harness", "vendor/anvil/build"):
            stack = "   at Fx.Stub.Mul(Int32 a, Int32 b) in /w/%s/Fx/Stub.cs:line 8\n" % root + TEST_FRAME
            for msg in ("Assert.True() Failure\nExpected: True", "faked", ""):
                self.assertEqual(self.kind(msg, stack), "error", (root, msg))

    def test_the_first_frame_with_a_path_decides_not_the_first_frame_nor_a_later_one(self):
        self.assertEqual(self.kind("faked", "   at Xunit.Sdk.Foo.Bar()\n   at System.X.Y()\n" + self.PRODUCT_FRAME), "error")
        helper = "   at Fx.Tests.Check.Six(Int32 v) in /w/test/Fx.Tests/Check.cs:line 5\n   at Fx.Tests.T.A() in /w/test/Fx.Tests/T.cs:line 7\n"
        self.assertEqual(self.kind("faked", helper + "   at Fx.Calc.Mul(Int32 a, Int32 b) in /w/src/Fx/Calc.cs:line 8"), "assertion")

    def test_with_no_frame_that_has_a_path_the_failure_is_an_error(self):
        # fail safe: without a PDB (a Release build) nothing says the assertion came from test code
        for stack in ("", None, self.NO_PATH):
            self.assertEqual(self.kind("Assert.True() Failure", stack), "error", repr(stack))

    def test_a_path_outside_the_checkout_is_an_error_too(self):
        self.assertEqual(self.kind("faked", "   at X.Y() in /elsewhere/test/T.cs:line 3"), "error")
        self.assertEqual(self.kind("faked", "   at X.Y() in /w/test/T.cs:line 3", ""), "error")

    def test_a_named_assertion_type_thrown_from_product_code_is_an_error_too(self):
        self.assertEqual(self.kind("Xunit.Sdk.EqualException : Values differ", self.PRODUCT_FRAME), "error")

    def test_parse_trx_takes_the_checkout_root_and_judges_the_stack_by_it(self):
        t = ct.parse_trx([trx_doc(trx_result("Fx.T", "A", "Failed", message="faked", stack=self.PRODUCT_FRAME))], "/w")
        self.assertEqual(t["Fx.T::A"]["k"], "error")

    def test_an_empty_message_is_an_assertion_whose_type_and_text_xunit_left_out(self):
        # every other exception is written `Type : message`, even one with no message of its own: only an elided assertion exception
        # can have no message at all (Assert.True(cond, "") of xunit: the failing CrossProcessIdTests of anvil.net's harness branch)
        for msg in ("", "  \n", None):
            self.assertEqual(self.kind(msg), "assertion", repr(msg))

    def test_mstest_names_the_type_of_an_exception_after_threw_exception(self):
        self.assertEqual(self.kind("Test method Fx.CalcTests.Mul threw exception: \nSystem.InvalidOperationException: boom"), "error")
        self.assertEqual(self.kind("Initialization method Fx.CalcTests.Init threw exception. System.NullReferenceException: x"), "error")
        self.assertEqual(self.kind("Test method Fx.CalcTests.Mul threw exception: \nMicrosoft.VisualStudio.TestTools.UnitTesting.AssertFailedException: Assert.Fail failed."), "assertion")

    def test_nunit_names_the_type_of_a_setup_failure_after_its_phase(self):
        self.assertEqual(self.kind("OneTimeSetUp: System.InvalidOperationException : boom"), "error")

    def test_parse_trx_classifies_each_failure_by_its_message(self):
        t = ct.parse_trx([trx_doc(trx_result("Fx.T", "A", "Failed", message="Assert.Equal() Failure"),
                                  trx_result("Fx.T", "B", "Failed", message="MyEx : boom"))], "/w")
        self.assertEqual((t["Fx.T::A"]["k"], t["Fx.T::B"]["k"]), ("assertion", "error"))


class DotnetNames(unittest.TestCase):
    """`[tests: ...]` names a dotnet test as Class.Method, Class::Method, the bare method, the simple or the full class name, and a theory
    row by any of those or by its display name (the rows of one theory are all its method)."""

    def names(self, tid):
        return ct.test_names(tid, dotnet=True)

    def test_a_test_is_named_by_class_dot_method_and_by_its_simple_or_full_class(self):
        n = self.names("Fx.CalcTests::Add")
        for want in ("Fx.CalcTests::Add", "CalcTests.Add", "Fx.CalcTests.Add", "CalcTests::Add", "Add", "CalcTests", "Fx.CalcTests"):
            self.assertIn(want, n)

    def test_a_theory_row_is_named_by_its_method_by_class_dot_method_and_by_its_display_name(self):
        n = self.names("Fx.MulTests::Mul(a: 2, b: 3, e: 6)")
        for want in ("Mul", "MulTests.Mul", "Fx.MulTests.Mul", "Mul(a: 2, b: 3, e: 6)", "MulTests.Mul(a: 2, b: 3, e: 6)",
                     "Fx.MulTests.Mul(a: 2, b: 3, e: 6)", "MulTests"):
            self.assertIn(want, n)

    def test_a_data_driven_row_with_a_space_before_its_arguments_is_named_by_its_method(self):
        self.assertIn("Add", self.names("Fx.CalcTests::Add (1,2)"))

    def test_a_fact_with_a_display_name_is_named_by_it_and_by_its_class(self):
        n = self.names("Fx.CalcTests::adds two numbers")
        for want in ("adds two numbers", "CalcTests.adds two numbers", "CalcTests"):
            self.assertIn(want, n)

    def test_a_nested_class_is_named_by_its_own_name_too(self):
        n = self.names("Fx.Outer+Inner::Add")
        for want in ("Inner", "Inner.Add", "Outer+Inner", "Outer+Inner.Add", "Fx.Outer+Inner"):
            self.assertIn(want, n)

    def test_a_name_that_is_only_part_of_another_is_not_that_test(self):
        n = self.names("Fx.CalcTests::AddTwo")
        for no in ("Add", "Calc", "Tests", "Fx", "CalcTests.Add", "Two"):
            self.assertNotIn(no, n)

    def test_a_theory_name_with_commas_is_joined_back_from_the_tag(self):
        tests = {"Fx.MulTests::Mul(a: 2, b: 3, e: 6)": {"s": "pass"}, "Fx.MulTests::Mul(a: 3, b: 3, e: 9)": {"s": "pass"}}
        parts = ct.parse_tests_tag("T-1: GREEN. mul [tests: MulTests.Mul(a: 2, b: 3, e: 6), Mul(a: 3, b: 3, e: 9)]")
        self.assertEqual(ct.join_names(parts, tests, dotnet=True), ["MulTests.Mul(a: 2, b: 3, e: 6)", "Mul(a: 3, b: 3, e: 9)"])

    def test_only_the_ids_of_the_dotnet_adapter_get_dotnet_aliases(self):
        # a JUnit id `com.acme.FooTest::bar()` and a native `Suite::case one` look like a dotnet id by shape, and are not one
        for tid in ("com.acme.FooTest::bar()", "Suite::case one", "dev.x.FooTest::bar", "Outer+Inner::go"):
            plain, dotnet = ct.test_names(tid), ct.test_names(tid, dotnet=True)
            file, rest = tid.split("::")
            simple = file.rsplit(".", 1)[-1]
            alias = simple + "." + re.sub(r"\s*\(.*\)$", "", rest)
            self.assertNotIn(alias, plain, tid)
            self.assertNotIn(file + "." + re.sub(r"\s*\(.*\)$", "", rest), plain, tid)
            self.assertIn(alias, dotnet, tid)
        self.assertIn("FooTest::bar()", ct.test_names("com.acme.FooTest::bar()"))  # the JUnit names stay
        self.assertIn("bar", ct.test_names("com.acme.FooTest::bar()"))

    def test_the_facts_of_a_commit_say_which_adapter_judges_it(self):
        fx = Fixture()
        self.addCleanup(fx.cleanup)
        a = fx.commit("init", {"x.txt": "a"})
        b = fx.commit("T-1: REFACTOR. x", {"x.txt": "b"})
        for adapter in (ct.DotnetAdapter(), ct.GradleAdapter()):
            self.assertEqual(ct.commit_facts(fx.dir, adapter, b, a).get("adapter"), adapter.name)


class DotnetAdapterPaths(unittest.TestCase):
    def test_classifies_src_harness_the_vendored_pin_and_tests(self):
        a = ct.DotnetAdapter()
        want = {"src/Anvil.Net/Reader.cs": (False, True, False), "src/Anvil.Net/Anvil.Net.csproj": (False, True, False),
                "harness/Anvil.Net.Harness/Program.cs": (False, True, False), "vendor/anvil": (False, True, True),
                "test/Anvil.Net.Tests/ReaderTests.cs": (True, False, False), "test/Anvil.Net.Tests/Anvil.Net.Tests.csproj": (True, False, False),
                "test/Anvil.Net.Tests/Support.cs": (True, False, False), "anvil.net.sln": (False, False, False), "docs/x.md": (False, False, False),
                "README.md": (False, False, False), "bench/Program.cs": (False, False, False), "scripts/run.sh": (False, False, False)}
        self.assertEqual({p: (a.is_test(p), a.is_product(p), a.is_input(p)) for p in want}, want)

    def test_tests_plural_is_a_test_directory_too_and_only_the_directory_itself(self):
        a = ct.DotnetAdapter()
        want = {"tests/Fx.Tests/CalcTests.cs": (True, False, False), "tests/Fx.Tests/Fx.Tests.csproj": (True, False, False),
                "test/Fx.Tests/CalcTests.cs": (True, False, False), "src/tests/Helper.cs": (False, True, False),
                "testsupport/Helper.cs": (False, False, False), "tests.md": (False, False, False)}
        self.assertEqual({p: (a.is_test(p), a.is_product(p), a.is_input(p)) for p in want}, want)


class PickDotnetAdapter(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(prefix="ctdd-pickdn-")
        self.addCleanup(shutil.rmtree, self.d, True)

    def touch(self, *paths):
        for p in paths:
            full = os.path.join(self.d, p)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            open(full, "w").close()

    def picked(self, changed, name="auto"):
        try:
            return ct.pick_adapter(self.d, name, changed).name
        except SystemExit as e:
            return str(e)

    def test_a_solution_with_a_test_project_picks_dotnet(self):
        self.touch("anvil.net.sln", "test/Anvil.Net.Tests/Anvil.Net.Tests.csproj", "src/Anvil.Net/Reader.cs")
        self.assertEqual(self.picked(["src/Anvil.Net/Reader.cs"]), "dotnet")
        self.assertEqual(self.picked(None), "dotnet")

    def test_a_solution_with_a_test_project_under_tests_picks_dotnet(self):
        self.touch("Fx.slnx", "tests/Fx.Tests/Fx.Tests.csproj", "src/Fx/Calc.cs")
        self.assertEqual(self.picked(["src/Fx/Calc.cs"]), "dotnet")
        self.assertEqual(self.picked(None), "dotnet")

    def test_detection_reads_tests_in_the_tree_of_the_head_commit(self):
        fx = Fixture()
        self.addCleanup(fx.cleanup)
        h = fx.commit("init", {"x.sln": "", "tests/A/A.csproj": "", "src/A.cs": ""})
        self.assertEqual(ct.detect_adapter(fx.dir, ["x"], h), "dotnet")
        h = fx.commit("both, the project under tests", {"test/readme.txt": "x"})
        self.assertEqual(ct.detect_adapter(fx.dir, ["x"], h), "dotnet")
        h = fx.commit("only a solution", {"tests/A/A.csproj": None})
        self.assertIsNone(ct.detect_adapter(fx.dir, ["x"], h))

    def test_a_solution_without_a_test_project_picks_nothing(self):
        self.touch("anvil.net.sln", "src/Anvil.Net/Anvil.Net.csproj")
        self.assertIn("cannot pick", self.picked(None))

    def test_a_test_project_without_a_solution_picks_nothing(self):
        self.touch("test/Anvil.Net.Tests/Anvil.Net.Tests.csproj")
        self.assertIn("cannot pick", self.picked(None))

    def test_the_other_adapters_keep_their_repos(self):
        self.touch("anvil.net.sln", "test/A/A.csproj", "package.json")
        self.assertEqual(self.picked(None), "node")
        os.remove(os.path.join(self.d, "package.json"))
        self.touch("build.gradle.kts", "src/test/java/T.java")
        self.assertEqual(self.picked(None), "gradle")

    def test_detection_reads_the_tree_of_the_head_commit(self):
        fx = Fixture()
        self.addCleanup(fx.cleanup)
        h = fx.commit("init", {"x.sln": "", "test/A/A.csproj": "", "src/A.cs": ""})
        self.assertEqual(ct.detect_adapter(fx.dir, ["x"], h), "dotnet")
        h = fx.commit("only a solution", {"test/A/A.csproj": None})
        self.assertIsNone(ct.detect_adapter(fx.dir, ["x"], h))

    def test_an_explicit_node_name_is_refused_for_a_dotnet_repo(self):
        self.touch("anvil.net.sln", "test/A/A.csproj")
        self.assertIn("contradicts", self.picked(None, "node"))


class DotnetMainOption(Base):
    def test_the_dotnet_name_is_a_choice_and_is_refused_for_a_repo_that_needs_another_adapter(self):
        b = self.fx.base()
        self.fx.commit("T-1: REFACTOR. x", {"src/lib.js": "exports.add = (a, b) => a + b; // c\n"})
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            try:
                rc = ct.main([self.fx.dir, b + "..HEAD", "--adapter", "dotnet", "--json", "--cache", self.cache])
            except SystemExit as e:
                rc = e.code
        self.assertEqual(rc, 2)
        self.assertIn("contradicts", err.getvalue())


class DotnetCacheKey(unittest.TestCase):
    class O:
        dotnet = "/a/dotnet"
        dotnet_sdk = "10.0.116"
        dotnet_arg = []

    ENV = ("DOTNET_ROOT", "DOTNET_ROLL_FORWARD", "DOTNET_gcServer", "NUGET_PACKAGES", "NUGET_HTTP_CACHE_PATH")

    def clean_env(self):
        return {k: v for k, v in os.environ.items() if not k.startswith(("DOTNET_", "NUGET_"))}

    def test_the_binary_the_sdk_version_and_the_arguments_are_in_the_key(self):
        k = ct.cache_key("dotnet", "abc", self.O)
        for attr, val in (("dotnet", "/b/dotnet"), ("dotnet_sdk", "10.0.117"), ("dotnet_arg", ["-c", "Release"])):
            o = type("O2", (self.O,), {attr: val})
            self.assertNotEqual(k, ct.cache_key("dotnet", "abc", o), attr)

    def test_the_dotnet_and_nuget_environment_is_in_the_key(self):
        with mock.patch.dict(os.environ, self.clean_env(), clear=True):
            k = ct.cache_key("dotnet", "abc", self.O)
            for var in self.ENV:
                with mock.patch.dict(os.environ, {var: "/x/" + var}):
                    self.assertNotEqual(k, ct.cache_key("dotnet", "abc", self.O), var)

    def test_a_variable_that_is_not_dotnet_or_nuget_is_not_in_the_key(self):
        with mock.patch.dict(os.environ, self.clean_env(), clear=True):
            k = ct.cache_key("dotnet", "abc", self.O)
            with mock.patch.dict(os.environ, {"DOTNETISH": "1", "MY_NUGET_X": "1", "PATH_X": "1"}):
                self.assertEqual(k, ct.cache_key("dotnet", "abc", self.O))


FAKE_RESULTS_DIR = 'dir=""; prev=""; for a in "$@"; do if [ "$prev" = "--results-directory" ]; then dir="$a"; fi; prev="$a"; done\n'


def fake_trx(text):
    """Shell for a fake dotnet that writes this TRX where the run asked for its results."""
    return FAKE_RESULTS_DIR + 'mkdir -p "$dir"; cat > "$dir/fake.trx" <<\'EOF_TRX\'\n' + text + "\nEOF_TRX\n"


class DotnetRunOutcomes(unittest.TestCase):
    """What a dotnet run is worth, without a real SDK: a script stands in for `dotnet`. A compile failure is deterministic and is cached as a
    build failure of its project."""

    class O:
        dotnet = None
        dotnet_arg = []
        dotnet_sdk = ""
        run_timeout = 60

    def run_script(self, script, projects=("A/A.csproj",), arg=(), root="test"):
        d = tempfile.mkdtemp(prefix="ctdd-fakedn-")
        self.addCleanup(shutil.rmtree, d, True)
        fake = os.path.join(d, "dotnet")
        with open(fake, "w") as f:
            f.write("#!/bin/sh\n" + script.replace("@D@", d) + "\n")
        os.chmod(fake, 0o755)
        work = os.path.join(d, "work")
        for p in projects:
            os.makedirs(os.path.join(work, root, os.path.dirname(p)), exist_ok=True)
            open(os.path.join(work, root, p), "w").close()
        o = type("O2", (self.O,), {"dotnet": fake, "dotnet_arg": list(arg)})
        return ct.DotnetAdapter().run(work, o), d, work

    def test_the_run_is_dotnet_test_of_the_project_with_trx_no_build_servers_and_an_offline_restore(self):
        script = ('printf "%s\\n" "$@" > @D@/argv\nenv > @D@/env\nfor a in "$@"; do case "$a" in -p:RestoreSources=*) '
                  'if [ -d "${a#-p:RestoreSources=}" ]; then echo restore-dir >> @D@/argv; fi;; esac; done\n')
        _, d, work = self.run_script(script, arg=["-c", "Release"])
        self.assertTrue(os.path.exists(os.path.join(d, "argv")), "the fake dotnet was not run")
        with open(os.path.join(d, "argv")) as f:
            argv = f.read().splitlines()
        argv += [""] * 11
        self.assertEqual(argv[0:5], ["test", os.path.join(work, "test", "A", "A.csproj"), "--logger", "trx;LogFilePrefix=ctdd", "--results-directory"])
        self.assertTrue(argv[5].startswith(tempfile.gettempdir()), argv)
        self.assertEqual(argv[6:8], ["--disable-build-servers", "-p:NuGetAudit=false"])
        self.assertEqual(argv[8:10], ["-c", "Release"])
        self.assertTrue(argv[10].startswith("-p:RestoreSources=") and "restore-dir" in argv, argv)
        self.assertTrue(os.path.exists(os.path.join(d, "env")), "the fake dotnet was not run")
        with open(os.path.join(d, "env")) as f:
            env = f.read().splitlines()
        self.assertIn("DOTNET_CLI_TELEMETRY_OPTOUT=1", env)
        self.assertIn("DOTNET_NOLOGO=1", env)

    def test_the_results_of_the_trx_are_the_tests_of_the_run_failed_tests_or_not(self):
        pass_ = trx_result("Fx.T", "A", "Passed")
        fail = trx_result("Fx.T", "B", "Failed", message="Assert.Equal() Failure", stack="   at Fx.T.B() in @D@/work/test/Fx.Tests/T.cs:line 3")
        res, _, _ = self.run_script(fake_trx(trx_doc(pass_, fail)) + "exit 1")
        self.assertEqual((res["ran"], res["tests"].get("Fx.T::A"), res["tests"].get("Fx.T::B", {}).get("k")), (True, {"s": "pass"}, "assertion"), res)

    def test_a_compile_failure_is_a_cached_build_failure_of_its_project(self):
        res, _, _ = self.run_script("echo 'T.cs(1,37): error CS0029: Cannot implicitly convert type' >&2; exit 1")
        self.assertEqual((res["ran"], res["tests"].get("<build:A.csproj>", {}).get("k")), (True, "build"), res)

    def test_a_failing_run_whose_report_has_no_failed_test_is_a_build_failure_too(self):
        res, _, _ = self.run_script(fake_trx(trx_doc(trx_result("Fx.T", "A", "Passed"))) + "echo 'error MSB4018: The task failed' >&2; exit 1")
        self.assertEqual((res["ran"], res["tests"].get("<build:A.csproj>", {}).get("k")), (True, "build"), res)

    def test_every_test_project_is_run_and_one_that_does_not_build_is_its_own_failure(self):
        script = ('case "$2" in *B.csproj) echo "error CS1002: ; expected" >&2; exit 1;; esac\n'
                  + fake_trx(trx_doc(trx_result("Fx.T", "A", "Passed"))))
        res, _, _ = self.run_script(script, projects=("A/A.csproj", "B/B.csproj"))
        self.assertEqual((res["ran"], sorted(res["tests"])), (True, ["<build:B.csproj>", "Fx.T::A"]), res)

    def test_the_projects_under_tests_are_run_and_with_test_too_every_project_of_both(self):
        script = 'echo "$2" >> @D@/projects\n' + fake_trx(trx_doc(trx_result("Fx.T", "A", "Passed")))
        res, d, work = self.run_script(script, projects=("A/A.csproj",), root="tests")
        self.assertEqual((res["ran"], res["tests"]), (True, {"Fx.T::A": {"s": "pass"}}), res)
        os.makedirs(os.path.join(work, "test", "B"))
        open(os.path.join(work, "test", "B", "B.csproj"), "w").close()
        self.assertEqual(ct.DotnetAdapter().projects(work),
                         [os.path.join(work, "test", "B", "B.csproj"), os.path.join(work, "tests", "A", "A.csproj")])

    def test_no_test_project_is_no_run(self):
        res, _, _ = self.run_script("exit 0", projects=())
        self.assertEqual((res["ran"], res["tests"]), (False, {}), res)
        self.assertIn("no test project", res["note"])

    def test_a_run_that_reports_no_test_is_no_run(self):
        res, _, _ = self.run_script("exit 0")
        self.assertEqual((res["ran"], res["tests"]), (False, {}), res)
        self.assertIn("no test report", res["note"])


    # a solution of many assemblies: a test project each; and no pin (BlockWork Studio, the pure port)
    def test_a_failure_is_not_hidden_by_a_pass_of_the_same_id_in_another_project(self):
        ok = fake_trx(trx_doc(trx_result("Fx.T", "A", "Passed")))
        bad = fake_trx(trx_doc(trx_result("Fx.T", "A", "Failed", message="Assert.Equal() Failure")))
        for failing in ('A', 'B'):
            script = 'case "$2" in *' + failing + '.csproj) ' + bad + ';; *) ' + ok + ';; esac\nexit 0'
            res, _, _ = self.run_script(script, projects=("A/A.csproj", "B/B.csproj"))
            self.assertEqual(res["tests"].get("Fx.T::A", {}).get("s"), "fail", (failing, res))

    def merged(self, first, second):
        script = 'case "$2" in *A.csproj) ' + first + ';; *) ' + second + ';; esac\nexit 0'
        res, _, _ = self.run_script(script, projects=("A/A.csproj", "B/B.csproj"))
        return res["tests"].get("Fx.T::A", {})

    def test_one_id_in_two_projects_keeps_the_worst_failure_whatever_the_order(self):
        frame = "   at Fx.Tests.T.A() in @D@/work/test/Fx.Tests/T.cs:line 7"
        assertion = fake_trx(trx_doc(trx_result("Fx.T", "A", "Failed", message="Assert.Equal() Failure", stack=frame)))
        error = fake_trx(trx_doc(trx_result("Fx.T", "A", "Failed", message="System.InvalidOperationException : boom", stack=frame)))
        self.assertEqual(self.merged(assertion, assertion).get("k"), "assertion")
        self.assertEqual(self.merged(assertion, error).get("k"), "error")
        self.assertEqual(self.merged(error, assertion).get("k"), "error")

    def test_one_id_in_two_projects_keeps_a_skip_over_a_pass_whatever_the_order(self):
        skipped = fake_trx(trx_doc(trx_result("Fx.T", "A", "NotExecuted", message="no")))
        passed = fake_trx(trx_doc(trx_result("Fx.T", "A", "Passed")))
        self.assertEqual(self.merged(skipped, passed).get("s"), "skip")
        self.assertEqual(self.merged(passed, skipped).get("s"), "skip")

    def test_a_repo_with_no_vendor_pin_runs_its_projects_and_builds_no_pin(self):
        res, d, work = self.run_script("exit 0", projects=("Core.Tests/Core.Tests.csproj", "Ui.Tests/Ui.Tests.csproj"))
        self.assertFalse(os.path.exists(os.path.join(work, "vendor")))
        self.assertIn("no test report", res["note"])


    # --- a run that says nothing about the commit (6b) ---
    def test_a_killed_dotnet_is_not_a_verdict(self):
        for script in ("exit 137", "kill -9 $$", "exit 143"):
            res, _, _ = self.run_script(script)
            self.assertEqual((res["ran"], res["tests"]), (False, {}), (script, res))

    def test_a_crashed_test_host_is_not_a_verdict_even_with_the_results_of_the_tests_that_ran(self):
        text = "The active test run was aborted. Reason: Test host process crashed : Process terminated."
        for script in ("echo '%s' >&2; exit 1" % text, fake_trx(trx_doc(trx_result("Fx.T", "A", "Passed"))) + "echo '%s'; echo 'Test Run Aborted.'; exit 1" % text):
            res, _, _ = self.run_script(script)
            self.assertEqual((res["ran"], res["tests"]), (False, {}), (script, res))
            self.assertIn("crashed", res["note"])

    def test_a_restore_that_cannot_be_done_offline_is_a_setup_error(self):
        for text in ("error NU1101: Unable to find package Nope.Pkg. No packages exist with this id in source(s): /tmp/x",
                     "error NU1102: Unable to find package Nope.Pkg with version (>= 1.2.3)",
                     "error NU1301: Unable to load the service index for source https://api.nuget.org/v3/index.json."):
            with self.assertRaises(ct.SetupError, msg=text):
                self.run_script("echo '%s' >&2; exit 1" % text)

    def test_a_network_failure_is_not_a_verdict(self):
        for text in ("System.Net.Http.HttpRequestException: Name or service not known (api.nuget.org:443)",
                     "System.Net.Sockets.SocketException (111): Connection refused", "Temporary failure in name resolution"):
            res, _, _ = self.run_script("echo '%s' >&2; exit 1" % text)
            self.assertEqual((res["ran"], res["tests"]), (False, {}), (text, res))

    def test_a_missing_dotnet_binary_is_a_setup_error(self):
        d = tempfile.mkdtemp(prefix="ctdd-fakedn-")
        self.addCleanup(shutil.rmtree, d, True)
        os.makedirs(os.path.join(d, "test", "A"))
        open(os.path.join(d, "test", "A", "A.csproj"), "w").close()
        try:
            ct.DotnetAdapter().run(d, type("O2", (self.O,), {"dotnet": "/nonexistent/dotnet"}))
        except ct.SetupError:
            return
        except Exception as e:
            self.fail("raised %s, not a SetupError: %s" % (type(e).__name__, e))
        self.fail("no SetupError")


class DotnetMain(Base):
    """The options of the run reach the adapter, and what makes a run what it is is part of its cache entry."""

    def fake(self, d):
        fake = os.path.join(d, "dotnet")
        with open(fake, "w") as f:
            f.write('#!/bin/sh\nif [ "$1" = "--version" ]; then cat ' + d + '/version; exit 0; fi\nprintf "%s\\n" "$@" >> ' + d + "/argv\n"
                    + fake_trx(trx_doc(trx_result("Fx.T", "A", "Passed"))))
        os.chmod(fake, 0o755)
        return fake

    def test_the_sdk_version_and_the_arguments_are_part_of_a_cached_run_and_reach_dotnet(self):
        d = tempfile.mkdtemp(prefix="ctdd-fakedn-")
        self.addCleanup(shutil.rmtree, d, True)
        fake = self.fake(d)
        b = self.fx.commit("init", {"x.sln": "", "test/A/A.csproj": "", "src/A.cs": "a"})
        self.fx.commit("T-1: REFACTOR. x", {"src/A.cs": "b"})

        def runs(version, *extra):
            with open(os.path.join(d, "version"), "w") as f:
                f.write(version + "\n")
            rc, commits, summary = self.check(b, "--adapter", "dotnet", "--dotnet", fake, *extra)
            return rc, [c["status"] for c in commits], summary["suite_runs"]

        self.assertEqual(runs("10.0.116"), (0, ["PASS"], 2))
        self.assertEqual(runs("10.0.116"), (0, ["PASS"], 0))  # the same SDK, the same arguments: from the cache
        self.assertEqual(runs("10.0.117"), (0, ["PASS"], 2))  # another SDK is another run
        self.assertEqual(runs("10.0.117", "--dotnet-arg=-c", "--dotnet-arg=Release"), (0, ["PASS"], 2))
        with open(os.path.join(d, "argv")) as f:
            self.assertIn("Release", f.read().splitlines())


DN_LIB = ('<Project Sdk="Microsoft.NET.Sdk">\n  <PropertyGroup>\n    <TargetFramework>net9.0</TargetFramework>\n    <ImplicitUsings>enable</ImplicitUsings>\n'
          '    <Nullable>enable</Nullable>\n  </PropertyGroup>\n</Project>\n')
DN_TEST = ('<Project Sdk="Microsoft.NET.Sdk">\n  <PropertyGroup>\n    <TargetFramework>net9.0</TargetFramework>\n    <ImplicitUsings>enable</ImplicitUsings>\n'
           '    <Nullable>enable</Nullable>\n    <IsPackable>false</IsPackable>\n    <RollForward>LatestMajor</RollForward>\n  </PropertyGroup>\n'
           '  <ItemGroup>\n    <PackageReference Include="coverlet.collector" Version="6.0.2" />\n'
           '    <PackageReference Include="Microsoft.NET.Test.Sdk" Version="17.12.0" />\n    <PackageReference Include="xunit" Version="2.9.2" />\n'
           '    <PackageReference Include="xunit.runner.visualstudio" Version="2.8.2" />\n  </ItemGroup>\n'
           '  <ItemGroup>\n    <Using Include="Xunit" />\n    <ProjectReference Include="..\\..\\src\\Fx\\Fx.csproj" />\n  </ItemGroup>\n</Project>\n')
CALC_CS = "namespace Fx;\n\npublic static class Calc\n{\n    public static int Add(int a, int b) => a + b;\n}\n"
CALC_CS_STUB = CALC_CS.replace("}\n", "    public static int Mul(int a, int b) => 0;\n}\n")
CALC_CS_REAL = CALC_CS_STUB.replace("=> 0;", "=> a * b;")


def xfact(name, body, attr="Fact"):
    return "    [%s]\n    public void %s() { %s }\n" % (attr, name, body)


def xtest(cls, *members, pre=""):
    """A test class of Fx.Tests: members are xfact texts or raw member text; pre is text before the class."""
    return "namespace Fx.Tests;\n\n%spublic class %s\n{\n%s}\n" % (pre, cls, "".join(members))


DN_MUL_RED = {"src/Fx/Calc.cs": CALC_CS_STUB, "test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", "Assert.Equal(6, Calc.Mul(2, 3));"))}


class DnBase(Base):
    def setUp(self):
        super().setUp()
        self.dotnet = shutil.which(os.environ.get("CHECK_TDD_DOTNET") or "dotnet")
        if not self.dotnet:
            self.fail("no dotnet found, so the dotnet adapter is not being tested: put dotnet on the PATH or set CHECK_TDD_DOTNET (a skip would hide it)")

    def dn_base(self, test_csproj=DN_TEST, lib_csproj=DN_LIB):
        return self.fx.commit("init", {"fx.sln": "", "src/Fx/Fx.csproj": lib_csproj, "src/Fx/Calc.cs": CALC_CS,
                                       "test/Fx.Tests/Fx.Tests.csproj": test_csproj,
                                       "test/Fx.Tests/CalcTests.cs": xtest("CalcTests", xfact("Add", "Assert.Equal(3, Calc.Add(1, 2));"))})

    def check_dn(self, base, *extra):
        return self.check(base, "--adapter", "dotnet", *extra)

    def last_dn(self, base, *extra):
        rc, commits, _ = self.check_dn(base, *extra)
        self.assertTrue(commits, "no commits reported (rc=%s)" % rc)
        return rc, commits[-1]

    def red_with(self, body, stub=True, pre=""):
        b = self.dn_base()
        files = {"test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", body), pre=pre)}
        if stub:
            files["src/Fx/Calc.cs"] = CALC_CS_STUB
        self.fx.commit("T-1: RED. mul", files)
        return self.last_dn(b)[1]


class DotnetSuite(DnBase):
    def test_a_red_that_asserts_is_a_genuine_red(self):
        rec = self.red_with("Assert.Equal(6, Calc.Mul(2, 3));")
        self.assertEqual((rec["status"], rec["data"]["newly_failing"]), ("PASS", 1), rec)

    def test_a_green_flips_its_named_test(self):
        b = self.dn_base()
        self.fx.commit("T-1: RED. mul", DN_MUL_RED)
        self.fx.commit("T-1: GREEN. mul [tests: MulTests.Mul]", {"src/Fx/Calc.cs": CALC_CS_REAL})
        rc, rec = self.last_dn(b)
        self.assertEqual((rec["status"], rc, rec["data"]["flipped"]), ("PASS", 0, 1), rec)

    def test_a_crashed_test_host_is_not_a_red_and_is_not_cached(self):
        b = self.dn_base()
        self.fx.commit("T-1: RED. mul", {"test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", 'Environment.FailFast("boom");'))})
        rc, rec = self.last_dn(b)
        self.assertEqual((rc, rec["status"]), (1, "FAIL"), rec)
        self.assertIn("did not run", " | ".join(rec["reasons"]))
        self.assertIn("crashed", " | ".join(rec["reasons"]))
        _, _, again = self.check_dn(b)
        self.assertEqual(again["suite_runs"], 1, again)  # the base commit is cached; the crashed one is run again

    def test_a_package_the_local_cache_lacks_is_a_setup_error_and_not_a_verdict(self):
        b = self.dn_base(DN_TEST.replace("</ItemGroup>", '  <PackageReference Include="Nope.Missing.Pkg" Version="1.2.3" />\n  </ItemGroup>', 1))
        self.fx.commit("T-1: REFACTOR. x", {"src/Fx/Calc.cs": CALC_CS + "// c\n"})
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check_dn(b)
        self.assertEqual((rc, commits), (2, []), err.getvalue())
        self.assertIn("setup error", err.getvalue())
        self.assertIn("NU1101", err.getvalue())

    def test_a_red_whose_assert_has_an_empty_message_is_a_genuine_red(self):
        rec = self.red_with('Assert.True(Calc.Mul(2, 3) == 6, "");')
        self.assertEqual((rec["status"], rec["data"]["newly_failing"]), ("PASS", 1), rec)

    def test_a_red_that_throws_a_custom_exception_is_not_a_red(self):
        rec = self.red_with("throw new MyEx();", pre="public class MyEx : Exception { }\n\n")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_red_whose_stub_throws_a_framework_exception_is_not_a_red(self):
        for exc in ('ArgumentOutOfRangeException("b")', "NotImplementedException()"):
            self.fx.cleanup()
            self.fx = Fixture()
            b = self.dn_base()
            self.fx.commit("T-1: RED. mul", {"src/Fx/Calc.cs": CALC_CS_STUB.replace("=> 0;", "=> throw new %s;" % exc),
                                             "test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", "Assert.Equal(6, Calc.Mul(2, 3));"))})
            rc, rec = self.last_dn(b)
            self.assertEqual(rec["status"], "FAIL", (exc, rec))
            self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_red_that_does_not_compile_is_not_a_red(self):
        rec = self.red_with("Assert.Equal(6, Calc.Nope(2, 3));", stub=False)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("do not fail on an assertion (build)", " | ".join(rec["reasons"]))

    def test_an_assert_fail_and_a_failed_assert_throws_are_assertions(self):
        for body in ('Assert.Fail("not yet");', "Assert.Throws<ArgumentException>(() => Calc.Mul(2, 3));", "Assert.True(Calc.Mul(2, 3) == 6);"):
            self.fx.cleanup()
            self.fx = Fixture()
            rec = self.red_with(body)
            self.assertEqual(rec["status"], "PASS", (body, rec))

    def test_a_green_that_breaks_a_passing_test_fails(self):
        b = self.dn_base()
        self.fx.commit("T-1: RED. mul", DN_MUL_RED)
        self.fx.commit("T-1: GREEN. mul [tests: MulTests.Mul]", {"src/Fx/Calc.cs": CALC_CS_REAL.replace("a + b", "a - b")})
        rc, rec = self.last_dn(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("passed at the parent fail", " | ".join(rec["reasons"]))

    def test_a_green_may_name_its_test_in_every_form(self):
        for name in ("Mul", "MulTests", "Fx.Tests.MulTests", "MulTests.Mul", "Fx.Tests.MulTests.Mul", "MulTests::Mul"):
            self.fx.cleanup()
            self.fx = Fixture()
            b = self.dn_base()
            self.fx.commit("T-1: RED. mul", DN_MUL_RED)
            self.fx.commit("T-1: GREEN. mul [tests: %s]" % name, {"src/Fx/Calc.cs": CALC_CS_REAL})
            rc, rec = self.last_dn(b)
            self.assertEqual((rec["status"], rc), ("PASS", 0), (name, rec))

    def test_a_green_may_name_the_rows_of_a_theory_by_the_method_or_one_by_its_display_name(self):
        theory = xtest("MulTests", "    [Theory]\n    [InlineData(2, 3, 6)]\n    [InlineData(3, 3, 9)]\n    public void Mul(int a, int b, int e) { Assert.Equal(e, Calc.Mul(a, b)); }\n")
        for names, rows in (("MulTests.Mul", 2), ("MulTests.Mul(a: 2, b: 3, e: 6), MulTests.Mul(a: 3, b: 3, e: 9)", 2), ("MulTests", 2)):
            self.fx.cleanup()
            self.fx = Fixture()
            b = self.dn_base()
            self.fx.commit("T-1: RED. mul", {"src/Fx/Calc.cs": CALC_CS_STUB, "test/Fx.Tests/MulTests.cs": theory})
            self.fx.commit("T-1: GREEN. mul [tests: %s]" % names, {"src/Fx/Calc.cs": CALC_CS_REAL})
            rc, rec = self.last_dn(b)
            self.assertEqual((rec["status"], rec["data"]["flipped"]), ("PASS", rows), (names, rec))

    def test_a_green_that_edits_an_unrelated_test_file_fails(self):
        b = self.dn_base()
        self.fx.commit("T-1: RED. mul", DN_MUL_RED)
        weak = xtest("CalcTests", xfact("Add", "Assert.Equal(3, 3);"))
        self.fx.commit("T-1: GREEN. mul [tests: MulTests.Mul]", {"src/Fx/Calc.cs": CALC_CS_REAL, "test/Fx.Tests/CalcTests.cs": weak})
        rc, rec = self.last_dn(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("GREEN changes test file(s): test/Fx.Tests/CalcTests.cs", " | ".join(rec["reasons"]))

    def test_a_green_that_adds_a_test_support_file_fails_too(self):
        b = self.dn_base()
        self.fx.commit("T-1: RED. mul", DN_MUL_RED)
        self.fx.commit("T-1: GREEN. mul [tests: MulTests.Mul]", {"src/Fx/Calc.cs": CALC_CS_REAL, "test/Fx.Tests/Support.cs": "namespace Fx.Tests;\n\ninternal class Support { }\n"})
        rc, rec = self.last_dn(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("GREEN changes test file(s)", " | ".join(rec["reasons"]))

    ENABLED = ("namespace Fx;\n\npublic static class Calc\n{\n    public static bool Enabled => %s;\n    public static int Add(int a, int b) => a + b;\n"
               "    public static int Mul(int a, int b) => %s;\n}\n")
    ONLY_IF_ENABLED = ("namespace Fx.Tests;\n\npublic sealed class IfEnabledAttribute : FactAttribute\n{\n"
                       "    public IfEnabledAttribute() { if (!Fx.Calc.Enabled) Skip = \"disabled\"; }\n}\n")

    def enabled_base(self):
        return self.fx.commit("init", {"fx.sln": "", "src/Fx/Fx.csproj": DN_LIB, "src/Fx/Calc.cs": self.ENABLED % ("true", "0"),
                                       "test/Fx.Tests/Fx.Tests.csproj": DN_TEST, "test/Fx.Tests/IfEnabled.cs": self.ONLY_IF_ENABLED,
                                       "test/Fx.Tests/CalcTests.cs": xtest("CalcTests", xfact("Add", "Assert.Equal(3, Calc.Add(1, 2));", attr="IfEnabled"))})

    def test_a_green_that_turns_a_passing_test_into_a_skipped_one_fails(self):
        b = self.enabled_base()
        self.fx.commit("T-1: RED. mul", {"test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", "Assert.Equal(6, Calc.Mul(2, 3));"))})
        self.fx.commit("T-1: GREEN. mul [tests: MulTests.Mul]", {"src/Fx/Calc.cs": self.ENABLED % ("false", "a * b")})
        rc, rec = self.last_dn(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("are skipped", " | ".join(rec["reasons"]))
        self.assertEqual(rec["data"]["regressed"], 1, rec)

    def test_a_skipped_test_is_not_a_pass_so_a_green_cannot_flip_to_it(self):
        b = self.enabled_base()
        self.fx.commit("T-1: RED. mul", {"test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", "Assert.Equal(6, Calc.Mul(2, 3));", attr="IfEnabled"))})
        self.fx.commit("T-1: GREEN. mul [tests: MulTests.Mul]", {"src/Fx/Calc.cs": self.ENABLED % ("false", "0")})
        rc, rec = self.last_dn(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("named test(s) did not flip", " | ".join(rec["reasons"]))
        self.assertEqual(rec["data"]["flipped"], 0, rec)

    def test_a_red_whose_only_new_test_is_skipped_has_no_newly_failing_test_and_reports_the_skip(self):
        b = self.enabled_base()
        self.fx.commit("T-1: RED. mul", {"test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", "Assert.Fail(\"x\");", attr="Fact(Skip = \"later\")"))})
        rc, rec = self.last_dn(b)
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("no test newly fails", " | ".join(rec["reasons"]))
        self.assertEqual(rec["data"].get("skipped"), 1, rec)

    def test_a_harness_source_tree_is_product_in_a_red_and_in_a_green(self):
        b = self.dn_base()
        self.fx.commit("T-1: RED. mul", dict(DN_MUL_RED, **{"harness/notes.txt": "stub\n"}))
        self.fx.commit("T-1: GREEN. mul [tests: MulTests.Mul]", {"src/Fx/Calc.cs": CALC_CS_REAL, "harness/notes.txt": "".join("line %d\n" % i for i in range(20))})
        rc, rec = self.last_dn(b, "--max-green-lines", "10")
        self.assertEqual(rec["status"], "FAIL", rec)
        self.assertIn("product diff of", " | ".join(rec["reasons"]))
        self.assertNotIn("open RED changed", " | ".join(rec["reasons"]))

    def test_the_users_checkout_is_untouched_and_a_second_run_is_served_from_the_cache(self):
        b = self.dn_base()
        self.fx.commit("T-1: REFACTOR. x", {"src/Fx/Calc.cs": CALC_CS + "// c\n"})
        _, _, s1 = self.check_dn(b)
        _, _, s2 = self.check_dn(b)
        self.assertEqual((s1["suite_runs"] > 0, s2["suite_runs"], s2["cache_hits"] > 0), (True, 0, True), (s1, s2))
        for d in ("bin", "obj", os.path.join("src", "Fx", "bin"), os.path.join("test", "Fx.Tests", "obj")):
            self.assertFalse(os.path.exists(os.path.join(self.fx.dir, d)), d)


    XLIB = DN_LIB.replace("</Project>", '  <ItemGroup>\n    <PackageReference Include="xunit.assert" Version="2.9.2" />\n  </ItemGroup>\n</Project>')

    def test_a_product_stub_that_throws_an_xunit_assertion_exception_is_not_a_red(self):
        # xunit elides the type of Xunit.Sdk exceptions whoever throws them: the top frame, in product code, says it was a stub
        stubs = ("public static int Mul(int a, int b) => throw Xunit.Sdk.TrueException.ForNonTrueValue(\"faked\", false);\n",
                 "public static int Mul(int a, int b) => throw new Faked();\n}\npublic class Faked : Xunit.Sdk.XunitException { public Faked() : base(\"faked\") { }\n")
        for stub in stubs:
            self.fx.cleanup()
            self.fx = Fixture()
            b = self.dn_base(lib_csproj=self.XLIB)
            calc = "namespace Fx;\n\npublic static class Calc\n{\n    public static int Add(int a, int b) => a + b;\n    " + stub + "}\n"
            self.fx.commit("T-1: RED. mul", {"src/Fx/Calc.cs": calc, "test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", "Assert.Equal(6, Calc.Mul(2, 3));"))})
            rc, rec = self.last_dn(b)
            self.assertEqual(rec["status"], "FAIL", (stub, rec))
            self.assertIn("do not fail on an assertion (error)", " | ".join(rec["reasons"]))

    def test_a_real_assert_called_from_a_helper_class_under_test_is_a_genuine_red(self):
        b = self.dn_base()
        helper = "namespace Fx.Tests;\n\ninternal static class Check\n{\n    public static void Six(int v) { Assert.True(v == 6, \"no\"); }\n}\n"
        self.fx.commit("T-1: RED. mul", {"src/Fx/Calc.cs": CALC_CS_STUB, "test/Fx.Tests/Check.cs": helper,
                                         "test/Fx.Tests/MulTests.cs": xtest("MulTests", xfact("Mul", "Check.Six(Calc.Mul(2, 3));"))})
        rc, rec = self.last_dn(b)
        self.assertEqual((rec["status"], rec["data"]["newly_failing"]), ("PASS", 1), rec)


class DotnetNativePin(DnBase):
    """vendor/anvil is built from the pin of each commit, parent and commit alike, as its own TESTING.md says (`make so-release anvil-dump`):
    the harness tests need Native's anvil-dump, and a missing tool is a failure of the run (FileNotFoundException), never a skip."""

    MAKEFILE = ("so-release:\n\tmkdir -p lib/release\n\techo v1 > lib/release/libanvil.so\n"
                "anvil-dump:\n\tmkdir -p build/tools\n\techo tool > build/tools/anvil-dump\n")
    TOOL_TEST = xtest("ToolTests", xfact("The_tool_is_built", 'Assert.True(File.Exists(Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, '
                                       '"..", "..", "..", "..", "..", "vendor", "anvil", "build", "tools", "anvil-dump"))), "no anvil-dump");'))

    def setUp(self):
        super().setUp()
        self.vdir = tempfile.mkdtemp(prefix="ctdd-vendor-")
        self.addCleanup(shutil.rmtree, self.vdir, True)
        subprocess.run(["git", "-C", self.vdir, "init", "-q", "-b", "main"], check=True)
        self.vsha = self.vendor_commit(self.MAKEFILE)
        mods = os.path.join(self.fx.dir, ".git", "modules", "vendor")
        os.makedirs(mods)
        subprocess.run(["git", "clone", "-q", "--bare", self.vdir, os.path.join(mods, "anvil")], check=True)

    def vendor_commit(self, makefile):
        with open(os.path.join(self.vdir, "Makefile"), "w") as f:
            f.write(makefile)
        subprocess.run(["git", "-C", self.vdir, "add", "-A"], check=True)
        subprocess.run(["git", "-C", self.vdir, *GIT_ID, "commit", "-q", "-m", "v"], check=True)
        return subprocess.run(["git", "-C", self.vdir, "rev-parse", "HEAD"], check=True, capture_output=True, text=True).stdout.strip()

    def pin(self, sha, subject):
        """Commit a new vendor/anvil gitlink (fx.commit's `add -A` would drop it: the directory is not in the work tree)."""
        self.fx.run("update-index", "--add", "--cacheinfo", "160000,%s,vendor/anvil" % sha)
        self.fx.run("commit", "-q", "-m", subject)

    def test_the_library_and_anvil_dump_are_built_from_the_pin_of_the_commit(self):
        b = self.dn_base()
        self.fx.commit("T-1: RED. the tool is there", {"test/Fx.Tests/ToolTests.cs": self.TOOL_TEST})
        self.pin(self.vsha, "T-1: GREEN. pin native [tests: ToolTests.The_tool_is_built]")
        rc, commits, _ = self.check_dn(b)
        self.assertEqual([(c["status"], c["kind"]) for c in commits], [("PASS", "RED"), ("PASS", "GREEN")], commits)
        self.assertEqual(commits[-1]["data"]["flipped"], 1, commits[-1])

    def test_a_pin_that_will_not_build_is_a_setup_error_not_a_verdict(self):
        b = self.dn_base()
        bad = self.vendor_commit("so-release:\n\tfalse\n")
        subprocess.run(["git", "-C", os.path.join(self.fx.dir, ".git", "modules", "vendor", "anvil"), "fetch", "-q", self.vdir, "main"], check=True)
        self.pin(bad, "T-1: REFACTOR. pin broken")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, commits, _ = self.check_dn(b)
        self.assertEqual((rc, commits), (2, []))
        self.assertIn("vendor/anvil", err.getvalue())
        self.assertIn("so-release", err.getvalue())

    def test_a_pin_without_an_anvil_dump_target_is_still_run(self):
        b = self.dn_base()
        only_library = self.vendor_commit("so-release:\n\tmkdir -p lib/release\n\techo v1 > lib/release/libanvil.so\n")
        subprocess.run(["git", "-C", os.path.join(self.fx.dir, ".git", "modules", "vendor", "anvil"), "fetch", "-q", self.vdir, "main"], check=True)
        self.pin(only_library, "T-1: REFACTOR. pin a native that has no anvil-dump")
        rc, commits, _ = self.check_dn(b)
        self.assertEqual((rc, [c["status"] for c in commits]), (0, ["PASS"]), commits)


class DotnetSlnx(unittest.TestCase):
    """The .NET 10 SDK writes a new solution as `<name>.slnx`: that is a solution too (BlockWork Studio)."""
    def test_a_slnx_solution_with_a_test_project_picks_dotnet(self):
        d = tempfile.mkdtemp(prefix="ctdd-slnx-")
        self.addCleanup(shutil.rmtree, d, True)
        for p in ("blockwork.slnx", "test/BlockWork.Core.Tests/BlockWork.Core.Tests.csproj"):
            os.makedirs(os.path.dirname(os.path.join(d, p)), exist_ok=True)
            open(os.path.join(d, p), "w").close()
        try:
            picked = ct.pick_adapter(d, "auto", None).name
        except SystemExit as e:
            picked = str(e)
        self.assertEqual(picked, "dotnet")

    def test_the_tree_of_the_head_commit_decides_for_a_slnx_too(self):
        fx = Fixture()
        self.addCleanup(fx.cleanup)
        h = fx.commit("init", {"x.slnx": "", "test/A.Tests/A.Tests.csproj": "", "src/A/A.cs": ""})
        self.assertEqual(ct.detect_adapter(fx.dir, ["x"], h), "dotnet")


class DotnetSolutionWithoutPin(DnBase):
    """A solution with no vendor/anvil (the pure anvil.net port, BlockWork Studio): several src assemblies, a test project of each under
    test/, xunit's own Assert, a .slnx solution, auto-detected."""
    LIB2 = DN_LIB
    TEST2 = DN_TEST.replace("Fx.csproj", "Fx2.csproj").replace("src\\Fx\\", "src\\Fx2\\")

    def base(self):
        return self.fx.commit("init", {
            "fx.slnx": "<Solution />\n", "src/Fx/Fx.csproj": DN_LIB, "src/Fx/Calc.cs": CALC_CS,
            "src/Fx2/Fx2.csproj": self.LIB2, "src/Fx2/Calc2.cs": CALC_CS.replace("namespace Fx;", "namespace Fx2;").replace("Calc", "Calc2"),
            "test/Fx.Tests/Fx.Tests.csproj": DN_TEST, "test/Fx.Tests/CalcTests.cs": xtest("CalcTests", xfact("Add", "Assert.Equal(3, Calc.Add(1, 2));")),
            "test/Fx2.Tests/Fx2.Tests.csproj": self.TEST2,
            "test/Fx2.Tests/Calc2Tests.cs": ("namespace Fx2.Tests;\n\npublic class Calc2Tests\n{\n" + xfact("Add", "Assert.Equal(3, Calc2.Add(1, 2));") + "}\n")})

    def test_a_red_in_the_second_test_project_and_its_green_are_judged_with_no_pin_built(self):
        b = self.base()
        stub = CALC_CS.replace("namespace Fx;", "namespace Fx2;").replace("Calc", "Calc2")
        stub = stub.replace("}\n", "    public static int Mul(int a, int b) => 0;\n}\n")
        self.fx.commit("T-1: RED. mul", {"src/Fx2/Calc2.cs": stub, "test/Fx2.Tests/MulTests.cs":
                       "namespace Fx2.Tests;\n\npublic class MulTests\n{\n" + xfact("Mul", "Assert.Equal(6, Calc2.Mul(2, 3));") + "}\n"})
        self.fx.commit("T-1: GREEN. mul [tests: MulTests.Mul]", {"src/Fx2/Calc2.cs": stub.replace("=> 0;", "=> a * b;")})
        rc, commits, _ = self.check(b)
        self.assertEqual((rc, [(c["status"], c["kind"]) for c in commits]), (0, [("PASS", "RED"), ("PASS", "GREEN")]), commits)


class XunitV3Reports(unittest.TestCase):
    """xunit v3 on the VSTest logger (xunit.runner.visualstudio 3.x with Microsoft.NET.Test.Sdk) writes the same TRX as v2, with the v3
    texts of the assertions (`Assert.Equal() Failure: Values differ`). The shape is written by hand: no xunit.v3 package is in the offline
    cache, so a real v3 run could not be captured."""
    V3_EXECUTOR = "executor://xunit/VsTestRunner3/netcoreapp"

    def test_a_v3_assertion_is_an_assertion_and_a_v3_exception_is_an_error(self):
        a = trx_result("Fx.T", "Eq", "Failed", message="Assert.Equal() Failure: Values differ\nExpected: 6\nActual:   0", executor=self.V3_EXECUTOR)
        s = trx_result("Fx.T", "Str", "Failed", message="Assert.Equal() Failure: Strings differ\n          \u2193 (pos 0)", executor=self.V3_EXECUTOR)
        e = trx_result("Fx.T", "Boom", "Failed", message="System.InvalidOperationException : nope", executor=self.V3_EXECUTOR)
        t = ct.parse_trx([trx_doc(a, s, e)], "/w")
        self.assertEqual({k: v["k"] for k, v in t.items()}, {"Fx.T::Eq": "assertion", "Fx.T::Str": "assertion", "Fx.T::Boom": "error"})


LOC = "Fx.RoundTripTests::RoundTrip_EveryComponent_SurvivesSaveLoadEqual(component: Locator { NameHint = , Key = locator })"
LOC_SP = "Fx.RoundTripTests::RoundTrip_EveryComponent_SurvivesSaveLoadEqual(component:   Locator { NameHint =  ,  Key = x }  )"
LOC_SEQ = "Fx.RoundTripTests::RoundTrip_EveryComponent_SurvivesSaveLoadEqual(component: Locator { A = , , B = , })"
LOC_NEST = "Fx.RoundTripTests::RoundTrip_EveryComponent_SurvivesSaveLoadEqual(component: Outer { In = Locator { NameHint = , Key = k }, Tag = , })"
LOC_PLAIN = "Fx.RoundTripTests::RoundTrip_EveryComponent_SurvivesSaveLoadEqual(component: Locator { NameHint = n, Key = locator })"


class WhitespaceFaithfulNames(unittest.TestCase):
    """BR-2612-anvl-002: a dotnet theory row whose display name holds a record's ToString with empty members (`NameHint = , Key`)
    must be nameable in [tests: ...] and [corrects: ...]: the tag keeps the text between separators exactly."""
    OPTS = type("O", (), {"lenient_tests": False, "batch_limit": 10, "max_green_lines": 150, "max_enabling_lines": 30})

    def green(self, rows, flipping, msg):
        parent = {"ran": True, "tests": {t: {"s": "fail", "k": "assertion"} for t in rows}}
        cur = {"ran": True, "tests": {t: ({"s": "pass"} if t in flipping else {"s": "fail", "k": "assertion"}) for t in rows}}
        facts = {"sha": "b" * 40, "test_files": [], "input_files": [], "product_files": ["src/a.cs"], "product_lines": 5, "adapter": "dotnet",
                 "named": ct.parse_tests_tag(msg), "added_files": set(), "strict_green": False, "gate": {"path": None, "exists": False, "verdict": None},
                 "correction": {"names": [], "reason": ""}, "enabling": {"declared": False, "reason": ""}}
        state = {"open_reds": [{"sha": "a" * 40, "files": {"test/R.cs"}, "pending": set(rows)}]}
        return ct.judge("GREEN", parent, cur, facts, state, self.OPTS)[0]

    def test_the_exact_row_id_of_the_bws_commit_is_named_by_its_full_text(self):
        for tid in (LOC, LOC_SP, LOC_SEQ, LOC_NEST):
            full = tid.split("::")[1]
            self.assertEqual(self.green([tid], {tid}, "T-1: GREEN. x [tests: RoundTripTests.%s]" % full), [], tid)
            self.assertEqual(self.green([tid], {tid}, "T-1: GREEN. x [tests: %s]" % full), [], tid)

    def test_the_names_are_joined_back_to_the_exact_text_not_a_normalised_one(self):
        rows = {LOC, LOC_SP, LOC_SEQ, LOC_NEST, LOC_PLAIN}
        for tid in rows:
            full = tid.split("::")[1]
            parts = ct.parse_tests_tag("[tests: %s]" % full)
            self.assertEqual(ct.join_names(parts, rows, dotnet=True), [full], tid)

    def test_only_some_rows_flip_and_each_flipped_row_is_named(self):
        rows = [LOC, LOC_SP, LOC_SEQ, LOC_NEST, LOC_PLAIN]
        flip = {LOC, LOC_SEQ, LOC_PLAIN}
        named = ", ".join(t.split("::")[1] for t in (LOC, LOC_SEQ, LOC_PLAIN))
        self.assertEqual(self.green(rows, flip, "T-1: GREEN. x [tests: %s]" % named), [])
        left_out = ", ".join(t.split("::")[1] for t in (LOC, LOC_SEQ))
        self.assertIn("batch", " ".join(self.green(rows, flip, "T-1: GREEN. x [tests: %s]" % left_out)))
        wrong = ", ".join(t.split("::")[1] for t in (LOC, LOC_SEQ, LOC_PLAIN, LOC_NEST))
        self.assertIn("did not flip", " ".join(self.green(rows, flip, "T-1: GREEN. x [tests: %s]" % wrong)))

    def test_two_ids_that_differ_only_in_whitespace_are_two_tests(self):
        a, b, c = "Fx.T::M(x: 1, y: )", "Fx.T::M(x: 1,  y: )", "Fx.T::M(x: 1 , y: )"
        rows = [a, b, c]
        self.assertEqual(self.green(rows, {b}, "T-1: GREEN. x [tests: M(x: 1,  y: )]"), [])
        self.assertEqual(self.green(rows, {c}, "T-1: GREEN. x [tests: M(x: 1 , y: )]"), [])
        self.assertIn("did not flip", " ".join(self.green(rows, {a}, "T-1: GREEN. x [tests: M(x: 1,  y: )]")))
        self.assertIn("batch", " ".join(self.green(rows, {a, b}, "T-1: GREEN. x [tests: M(x: 1,  y: )]")))

    def test_a_list_still_splits_and_the_old_spacing_still_joins(self):
        rows = {"Fx.T::A", "Fx.T::B", "Fx.U::M(a: 1, b: 2)"}
        parts = ct.parse_tests_tag("[tests:A,  B ,M(a: 1, b: 2)]")
        self.assertEqual(parts, ["A", "B", "M(a: 1", "b: 2)"])
        self.assertEqual(ct.join_names(parts, rows, dotnet=True), ["A", "B", "M(a: 1, b: 2)"])
        self.assertEqual(ct.join_names(ct.parse_tests_tag("[tests: M(a: 1,b: 2)]"), rows, dotnet=True), ["M(a: 1, b: 2)"])

    def red(self, names, rows, passing):
        parent = {"ran": True, "tests": {t: {"s": "fail", "k": "assertion"} for t in rows}}
        cur = {"ran": True, "tests": {t: ({"s": "pass"} if t in passing else {"s": "fail", "k": "assertion"}) for t in rows}}
        corr = ct.parse_correction("T-1: RED. fix [corrects: %s]\n\nReason: owner ruled\n" % names)
        facts = {"sha": "b" * 40, "test_files": ["test/R.cs"], "input_files": [], "product_files": [], "product_lines": 0, "adapter": "dotnet",
                 "correction": corr, "added_files": set(), "named": []}
        state = {"open_reds": [{"sha": "a" * 40, "files": {"test/R.cs"}, "pending": set(rows)}]}
        return ct.judge("RED", parent, cur, facts, state, self.OPTS)[0]

    def test_a_correction_names_a_row_with_empty_members(self):
        rows = [LOC, LOC_SP, LOC_NEST]
        names = ", ".join(t.split("::")[1] for t in (LOC, LOC_NEST))
        self.assertEqual(self.red(names, rows, {LOC, LOC_NEST}), [])


# A fake dotnet for whole-range runs without an SDK. Each project has a Cases.txt of `name needle` lines: the test
# passes when src/Calc.cs holds the needle, else it fails on an xunit assertion raised in the project's own directory.
LAYOUT_DOTNET = """#!@PYTHON@
import os, sys
if sys.argv[1] == "--version":
    print("8.0.0")
    sys.exit(0)
folder = os.path.dirname(os.path.realpath(sys.argv[2]))
out = sys.argv[sys.argv.index("--results-directory") + 1]
src = open("src/Calc.cs").read()
res, defs, failed = "", "", 0
for n, line in enumerate(open(os.path.join(folder, "Cases.txt")).read().split("\\n")):
    if not line:
        continue
    name, needle = line.split()
    ok = needle in src
    failed += not ok
    err = "" if ok else ("<Output><ErrorInfo><Message>Assert.True() Failure</Message><StackTrace>   at Fx.T.%s() in %s/T.cs:line 1"
                         "</StackTrace></ErrorInfo></Output>" % (name, folder))
    res += '<UnitTestResult executionId="e%d" testName="Fx.T.%s" outcome="%s">%s</UnitTestResult>' % (n, name, "Passed" if ok else "Failed", err)
    defs += ('<UnitTest name="Fx.T.%s" id="t%d"><Execution id="e%d" /><TestMethod className="Fx.T" name="%s" '
             'adapterTypeName="executor://xunit/VsTestRunner2/netcoreapp" /></UnitTest>' % (name, n, n, name))
os.makedirs(out, exist_ok=True)
with open(os.path.join(out, "fake.trx"), "w") as f:
    f.write('<?xml version="1.0" encoding="utf-8"?><TestRun id="x" xmlns="@NS@"><Results>%s</Results>'
            '<TestDefinitions>%s</TestDefinitions></TestRun>' % (res, defs))
sys.exit(1 if failed else 0)
"""


class DotnetLayouts(Base):
    """RED and GREEN over a whole range for a .NET repo with tests/, and with both tests/ and test/."""

    def setUp(self):
        super().setUp()
        tools = tempfile.mkdtemp(prefix="ctdd-fakedn-")
        self.addCleanup(shutil.rmtree, tools, True)
        self.dotnet = os.path.join(tools, "dotnet")
        with open(self.dotnet, "w") as f:
            f.write(LAYOUT_DOTNET.replace("@PYTHON@", sys.executable).replace("@NS@", TRX_NS))
        os.chmod(self.dotnet, 0o755)

    def base(self, *folders):
        files = {"Fx.sln": "", "src/Calc.cs": "add\n"}
        for folder in folders:
            tag = folder.split("/")[0]
            files["%s/P.csproj" % folder] = ""
            files["%s/Cases.txt" % folder] = "add_%s add\n" % tag
        return self.fx.commit("init", files)

    def red(self, folder):
        tag = folder.split("/")[0]
        return self.fx.commit("T-1: RED. mul", {"%s/Cases.txt" % folder: "add_%s add\nmul_%s mul\n" % (tag, tag)})

    def verdicts(self, base):
        rc, commits, summary = self.check(base, "--dotnet", self.dotnet)
        return rc, [(c["kind"], c["status"]) for c in commits], commits

    def red_green(self, folders, red_in):
        b = self.base(*folders)
        self.red(red_in)
        self.fx.commit("T-1: GREEN. mul [tests: mul_%s]" % red_in.split("/")[0], {"src/Calc.cs": "add\nmul\n"})
        rc, verdicts, commits = self.verdicts(b)
        self.assertEqual((rc, verdicts), (0, [("RED", "PASS"), ("GREEN", "PASS")]), commits)

    def test_red_and_green_pass_with_the_tests_under_tests(self):
        self.red_green(["tests/Fx.Tests"], "tests/Fx.Tests")

    def test_red_under_tests_passes_in_a_repo_with_both(self):
        self.red_green(["test/Old.Tests", "tests/Fx.Tests"], "tests/Fx.Tests")

    def test_red_under_test_passes_in_a_repo_with_both(self):
        self.red_green(["test/Old.Tests", "tests/Fx.Tests"], "test/Old.Tests")

    def test_a_green_that_changes_a_file_under_tests_fails(self):
        b = self.base("tests/Fx.Tests")
        self.red("tests/Fx.Tests")
        self.fx.commit("T-1: GREEN. mul [tests: mul_tests]", {"src/Calc.cs": "add\nmul\n", "tests/Fx.Tests/Support.cs": "// x\n"})
        rc, verdicts, commits = self.verdicts(b)
        self.assertEqual((rc, verdicts), (1, [("RED", "PASS"), ("GREEN", "FAIL")]), commits)
        self.assertIn("GREEN changes test file(s): tests/Fx.Tests/Support.cs", " | ".join(commits[-1]["reasons"]))


if __name__ == "__main__":
    unittest.main(verbosity=1)
