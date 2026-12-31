#!/usr/bin/env python3
"""parity-matrix: which Native changes does each variant's pin lack? (STANDARDS section 10)

Reads conformance/parity-ledger.txt and each variant's vendor/anvil pin. See scripts/parity/README.md.
"""
import argparse
import collections
import json
import os
import re
import subprocess
import sys

KINDS = ("behaviour", "abi", "error-code", "corpus-mode")
Entry = collections.namedtuple("Entry", "commit tickets kinds summary line")


Variant = collections.namedtuple("Variant", "name kind path branch frozen", defaults=(None,))
Pin = collections.namedtuple("Pin", "status sha ref detail")
VARIANT_KINDS = ("port", "binding")


class LedgerError(Exception):
    pass


class ConfigError(Exception):
    pass


class LimitError(Exception):
    pass


# a bare word (spec/grammar/anvl.ebnf bare-word) that reads back as the same text
BARE_WORD = re.compile(r"[A-Za-z0-9_./][A-Za-z0-9_.\-/:$]*")
RESERVED = ("true", "false", "null", "include", "import", "vars")
NUMBER_LIKE = re.compile(r"\d+(\.\d*)?([eE][+-]?\d*)?")  # numbers, and the malformed ones the reader refuses
ESCAPES = {"\\": "\\\\", '"': '\\"', "\n": "\\n", "\t": "\\t", "\r": "\\r"}
RELEASE_HEADING = re.compile(r"^## \[v?(\d+\.\d+\.\d+[^\]\s]*)\]", re.M)


def anvl_value(v):
    """A scalar in ANVL: a bare literal where it reads back as the same text, else a quoted string."""
    if v is None:
        return "null"
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    if BARE_WORD.fullmatch(v) and v not in RESERVED and not v.startswith("//") and not NUMBER_LIKE.fullmatch(v):
        return v
    return '"%s"' % "".join(ESCAPES.get(c, c) for c in v)


def released_version(repo, rev, path):
    """The newest release cut in the changelog `path` at `rev` (without its "v"), or None when there is none."""
    found = RELEASE_HEADING.search(git(repo, "show", "%s:%s" % (rev, path)) or "")
    return found.group(1) if found else None


def field_name(name):
    """A variant's name as an ANVL name (letters, digits and `_`, not starting with a digit)."""
    name = re.sub(r"[^A-Za-z0-9_]", "_", name)
    return "v_" + name if name[:1].isdigit() else name


MAX_RECORDS, MAX_FIELDS, MAX_BYTES = 10000, 64, 256 * 1024


