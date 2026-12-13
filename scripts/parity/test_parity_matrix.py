#!/usr/bin/env python3
"""Tests for parity-matrix.py. Fixture repos are made in a temp dir; no real repo is read."""
import importlib.util
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SPEC = importlib.util.spec_from_file_location("parity_matrix", os.path.join(HERE, "parity-matrix.py"))
pm = importlib.util.module_from_spec(SPEC)
sys.modules["parity_matrix"] = pm
SPEC.loader.exec_module(pm)

A = "a" * 40
B = "b" * 40
HEADER = "parity-ledger 1\n"
GIT_ENV = dict(os.environ, GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@example.invalid", GIT_COMMITTER_NAME="t",
               GIT_COMMITTER_EMAIL="t@example.invalid", GIT_CONFIG_GLOBAL="/dev/null", GIT_CONFIG_SYSTEM="/dev/null")


def git(cwd, *args):
    p = subprocess.run(["git", "-C", cwd] + list(args), capture_output=True, text=True, env=GIT_ENV)
    if p.returncode != 0:
        raise RuntimeError("git %s: %s" % (" ".join(args), p.stderr))
    return p.stdout.strip()


def make_variant(root, name, pin, branch="main", extra=()):
    """A variant repo whose default branch commits the vendor/anvil gitlink `pin` (None: no gitlink)."""
    path = os.path.join(root, name)
    os.makedirs(path)
    git(path, "init", "-q", "-b", branch)
    with open(os.path.join(path, "README"), "w") as f:
        f.write(name)
    git(path, "add", "README")
    if pin:
        git(path, "update-index", "--add", "--cacheinfo", "160000,%s,vendor/anvil" % pin)
    git(path, "commit", "-q", "-m", "init")
    return path


class LedgerParseTests(unittest.TestCase):
    def test_parse_one_line_fields(self):
        es = pm.parse_ledger(HEADER + "%s BR-2611-anvl-parser-002 error-code the reader refuses nesting past 256 (4023)\n" % A)
        self.assertEqual(len(es), 1)
        e = es[0]
        self.assertEqual(e.commit, A)
        self.assertEqual(e.tickets, ["BR-2611-anvl-parser-002"])
        self.assertEqual(e.kinds, ["error-code"])
        self.assertEqual(e.summary, "the reader refuses nesting past 256 (4023)")

    def test_comments_and_blank_lines_are_skipped(self):
        es = pm.parse_ledger("# top\n\n" + HEADER + "# note\n\n%s T-1 abi one\n   \n" % A)
        self.assertEqual([e.commit for e in es], [A])

    def test_entries_keep_file_order_and_line_numbers(self):
        es = pm.parse_ledger(HEADER + "%s T-1 abi one\n%s T-2 behaviour two\n" % (B, A))
        self.assertEqual([e.commit for e in es], [B, A])
        self.assertEqual([e.line for e in es], [2, 3])

    def test_several_tickets_and_kinds(self):
        es = pm.parse_ledger(HEADER + "%s T-1,T-2 abi,error-code both\n" % A)
        self.assertEqual(len(es), 1)
        self.assertEqual(es[0].tickets, ["T-1", "T-2"])
        self.assertEqual(es[0].kinds, ["abi", "error-code"])

    def test_header_is_required(self):
        with self.assertRaises(pm.LedgerError) as cm:
            pm.parse_ledger("%s T-1 abi one\n" % A)
        self.assertIn("parity-ledger 1", str(cm.exception))

    def test_unknown_kind_names_the_line(self):
        with self.assertRaises(pm.LedgerError) as cm:
            pm.parse_ledger(HEADER + "%s T-1 abi one\n%s T-2 speedup two\n" % (A, B))
        self.assertIn("line 3", str(cm.exception))
        self.assertIn("speedup", str(cm.exception))

    def test_bad_commit_is_refused(self):
        for bad in ("xyz1234", "abc", "a" * 41):
            with self.assertRaises(pm.LedgerError, msg=bad):
                pm.parse_ledger(HEADER + "%s T-1 abi one\n" % bad)

    def test_missing_summary_is_refused(self):
        with self.assertRaises(pm.LedgerError):
            pm.parse_ledger(HEADER + "%s T-1 abi\n" % A)

    def test_duplicate_commit_and_ticket_is_refused(self):
        with self.assertRaises(pm.LedgerError) as cm:
            pm.parse_ledger(HEADER + "%s T-1 abi one\n%s T-1 abi again\n" % (A, A))
        self.assertIn("duplicate", str(cm.exception))

    def test_same_commit_may_carry_different_tickets(self):
        es = pm.parse_ledger(HEADER + "%s T-1 abi one\n%s T-2 behaviour two\n" % (A, A))
        self.assertEqual(len(es), 2)


