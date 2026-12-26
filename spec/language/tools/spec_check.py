#!/usr/bin/env python3
"""spec_check.py - runs the ANVL Language Specification probes and cross-checks the spec text.

Usage: spec_check.py <spec dir> <anvil-dump> [--src <parser source root>] [--pin <commit>] [--area AREA] [-v]
  <spec dir> holds one *-spec.md (Part I: anvl-spec.md) and probes/.   Exit: 0 = MATCH 100%, 1 = not, 2 = usage error.

PROBE FORMAT. Probes live in probes/<AREA>/ (AREA = uppercase word); an ID is AREA-NNN (e.g. LEX-012).
  1. Single file:  probes/LEX/LEX-012.anvl (input, byte for byte) + probes/LEX/LEX-012.expect.
     The input may have another extension (LEX-012.amp, .asl); the .expect has the same stem.
  2. Directory:    probes/INC/INC-003/ holds `expect` and the input files; entry is main.anvl
     unless `expect` says `entry <name>`.
The dialect is chosen by anvil-dump itself: the entry file's extension (.anvl/.aml = AML,
.amp = AMP, .asl = ASL) or a `#!amp` / `#!asl` shebang first line; no directive is needed.
Includes resolve relative to the including file; the tool runs anvil-dump with the probe's
directory as cwd and passes the bare entry name, so printed paths are stable.

.expect directives, one per line; `#` comments and blank lines allowed:
  status ok | status error      required
  code 4017                     required when status error (the specific code; matches any
                                printed error record)
  name ANVL_ERR_...             optional, must match the printed name of the (coded) error
  at 1:5                        optional line:column of that error record
  args --fragment               optional extra anvil-dump arguments (--fragment, --identity)
  entry main.amp                optional, directory probes only
  dump-seq <substring>          repeatable: these must appear in this order in the dump
  dump <substring>              repeatable: dump output must contain it
  nodump <substring>            repeatable: dump output must not contain it
  same-as <PROBE-ID>            this probe's normalised dump must equal the other's

same-as uses the plain dump (not --identity: identity numbering only helps to compare values
inside ONE dump). Both dumps are normalised: the `input-bytes`, `identity` lines are dropped;
`bytes=N`, `*span=a-b`, `line=`/`column=` and `decl=` (all source-position/size dependent) are
blanked; `path="./x"` becomes `path="x"`. Value/structure lines remain, so inputs that differ
only in layout (spacing, comments, quoting) compare equal. A probe that itself passes
`args --identity` keeps its id=N fields, so identity-equivalence can be compared the same way.

MATCH. A run ends in `MATCH 100%` only when every probe passes, no citation is missing, no probe
is uncited, every catalogue code is covered or untestable, the catalogue agrees with the header,
and the pin holds: --src and --pin are given, --pin names the commit in the spec's status line
("main commit <hex>"), and --src is a git checkout whose HEAD is that commit, or a commit whose
reader sources (src/, include/, tools/, Makefile) are identical to it. A run with --area never
claims a match. anvil-dump reports no build commit; the run prints its dump-format version and the
binary's SHA-256, so a report names the reader it used.

CONF. A spec dir may hold `check.conf`: UTF-8, one `key value` per line, blank lines and `#` lines ignored. Keys:
`target <words>` (the make arguments of the CURRENT build; default `anvil-dump WITH_ASL=0`; each word is a target name
or a feature switch WITH_<NAME>=0 or =1, at least one target name; no other make variable), `tool <path>` (the dump tool
in the built tree; default build/tools/anvil-dump; a given --dump wins) and `header <path>` (repeatable; read in
addition to include/anvil_error_codes.h; one code number with two names across the headers fails the run). Refused with
exit 2, naming check.conf and the line: an unknown key, a key without a value, a second target or tool, another target
word, and a tool or header path that is absolute, holds `..`, or (with --src) resolves outside --src, and (with --src) a
header path that goes through a symlink or a header that is missing, not a regular file or not UTF-8, all before any
build; also a check.conf that is a symlink, is not a regular file or cannot be read. --check-current includes the header
files of check.conf in its dirty check, and refuses one that git does not track, as it refuses an untracked check.conf
in a spec dir inside --src. A dump tool that is not a regular, executable file (from check.conf or --dump) is refused
with exit 2.

CURRENT. `spec_check.py --check-current <spec dir> --src <tree> [--dump <anvil-dump>] [--area AREA] [-v]` runs the same
probe, citation, catalogue and header checks against --src with no pin. It refuses a dirty --src (an uncommitted or
untracked change under src, include, tools, Makefile, spec/language, a header named by check.conf, or the given spec dir
when it lies inside --src: exit 2, the paths named). Without --dump it builds anvil-dump from `git archive HEAD` of
--src (`make` with the target of check.conf, default `anvil-dump WITH_ASL=0`, in a temporary directory, removed
afterwards, --src never written); a failed build prints `build failed:` and exits 2. It never prints MATCH and never
touches the status line; it ends in `CURRENT OK` (exit 0), `CURRENT FAIL` (exit 1) or, for an --area run that passes,
`CURRENT PARTIAL` (exit 1: part of the probes ran). A FAIL line names the spec sections that cite the probe: `FAIL
LEX-001 (cited in 3.4)`.

Spec text: citations are bracketed ID lists, `[LEX-012, LEX-013]`. The catalogue is the markdown
table under a heading containing "Error codes"; rows start `| 4017 | ANVL_ERR_... |`; a row whose
last column contains `untestable` needs no probe. Optional line in the spec file:
`<!-- catalogue-scope: 2000-4499,5000-5099 -->` limits the header-completeness check.

Header codes are `ANVL_ERR_<NAME> = <N>`, `#define ANVL_ERR_<NAME> <N>` or
`#define ANVL_ERR_<NAME> ((anvl_err_code)<N>)`, <N> decimal, each `#define` alone on its line but for a comment; a
`#define` with any other value, and any other prefix, is not read. One number with two
names, in two headers or in the two forms of one header, fails the run.

Coverage. A catalogue code is covered by a probe that expects it (`status error` + `code`), or that has a `dump` or
`dump-seq` line with the tokens `code=<N> name=<NAME>`, NAME being the catalogue's; another NAME fails the run. `nodump`
lines cover nothing.
"""
import hashlib
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
from bisect import bisect
from collections import defaultdict