def render_list(name, records):
    """A Rivet dataset: one named list of flat records; an empty one is `name := null;`."""
    if not records:
        return "#!aml\n%s := null;\n" % name
    if len(records) > MAX_RECORDS:
        raise LimitError("%s has %d records; Rivet takes at most %d" % (name, len(records), MAX_RECORDS))
    widest = max(len(r) for r in records)
    if widest > MAX_FIELDS:
        raise LimitError("%s has %d fields in a record; Rivet takes at most %d" % (name, widest, MAX_FIELDS))
    rows = ["   { %s }" % " ".join("%s := %s;" % (k, anvl_value(v)) for k, v in r.items()) for r in records]
    text = "#!aml\n%s := [\n%s\n];\n" % (name, ",\n".join(rows))
    if len(text.encode()) > MAX_BYTES:
        raise LimitError("%s is %d bytes; Rivet takes at most %d KiB" % (name, len(text.encode()), MAX_BYTES // 1024))
    return text


def summary_record(name, kind, version, sha, behind, frozen):
    # `state` repeats `frozen` as a word: a widget cannot colour by a boolean (`true` is not a key)
    return {"name": name, "kind": kind, "repo": "anvil" if kind == "core" else name, "version": version,
            "pin": sha[:7] if sha else None, "behind": behind, "frozen": frozen, "state": "frozen" if frozen else "active"}


def render_summary_anvl(matrix):
    """The `variants` dataset: Native first, then one record per variant."""
    n = matrix["native"]
    records = [summary_record("Native", "core", n["version"], n["head"], 0, False)]
    records += [summary_record(v["name"], v["kind"], v["version"], v["pin"]["sha"], v["missing"], bool(v["frozen"]))
                for v in matrix["variants"]]
    return render_list("variants", records)


def cell(state, frozen_covers):
    """done, missing, or na: a pin that cannot be read, or an entry newer than a frozen variant's freeze."""
    if state == "mirrored":
        return "done"
    return "missing" if state == "missing" and frozen_covers else "na"


def render_detail_anvl(matrix):
    """The `changes` dataset: one record per parity-ledger entry, one field per variant."""
    fields = [field_name(v["name"]) for v in matrix["variants"]]
    for f in fields:
        if fields.count(f) > 1 or f in ("sha", "ticket", "kinds"):
            raise ConfigError("two fields would be called %s; rename a variant" % f)
    records = []
    for i, r in enumerate(matrix["entries"]):
        record = {"sha": r["commit"][:7], "ticket": "/".join(r["tickets"]), "kinds": "/".join(r["kinds"])}
        for f, v in zip(fields, matrix["variants"]):
            covers = not v["frozen"] or is_ancestor(matrix["native"]["path"], r["commit"], v["frozen"])
            record[f] = cell(v["states"][i], covers)
        records.append(record)
    return render_list("changes", records)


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
    """Parse the variants config: `<name> <port|binding> <path> [<branch>] [frozen=<ref>]` per line, `#` comments,
    `~` expanded. `frozen=<ref>` marks a variant frozen at that Native release (STANDARDS 10.8)."""
    out = []
    for no, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        f = line.split()
        frozen = None
        if f[-1].startswith("frozen="):
            frozen = f.pop()[len("frozen="):]
            if not frozen:
                raise ConfigError("line %d: 'frozen=' needs a Native release" % no)
        if len(f) not in (3, 4):
            raise ConfigError("line %d: want '<name> <port|binding> <path> [<branch>] [frozen=<ref>]'" % no)
        if f[1] not in VARIANT_KINDS:
            raise ConfigError("line %d: unknown kind %r (one of %s)" % (no, f[1], ", ".join(VARIANT_KINDS)))
        out.append(Variant(f[0], f[1], os.path.expanduser(f[2]), f[3] if len(f) == 4 else None, frozen))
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
    return git(native, "rev-parse", "--verify", "-q", "%s^{commit}" % ref)


def check_entries(native, entries):
    """The entries whose commit the Native repo does not have."""
    return [e for e in entries if resolve_commit(native, e.commit) is None]


def is_ancestor(native, older, newer):
    """True when `older` is `newer` or reachable from it (git merge-base --is-ancestor)."""
    env = dict(os.environ, GIT_OPTIONAL_LOCKS="0")
    p = subprocess.run(["git", "-C", native, "merge-base", "--is-ancestor", older, newer], env=env, capture_output=True)
    return p.returncode == 0


def compute_matrix(native, entries, variants):
    """The matrix as a plain dict (see README): native info, entries, and per variant its pin and one state per
    entry (mirrored, missing or unknown) with the missing count (None when the pin is unusable)."""
    head = git(native, "rev-parse", "HEAD") or ""
    rows = []
    for e in entries:
        full = resolve_commit(native, e.commit)
        rows.append({"commit": full or e.commit, "known": full is not None, "tickets": list(e.tickets),
                     "kinds": list(e.kinds), "summary": e.summary})
    out = []
    for v in variants:
        pin = read_pin(v.path, v.branch)
        info = {"status": pin.status, "sha": pin.sha, "ref": pin.ref, "detail": pin.detail, "describe": ""}
        if pin.status == "ok":
            full = resolve_commit(native, pin.sha)
            if full is None:
                info["status"] = "unknown-pin"
                info["detail"] = "the Native repo has no commit %s" % pin.sha
            else:
                info["sha"] = full
                info["describe"] = git(native, "describe", "--tags", "--always", full) or ""
        version = released_version(v.path, "refs/heads/%s" % pin.ref, "CHANGELOG.md") if pin.ref else None
        states = []
        for r in rows:
            if info["status"] != "ok" or not r["known"]:
                states.append("unknown")
            else:
                states.append("mirrored" if is_ancestor(native, r["commit"], info["sha"]) else "missing")
        out.append({"name": v.name, "kind": v.kind, "path": v.path, "branch": v.branch, "frozen": v.frozen, "version": version,
                    "pin": info, "states": states,
                    "missing": None if info["status"] != "ok" else states.count("missing")})
    return {"native": {"path": native, "head": head, "describe": git(native, "describe", "--tags", "--always", "HEAD") or "",
                       "version": released_version(native, "HEAD", "docs/changelog.md")},
            "entries": rows, "variants": out}


def strict_failures(matrix, native, ref):
    """(variant name, entry commit or None, reason) for every entry at or before `ref` that a variant lacks,
    and for every variant whose pin could not be read. A frozen variant answers only for the entries that are also
    at or before its freeze."""
    out = []
    older = [i for i, r in enumerate(matrix["entries"]) if r["known"] and is_ancestor(native, r["commit"], ref)]
    for v in matrix["variants"]:
        if v["pin"]["status"] != "ok":
            out.append((v["name"], None, "pin unreadable (%s): %s" % (v["pin"]["status"], v["pin"]["detail"])))
            continue
        for i in older:
            if v["states"][i] == "missing":
                r = matrix["entries"][i]
                if v["frozen"] and not is_ancestor(native, r["commit"], v["frozen"]):
                    continue
                out.append((v["name"], r["commit"], "%s %s" % (",".join(r["tickets"]), r["summary"])))
    return out


def kind_text(v):
    return "%s, frozen at %s" % (v["kind"], v["frozen"]) if v["frozen"] else v["kind"]


def render_text(matrix, summary_only=False):
    n = matrix["native"]
    lines = ["ANVL parity matrix: Native %s (%s), ledger of %d entries" % (n["describe"], n["head"][:7], len(matrix["entries"])), ""]
    rows = [("#", "Variant", "Kind", "Pin", "Describe", "Missing")]
    for i, v in enumerate(matrix["variants"], 1):
        p = v["pin"]
        if p["status"] == "ok":
            rows.append((str(i), v["name"], kind_text(v), p["sha"][:7], p["describe"], "%d of %d" % (v["missing"], len(matrix["entries"]))))
        else:
            rows.append((str(i), v["name"], kind_text(v), "-", "%s: %s" % (p["status"], p["detail"]), "n/a"))
    # the name column leads the line so that a row starts with the variant name
    widths = [max(len(r[c]) for r in rows) for c in range(6)]
    for r in rows:
        lines.append("  ".join([r[1].ljust(widths[1]), r[0].rjust(widths[0]), r[2].ljust(widths[2]), r[3].ljust(widths[3]),
                                r[5].ljust(widths[5]), r[4]]).rstrip())
    if summary_only:
        return "\n".join(lines) + "\n"
    lines += ["", "Entries (+ mirrored, - missing, ? unknown; columns are the # of the variants above):"]
    marks = {"mirrored": "+", "missing": "-", "unknown": "?"}
    for i, r in enumerate(matrix["entries"]):
        cells = " ".join(marks[v["states"][i]] for v in matrix["variants"])
        lines.append("  %s  %s  %-26s %s" % (r["commit"][:7], cells, ",".join(r["tickets"]), "/".join(r["kinds"])))
    lines += ["", "Missing, per variant:"]
    for v in matrix["variants"]:
        if v["pin"]["status"] != "ok":
            lines.append("  %s: cannot say (%s: %s)" % (v["name"], v["pin"]["status"], v["pin"]["detail"]))
            continue
        gaps = [r for r, st in zip(matrix["entries"], v["states"]) if st == "missing"]
        lines.append("  %s (pin %s %s): %s" % (v["name"], v["pin"]["sha"][:7], v["pin"]["describe"], "none" if not gaps else "%d" % len(gaps)))
        for r in gaps:
            lines.append("    %s %s %s %s" % (r["commit"][:7], ",".join(r["tickets"]), "/".join(r["kinds"]), r["summary"]))
    return "\n".join(lines) + "\n"


def main(argv=None):
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="Print which parity-ledger entries each variant's vendor/anvil pin lacks.")
    ap.add_argument("--native", default=os.path.dirname(os.path.dirname(here)), help="the Native repo (default: this one)")
    ap.add_argument("--ledger", help="default: <native>/conformance/parity-ledger.txt")
    ap.add_argument("--config", default=os.path.join(here, "variants.conf"))
    ap.add_argument("--variant", action="append", default=[], metavar="NAME=PATH", help="override a variant's repo path")
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    ap.add_argument("--summary-only", action="store_true")
    ap.add_argument("--anvl", choices=("summary", "detail"), help="write a Rivet dataset in ANVL")
    ap.add_argument("--strict", metavar="REF", help="exit 1 when a variant lacks an entry at or before REF (a Native commit or tag)")
    a = ap.parse_args(argv)
    native = os.path.abspath(a.native)
    try:
        with open(a.ledger or os.path.join(native, "conformance", "parity-ledger.txt")) as f:
            entries = parse_ledger(f.read())
        with open(a.config) as f:
            variants = apply_overrides(parse_config(f.read()), a.variant)
    except (OSError, LedgerError, ConfigError) as e:
        print("parity-matrix: %s" % e, file=sys.stderr)
        return 2
    if resolve_commit(native, "HEAD") is None:
        print("parity-matrix: %s is not a Native git repository" % native, file=sys.stderr)
        return 2
    bad = check_entries(native, entries)
    if bad:
        for e in bad:
            print("parity-matrix: ledger line %d: Native has no commit %s" % (e.line, e.commit), file=sys.stderr)
        return 2
    for v in variants:
        if v.frozen and resolve_commit(native, v.frozen) is None:
            print("parity-matrix: %s frozen=%s: Native has no such commit or tag" % (v.name, v.frozen), file=sys.stderr)
            return 2
    ref = None
    if a.strict:
        ref = resolve_commit(native, a.strict)
        if ref is None:
            print("parity-matrix: --strict %s: Native has no such commit or tag" % a.strict, file=sys.stderr)
            return 2
    matrix = compute_matrix(native, entries, variants)
    if a.anvl:
        for v in matrix["variants"]:
            if v["pin"]["status"] != "ok":
                print("parity-matrix: %s: pin unreadable (%s): %s" % (v["name"], v["pin"]["status"], v["pin"]["detail"]), file=sys.stderr)
        try:
            sys.stdout.write({"summary": render_summary_anvl, "detail": render_detail_anvl}[a.anvl](matrix))
        except (LimitError, ConfigError) as e:
            print("parity-matrix: %s" % e, file=sys.stderr)
            return 2
    elif a.json:
        print(json.dumps(matrix, indent=2))
    else:
        sys.stdout.write(render_text(matrix, a.summary_only))
    if ref:
        fails = strict_failures(matrix, native, ref)
        for name, commit, why in fails:
            print("parity-matrix: --strict %s: %s lacks %s %s" % (a.strict, name, (commit or "-")[:7], why), file=sys.stderr)
        if fails:
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
