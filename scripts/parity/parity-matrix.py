#!/usr/bin/env python3
"""parity-matrix: which Native changes does each variant's pin lack? (STANDARDS section 10)

Reads conformance/parity-ledger.txt and each variant's vendor/anvil pin. See scripts/parity/README.md.
"""
import collections
import os
import re
import subprocess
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


def git(repo, *args):
    """Run a read-only git command in repo; return stripped stdout, or None when git fails."""
    env = dict(os.environ, GIT_OPTIONAL_LOCKS="0")
    p = subprocess.run(["git", "-C", repo] + list(args), capture_output=True, text=True, env=env)
    return p.stdout.strip() if p.returncode == 0 else None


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
    out = []
    for no, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        f = line.split()
        if len(f) not in (3, 4):
            raise ConfigError("line %d: want '<name> <port|binding> <path> [<branch>]'" % no)
        if f[1] not in VARIANT_KINDS:
            raise ConfigError("line %d: unknown kind %r (one of %s)" % (no, f[1], ", ".join(VARIANT_KINDS)))
        out.append(Variant(f[0], f[1], os.path.expanduser(f[2]), f[3] if len(f) == 4 else None))
    return out


def apply_overrides(variants, overrides):
    """Replace paths: overrides is a list of 'name=path'. An unknown name raises ConfigError."""
    paths = {}
    names = [v.name for v in variants]
    for o in overrides:
        name, sep, path = o.partition("=")
        if not sep or name not in names or not path:
            raise ConfigError("override %r: want NAME=PATH with NAME one of %s" % (o, ", ".join(names)))
        paths[name] = os.path.expanduser(path)
    return [v._replace(path=paths.get(v.name, v.path)) for v in variants]


def read_pin(path, branch=None):
    """The vendor/anvil gitlink at the tip of the variant's default branch, read without touching the repo.
    Returns Pin(status, sha, ref, detail); status is ok, no-repo, no-branch or no-pin."""
    if not os.path.isdir(path):
        return Pin("no-repo", None, None, "%s is not a directory" % path)
    top = git(path, "rev-parse", "--git-dir")
    if top is None:
        return Pin("no-repo", None, None, "%s is not a git repository" % path)
    if branch:
        candidates = [branch]
    else:
        candidates = []
        head = git(path, "symbolic-ref", "-q", "refs/remotes/origin/HEAD")
        if head and head.startswith("refs/remotes/origin/"):
            candidates.append(head[len("refs/remotes/origin/"):])
        candidates += ["main", "master"]
    ref = None
    for c in candidates:
        if git(path, "rev-parse", "--verify", "-q", "refs/heads/%s^{commit}" % c):
            ref = c
            break
    if ref is None:
        return Pin("no-branch", None, None, "no branch %s" % " or ".join(dict.fromkeys(candidates)))
    entry = git(path, "ls-tree", "refs/heads/%s" % ref, "vendor/anvil")
    mode, _, rest = (entry or "").partition(" ")
    kind, _, rest = rest.partition(" ")
    sha = rest.split("\t")[0]
    if mode != "160000" or kind != "commit" or not sha:
        return Pin("no-pin", None, ref, "no vendor/anvil gitlink on %s" % ref)
    return Pin("ok", sha, ref, "")


def resolve_commit(native, ref):
    """The full sha of a commit, tag or branch in the Native repo, or None when it has none such."""
    return None


def check_entries(native, entries):
    """The entries whose commit the Native repo does not have."""
    return []


def compute_matrix(native, entries, variants):
    """The matrix as a plain dict (see README): native info, entries, and per variant its pin and one state per
    entry (mirrored, missing or unknown) with the missing count (None when the pin is unusable)."""
    pin = {"status": "", "sha": None, "ref": None, "detail": "", "describe": ""}
    return {"native": {}, "entries": [], "variants": [{"states": [], "missing": None, "pin": pin}]}


def strict_failures(matrix, native, ref):
    """(variant name, entry commit or None, reason) for every entry at or before `ref` that a variant lacks,
    and for every variant whose pin could not be read."""
    return None


def main(argv=None):
    return 0


if __name__ == "__main__":
    sys.exit(main())