ID_RE = re.compile(r"^([A-Z]+)-(\d{3})$")
ERR_RE = re.compile(r"^error code=(\d+) name=(\S+) .*? line=(\d+) column=(\d+) ")
PIN_RE = re.compile(r"(?<!\S)code=([0-9]+)[ \t]+name=(\S+)")  # an error record in a dump line, as whole tokens
# the header forms of a code: an enum line, and a #define of a decimal number, bare or cast, alone but for a comment
ENUM_RE = re.compile(r"\b(ANVL_ERR_[A-Z0-9_]+)\s*=\s*(\d+)")
DEFINE_RE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(ANVL_ERR_[A-Z0-9_]+)[ \t]+"
                       r"(?:(0|[1-9][0-9]*)|\([ \t]*\([ \t]*anvl_err_code[ \t]*\)[ \t]*(0|[1-9][0-9]*)[ \t]*\))"
                       r"[ \t]*(?://.*|/\*[^*]*\*+(?:[^/*][^*]*\*+)*/[ \t]*)?$", re.M)
CORE_HEADER = "include/anvil_error_codes.h"
# what a spec dir without check.conf (or without a key in it) gets
CONF_DEFAULTS = {"target": ("anvil-dump", "WITH_ASL=0"), "tool": "build/tools/anvil-dump", "header": ()}
# A target word is one of these only. Building a dump tool needs feature switches, no other variable: SHELL, CC or a
# source dir would run or compile something else; make expands `$(...)` in a value and takes `-x` as an option.
ASSIGN_RE = re.compile(r"WITH_[A-Z0-9_]+=[01]")
TARGET_RE = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]*")


def usage(msg=None):
    if msg:
        print("spec_check: " + msg, file=sys.stderr)
    print(next(line for line in __doc__.split("\n") if line.startswith("Usage:")), file=sys.stderr)
    sys.exit(2)