CONFIG = """# name kind path [branch]
anvil.js port ~/anvil.js
anvl-py-binding binding /abs/py-binding
anvil.java binding /abs/anvil.java master
"""


class ConfigTests(unittest.TestCase):
    def test_parse_config_fields(self):
        vs = pm.parse_config(CONFIG)
        self.assertEqual([v.name for v in vs], ["anvil.js", "anvl-py-binding", "anvil.java"])
        self.assertEqual([v.kind for v in vs], ["port", "binding", "binding"])
        self.assertEqual(vs[1].path, "/abs/py-binding")

    def test_branch_is_optional(self):
        vs = pm.parse_config(CONFIG)
        self.assertEqual([v.branch for v in vs], [None, None, "master"])

    def test_tilde_is_expanded(self):
        vs = pm.parse_config(CONFIG)
        self.assertEqual(len(vs), 3)
        self.assertEqual(vs[0].path, os.path.expanduser("~/anvil.js"))

    def test_bad_kind_is_refused(self):
        with self.assertRaises(pm.ConfigError) as cm:
            pm.parse_config("x library /p\n")
        self.assertIn("line 1", str(cm.exception))

    def test_short_line_is_refused(self):
        with self.assertRaises(pm.ConfigError):
            pm.parse_config("x port\n")

    def test_override_replaces_a_path(self):
        vs = pm.apply_overrides(pm.parse_config(CONFIG), ["anvil.js=/elsewhere/js"])
        self.assertEqual(len(vs), 0 + 3)
        self.assertEqual(vs[0].path, "/elsewhere/js")
        self.assertEqual(vs[1].path, "/abs/py-binding")

    def test_override_of_unknown_variant_is_refused(self):
        with self.assertRaises(pm.ConfigError):
            pm.apply_overrides(pm.parse_config(CONFIG), ["nope=/x"])


class PinTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name

    def test_reads_the_committed_gitlink(self):
        path = make_variant(self.root, "v", A)
        pin = pm.read_pin(path)
        self.assertEqual((pin.status, pin.sha), ("ok", A))

    def test_a_staged_but_uncommitted_pin_is_ignored(self):
        path = make_variant(self.root, "v", A)
        git(path, "update-index", "--cacheinfo", "160000,%s,vendor/anvil" % B)
        self.assertEqual(pm.read_pin(path).sha, A)

    def test_reads_the_default_branch_not_the_checked_out_one(self):
        path = make_variant(self.root, "v", A)
        git(path, "checkout", "-q", "-b", "feature")
        git(path, "update-index", "--cacheinfo", "160000,%s,vendor/anvil" % B)
        git(path, "commit", "-q", "-m", "repin")
        self.assertEqual(pm.read_pin(path).sha, A)

    def test_master_is_found_when_there_is_no_main(self):
        path = make_variant(self.root, "v", A, branch="master")
        pin = pm.read_pin(path)
        self.assertEqual((pin.status, pin.sha), ("ok", A))

    def test_a_named_branch_is_honoured(self):
        path = make_variant(self.root, "v", A)
        git(path, "checkout", "-q", "-b", "release")
        git(path, "update-index", "--cacheinfo", "160000,%s,vendor/anvil" % B)
        git(path, "commit", "-q", "-m", "repin")
        self.assertEqual(pm.read_pin(path, "release").sha, B)

    def test_a_named_branch_that_does_not_exist_is_reported(self):
        path = make_variant(self.root, "v", A)
        self.assertEqual(pm.read_pin(path, "nope").status, "no-branch")

    def test_missing_repo_is_reported_not_raised(self):
        pin = pm.read_pin(os.path.join(self.root, "absent"))
        self.assertEqual(pin.status, "no-repo")
        self.assertTrue(pin.detail)

    def test_a_directory_that_is_not_a_repo_is_reported(self):
        os.makedirs(os.path.join(self.root, "plain"))
        self.assertEqual(pm.read_pin(os.path.join(self.root, "plain")).status, "no-repo")

    def test_a_repo_without_vendor_anvil_has_no_pin(self):
        path = make_variant(self.root, "v", None)
        self.assertEqual(pm.read_pin(path).status, "no-pin")

    def test_reading_leaves_the_repo_untouched(self):
        path = make_variant(self.root, "v", A)
        before = (sorted(os.listdir(os.path.join(path, ".git"))), git(path, "status", "--porcelain"), git(path, "rev-parse", "HEAD"))
        self.assertEqual(pm.read_pin(path).status, "ok")
        after = (sorted(os.listdir(os.path.join(path, ".git"))), git(path, "status", "--porcelain"), git(path, "rev-parse", "HEAD"))
        self.assertEqual(before, after)


