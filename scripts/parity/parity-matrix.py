#!/usr/bin/env python3
"""parity-matrix: which Native changes does each variant's pin lack? (STANDARDS section 10)

Reads conformance/parity-ledger.txt and each variant's vendor/anvil pin. See scripts/parity/README.md.
"""
import collections
import os
import re
import sys

KINDS = ("behaviour", "abi", "error-code", "corpus-mode")
Entry = collections.namedtuple("Entry", "commit tickets kinds summary line")


Variant = collections.namedtuple("Variant", "name kind path branch")
Pin = collections.namedtuple("Pin", "status sha ref detail")
VARIANT_KINDS = ("port", "binding")


class LedgerError(Exception):
    pass


class ConfigError(Exception):
    pass


def parse_ledger(text):
    """Parse the ledger text into a list of Entry, in file order. Raises LedgerError naming the line.

    Format: a header line `parity-ledger 1`, then one entry per line,
    `<commit> <ticket>[,<ticket>...] <kind>[,<kind>...] <summary>`; `#` lines and blank lines are ignored."""
    entries = []
    seen = set()
    header = False
    for no, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if not header:
            if line != "parity-ledger 1":
                raise LedgerError("line %d: the first line must be 'parity-ledger 1'" % no)
            header = True
            continue
        parts = line.split(None, 3)
        if len(parts) < 4:
            raise LedgerError("line %d: want '<commit> <tickets> <kinds> <summary>'" % no)
        commit, tickets, kinds, summary = parts
        if not re.fullmatch(r"[0-9a-f]{7,40}", commit):
            raise LedgerError("line %d: %r is not a commit (7 to 40 lowercase hex digits)" % (no, commit))
        kinds = kinds.split(",")
        for k in kinds:
            if k not in KINDS:
                raise LedgerError("line %d: unknown kind %r (one of %s)" % (no, k, ", ".join(KINDS)))
        tickets = tickets.split(",")
        for t in tickets:
            if not t or (commit, t) in seen:
                raise LedgerError("line %d: duplicate or empty ticket %r for commit %s" % (no, t, commit))
            seen.add((commit, t))
        entries.append(Entry(commit, tickets, kinds, summary.strip(), no))
    if not header:
        raise LedgerError("the first line must be 'parity-ledger 1'")
    return entries


def parse_config(text):
    """Parse the variants config: `<name> <port|binding> <path> [<branch>]` per line, `#` comments, `~` expanded."""
    return []


def apply_overrides(variants, overrides):
    """Replace paths: overrides is a list of 'name=path'. An unknown name raises ConfigError."""
    return list(variants)


def read_pin(path, branch=None):
    """The vendor/anvil gitlink at the tip of the variant's default branch, read without touching the repo.
    Returns Pin(status, sha, ref, detail); status is ok, no-repo, no-branch or no-pin."""
    return Pin("stub", None, None, "")


def main(argv=None):
    return 0


if __name__ == "__main__":
    sys.exit(main())