def parse_args(argv):
    opts = {"src": None, "pin": "(none)", "area": None, "v": False, "check-current": None, "dump": None}
    pos = []
    i = 0
    while i < len(argv):
        a = argv[i]
        if a in ("--src", "--pin", "--area", "--check-current", "--dump"):
            if i + 1 >= len(argv):
                usage(a + " needs a value")
            opts[a[2:]] = argv[i + 1]
            i += 1
        elif a == "-v":
            opts["v"] = True
        elif a.startswith("-"):
            usage("unknown option " + a)
        else:
            pos.append(a)
        i += 1
    if opts["check-current"]:
        if pos or not opts["src"]:
            usage("--check-current <spec dir> needs --src <tree>")
        return opts["check-current"], opts["dump"], opts
    if len(pos) != 2:
        usage("need <spec dir> and <anvil-dump path>")
    return pos[0], pos[1], opts


def leaves_src(path, src):
    """True for an absolute path, one with `..`, or (src given) one that resolves outside src."""
    if os.path.isabs(path) or os.pardir in path.split("/") or "\0" in path:
        return True
    if not src:
        return False
    root = os.path.realpath(src)
    return os.path.commonpath([root, os.path.realpath(os.path.join(root, path))]) != root


def header_fault(src, rel):
    """Why the header rel of src cannot be read, or None."""
    path = os.path.join(src, rel)
    if not os.path.exists(path):
        return "is missing"
    if not os.path.isfile(path):
        return "is not a regular file"
    try:
        with open(path, encoding="utf-8") as f:
            f.read()
    except UnicodeDecodeError:
        return "is not UTF-8"
    except OSError as e:
        return "cannot be read: %s" % e.strerror
    return None


def rel_in_src(path, src, resolve=os.path.realpath):
    """path relative to src, both put through resolve ("." for src itself); None when it lies outside src."""
    rel = os.path.relpath(resolve(path), resolve(src))
    return None if rel.split(os.sep)[0] == os.pardir else rel


def untracked(src, rel):
    """True when git does not track the file rel of src: the dirty check never sees an ignored one."""
    return git(src, "ls-files", "--error-unmatch", "--", ":(literal)" + rel) is None


def read_conf(spec_dir, src, current):
    """The settings of <spec dir>/check.conf over CONF_DEFAULTS; anything wrong in the file is a usage error."""
    conf = dict(CONF_DEFAULTS)
    path = os.path.join(spec_dir, "check.conf")
    if not os.path.lexists(path):
        return conf
    if os.path.islink(path) or not os.path.isfile(path):
        usage("%s: not a regular file" % path)
    if current:
        rel = rel_in_src(path, src)
        if rel is not None and untracked(src, rel):
            usage("%s: not tracked in --src" % path)
    try:
        with open(path, encoding="utf-8") as f:
            lines = f.read().split("\n")
    except (OSError, UnicodeDecodeError) as e:
        usage("%s: cannot read: %s" % (path, e))
    seen = set()
    for n, raw in enumerate(lines, 1):
        words = raw.strip().split(None, 1)
        if not words or words[0].startswith("#"):
            continue
        key, at = words[0], "%s:%d: " % (path, n)
        if key not in CONF_DEFAULTS:
            usage(at + "unknown key %r" % key)
        if len(words) < 2:
            usage(at + "key %s has no value" % key)
        if key != "header" and key in seen:
            usage(at + "%s is given twice" % key)
        seen.add(key)
        value = words[1]
        if key == "target":
            conf[key] = value.split()
            bad = [w for w in conf[key] if not (ASSIGN_RE.fullmatch(w) or TARGET_RE.fullmatch(w))]
            if bad:
                usage(at + "target word %r is neither WITH_<NAME>=0|1 nor a target name" % bad[0])
            if not any(TARGET_RE.fullmatch(w) for w in conf[key]):
                usage(at + "target names no make target")
            continue
        if leaves_src(value, src):
            usage(at + "%s path %s leaves --src" % (key, value))
        if key == "header" and src:
            # git sees a symlink, not what is read through it: neither the dirty nor the tracked check would hold
            root = os.path.realpath(src)
            if os.path.realpath(os.path.join(root, value)) != os.path.normpath(os.path.join(root, value)):
                usage(at + "header path %s goes through a symlink" % value)
            fault = header_fault(src, value)
            if fault:
                usage(at + "header %s %s" % (value, fault))
            if current and untracked(src, value):
                usage(at + "header %s is not tracked in --src" % value)
        conf[key] = value if key == "tool" else conf[key] + (value,)
    return conf


