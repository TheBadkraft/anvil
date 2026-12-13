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


if __name__ == "__main__":
    unittest.main()