def make_native(root):
    """A Native fixture: main has c1..c4 (tag v1 on c2); `side` branches off c2 and is not on main."""
    path = os.path.join(root, "native")
    os.makedirs(path)
    git(path, "init", "-q", "-b", "main")
    shas = {}
    for n in ("c1", "c2", "c3", "c4"):
        git(path, "commit", "-q", "--allow-empty", "-m", n)
        shas[n] = git(path, "rev-parse", "HEAD")
        if n == "c2":
            git(path, "tag", "v1")
    git(path, "checkout", "-q", "-b", "side", shas["c2"])
    git(path, "commit", "-q", "--allow-empty", "-m", "side")
    shas["side"] = git(path, "rev-parse", "HEAD")
    git(path, "checkout", "-q", "main")
    return path, shas


def ledger_for(shas, names=("c2", "c3", "c4")):
    return pm.parse_ledger(HEADER + "".join("%s T-%s abi change %s\n" % (shas[n], n, n) for n in names))


class MatrixTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        self.native, self.shas = make_native(self.root)
        self.entries = ledger_for(self.shas)

    def variant(self, name, pin, kind="port"):
        return pm.Variant(name, kind, make_variant(self.root, name, pin), None)

    def states(self, v):
        m = pm.compute_matrix(self.native, self.entries, [v])
        return m["variants"][0]

    def test_a_pin_at_the_entry_commit_counts_as_mirrored(self):
        r = self.states(self.variant("v", self.shas["c3"]))
        self.assertEqual(r["states"], ["mirrored", "mirrored", "missing"])

    def test_an_entry_newer_than_the_pin_is_missing(self):
        r = self.states(self.variant("v", self.shas["c1"]))
        self.assertEqual(r["states"], ["missing", "missing", "missing"])
        self.assertEqual(r["missing"], 3)

    def test_a_pin_on_a_side_branch_counts_what_it_descends_from(self):
        r = self.states(self.variant("v", self.shas["side"]))
        self.assertEqual(r["states"], ["mirrored", "missing", "missing"])

    def test_a_pin_native_does_not_have_makes_every_entry_unknown(self):
        r = self.states(self.variant("v", "d" * 40))
        self.assertEqual(r["states"], ["unknown"] * 3)
        self.assertEqual(r["pin"]["status"], "unknown-pin")
        self.assertIsNone(r["missing"])

    def test_a_missing_repo_keeps_its_reason_and_every_entry_is_unknown(self):
        v = pm.Variant("gone", "binding", os.path.join(self.root, "absent"), None)
        r = self.states(v)
        self.assertEqual(r["pin"]["status"], "no-repo")
        self.assertTrue(r["pin"]["detail"])
        self.assertEqual(r["states"], ["unknown"] * 3)

    def test_the_matrix_lists_entries_with_their_resolved_commit(self):
        m = pm.compute_matrix(self.native, self.entries, [self.variant("v", self.shas["c4"])])
        self.assertEqual([e["commit"] for e in m["entries"]], [self.shas[n] for n in ("c2", "c3", "c4")])
        self.assertEqual(m["entries"][0]["tickets"], ["T-c2"])
        self.assertEqual(m["variants"][0]["missing"], 0)

    def test_the_pin_is_described_by_the_nearest_tag(self):
        r = self.states(self.variant("v", self.shas["c3"]))
        self.assertTrue(r["pin"]["describe"].startswith("v1-1-g"), r["pin"]["describe"])

    def test_check_entries_reports_commits_native_does_not_have(self):
        es = pm.parse_ledger(HEADER + "%s T-1 abi real\n%s T-2 abi ghost\n" % (self.shas["c2"], "e" * 40))
        bad = pm.check_entries(self.native, es)
        self.assertEqual([e.commit for e in bad], ["e" * 40])


class StrictTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        self.native, self.shas = make_native(self.root)
        self.entries = ledger_for(self.shas)

    def failures(self, pin, ref):
        v = pm.Variant("v", "port", make_variant(self.root, "v", pin), None)
        m = pm.compute_matrix(self.native, self.entries, [v])
        return pm.strict_failures(m, self.native, ref)

    def test_a_variant_lacking_an_entry_at_or_before_the_ref_fails(self):
        f = self.failures(self.shas["c1"], "v1")
        self.assertTrue(f)
        self.assertEqual([x[0] for x in f], ["v"])
        self.assertEqual(f[0][1], self.shas["c2"])

    def test_entries_newer_than_the_ref_do_not_count(self):
        self.assertEqual(self.failures(self.shas["c2"], "v1"), [])

    def test_an_unreadable_pin_fails_strict(self):
        v = pm.Variant("gone", "binding", os.path.join(self.root, "absent"), None)
        m = pm.compute_matrix(self.native, self.entries, [v])
        f = pm.strict_failures(m, self.native, "v1")
        self.assertTrue(f)
        self.assertEqual(len(f), 1)
        self.assertIsNone(f[0][1])


if __name__ == "__main__":
    unittest.main()