def find_probes(probes_dir, area):
    """Returns {id: dict(dir, entry, expect_path)}; entry is a file name, resolved later."""
    found = {}
    if not os.path.isdir(probes_dir):
        return found
    for a in sorted(os.listdir(probes_dir)):
        adir = os.path.join(probes_dir, a)
        if not os.path.isdir(adir) or not re.fullmatch(r"[A-Z]+", a) or (area and a != area):
            continue
        for name in sorted(os.listdir(adir)):
            full = os.path.join(adir, name)
            if os.path.isdir(full) and ID_RE.match(name):
                found[name] = {"dir": full, "entry": "main.anvl", "expect": os.path.join(full, "expect")}
            elif name.endswith(".expect") and ID_RE.match(name[:-7]):
                pid = name[:-7]
                inputs = [f for f in os.listdir(adir) if f.startswith(pid + ".") and f != name]
                found[pid] = {"dir": adir, "entry": inputs[0] if len(inputs) == 1 else None,
                              "expect": full, "inputs": inputs}
    return found


def parse_expect(path):
    ex = {"dump": [], "nodump": [], "dump-seq": [], "args": [], "errors": []}
    try:
        lines = open(path, encoding="utf-8").read().splitlines()
    except OSError as e:
        ex["errors"].append("cannot read expect: %s" % e)
        return ex
    for n, raw in enumerate(lines, 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        key, _, val = line.partition(" ")
        val = val.strip()
        if key in ("dump", "nodump", "dump-seq"):
            ex[key].append(val)
        elif key == "args":
            ex["args"] = val.split()
        elif key in ("status", "code", "name", "at", "entry", "same-as"):
            ex[key] = val
        else:
            ex["errors"].append("expect line %d: unknown directive %r" % (n, key))
    if ex.get("status") not in ("ok", "error"):
        ex["errors"].append("expect: `status ok|error` is required")
    if ex.get("status") == "error" and "code" not in ex:
        ex["errors"].append("expect: `code` is required when status is error")
    return ex


def run_dump(dump, probe, ex):
    entry = ex.get("entry") or probe["entry"]
    if entry is None:
        return None, "cannot find exactly one input file for the probe"
    cmd = [dump] + ex["args"] + [entry]
    try:
        r = subprocess.run(cmd, cwd=probe["dir"], capture_output=True, timeout=60)
    except subprocess.TimeoutExpired:
        return None, "anvil-dump timed out"
    out = r.stdout.decode("utf-8", "replace")
    if r.returncode != 0:
        return None, "anvil-dump exit %d: %s" % (r.returncode, r.stderr.decode("utf-8", "replace").strip())
    return out, None


def normalise(out):
    keep = []
    for line in out.splitlines():
        if line.startswith(("input-bytes", "identity ")):
            continue
        line = re.sub(r"\bbytes=\d+", "bytes=_", line)
        line = re.sub(r"\b([a-z-]*span)=(\d+-\d+|none)", r"\1=_", line)
        line = re.sub(r"\b(line|column)=\d+", r"\1=_", line)
        line = re.sub(r'\bdecl=".*?(?<!\\)"', "decl=_", line)
        line = line.replace('path="./', 'path="')
        keep.append(line)
    return "\n".join(keep)


def check_probe(pid, probe, ex, out):
    """Returns a list of difference strings (empty = pass)."""
    diffs = list(ex["errors"])
    if out is None:
        return diffs
    out = out.replace('path="./', 'path="')  # dump/nodump see paths without a leading ./
    m = re.search(r"^status (\w+)$", out, re.M)
    status = m.group(1) if m else "?"
    if "status" in ex and status != ex["status"]:
        diffs.append("status: expected %s, got %s" % (ex["status"], status))
    errs = [ERR_RE.match(l) for l in out.splitlines() if l.startswith("error ")]
    errs = [e for e in errs if e]
    if ex.get("status") == "error":
        want = [e for e in errs if e.group(1) == ex.get("code")]
        if not want:
            diffs.append("code: expected %s, got %s" % (ex.get("code"), [e.group(1) for e in errs] or "none"))
        else:
            if "name" in ex and want[0].group(2) != ex["name"]:
                diffs.append("name: expected %s, got %s" % (ex["name"], want[0].group(2)))
            if "at" in ex and "%s:%s" % (want[0].group(3), want[0].group(4)) != ex["at"]:
                diffs.append("at: expected %s, got %s:%s" % (ex["at"], want[0].group(3), want[0].group(4)))
    for s in ex["dump"]:
        if s not in out:
            diffs.append("dump: missing %r" % s)
    for s in ex["nodump"]:
        if s in out:
            diffs.append("nodump: found %r" % s)
    pos = 0
    for s in ex["dump-seq"]:
        k = out.find(s, pos)
        if k < 0:
            diffs.append("dump-seq: %r not found after the previous dump-seq line" % s)
            break
        pos = k + len(s)
    return diffs


def dump_pins(ex):
    """The (code, name) error records that the probe's dump and dump-seq lines require; nodump lines require none."""
    return {(int(code), name) for line in ex["dump"] + ex["dump-seq"] for code, name in PIN_RE.findall(line)}


def read_spec(spec_path):
    text = open(spec_path, encoding="utf-8").read()
    cites = set()
    heads = [(m.start(), m.group(1)) for m in re.finditer(r"^#{2,3}[ \t]+(\d+(?:\.\d+)?)", text, re.M)]
    where = defaultdict(set)    # probe id -> the numbers of the sections that cite it
    for m in re.finditer(r"\[([A-Z]+-\d{3}(?:\s*,\s*[A-Z]+-\d{3})*)\]", text):
        ids = [x.strip() for x in m.group(1).split(",")]
        cites.update(ids)
        k = bisect(heads, (m.start(), "")) - 1
        for i in ids:
            where[i].add(heads[k][1] if k >= 0 else "?")
    scope = None
    m = re.search(r"<!--\s*catalogue-scope:\s*([\d,\s-]+?)\s*-->", text)
    if m:
        scope = [tuple(int(x) for x in r.split("-")) for r in m.group(1).replace(" ", "").split(",") if r]
    cat = {}      # code -> (name, untestable)
    in_cat = False
    for line in text.splitlines():
        if line.startswith("#"):
            in_cat = "error codes" in line.lower()
            continue
        if in_cat and line.startswith("|"):
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) >= 2 and cells[0].isdigit():
                cat[int(cells[0])] = (cells[1], "untestable" in cells[-1].lower())
    return cites, scope, cat, where


