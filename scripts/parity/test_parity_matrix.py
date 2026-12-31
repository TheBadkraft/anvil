#!/usr/bin/env python3
"""Tests for parity-matrix.py. Fixture repos are made in a temp dir; no real repo is read."""
import importlib.util
import json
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
anvl-java-binding binding /abs/anvl-java-binding master
"""


class ConfigTests(unittest.TestCase):
    def test_parse_config_fields(self):
        vs = pm.parse_config(CONFIG)
        self.assertEqual([v.name for v in vs], ["anvil.js", "anvl-py-binding", "anvl-java-binding"])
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


class CliTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        self.native, self.shas = make_native(self.root)
        self.ledger = os.path.join(self.root, "ledger.txt")
        self.write_ledger(HEADER + "".join("%s T-%s abi change %s\n" % (self.shas[n], n, n) for n in ("c2", "c3", "c4")))
        self.new = make_variant(self.root, "new", self.shas["c4"])
        self.old = make_variant(self.root, "old", self.shas["c2"])
        self.config = os.path.join(self.root, "variants.conf")
        with open(self.config, "w") as f:
            f.write("new port /nowhere/new\nold binding /nowhere/old\n")

    def write_ledger(self, text):
        with open(self.ledger, "w") as f:
            f.write(text)

    def run_cli(self, *args, variants=True):
        cmd = [sys.executable, "-B", os.path.join(HERE, "parity-matrix.py"), "--native", self.native, "--ledger", self.ledger,
               "--config", self.config]
        if variants:
            cmd += ["--variant", "new=" + self.new, "--variant", "old=" + self.old]
        p = subprocess.run(cmd + list(args), capture_output=True, text=True, env=GIT_ENV)
        return p.returncode, p.stdout, p.stderr

    def test_summary_table_has_pin_describe_and_missing_count(self):
        rc, out, err = self.run_cli()
        self.assertEqual(rc, 0, err)
        row_old = [ln for ln in out.splitlines() if ln.startswith("old")]
        row_new = [ln for ln in out.splitlines() if ln.startswith("new")]
        self.assertEqual(len(row_old), 1, out)
        self.assertIn(self.shas["c2"][:7], row_old[0])
        self.assertIn("v1", row_old[0])
        self.assertIn("2 of 3", row_old[0])
        self.assertIn("0 of 3", row_new[0])

    def test_missing_entries_are_listed_per_variant(self):
        rc, out, err = self.run_cli()
        self.assertIn("Missing, per variant", out)
        detail = out.split("Missing, per variant")[1]
        self.assertIn("T-c3", detail)
        self.assertIn(self.shas["c4"][:7] + " T-c4", detail)
        self.assertNotIn("T-c2", detail)

    def test_summary_only_leaves_out_the_detail(self):
        rc, out, err = self.run_cli("--summary-only")
        self.assertIn("2 of 3", out)
        self.assertNotIn("Missing, per variant", out)

    def test_json_is_machine_readable(self):
        rc, out, err = self.run_cli("--json")
        self.assertTrue(out.strip(), err)
        m = json.loads(out)
        self.assertEqual([v["name"] for v in m["variants"]], ["new", "old"])
        self.assertEqual(m["variants"][1]["states"], ["mirrored", "missing", "missing"])
        self.assertEqual(m["variants"][1]["missing"], 2)
        self.assertEqual(len(m["entries"]), 3)

    def test_a_missing_repo_is_reported_clearly(self):
        rc, out, err = self.run_cli("--variant", "old=" + os.path.join(self.root, "gone"))
        self.assertEqual(rc, 0, err)
        self.assertNotIn("Traceback", err)
        self.assertIn("no-repo", out)
        self.assertTrue(any(ln.startswith("old") and "n/a" in ln for ln in out.splitlines()), out)

    def test_strict_exits_1_for_a_gap_and_0_when_clean(self):
        rc, out, err = self.run_cli("--strict", "v1")
        self.assertEqual(rc, 0, err)
        rc, out, err = self.run_cli("--strict", self.shas["c3"])
        self.assertEqual(rc, 1, out)
        self.assertIn("old", err + out)
        self.assertIn("T-c3", err + out)
        rc, out, err = self.run_cli("--strict", self.shas["c4"])
        self.assertEqual(rc, 1)

    def test_strict_with_an_unknown_ref_is_a_usage_error(self):
        rc, out, err = self.run_cli("--strict", "no-such-tag")
        self.assertEqual(rc, 2)
        self.assertIn("no-such-tag", err)

    def test_a_bad_ledger_exits_2_and_names_the_line(self):
        self.write_ledger(HEADER + "%s T-1 abi fine\n%s T-2 speed slow\n" % (self.shas["c2"], self.shas["c3"]))
        rc, out, err = self.run_cli()
        self.assertEqual(rc, 2)
        self.assertIn("line 3", err)

    def test_a_ledger_commit_native_lacks_exits_2(self):
        self.write_ledger(HEADER + "%s T-1 abi ghost\n" % ("e" * 40))
        rc, out, err = self.run_cli()
        self.assertEqual(rc, 2)
        self.assertIn("e" * 12, err)

    def test_paths_come_from_the_config_unless_overridden(self):
        with open(self.config, "w") as f:
            f.write("new port %s\nold binding %s\n" % (self.new, self.old))
        rc, out, err = self.run_cli(variants=False)
        self.assertEqual(rc, 0, err)
        self.assertIn("2 of 3", out)
        rc, out, err = self.run_cli("--variant", "nope=/x", variants=False)
        self.assertEqual(rc, 2)


REPO_ROOT = os.path.dirname(os.path.dirname(HERE))


class ShippedDataTests(unittest.TestCase):
    """The ledger and the variants config that ship with Native."""

    def ledger(self):
        path = os.path.join(REPO_ROOT, "conformance", "parity-ledger.txt")
        self.assertTrue(os.path.exists(path), path)
        with open(path) as f:
            return pm.parse_ledger(f.read())

    def test_the_shipped_ledger_parses_and_is_not_empty(self):
        self.assertGreater(len(self.ledger()), 20)

    def test_every_shipped_ticket_is_a_rivet_id(self):
        es = self.ledger()
        self.assertTrue(es)
        for e in es:
            for t in e.tickets:
                self.assertRegex(t, r"^(BR|FR|SR)-\d{4}-anvl-[a-z0-9-]+$", "line %d" % e.line)

    def test_the_shipped_ledger_starts_after_v0_11_0_rc_and_is_oldest_first(self):
        es = self.ledger()
        self.assertTrue(es)
        self.assertTrue(es[0].summary)
        self.assertEqual(sorted(set(k for e in es for k in e.kinds)), sorted(pm.KINDS))

    # Every repo we ship that carries a vendor/anvil pin, with its kind. A new one is added here and to variants.conf
    # together (the list is stated, not found by scanning the disk). The Java FFM binding is anvl-java-binding
    # (JAVA-R0, 2026-12-15) and anvil.java the pure port; the .NET binding is anvl-net-binding (NET-R0, 2026-12-22,
    # assembly Anvil.Net.Interop) and anvil.net the pure port.
    SHIPPED = {"anvil.js": "port", "anvil.py": "port", "anvil.java": "port", "anvil.net": "port",
               "anvl-py-binding": "binding", "anvl-net-binding": "binding", "anvl-java-binding": "binding"}
    RETIRED = ("anvil.node", "anvil.wasm")  # owner 2026-12-12: retired with the anvil.js port

    def config(self):
        path = os.path.join(HERE, "variants.conf")
        self.assertTrue(os.path.exists(path), path)
        with open(path) as f:
            return {v.name: v for v in pm.parse_config(f.read())}

    def test_the_shipped_config_lists_every_shipped_repo_with_a_pin(self):
        vs = self.config()
        self.assertEqual({n: v.kind for n, v in vs.items()}, self.SHIPPED)
        self.assertEqual(vs["anvil.java"].branch, "master")
        self.assertEqual(vs["anvl-java-binding"].branch, "master")
        for name, v in vs.items():
            self.assertEqual(os.path.basename(v.path), name)
        for name in self.RETIRED:
            self.assertNotIn(name, vs)

    def test_the_shipped_config_freezes_the_two_old_bindings_at_v0_14_1_rc(self):
        frozen = {n: v.frozen for n, v in self.config().items() if v.frozen}
        self.assertEqual(frozen, {"anvl-java-binding": "v0.14.1-rc", "anvl-net-binding": "v0.14.1-rc"})


class FrozenTests(unittest.TestCase):
    """A variant frozen at a Native release (STANDARDS 10.8): `frozen=REF` in the config."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        self.native, self.shas = make_native(self.root)
        self.entries = ledger_for(self.shas)

    def matrix(self, pin, frozen):
        v = pm.Variant("v", "binding", make_variant(self.root, "v", pin), None, frozen)
        return pm.compute_matrix(self.native, self.entries, [v])

    def test_parse_config_reads_the_frozen_marker(self):
        vs = pm.parse_config("a binding /p/a frozen=v1\nb binding /p/b master frozen=v2\nc port /p/c\n")
        self.assertEqual([(v.branch, v.frozen) for v in vs], [(None, "v1"), ("master", "v2"), (None, None)])

    def test_an_empty_frozen_marker_is_refused(self):
        with self.assertRaises(pm.ConfigError) as cm:
            pm.parse_config("a binding /p/a frozen=\n")
        self.assertIn("line 1", str(cm.exception))

    def test_the_text_matrix_shows_a_frozen_variant(self):
        out = pm.render_text(self.matrix(self.shas["c2"], "v1"))
        row = [ln for ln in out.splitlines() if ln.startswith("v ")][0]
        self.assertIn("frozen at v1", row)
        self.assertIn("2 of 3", row)

    def test_strict_skips_what_a_frozen_variant_lacks_after_its_freeze(self):
        m = self.matrix(self.shas["c2"], "v1")
        self.assertEqual(pm.strict_failures(m, self.native, self.shas["c4"]), [])

    def test_strict_still_fails_a_frozen_variant_short_of_its_freeze(self):
        m = self.matrix(self.shas["c1"], "v1")
        self.assertEqual([f[1] for f in pm.strict_failures(m, self.native, self.shas["c4"])], [self.shas["c2"]])

    def test_the_cli_passes_strict_for_a_frozen_variant_and_refuses_an_unknown_freeze(self):
        ledger = os.path.join(self.root, "ledger.txt")
        with open(ledger, "w") as f:
            f.write(HEADER + "".join("%s T-%s abi change %s\n" % (self.shas[n], n, n) for n in ("c2", "c3", "c4")))
        old = make_variant(self.root, "old", self.shas["c2"])
        config = os.path.join(self.root, "variants.conf")
        cmd = [sys.executable, "-B", os.path.join(HERE, "parity-matrix.py"), "--native", self.native, "--ledger", ledger,
               "--config", config, "--strict", self.shas["c4"]]
        with open(config, "w") as f:
            f.write("old binding %s frozen=v1\n" % old)
        p = subprocess.run(cmd, capture_output=True, text=True, env=GIT_ENV)
        self.assertEqual(p.returncode, 0, p.stderr)
        with open(config, "w") as f:
            f.write("old binding %s frozen=no-such-tag\n" % old)
        p = subprocess.run(cmd, capture_output=True, text=True, env=GIT_ENV)
        self.assertEqual(p.returncode, 2, p.stderr)
        self.assertIn("no-such-tag", p.stderr)


if __name__ == "__main__":
    unittest.main()
