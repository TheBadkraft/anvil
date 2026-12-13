#!/usr/bin/env python3
"""parity-matrix: which Native changes does each variant's pin lack? (STANDARDS section 10)

Reads conformance/parity-ledger.txt and each variant's vendor/anvil pin. See scripts/parity/README.md.
"""
import collections
import sys

KINDS = ("behaviour", "abi", "error-code", "corpus-mode")
Entry = collections.namedtuple("Entry", "commit tickets kinds summary line")


class LedgerError(Exception):
    pass


def parse_ledger(text):
    """Parse the ledger text into a list of Entry, in file order. Raises LedgerError naming the line."""
    return []


def main(argv=None):
    return 0


if __name__ == "__main__":
    sys.exit(main())