READER_PATHS = ["src", "include", "tools", "Makefile"]
CURRENT_PATHS = READER_PATHS + ["spec/language"]
build_proc = None   # the build step that is running, so main()'s cleanup can end it


# git hooks inherit these; under GIT_LITERAL_PATHSPECS `:(literal)x` is a file name that matches nothing
PATHSPEC_ENV = ("GIT_LITERAL_PATHSPECS", "GIT_GLOB_PATHSPECS", "GIT_NOGLOB_PATHSPECS", "GIT_ICASE_PATHSPECS")


def git(src, *args):
    env = {k: v for k, v in os.environ.items() if k not in PATHSPEC_ENV}
    r = subprocess.run(["git", "-C", src] + list(args), capture_output=True, text=True, env=env)
    return r.stdout.strip() if r.returncode == 0 else None


def check_pin(src, pin, spec_text):
    """Returns a list of error strings; empty means the pin holds."""
    errs = []
    m = re.search(r"main\s+commit\s+([0-9a-f]{7,40})", spec_text)
    spec_pin = m.group(1) if m else None
    if not spec_pin:
        errs.append("the spec's status line names no 'main commit <hex>'")
    if pin == "(none)":
        return errs + ["--pin is required for a match"]
    if spec_pin and not (pin.startswith(spec_pin) or spec_pin.startswith(pin)):
        errs.append("--pin %s is not the spec's commit %s" % (pin, spec_pin))
    head = git(src, "rev-parse", "HEAD")
    full = git(src, "rev-parse", "--verify", "--quiet", pin + "^{commit}")
    if head is None:
        errs.append("--src %s is not a git checkout" % src)
    elif full is None:
        errs.append("--pin %s is not a commit in --src" % pin)
    elif head == full:
        print("pin: --src HEAD is %s" % full[:12])
    else:
        diff = git(src, "diff", "--name-only", full, head, "--", *READER_PATHS)
        if diff is None or diff:
            errs.append("--src HEAD %s differs from the pin in reader sources: %s"
                        % (head[:12], " ".join((diff or "(git diff failed)").split()[:8])))
        else:
            print("pin: --src HEAD %s has the reader sources of %s" % (head[:12], full[:12]))
    return errs


