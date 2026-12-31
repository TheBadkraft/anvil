#!/usr/bin/env python3
"""Tests for the parity grid in Rivet (FR-2612-anvl-007): the ANVL datasets parity-matrix.py writes, push-rivet.sh and
the widget definitions. Fixture repos are made in a temp dir and `rivet` is a stand-in: nothing is pushed."""
import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import test_parity_matrix as base  # noqa: E402  (the fixture repos)

pm = base.pm
SCRIPT = os.path.join(HERE, "push-rivet.sh")
WIDGETS = os.path.join(HERE, "widgets")


def commit_file(repo, path, text):
    full = os.path.join(repo, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w") as f:
        f.write(text)
    base.git(repo, "add", path)
    base.git(repo, "commit", "-q", "-m", "add " + path)


def changelog(*headings):
    return "# Changelog\n\n" + "".join("## %s\n\n- x\n\n" % h for h in headings)


class Fixture(unittest.TestCase):
    """A Native with tag v1 on c2 and a released version, and three variants."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        self.native, self.shas = base.make_native(self.root)
        commit_file(self.native, "docs/changelog.md", changelog("[Unreleased]", "[v1.2.0-rc] - (2026-12-30)", "[v1.1.0-rc]"))
        self.head = base.git(self.native, "rev-parse", "HEAD")
        self.entries = base.ledger_for(self.shas)

    def variant(self, name, pin, kind="port", frozen=None, release=None):
        path = base.make_variant(self.root, name, pin)
        commit_file(path, "CHANGELOG.md", changelog("[Unreleased]", "[v%s] - (2026-11-05)" % release) if release else changelog("[Unreleased]"))
        return pm.Variant(name, kind, path, None, frozen)

    def matrix(self, *variants):
        return pm.compute_matrix(self.native, self.entries, list(variants))


def fake_matrix(variants=1, entries=1, summary="x", name="v%d"):
    """A matrix as compute_matrix shapes it, without repos."""
    rows = [{"commit": "%040x" % i, "known": True, "tickets": ["T-%d" % i], "kinds": ["abi"], "summary": summary} for i in range(entries)]
    vs = [{"name": name % i, "kind": "port", "repo": name % i, "version": None, "frozen": None,
           "pin": {"status": "ok", "sha": "a" * 40, "detail": ""}, "states": ["mirrored"] * entries, "missing": 0} for i in range(variants)]
    return {"native": {"path": "/n", "head": "b" * 40, "describe": "", "version": None}, "entries": rows, "variants": vs}


class ValueTests(unittest.TestCase):
    def test_anvl_value_writes_bare_words_where_they_read_back_as_text(self):
        for s in ("anvil.js", "anvl-py-binding", "0.15.0-rc", "7332bfe", "0441da8", "behaviour/abi", "FR-2612-anvl-007"):
            self.assertEqual(pm.anvl_value(s), s)

    def test_anvl_value_quotes_what_would_read_as_something_else(self):
        for s in ("1234567", "12e4567", "1.5", "1e", "1.", "true", "false", "null", "include", "vars", "import",
                  "two words", "a,b", "//host", "-x", ""):
            self.assertEqual(pm.anvl_value(s), '"%s"' % s)

    def test_anvl_value_escapes_quoted_text(self):
        self.assertEqual(pm.anvl_value('a "b" \\c\nd\te\r'), '"a \\"b\\" \\\\c\\nd\\te\\r"')

    def test_anvl_value_writes_scalars(self):
        self.assertEqual([pm.anvl_value(v) for v in (None, True, False, 0, 12)], ["null", "true", "false", "0", "12"])


class SummaryTests(Fixture):
    def rows(self, text):
        self.assertEqual(text.splitlines()[:2], ["#!aml", "variants := ["])
        self.assertTrue(text.endswith("\n];\n"), text)
        return text.splitlines()[2:-1]

    def test_the_summary_has_a_native_core_row_first(self):
        rows = self.rows(pm.render_summary_anvl(self.matrix()))
        self.assertEqual(len(rows), 1)
        self.assertRegex(rows[0], r'^   \{ name := Native; kind := core; repo := anvil; version := 1\.2\.0-rc; pin := "?%s"?; '
                                  r"behind := 0; frozen := false; state := active; \}$" % self.head[:7])

    def test_the_summary_has_one_record_per_variant(self):
        text = pm.render_summary_anvl(self.matrix(self.variant("new.js", self.shas["c4"], release="0.3.0-rc"),
                                                  self.variant("old", self.shas["c2"], "binding", frozen="v1")))
        rows = self.rows(text)
        self.assertEqual(len(rows), 3, text)
        self.assertRegex(rows[1], r'^   \{ name := new\.js; kind := port; repo := new\.js; version := 0\.3\.0-rc; pin := "?%s"?; '
                                  r"behind := 0; frozen := false; state := active; \},?$" % self.shas["c4"][:7])
        self.assertRegex(rows[2], r'^   \{ name := old; kind := binding; repo := old; version := null; pin := "?%s"?; '
                                  r"behind := 2; frozen := true; state := frozen; \}$" % self.shas["c2"][:7])
        self.assertTrue(rows[0].endswith("},") and rows[1].endswith("},"), text)

    def test_an_unreadable_pin_is_null_not_zero(self):
        gone = pm.Variant("gone", "port", os.path.join(self.root, "absent"), None)
        rows = self.rows(pm.render_summary_anvl(self.matrix(gone)))
        self.assertIn("repo := gone; version := null; pin := null; behind := null;", rows[1])

    def test_the_released_version_is_the_newest_cut_changelog_section_on_the_default_branch(self):
        v = self.variant("v", self.shas["c4"], release="0.3.0")
        base.git(v.path, "checkout", "-q", "-b", "next")
        commit_file(v.path, "CHANGELOG.md", changelog("[v9.9.9]"))
        self.assertEqual(self.matrix(v)["variants"][0]["version"], "0.3.0")

    def test_the_cli_writes_the_summary_and_warns_about_an_unreadable_pin(self):
        ledger = os.path.join(self.root, "ledger.txt")
        with open(ledger, "w") as f:
            f.write(base.HEADER + "%s T-1 abi one\n" % self.shas["c2"])
        config = os.path.join(self.root, "variants.conf")
        with open(config, "w") as f:
            f.write("gone port %s\n" % os.path.join(self.root, "absent"))
        p = subprocess.run([sys.executable, "-B", os.path.join(HERE, "parity-matrix.py"), "--native", self.native, "--ledger", ledger,
                            "--config", config, "--anvl", "summary"], capture_output=True, text=True, env=base.GIT_ENV)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertEqual(p.stdout.splitlines()[:2], ["#!aml", "variants := ["], p.stdout)
        self.assertIn("gone", p.stderr)
        self.assertIn("no-repo", p.stderr)


class DetailTests(Fixture):
    def test_a_field_name_is_an_anvl_name(self):
        self.assertEqual([pm.field_name(n) for n in ("anvil.js", "anvl-py-binding", "Anvil.Net", "9x")],
                         ["anvil_js", "anvl_py_binding", "Anvil_Net", "v_9x"])

    def test_the_detail_has_one_record_per_ledger_entry(self):
        text = pm.render_detail_anvl(self.matrix(self.variant("a.js", self.shas["c4"]), self.variant("b", self.shas["c2"])))
        lines = text.splitlines()
        self.assertEqual(lines[:2], ["#!aml", "changes := ["], text)
        self.assertEqual(len(lines), 6, text)
        want = [("c2", "done", "done"), ("c3", "done", "missing"), ("c4", "done", "missing")]
        for line, (n, a, b) in zip(lines[2:-1], want):
            self.assertRegex(line, r'^   \{ sha := "?%s"?; ticket := T-%s; kinds := abi; a_js := %s; b := %s; \},?$'
                             % (self.shas[n][:7], n, a, b))
        self.assertEqual(lines[-1], "];")

    def test_a_frozen_variant_is_na_after_its_freeze_and_missing_before_it(self):
        text = pm.render_detail_anvl(self.matrix(self.variant("f", self.shas["c1"], "binding", frozen="v1")))
        self.assertEqual(re.findall(r" f := (\w+);", text), ["missing", "na", "na"])

    def test_an_unknown_pin_is_na(self):
        gone = pm.Variant("gone", "port", os.path.join(self.root, "absent"), None)
        self.assertEqual(re.findall(r" gone := (\w+);", pm.render_detail_anvl(self.matrix(gone))), ["na"] * 3)

    def test_two_variants_with_one_field_name_are_refused(self):
        m = fake_matrix(variants=2)
        m["variants"][0]["name"], m["variants"][1]["name"] = "a.b", "a-b"
        with self.assertRaises(pm.ConfigError) as cm:
            pm.render_detail_anvl(m)
        self.assertIn("a_b", str(cm.exception))


class LimitTests(unittest.TestCase):
    def test_more_than_64_fields_is_refused(self):
        text = pm.render_detail_anvl(fake_matrix(variants=61))
        self.assertEqual(text.count(" := "), 1 + 64)
        with self.assertRaises(pm.LimitError) as cm:
            pm.render_detail_anvl(fake_matrix(variants=62))
        self.assertIn("64", str(cm.exception))

    def test_more_than_10000_records_is_refused(self):
        # the byte limit comes first for the real datasets, so the record limit is shown with the smallest record
        self.assertEqual(pm.render_list("r", [{"a": 1}] * 10000).count("\n   { "), 10000)
        with self.assertRaises(pm.LimitError) as cm:
            pm.render_list("r", [{"a": 1}] * 10001)
        self.assertIn("10000", str(cm.exception))

    def test_more_than_256_kib_is_refused(self):
        with self.assertRaises(pm.LimitError) as cm:
            pm.render_summary_anvl(fake_matrix(variants=2000, name="v" * 60 + "%d"))
        self.assertIn("256", str(cm.exception))

    def test_an_empty_list_is_written_as_null(self):
        self.assertEqual(pm.render_detail_anvl(fake_matrix(entries=0)), "#!aml\nchanges := null;\n")


FAKE_RIVET = """#!/bin/sh
echo "$@" >> "$FAKE_LOG/calls"
cp "$6" "$FAKE_LOG/$4.anvl"
exit ${FAKE_RC:-0}
"""


class PushTests(Fixture):
    def setUp(self):
        super().setUp()
        self.log = os.path.join(self.root, "log")
        self.scratch = os.path.join(self.root, "scratch")
        bin_dir = os.path.join(self.root, "bin")
        for d in (self.log, self.scratch, bin_dir):
            os.makedirs(d)
        with open(os.path.join(bin_dir, "rivet"), "w") as f:
            f.write(FAKE_RIVET)
        os.chmod(os.path.join(bin_dir, "rivet"), 0o755)
        v = self.variant("v", self.shas["c2"])
        ledger = os.path.join(self.root, "ledger.txt")
        with open(ledger, "w") as f:
            f.write(base.HEADER + "%s T-1 abi one\n" % self.shas["c3"])
        config = os.path.join(self.root, "variants.conf")
        with open(config, "w") as f:
            f.write("v port %s\n" % v.path)
        self.args = ["--native", self.native, "--ledger", ledger, "--config", config]
        self.env = dict(base.GIT_ENV, PATH=bin_dir + os.pathsep + os.environ["PATH"], TMPDIR=self.scratch, FAKE_LOG=self.log,
                        PYTHONDONTWRITEBYTECODE="1", RIVET_CREDENTIALS_FILE=os.path.join(self.root, "creds"))

    def push(self, *args, **env):
        e = dict(self.env, **env)
        e = {k: v for k, v in e.items() if v is not None}
        return subprocess.run(["sh", SCRIPT] + list(args), capture_output=True, text=True, env=e)

    def calls(self):
        path = os.path.join(self.log, "calls")
        if not os.path.exists(path):
            return []
        with open(path) as f:
            return f.read().splitlines()

    def read(self, name):
        with open(os.path.join(self.log, name)) as f:
            return f.read()

    def test_it_refuses_without_a_credentials_file(self):
        for value in (None, ""):
            p = self.push(*self.args, RIVET_CREDENTIALS_FILE=value)
            self.assertEqual(p.returncode, 2, p.stderr)
            self.assertIn("RIVET_CREDENTIALS_FILE", p.stderr)
        self.assertEqual(self.calls(), [])

    def test_it_pushes_both_datasets_of_project_anvil(self):
        p = self.push(*self.args)
        self.assertEqual(p.returncode, 0, p.stderr)
        calls = [c.split() for c in self.calls()]
        self.assertEqual([(c[0], c[1], c[2]) for c in calls], [("data", "push", "anvil")] * 2)
        self.assertEqual([c[3] for c in calls], ["parity", "parity-changes"])
        self.assertTrue(self.read("parity.anvl").startswith("#!aml\nvariants := [\n"))
        self.assertIn("name := v;", self.read("parity.anvl"))
        self.assertTrue(self.read("parity-changes.anvl").startswith("#!aml\nchanges := [\n"))

    def test_its_temporary_folder_is_gone_afterwards_even_when_rivet_fails(self):
        for rc in ("0", "3"):
            p = self.push(*self.args, FAKE_RC=rc)
            self.assertEqual(p.returncode, int(rc), p.stderr)
            self.assertIn(self.scratch + os.sep, self.calls()[-1])
            self.assertEqual(os.listdir(self.scratch), [])

    def test_it_pushes_nothing_when_the_matrix_fails(self):
        p = self.push(*(self.args + ["--ledger", os.path.join(self.root, "absent")]))
        self.assertEqual(p.returncode, 2, p.stderr)
        self.assertIn("parity-matrix:", p.stderr)
        self.assertEqual(self.calls(), [])
        self.assertEqual(os.listdir(self.scratch), [])

    def test_a_dry_run_prints_both_datasets_and_pushes_nothing(self):
        p = self.push("--dry-run", *self.args, RIVET_CREDENTIALS_FILE=None)
        self.assertEqual(p.returncode, 0, p.stderr)
        for want in ("rivet data push anvil parity --from", "rivet data push anvil parity-changes --from",
                     "variants := [", "changes := ["):
            self.assertIn(want, p.stdout)
        self.assertEqual(self.calls(), [])
        self.assertEqual(os.listdir(self.scratch), [])

    def test_the_script_names_no_credentials_file(self):
        self.assertTrue(os.path.exists(SCRIPT), SCRIPT)
        with open(SCRIPT) as f:
            text = f.read()
        self.assertNotRegex(text, r"\.config|agents/|RIVET_CREDENTIALS_FILE=[^\s\"'.]|export RIVET")


class WidgetTests(unittest.TestCase):
    def widget(self, name):
        path = os.path.join(WIDGETS, name + ".anvl")
        self.assertTrue(os.path.exists(path), path)
        with open(path) as f:
            text = f.read()
        self.assertTrue(text.startswith("#!aml\n"), text)
        self.assertEqual(len(re.findall(r"^widget := \{", text, re.M)), 1)
        return text

    def one(self, text, key):
        found = re.findall(r"^\s*%s := ([^;]+);" % key, text, re.M)
        self.assertEqual(len(found), 1, key)
        return found[0]

    def columns(self, text):
        return re.findall(r"\{ field := (\w+);", text)

    def test_the_grid_draws_the_summary_on_the_project_page(self):
        text = self.widget("parity-grid")
        self.assertEqual([self.one(text, k) for k in ("kind", "dataset", "rows", "label", "place")],
                         ["grid", "parity", "variants", "name", "project"])
        fields = set(re.findall(r"(\w+) := ", pm.render_summary_anvl(fake_matrix()).split("\n")[2]))
        self.assertTrue(self.columns(text))
        self.assertLessEqual(set(self.columns(text)) | {"name", "behind", "state"}, fields)

    def test_the_grid_colours_by_how_far_behind_and_greys_the_frozen(self):
        text = self.widget("parity-grid")
        self.assertEqual(self.one(text, "color_by"), "behind")
        self.assertEqual(self.one(text, "thresholds"), "[ [0, green], [1, amber], [6, red] ]")
        self.assertIn("colors := { frozen := grey; };", text)
        self.assertIn("behind", self.columns(text))
        self.assertIn("state", self.columns(text))

    def test_the_changes_table_has_a_column_for_every_shipped_variant(self):
        text = self.widget("parity-changes")
        self.assertEqual([self.one(text, k) for k in ("kind", "dataset", "rows", "label", "place")],
                         ["table", "parity-changes", "changes", "ticket", "project"])
        with open(os.path.join(HERE, "variants.conf")) as f:
            names = [v.name for v in pm.parse_config(f.read())]
        self.assertEqual(self.columns(text), ["sha", "kinds"] + [pm.field_name(n) for n in names])
        for n in names:
            self.assertIn("{ field := %s; label := %s; }" % (pm.field_name(n), n), text)

    def test_the_changes_table_colours_each_value(self):
        text = self.widget("parity-changes")
        self.assertIn("colors := { done := green; missing := red; na := grey; };", text)


if __name__ == "__main__":
    unittest.main()