def read_header(src, rel):
    """The header's codes, {number: name}, for its enum lines and for its #define lines."""
    text = open(os.path.join(src, rel), encoding="utf-8").read()
    enum = {int(m.group(2)): m.group(1) for m in ENUM_RE.finditer(text)}
    define = {int(m.group(2) or m.group(3)): m.group(1) for m in DEFINE_RE.finditer(text)}
    return enum, define


def read_headers(src, extra):
    """The codes of the core header and the extra ones, and a line for each number that two of them name differently."""
    codes, origin, twice = {}, {}, []
    for rel in (CORE_HEADER,) + extra:
        for form in read_header(src, rel):
            for code, name in form.items():
                if codes.setdefault(code, name) != name:
                    twice.append("code %d is defined twice: %s (%s), %s (%s)"
                                 % (code, codes[code], origin[code], name, rel))
                origin.setdefault(code, rel)
    return codes, twice


def build_dump(src, tmp, conf):
    """The dump tool built from `git archive HEAD` of src, inside tmp (src is never written); exits 2 on a failure."""
    tar = os.path.join(tmp, "src.tar")
    steps = [["git", "-C", src, "archive", "--format=tar", "-o", tar, "HEAD"], ["tar", "-x", "-C", tmp, "-f", tar],
             ["make", "-C", tmp, *conf["target"]]]
    global build_proc
    for cmd in steps:
        # its own session, so a signal to the group reaches whatever the step started (make's children)
        build_proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, start_new_session=True)
        stdout, stderr = build_proc.communicate()
        if build_proc.returncode != 0:
            print("build failed: %s exit %d: %s" % (" ".join(cmd[:3]), build_proc.returncode, (stdout + stderr)[-600:].strip()),
                  file=sys.stderr)
            sys.exit(2)
    return os.path.join(tmp, conf["tool"])


def stop_build(p):
    """Ends a build step that is still running, with the processes it started: SIGTERM to its group, SIGKILL after 5 s."""
    if p is None or p.pid <= 1 or p.poll() is not None:
        return
    for sig, wait in ((signal.SIGTERM, 5), (signal.SIGKILL, None)):
        try:
            os.killpg(p.pid, sig)
            p.wait(timeout=wait)
            return
        except ProcessLookupError:
            return
        except subprocess.TimeoutExpired:
            pass


def main():
    spec_dir, dump, opts = parse_args(sys.argv[1:])
    tmp = None
    signal.signal(signal.SIGTERM, lambda signum, frame: sys.exit(143))  # so the finally below runs on SIGTERM
    try:
        # read before the dirty check and the build; run() refuses a spec dir that is no directory
        current = bool(opts["check-current"])
        conf = read_conf(spec_dir, opts["src"], current) if os.path.isdir(spec_dir) else dict(CONF_DEFAULTS)
        if opts["check-current"]:
            paths = list(CURRENT_PATHS)
            # the given spec dir, as named (a symlink in it can be pointed elsewhere) and as it really is (--src can be
            # given through a symlink); "." (the --src root) is the whole tree
            rels = [rel_in_src(spec_dir, opts["src"], resolve) for resolve in (os.path.abspath, os.path.realpath)]
            paths.extend(":(literal)" + rel for rel in dict.fromkeys(rels) if rel is not None)
            paths.extend(":(literal)" + h for h in conf["header"])  # a name such as `:!src` is a file, not magic
            dirty = git(opts["src"], "status", "--porcelain", "--", *paths)
            if dirty is None or dirty:
                print("dirty --src: " + (dirty or "(git status failed)").replace("\n", "\n  "), file=sys.stderr)
                sys.exit(2)
            if not dump:
                tmp = tempfile.mkdtemp(prefix="spec-check-")
                dump = build_dump(opts["src"], tmp, conf)
        run(spec_dir, dump, opts, conf)
    finally:
        stop_build(build_proc)
        if tmp:
            shutil.rmtree(tmp, ignore_errors=True)


def find_spec(spec_dir):
    """The spec dir's one *-spec.md; none, or more than one, is a usage error naming what was found."""
    names = sorted(n for n in os.listdir(spec_dir)
                   if n.endswith("-spec.md") and os.path.isfile(os.path.join(spec_dir, n)))
    if not names:
        usage("spec dir %s holds no *-spec.md" % spec_dir)
    if len(names) > 1:
        usage("spec dir %s holds more than one *-spec.md: %s" % (spec_dir, ", ".join(names)))
    return os.path.join(spec_dir, names[0])


def run(spec_dir, dump, opts, conf):
    if not os.path.isdir(spec_dir) or not os.path.isfile(dump) or not os.access(dump, os.X_OK):
        usage("spec dir is not a directory, or anvil-dump is not executable")
    spec_path = find_spec(spec_dir)
    dump = os.path.abspath(dump)
    print("spec_check  pin=%s  anvil-dump=%s" % (opts["pin"], dump))
    with open(dump, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    first = subprocess.run([dump, "-"], input=b"", capture_output=True).stdout
    first = first.decode("utf-8", "replace").split("\n")[0] or "(no version line)"
    print("anvil-dump: %s, sha256 %s" % (first, digest))

    cites, scope, cat, where = read_spec(spec_path)
    probes = find_probes(os.path.join(spec_dir, "probes"), opts["area"])
    exps = {pid: parse_expect(p["expect"]) for pid, p in probes.items()}
    outs = {}
    npass = nfail = 0
    print("\n== Probes ==")
    for pid in sorted(probes):
        p, ex = probes[pid], exps[pid]
        diffs = []
        if p["entry"] is None and "entry" not in ex:
            diffs.append("cannot find exactly one input file for the probe")
            out = None
        else:
            out, err = run_dump(dump, p, ex)
            if err:
                diffs.append(err)
            outs[pid] = out
        diffs += check_probe(pid, p, ex, out)
        if "same-as" in ex and out is not None:
            other = ex["same-as"]
            if other not in probes:
                diffs.append("same-as: no probe %s" % other)
            else:
                if other not in outs:
                    o2, e2 = run_dump(dump, probes[other], exps[other])
                    outs[other] = o2
                if outs[other] is None or normalise(out) != normalise(outs[other]):
                    diffs.append("same-as %s: normalised dumps differ" % other)
        if diffs:
            nfail += 1
            print("FAIL %s%s" % (pid, " (cited in %s)" % ", ".join(sorted(where[pid])) if where.get(pid) else ""))
            for d in diffs:
                print("     - " + d)
        else:
            npass += 1
            if opts["v"]:
                print("PASS %s" % pid)
    if not opts["v"]:
        print("(%d PASS not listed; -v lists them)" % npass)

    cites_all = {c for c in cites if not opts["area"] or c.startswith(opts["area"] + "-")}
    missing = sorted(cites_all - set(probes))
    uncited = sorted(set(probes) - cites)
    print("\n== Citations ==")
    for c in missing:
        print("ERROR cited probe does not exist: %s" % c)
    for u in uncited:
        print("ERROR probe never cited: %s" % u)

    # catalogue coverage counts every probe's expected codes, whatever --area runs (an area run is still partial)
    every = exps if not opts["area"] else {k: parse_expect(p["expect"]) for k, p in
                                           find_probes(os.path.join(spec_dir, "probes"), None).items()}
    expected_codes = {int(ex["code"]) for ex in every.values()
                      if ex.get("status") == "error" and ex.get("code", "").isdigit()}
    misnamed = []
    for pid in sorted(every):
        for code, name in sorted(dump_pins(every[pid])):
            if code not in cat:
                continue
            if name == cat[code][0]:
                expected_codes.add(code)
            else:
                misnamed.append("probe %s pins code %d as %s, the catalogue says %s"
                                % (pid, code, name, cat[code][0]))
    covered = [c for c in sorted(cat) if c in expected_codes]
    untest = [c for c in sorted(cat) if c not in expected_codes and cat[c][1]]
    uncovered = [c for c in sorted(cat) if c not in expected_codes and not cat[c][1]]
    print("\n== Catalogue coverage ==")
    for line in misnamed:
        print("ERROR " + line)
    for c in uncovered:
        print("ERROR no probe expects code %d (%s)" % (c, cat[c][0]))
    for c in untest:
        print("untestable: %d (%s)" % (c, cat[c][0]))

    header_only = []
    twice = []
    if opts["src"]:
        print("\n== Header comparison ==")
        try:
            hdr, twice = read_headers(opts["src"], conf["header"])
        except (OSError, UnicodeDecodeError) as e:
            usage("cannot read header: %s" % e)
        for line in twice:
            print("ERROR " + line)

        def in_scope(c):
            return scope is None or any(lo <= c <= hi for lo, hi in scope)
        header_only = sorted(c for c in hdr if c not in cat and in_scope(c))
        by_k = defaultdict(list)
        for c in header_only:
            by_k[c // 1000].append(c)
        for k in sorted(by_k):
            print("header codes missing from catalogue, %dxxx (%d): %s" % (k, len(by_k[k]), ", ".join(map(str, by_k[k]))))
        out_of_scope = sum(1 for c in hdr if c not in cat and not in_scope(c))
        if out_of_scope:
            print("(%d header codes outside catalogue-scope not listed)" % out_of_scope)
        for c in sorted(cat):
            if c not in hdr:
                print("ERROR catalogue code %d (%s) is not in the header" % (c, cat[c][0]))
            elif hdr[c] != cat[c][0]:
                print("ERROR mismatch for %d: catalogue %s, header %s" % (c, cat[c][0], hdr[c]))
        for name in sorted({cat[c][0] for c in cat}):
            nums = [c for c in hdr if hdr[c] == name]
            if nums and not any(cat[n][0] == name for n in nums if n in cat):
                print("ERROR name %s: catalogue number differs from header %s" % (name, nums))
        cat_bad = [c for c in cat if c not in hdr or hdr[c] != cat[c][0]]
    else:
        cat_bad = []

    print("\nprobes %d pass %d fail %d; citations missing %d; uncited %d; "
          "catalogue codes %d covered %d untestable %d uncovered %d; header-only %d"
          % (len(probes), npass, nfail, len(missing), len(uncited), len(cat), len(covered),
             len(untest), len(uncovered), len(header_only)))
    ok = (nfail == 0 and not missing and not uncited and not uncovered and not header_only and not cat_bad
          and not twice and not misnamed)
    if opts["check-current"]:
        partial = ok and opts["area"]
        print("CURRENT PARTIAL" if partial else "CURRENT OK" if ok else "CURRENT FAIL")
        sys.exit(0 if ok and not partial else 1)
    if ok and opts["area"]:
        print("no MATCH claim: --area runs part of the probes")
        ok = False
    if ok and not opts["src"]:
        print("no MATCH claim: the header and pin checks need --src <parser source root>")
        ok = False
    if ok:
        pin_errs = check_pin(opts["src"], opts["pin"], open(spec_path, encoding="utf-8").read())
        for e in pin_errs:
            print("ERROR pin: " + e)
        ok = not pin_errs
    if ok:
        print("MATCH 100%")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
