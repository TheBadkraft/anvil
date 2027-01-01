#!/usr/bin/env python3
"""check-tdd: mechanical checker of the strict-TDD protocol (agents/STANDARDS.md section 3).

    check-tdd.py <repo> <base>..<head> [options]

Replays the commits of base..head (oldest first) in a scratch clone, runs the repo's test suite at
each commit and at its parent, classifies each commit by its subject tag and checks the rules:

  <ticket>: RED.       builds and runs; a test that passed (or did not exist) at the parent now fails,
                       and every newly failing test fails on an ASSERTION (never a TypeError, a missing
                       export, a build error or a crash). Test files change; product code only as stubs.
  <ticket>: GREEN.     no test that passed at the parent fails; at least one that failed passes; the test
                       files of the open REDs are unchanged. Name the targets: [tests: a, b]. Tests that
                       flipped beyond the named ones are a FAIL (a batch).
                       A RED may also carry a declared correction of a WRONG pending test of an open RED: `[corrects: a, b]`
                       (same names as [tests: ...]) and a `Reason: ...` line in the body. The named pending tests may then pass,
                       change, be renamed or be removed, and the RED needs no newly failing test; a pending test not named still
                       weakens (FAIL). Every name must be a pending test; no reason, or a stray name, is a FAIL. Only a RED.
                       One name, one test (a file or class name that covers several pending tests is refused). Every named test must
                       pass or disappear (one that still fails is not corrected). No collateral: a test that passed at the parent must
                       still pass, and only the test files that contain the corrected tests change (new files may be added).
                       The tag and the Reason line are read only from the subject and the trailer paragraphs, never from earlier prose.
                       The notes and the pass record (`corrections`) list each corrected test and the reason.
                       A GREEN may be ENABLING: it declares `[enabling]` and carries a `Reason: ...` line (both read only from the subject
                       and the trailer paragraphs, as `[corrects: ...]` is). It may then flip more than --batch-limit tests, provided its
                       changed lines are at most --max-enabling-lines (default 30; the 150-line limit does not apply to it; every changed line of every non-test file counts, whatever the adapter calls product, a line counts max(1, ceil(characters / 120)), a rename is an add plus a delete, a bare CR is a line break; a binary change or a gitlink (submodule pin) change is refused), every flipped
                       test was pending (failing) in an open RED, no test that passed at the parent changes outcome, and it changes no
                       test file (any adapter). `[tests: ...]` must still cover every flipped test; under [enabling] only, one name may
                       cover several tests (node `file`, python `file`, gradle/JUnit `Class`, dotnet `Class`; a `Class.Method`, `file > name`
                       or `file::name` still names one test). Only a GREEN may be enabling; a stray [enabling] or no reason is a FAIL.
                       The notes and the pass record (`enabling`: commit, flip count, changed lines, reason) list each enabling GREEN.
                       An ordinary GREEN keeps the --batch-limit (10) and --max-green-lines (150) limits, and its names. Its product lines (only what the adapter calls
                       product, as before) are weighed as an enabling GREEN's lines are (BR-2612-anvl-tooling-010): a changed line counts max(1, ceil(characters / 120)),
                       a rename is an add plus a delete, a bare CR is a line break (CRLF is one). A binary product file has no text lines and weighs 0 (a GREEN
                       whose only product change is binary counts 1); the 150 limit does not see its size.
  <ticket>: PERF.      suite fully green before and after, no test file changed, and a gate record
                       [gate: path] that says fail -> pass.
  <ticket>: REFACTOR.  suite green before and after, no test file changed, the same set of tests.
  anything else        must not touch product code.

Adapters (--adapter, default auto): node (package.json), native (test/unit), python (tooling: scripts/ and .claude/hooks/),
pypackage (a pyproject.toml repo with tests/, as anvil.py: product src/ and the vendor/anvil pin, tests tests/ under pytest;
it builds vendor/anvil from each commit's pin and needs an interpreter with pytest: --python, CHECK_TDD_PYTHON, <repo>/.venv).
gradle (a Gradle/JUnit repo, as anvl-java-binding: build.gradle(.kts) and src/test; product is every source set under src/ except src/test/ (src/main/,
src/harness/, src/testFixtures/) and the vendor/anvil pin, tests are src/test/; runs `./gradlew --no-daemon test` (or --gradle BIN, --gradle-task,
--gradle-arg=--offline) in the scratch clone and reads build/test-results/*/*.xml, every Test task. A failure is an assertion only when its type
name is a known assertion type (AssertionError, AssertionFailedError, MultipleFailuresError, ComparisonFailure, *AssertionError,
*AssertionFailedError); any other throwable and any build failure is an error, not a RED. A skipped test is never a pass, and a test that passed
and is skipped later is a regression. A GREEN changes no test file. Name tests as Class::method(), method, or the class (all its tests).)
dotnet (a .NET solution repo, as anvil.net: a .sln or .slnx and a test project under test/ or tests/; product is src/, harness/ and the vendor/anvil pin, tests are test/ and tests/;
runs `dotnet test` with the TRX logger on every project under test/ and tests/ in the scratch clone, offline: an empty restore source, so only the NuGet global packages
folder serves it, and a missing package is a setup error (--dotnet BIN, --dotnet-arg); the pin is built first (`make so-release anvil-dump`). The TRX has no exception-type field: a failure is an assertion only
when its message names no type (xunit and NUnit leave out the type of their own assertion exceptions) or names Xunit.Sdk.*Exception, NUnit's
AssertionException or MSTest's AssertFailedException, and only for an outcome Failed (a Timeout, Aborted or unknown outcome is an error whatever its message);
any other type, an xunit cleanup failure, a build failure (<build:project>) and a crashed test host (not cached) are errors. xunit elides the type of every
Xunit.Sdk exception, a product stub's too, so the stack decides: an assertion counts only when the first frame with a file path (it needs a PDB; Release builds emit portable PDBs too) is under
the checkout and not under src/, harness/ or vendor/anvil; no frame with a path, or one outside the checkout, is an error (fail safe). A skipped test is never
a pass. A GREEN changes no test file. Name tests as Class.Method, Class::Method, method, or the class (a theory's rows included); only the dotnet adapter's
ids get these dotnet aliases.)

What a name in [tests: ...] / [corrects: ...] may contain: the list splits at every comma outside `[...]`, then neighbouring pieces
are joined back, the longest join first, into the exact text of a real test id (or of one of its aliases above): the text between the
commas is kept as written, spaces included, so a dotnet row `M(component: Locator { NameHint = , Key = k })`, one with ",  " runs
or spaces inside the parentheses, or a nested record, is named by writing it as the runner prints it. Only the whitespace around a whole
name is stripped. Two ids that differ only in whitespace are two tests, and a name matches only an id whose text is equal to it. A
hand-written tag that spaces its commas differently (`M(a: 1,b: 2)` for `M(a: 1, b: 2)`) still joins, but only when no exact join exists.

Run it under the memory cap, on your own cores (STANDARDS section 8):
  systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 -p RuntimeMaxSec=900 -- \
      taskset -c 6-7 python3 scripts/tdd/check-tdd.py ~/Projects/repos/anvil.js 8d484da..022aa4c

Exit: 0 all PASS, 1 any FAIL, 2 usage or environment error, 3 incomplete (--budget reached; run again,
results are cached per commit SHA).
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

ADAPTER_VERSION = "4"
HERE = os.path.dirname(os.path.abspath(__file__))
ANSI = re.compile(r"\x1b\[[0-9;]*m")
TAG = re.compile(r"^(?P<ticket>[A-Za-z0-9._/-]+(?:,\s*[A-Za-z0-9._/-]+)*): (?P<kind>RED|GREEN|PERF|REFACTOR)\.")
GATE_TAG = re.compile(r"\[gate:\s*([^\]\s]+)\s*\]")
ATTRIBUTION_LINE = re.compile(r"^\s*(Co-Authored-By|Signed-off-by):", re.I)
REASON_LINE = re.compile(r"^[ \t]*reason:[ \t]*(\S.*?)\s*$", re.I | re.M)


# ---------------------------------------------------------------------------------------------
# git helpers
# ---------------------------------------------------------------------------------------------
def git(repo, *args, check=True, text=True):
    p = subprocess.run(["git", "-C", repo, *args], capture_output=True, text=text, errors="replace" if text else None)
    if check and p.returncode != 0:
        raise RuntimeError("git %s failed: %s" % (" ".join(args), p.stderr.strip()))
    return p.stdout


def run_suite(cmd, timeout=None, **kw):
    """subprocess.run in its own process group: whatever ends the run (timeout, SIGTERM, Ctrl-C), the suite's whole
    tree is killed, not just the npm or make at its root.
    Text is decoded as UTF-8 with replacement, whatever the locale: a suite may print any bytes, and that must not end the checker."""
    p = subprocess.Popen(cmd, start_new_session=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=kw.get("text"),
                         encoding="utf-8" if kw.get("text") else None, errors="replace" if kw.get("text") else None,
                         **{k: v for k, v in kw.items() if k in ("cwd", "env")})
    try:
        out, err = p.communicate(timeout=timeout)
    except BaseException:
        try:
            os.killpg(p.pid, signal.SIGKILL)
        except OSError:
            pass
        p.wait()
        raise
    return subprocess.CompletedProcess(cmd, p.returncode, out, err)


def source_hash():
    """The sources that decide what a run measures: this adapter, the python runner, the node reporter and the pytest plugin."""
    h = hashlib.sha1()
    for path in (os.path.abspath(__file__), os.path.join(HERE, "python-runner.py"), os.path.join(HERE, "node-reporter.js"), os.path.join(HERE, "ctdd_pytest_plugin.py")):
        try:
            with open(path, "rb") as f:
                h.update(f.read())
        except OSError:
            h.update(b"?")
    return h.hexdigest()[:10]


def under(path, prefixes):
    for pre in prefixes:
        if pre.endswith("/"):
            if path.startswith(pre):
                return True
        elif path == pre or path.startswith(pre + "/"):
            return True
    return False


# ---------------------------------------------------------------------------------------------
# test-output parsers (pure; unit-tested)
# ---------------------------------------------------------------------------------------------
def parse_node_events(lines, root=""):
    """JSON lines from node-reporter.js -> {id: {s, k, m}}.

    s: pass | fail | skip.  k (fails only): assertion | error | crash.  Children are reported before
    their parent, so a record's path is completed when its parent arrives."""
    done, pending = [], []
    for line in lines:
        line = line.strip()
        if not line.startswith("{"):
            continue
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        kids = [p for p in pending if p["nesting"] > ev["nesting"]]
        pending = [p for p in pending if p["nesting"] <= ev["nesting"]]
        for kid in kids:
            kid["path"].insert(0, ev["name"])
            done.append(kid)
        ev["path"] = [ev["name"]]
        ev["container"] = bool(kids)
        pending.append(ev)
    done.extend(pending)
    tests, seen = {}, {}
    for ev in done:
        failed = ev["r"] == "fail"
        if ev["container"] and (not failed or ev.get("failureType") == "subtestsFailed"):
            continue
        if failed and ev.get("failureType") == "subtestsFailed":
            continue  # a suite that only reports its children's failures
        f = ev.get("file") or ""
        if root and f.startswith(root):
            f = f[len(root):].lstrip("/")
        is_file_crash = failed and ev["nesting"] == 0 and ev["name"] == f and not ev["container"]
        tid = f if is_file_crash else (f + " > " if f else "") + " > ".join(ev["path"])
        n = seen.get(tid, 0) + 1
        seen[tid] = n
        if n > 1:
            tid += " #%d" % n
        rec = {"s": ev["r"]}
        if failed:
            if is_file_crash:
                rec["k"] = "crash"
            elif ev.get("code") == "ERR_ASSERTION" or ev.get("errName") == "AssertionError":
                rec["k"] = "assertion"
            else:
                rec["k"] = "error"
            rec["m"] = "%s: %s" % (ev.get("errName") or ev.get("code") or "error", ev.get("message", ""))
        tests[tid] = rec
    return tests


def parse_pytest_events(lines, exit_code):
    """JSON lines from ctdd_pytest_plugin.py -> {id: {s, k, m}}.

    Events per test: start, then pass | fail | skip; a teardown failure arrives after the pass. A failure is never
    hidden by a later pass, and a test that started and has no outcome crashed the process (exit_code says how)."""
    rank = {"start": 0, "pass": 1, "skip": 1, "fail": 2}
    last = {}
    for line in lines:
        line = line.strip()
        if not line.startswith("{"):
            continue
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        tid, s = ev.get("id"), ev.get("s")
        if not tid or s not in rank:
            continue
        if tid not in last or rank[s] >= rank[last[tid]["s"]]:
            last[tid] = ev
    tests = {}
    for tid, ev in last.items():
        if ev["s"] == "start":
            tests[tid] = {"s": "fail", "k": "crash", "m": "no outcome (process ended, exit status %s)" % exit_code}
        elif ev["s"] == "fail":
            tests[tid] = {"s": "fail", "k": ev.get("k") or "error", "m": ev.get("m", "")}
        else:
            tests[tid] = {"s": ev["s"]}
    return tests


def parse_testbit(text, suite, exit_code, build_ok=True):
    """Output of one native test binary built on testbit -> {id: {s, k, m}}.

    A test with a [TEST] line and no outcome line, in a process that did not exit cleanly, crashed."""
    tests = {}
    cur = None
    for line in ANSI.sub("", text).splitlines():
        s = line.strip()
        if s.startswith("[TEST]"):
            if cur is not None:
                tests[cur] = {"s": "fail", "k": "crash", "m": "no outcome (process ended)"}
            cur = "%s::%s" % (suite, s[len("[TEST]"):].strip())
        elif cur is not None and s.startswith("-- passed"):
            tests[cur] = {"s": "pass"}
            cur = None
        elif cur is not None and s.startswith("-- skipped"):
            tests[cur] = {"s": "skip"}
            cur = None
        elif cur is not None and s.startswith("-- FAILED"):
            tests[cur] = {"s": "fail", "k": "assertion", "m": s}
            cur = None
    if cur is not None:
        tests[cur] = {"s": "fail", "k": "crash", "m": "crashed or exited (status %s) inside the test" % exit_code}
    if not tests and exit_code != 0:
        tests["%s::<build>" % suite] = {"s": "fail", "k": "build", "m": "no test ran (build, link error or crash before the first test)"}
    return tests


# ---------------------------------------------------------------------------------------------
# adapters: run the repo's suite at the checked-out commit
# ---------------------------------------------------------------------------------------------
class Adapter:
    name = "?"
    product = []
    tests = []
    test_inputs = []  # product-side paths that are also test input (a vendored corpus): moving them can make a RED
    strict_green_tests = False  # a GREEN may not change any test file (only adapters whose histories were measured to need none)

    def run(self, work, opts):
        """-> {"ran": bool, "tests": {id: {s,k,m}}, "note": str}"""
        raise NotImplementedError

    def is_test(self, path):
        return under(path, self.tests)

    def is_product(self, path):
        return under(path, self.product)

    def is_input(self, path):
        return under(path, self.test_inputs)


class PythonAdapter(Adapter):
    """Tooling repos: scripts/ and .claude/hooks/. Tests are test_*.py files in those trees; everything else
    in .claude/hooks/ and the .py/.js files under scripts/ are product."""
    name = "python"
    roots = ("scripts/", ".claude/hooks/")

    def is_test(self, path):
        return under(path, self.roots) and path.endswith(".py") and os.path.basename(path).startswith("test_")

    def is_product(self, path):
        if self.is_test(path) or not under(path, self.roots):
            return False
        return path.startswith(".claude/hooks/") or path.endswith((".py", ".js"))

    def run(self, work, opts):
        fd, dest = tempfile.mkstemp(prefix="ctdd-py-")
        os.close(fd)
        try:
            p = run_suite([sys.executable, os.path.join(HERE, "python-runner.py"), work, dest],
                               capture_output=True, text=True, timeout=opts.run_timeout)
            with open(dest) as f:
                recs = [json.loads(ln) for ln in f.read().splitlines() if ln.strip()]
        finally:
            os.unlink(dest)
        tests = {r["id"]: {k: v for k, v in (("s", r["s"]), ("k", r["k"]), ("m", r["m"])) if v} for r in recs}
        note = "" if tests else "no scripts/**/test_*.py ran (exit %d): %s" % (p.returncode, (p.stderr or p.stdout)[-300:].strip())
        return {"ran": bool(tests), "tests": tests, "note": note}


class NodeAdapter(Adapter):
    """anvil.js and other node:test repos: `npm test`, and `npm run compat` when package.json has it (anvil-node's own
    tests run against anvil.js; `npm test` does not cover them). Events come from the check-tdd reporter, written
    to a file by NODE_OPTIONS, so the inner `node --test` that the compat script spawns is captured too."""
    name = "node"
    product = ["src/", "node/", "js/", "vendor/anvil"]
    tests = ["test/"]
    test_inputs = ["vendor/anvil"]

    def _events(self, cmd, work, opts, root_strip, inner_tap=False):
        reporter = os.path.join(HERE, "node-reporter.js")
        fd, dest = tempfile.mkstemp(prefix="ctdd-ev-")
        os.close(fd)
        try:
            # `--test-reporter=` after the files would be taken as a script argument, so it goes in NODE_OPTIONS
            extra = "--test-reporter=%s --test-reporter-destination=%s" % (reporter, dest)
            if inner_tap:  # a script that passes its own --test-reporter: node wants one destination per reporter
                extra += " --test-reporter-destination=stdout"
            env = dict(os.environ, NODE_OPTIONS=(os.environ.get("NODE_OPTIONS", "") + " " + extra).strip())
            p = run_suite(cmd, cwd=work, capture_output=True, text=True, timeout=opts.run_timeout, env=env)
            with open(dest) as f:
                lines = f.read().splitlines()
        finally:
            os.unlink(dest)
        tests = parse_node_events(lines, root=root_strip)
        note = "" if tests else "%s produced no test events (exit %d): %s" % (" ".join(cmd), p.returncode, (p.stderr or p.stdout)[-300:].strip())
        return tests, note

    def run(self, work, opts):
        tests, note = self._events(["npm", "test", "--silent"], work, opts, os.path.realpath(work))
        try:
            with open(os.path.join(work, "package.json")) as f:
                scripts = json.load(f).get("scripts", {})
        except (OSError, ValueError):
            scripts = {}
        if tests and "compat" in scripts and not opts.no_compat:
            ctests, cnote = self._events(["npm", "run", "compat", "--silent"], work, opts, "", inner_tap=True)
            if not ctests:
                raise SetupError("`npm run compat` produced no test events, so its tests were not measured: %s" % cnote)
            for tid, rec in ctests.items():
                tests["compat:" + re.sub(r"^/[^ ]*?anvil-compat-[^/]+/", "", tid)] = rec
            note = cnote
        return {"ran": bool(tests), "tests": tests, "note": note}


class NativeAdapter(Adapter):
    """ANVL Native: each test/unit/test_<suite>.c through `make -C test/unit test_<suite>` (testbit)."""
    name = "native"
    product = ["src/", "include/"]
    tests = ["test/"]

    def run(self, work, opts):
        unit = os.path.join(work, "test", "unit")
        suites = sorted(f[5:-2] for f in os.listdir(unit) if f.startswith("test_") and f.endswith(".c")) if os.path.isdir(unit) else []
        if not suites:
            return {"ran": False, "tests": {}, "note": "no test/unit/test_*.c"}
        shutil.rmtree(os.path.join(unit, "bin"), ignore_errors=True)
        tests = {}
        for s in suites:
            cmd = native_make_cmd(unit, s, opts)
            p = run_suite(cmd, capture_output=True, text=True, timeout=opts.run_timeout)
            tests.update(parse_testbit(p.stdout, s, p.returncode))
        return {"ran": True, "tests": tests, "note": ""}


def build_vendor_native(work, opts):
    """The documented build of a binding's pin (anvil.py: `make fuzz-tool`, and the error text of _lib.py; anvil.net's TESTING.md:
    `make so-release anvil-dump`): libanvil.so with `make -C vendor/anvil so-release`, which the binding loads from
    vendor/anvil/lib/release, then anvil-dump (the fuzz and conformance tests: pypackage's skip without it, anvil.net's fail
    without it). Built at every suite run, parent and commit alike, from the pin of that commit: it takes seconds, so there is no
    cache to go stale. A pin that will not build is a setup error, not a verdict on the tests."""
    vendor = os.path.join(work, "vendor", "anvil")
    if not os.path.isfile(os.path.join(vendor, "Makefile")):
        return
    p = run_suite(["make", "-C", vendor, "so-release"], capture_output=True, text=True, timeout=opts.run_timeout)
    if p.returncode != 0:
        raise SetupError("vendor/anvil does not build: `make -C vendor/anvil so-release` exit %d: %s"
                         % (p.returncode, (p.stderr or p.stdout)[-300:].strip()))
    run_suite(["make", "-C", vendor, "anvil-dump"], capture_output=True, text=True, timeout=opts.run_timeout)


class PyPackageAdapter(Adapter):
    """A python package repo shaped like anvil.py: product is src/ and the vendored native pin, tests are tests/ (pytest)."""
    name = "pypackage"
    product = ["src/", "vendor/anvil"]
    tests = ["tests/"]
    test_inputs = ["vendor/anvil"]

    def run(self, work, opts):
        build_vendor_native(work, opts)
        fd, dest = tempfile.mkstemp(prefix="ctdd-pt-")
        os.close(fd)
        try:
            env = dict(os.environ, CTDD_PYTEST_OUT=dest, PYTHONDONTWRITEBYTECODE="1",
                       PYTHONPATH=os.pathsep.join([HERE] + ([os.environ["PYTHONPATH"]] if os.environ.get("PYTHONPATH") else [])))
            cmd = [opts.python, "-m", "pytest", "-p", "ctdd_pytest_plugin", "-p", "no:cacheprovider", "-q", "--continue-on-collection-errors"]
            p = run_suite(cmd, cwd=work, capture_output=True, text=True, timeout=opts.run_timeout, env=env)
            with open(dest) as f:
                lines = f.read().splitlines()
        finally:
            os.unlink(dest)
        tests = parse_pytest_events(lines, p.returncode)
        note = "" if tests else "pytest produced no test events (exit %d): %s" % (p.returncode, (p.stderr or p.stdout)[-300:].strip())
        return {"ran": bool(tests), "tests": tests, "note": note}


ASSERTION_TYPES = ("AssertionError", "AssertionFailedError", "ComparisonFailure", "MultipleFailuresError")  # name endings


def junit_kind(element, ty):
    """k of a failed JUnit XML case. Gradle writes every failed test as <failure> (never <error>), so the element says
    nothing: the type does. A failure is an assertion only when its type is a known assertion type, by name:
    java.lang.AssertionError, org.opentest4j.AssertionFailedError, MultipleFailuresError (opentest4j, AssertJ), junit's
    ComparisonFailure, or any type whose name ends in AssertionError or AssertionFailedError (a project's own subclass of
    those, hamcrest's, AssertJ's). Everything else is an error: a custom runtime or checked exception, a JUnit
    infrastructure exception (ParameterResolutionException, PreconditionViolationException), a JDK exception, an empty
    type. The hierarchy is not consulted: an assertion subclass with another name is reported as an error (strict)."""
    if element == "failure" and ty.endswith(ASSERTION_TYPES):
        return "assertion"
    return "error"


def junit_message(ty, message):
    """`type: message`, the type once: Gradle's message often starts with it already."""
    if not ty or message.startswith(ty):
        return (message or ty)[:200]
    return ("%s: %s" % (ty, message) if message else ty)[:200]


def parse_junit_xml(texts):
    """JUnit XML report texts (one per test class) -> {"Class::method()": {s, k, m}}.

    pass | skip | fail; a failure of any case is never hidden by another record of the same id (a repeated or a teardown
    record), and an error is not downgraded to an assertion. A skipped or disabled case is `skip`: never a pass."""
    import xml.etree.ElementTree as ET
    rank = {"pass": 0, "skip": 1, "assertion": 2, "error": 3}
    tests, strength = {}, {}
    for text in texts:
        try:
            root = ET.fromstring(text)
        except ET.ParseError:
            continue
        for case in root.iter("testcase"):
            tid = "%s::%s" % (case.get("classname", ""), case.get("name", ""))
            rec, key = {"s": "pass"}, "pass"
            for child in case:
                if child.tag in ("failure", "error"):
                    k = junit_kind(child.tag, child.get("type", ""))
                    if rank[k] >= rank[key]:
                        rec = {"s": "fail", "k": k, "m": junit_message(child.get("type") or "", child.get("message") or "")}
                        key = k
                elif child.tag == "skipped" and rank[key] < rank["skip"]:
                    rec, key = {"s": "skip"}, "skip"
            if tid not in tests or rank[key] > strength[tid]:
                tests[tid], strength[tid] = rec, rank[key]
    return tests


DOTNET_ASSERTION_TYPES = ("NUnit.Framework.AssertionException", "Microsoft.VisualStudio.TestTools.UnitTesting.AssertFailedException")
XUNIT_NOT_ASSERTIONS = ("Xunit.Sdk.TestTimeoutException", "Xunit.Sdk.TestClassException", "Xunit.Sdk.TestPipelineException")
TRX_TYPE = re.compile(r"^(?:(?:OneTime)?(?:SetUp|TearDown): )?([A-Za-z_][\w+`]*(?:\.[A-Za-z_][\w+`]*)*) :(?:\s|$)")  # `Type : message` (xunit, NUnit)
TRX_MSTEST_TYPE = re.compile(r"threw exception[.:]?\s+([A-Za-z_][\w+`]*(?:\.[A-Za-z_][\w+`]*)*):")  # MSTest: `... threw exception: \nType: message`
TRX_ELIDED_ERRORS = tuple(re.compile(p) for p in (
    r"^Test execution timed out after", r"^(?:Class|Collection|Assembly) fixture type '", r"^The following constructor parameters did not have matching fixture data",
    r"^A test class may only define a single public constructor",
    r"^\[Test [A-Za-z]+ Cleanup Failure"))  # what xunit says without a type, or with it after a prefix, and is not an assertion (a fixture's Dispose threw)


TRX_FRAME = re.compile(r"\sin\s((?:/|[A-Za-z]:[\\/]).+?):line\s+\d+\s*$")  # `   at Ns.Cls.M(args) in /path/File.cs:line 12`


def trx_assertion_site(stack, work_root):
    """Where the exception that xunit and NUnit report without its type came from: "test" when the first frame of the stack that has a
    file path lies in the checkout and not under a product path (src/, harness/, vendor/anvil), "product" when it does, "" when no
    frame has a path or the path is outside the checkout. xunit trims its own frames, so the first frame of a real assertion is the
    test method or a helper of test code; a stub that throws an Xunit.Sdk exception (the type is elided just the same) has a frame of
    product code on top. The paths come from the PDBs (portable PDBs, which Release builds emit too)."""
    for line in (stack or "").splitlines():
        m = TRX_FRAME.search(line)
        if not m:
            continue
        path = m.group(1)
        for base in filter(None, (work_root, os.path.realpath(work_root) if work_root else "")):
            if path.startswith(base.rstrip("/") + "/"):
                rel = path[len(base.rstrip("/")) + 1:]
                return "product" if under(rel, DotnetAdapter.product) else "test"
        return ""
    return ""


def trx_kind(message, stack="", work_root=""):
    """k of a failed TRX result. The TRX has no field for the exception type; the message carries it. xunit and NUnit write `Type : message`
    for an exception and leave the type out of their own assertion exceptions (Xunit.Sdk.*, AssertionException); MSTest names the type
    after `threw exception:`. A named type is an assertion only when it is a known assertion type, by exact name (Xunit.Sdk.*Exception,
    NUnit.Framework.AssertionException, MSTest's AssertFailedException); any other type, a custom or a framework exception, is an error.
    With no type in the message the exception was an assertion, unless the message is one of the infrastructure failures xunit reports
    the same way. That includes no message at all: every other exception is written `Type : message`, even one with no message of
    its own, so only an elided assertion exception (`Assert.True(cond, "")`) can have none. The hierarchy is not consulted. An
    assertion whose own message starts `Type : ` reads as that type (an error): strict.

    The type of an Xunit.Sdk exception is elided whoever throws it, so a product stub that throws one looks like an assertion. The stack
    decides what the message cannot: an assertion counts only when the first frame with a file path is in test code (trx_assertion_site).
    With no frame that has a path (no PDB, as when the build was told not to emit one, or the stack is empty) or a path outside the checkout, nothing says where
    it was thrown: an error."""
    lines = [ln.strip() for ln in (message or "").splitlines() if ln.strip()]
    if not lines:
        assertion = True
    else:
        m = TRX_TYPE.match(lines[0]) or TRX_MSTEST_TYPE.search(message)
        if m:
            ty = m.group(1)
            assertion = (ty.startswith("Xunit.Sdk.") and ty.endswith("Exception") and ty not in XUNIT_NOT_ASSERTIONS and ty.count(".") == 2) or ty in DOTNET_ASSERTION_TYPES
        else:
            assertion = not any(p.match(lines[0]) for p in TRX_ELIDED_ERRORS)
    return "assertion" if assertion and trx_assertion_site(stack, work_root) == "test" else "error"


TRX_SKIPPED = ("NotExecuted", "Inconclusive", "Pending", "NotRunnable")  # an outcome that ran no assertion: never a pass


def trx_local(el):
    return el.tag.rsplit("}", 1)[-1]


def trx_children(el, name):
    return [c for c in el if trx_local(c) == name]


def trx_id(display, cls):
    """`Class::display name`: the display name of xunit and NUnit starts with the class, MSTest's may not."""
    if not cls:
        head = display.split("(", 1)[0]
        cls = head.rsplit(".", 1)[0] if "." in head else ""
    rest = display[len(cls) + 1:] if cls and display.startswith(cls + ".") else display
    return "%s::%s" % (cls, rest) if cls else display


def parse_trx(texts, work_root=""):  # work_root: the checkout the stack paths of the failures are judged by
    """TRX report texts (VSTest's trx logger, one per test project) -> {"Class::display name": {s, k, m}}.

    Passed is a pass; NotExecuted, Inconclusive and the like are a skip, never a pass; every other outcome, a name this parser does
    not know included, is a failure of kind error, and only a Failed outcome can be an assertion (the message of a Timeout or an
    Aborted result may be empty, and an empty message reads as an elided assertion exception). A failure of a name is never hidden by another record of that name. A data-driven
    parent (MSTest, NUnit) is not a test: its rows are."""
    import xml.etree.ElementTree as ET
    rank = {"pass": 0, "skip": 1, "fail": 2}
    tests = {}

    def put(tid, rec):
        if tid not in tests or rank[rec["s"]] > rank[tests[tid]["s"]]:
            tests[tid] = rec

    for text in texts:
        try:
            root = ET.fromstring(text.lstrip("﻿") if isinstance(text, str) else text)
        except ET.ParseError:
            continue
        classes = {}
        for defn in root.iter():
            if trx_local(defn) == "UnitTest":
                for ex in trx_children(defn, "Execution"):
                    for m in trx_children(defn, "TestMethod"):
                        classes[ex.get("id")] = m.get("className") or ""

        def walk(res, inherited):
            cls = classes.get(res.get("executionId"), inherited)
            rows = [r for inner in trx_children(res, "InnerResults") for r in trx_children(inner, "UnitTestResult")]
            if rows:
                for row in rows:
                    walk(row, cls)
                return
            outcome = res.get("outcome", "")
            tid = trx_id(res.get("testName", ""), cls)
            if outcome == "Passed":
                put(tid, {"s": "pass"})
            elif outcome in TRX_SKIPPED:
                put(tid, {"s": "skip"})
            else:
                msg, stack = "", ""
                for info in res.iter():
                    if trx_local(info) == "Message":
                        msg = info.text or ""
                    elif trx_local(info) == "StackTrace":
                        stack = info.text or ""
                put(tid, {"s": "fail", "k": trx_kind(msg, stack, work_root) if outcome == "Failed" else "error", "m": msg[:200]})

        for results in root.iter():
            if trx_local(results) == "Results":
                for res in trx_children(results, "UnitTestResult"):
                    walk(res, "")
    return tests


NETWORK_FAILURES = ("UnknownHostException", "Connection refused", "Connection reset", "Read timed out", "connect timed out", "Could not GET",
                    "Could not HEAD", "Network is unreachable", "No route to host", "Temporary failure in name resolution")
LOST_RUNS = ("Gradle build daemon disappeared unexpectedly",)  # the daemon was killed mid-run (the OOM killer): rc 1, so the exit status does not say it


class GradleAdapter(Adapter):
    """A Gradle/JUnit repo (anvl-java-binding, anvil.java): product is every source set under src/ except src/test/ (src/main/, a src/harness/, src/testFixtures/) and the vendored native pin,
    tests are src/test/ only.
    Runs the repo's own test task (`./gradlew --no-daemon test`, or --gradle BIN for a repo without a wrapper) in the scratch
    clone and reads the JUnit XML reports of every Test task in build/test-results/*/ (test, and
    any conformance or fuzz task the test task is finalized by). A build that fails without a failing
    test (the sources do not compile, a missing class, a test JVM that crashed) is one `<build>` failure of kind build: a
    RED has to compile (stubs, not missing symbols). The pin is built by the repo's own build, from that commit's gitlink."""
    name = "gradle"
    product = ["vendor/anvil"]  # and every source set under src/ but src/test/ (is_product): main, harness, testFixtures, ...
    tests = ["src/test/"]
    test_inputs = ["vendor/anvil"]
    strict_green_tests = True  # measured: 0 of 7 tagged GREENs of the gradle history touch a test file (native: 3 of 105, so not there)

    def is_product(self, path):
        return (path.startswith("src/") and not under(path, self.tests)) or under(path, self.product)

    def command(self, work, opts):
        wrapper = os.path.join(work, "gradlew")
        if os.path.isfile(wrapper):
            base = ["sh", wrapper]
        elif opts.gradle and os.path.isfile(opts.gradle):
            base = [opts.gradle]
        else:
            raise SetupError("the repo has no ./gradlew at this commit and --gradle %s (CHECK_TDD_GRADLE) is not a gradle binary" % (opts.gradle or "is not given"))
        return base + ["--no-daemon", "--no-build-cache", "--no-configuration-cache", "--console=plain"] + list(opts.gradle_arg) + [opts.gradle_task]

    def run(self, work, opts):
        env = dict(os.environ)
        env.setdefault("GRADLE_OPTS", "-Xmx1g -XX:MaxMetaspaceSize=512m")
        p = run_suite(self.command(work, opts), cwd=work, capture_output=True, text=True, timeout=opts.run_timeout, env=env)
        root = os.path.join(work, "build", "test-results")  # every Test task has its own directory: test, conformance, fuzz, ...
        texts = []
        for sub in sorted(os.listdir(root)) if os.path.isdir(root) else []:
            d = os.path.join(root, sub)
            for name in sorted(os.listdir(d)) if os.path.isdir(d) else []:
                if name.endswith(".xml"):
                    with open(os.path.join(d, name), encoding="utf-8", errors="replace") as f:
                        texts.append(f.read())
        tests = parse_junit_xml(texts)
        out = (p.stdout or "") + (p.stderr or "")
        if p.returncode != 0 and (p.returncode < 0 or p.returncode in (137, 143) or any(m in out for m in LOST_RUNS)
                                  or (not tests and any(m in out for m in NETWORK_FAILURES))):
            # killed (OOM, cap, signal, a daemon that disappeared) or the network failed: nothing to say about this commit, so ran False and nothing is cached
            return {"ran": False, "tests": {}, "note": "gradle did not finish (exit %d, killed or a network failure): %s" % (p.returncode, out[-300:].strip())}
        if p.returncode != 0 and "There were failing tests" not in out:
            tail = " / ".join(ln.strip() for ln in out.splitlines() if ln.strip())[-300:]
            tests["<build>"] = {"s": "fail", "k": "build", "m": "gradle exit %d without a failing test (compile error, crash, setup): %s" % (p.returncode, tail)}
        note = "" if tests else "gradle produced no test report (exit %d): %s" % (p.returncode, out[-300:].strip())
        return {"ran": bool(tests), "tests": tests, "note": note}


DOTNET_LOST_RUNS = ("Test host process crashed", "The active test run was aborted", "Test Run Aborted")  # the test host died: nothing about the commit
DOTNET_NETWORK_FAILURES = ("Name or service not known", "Temporary failure in name resolution", "Connection refused", "Network is unreachable",
                           "No route to host", "Unable to load the service index")
NUGET_ERROR = re.compile(r"error NU\d{4}")  # a failed restore: with an empty source only the global packages folder can satisfy it


def merge_rank(rec):
    """How bad a test's outcome is when one id appears in several projects: fail over skip over pass; among failures an error over an
    assertion over a build failure (the strictest reading of a RED wins). A tie keeps the first project's."""
    if rec["s"] == "fail":
        return (2, {"error": 2, "assertion": 1, "build": 0}.get(rec.get("k"), 2))
    return (1 if rec["s"] == "skip" else 0, 0)


class DotnetAdapter(Adapter):
    """A .NET solution repo (anvil.net): product is src/, harness/ and the vendored native pin, tests are test/ and tests/ only (a repo may have either or both).
    Runs `dotnet test` with the TRX logger on every project under them in the checker's scratch clone, offline: the restore source is an
    empty directory, so only the NuGet global packages folder (the local cache) can satisfy it. The TRX of each project is read; a
    project whose run failed without a failed test in its report (it did not compile) is one `<build:project>` failure of kind build,
    so a RED has to compile (stubs, not missing symbols). The pin, when the repo has a vendor/anvil, is built first (`make so-release anvil-dump`, as its harness documents); a repo without one (the pure port) skips it. The solution is a *.sln or a *.slnx. A run that says nothing about the commit is ran False and never cached: dotnet
    killed (the OOM killer, the cap), a test host that crashed, the network failing. A restore that fails is a setup error: the package
    is not in the local cache."""
    name = "dotnet"
    product = ["src/", "harness/", "vendor/anvil"]
    test_dirs = ("test", "tests")
    tests = [d + "/" for d in test_dirs]
    test_inputs = ["vendor/anvil"]
    strict_green_tests = True  # measured: 0 of the 51 GREENs of anvil.net's parity and harness branches (390a05e..dbed737) touch a test file

    def projects(self, work):
        found = []
        for top in self.test_dirs:
            for dp, dn, fn in os.walk(os.path.join(work, top)):
                dn[:] = sorted(d for d in dn if d not in ("bin", "obj"))
                found += [os.path.join(dp, f) for f in sorted(fn) if f.endswith(".csproj")]
        return found

    def command(self, project, results, sources, opts):
        # the restore source comes last: the last of two values of a property wins, so --dotnet-arg cannot bring the network back
        return ([opts.dotnet or "dotnet", "test", project, "--logger", "trx;LogFilePrefix=ctdd", "--results-directory", results,
                 "--disable-build-servers", "-p:NuGetAudit=false"] + list(opts.dotnet_arg) + ["-p:RestoreSources=" + sources])

    def run(self, work, opts):
        env = dict(os.environ)
        for var, val in (("DOTNET_CLI_TELEMETRY_OPTOUT", "1"), ("DOTNET_NOLOGO", "1"), ("DOTNET_SKIP_FIRST_TIME_EXPERIENCE", "1")):
            env.setdefault(var, val)
        projects = self.projects(work)
        if not projects:
            return {"ran": False, "tests": {}, "note": "no test project (test/**/*.csproj or tests/**/*.csproj) at this commit"}
        build_vendor_native(work, opts)
        scratch = tempfile.mkdtemp(prefix="ctdd-dn-")
        tests = {}
        try:
            sources = os.path.join(scratch, "no-sources")
            os.makedirs(sources)
            for n, project in enumerate(projects):
                results = os.path.join(scratch, "results%d" % n)
                try:
                    p = run_suite(self.command(project, results, sources, opts), cwd=work, capture_output=True, text=True, timeout=opts.run_timeout, env=env)
                except OSError as e:
                    raise SetupError("cannot run dotnet (%s): %s" % (opts.dotnet or "dotnet", e))
                out = (p.stdout or "") + (p.stderr or "")
                if p.returncode < 0 or p.returncode in (137, 143):
                    return {"ran": False, "tests": {}, "note": "dotnet was killed (exit %d): %s" % (p.returncode, out[-300:].strip())}
                if NUGET_ERROR.search(out):
                    raise SetupError("restore of %s failed offline (a package is not in the NuGet global packages folder): %s"
                                     % (os.path.basename(project), " / ".join(ln.strip() for ln in out.splitlines() if NUGET_ERROR.search(ln))[:300]))
                if any(m in out for m in DOTNET_LOST_RUNS) or (p.returncode != 0 and not os.path.isdir(results) and any(m in out for m in DOTNET_NETWORK_FAILURES)):
                    return {"ran": False, "tests": {}, "note": "the test host crashed or the network failed (exit %d): %s" % (p.returncode, out[-300:].strip())}
                texts = []
                for name in sorted(os.listdir(results)) if os.path.isdir(results) else []:
                    if name.endswith(".trx"):
                        with open(os.path.join(results, name), "rb") as f:
                            texts.append(f.read())
                found = parse_trx(texts, work)
                if p.returncode != 0 and not any(r["s"] == "fail" for r in found.values()):
                    tail = " / ".join(ln.strip() for ln in out.splitlines() if ln.strip())[-300:]
                    found["<build:%s>" % os.path.basename(project)] = {
                        "s": "fail", "k": "build", "m": "dotnet test exit %d without a failed test (compile error, crash, setup): %s" % (p.returncode, tail)}
                for tid, rec in found.items():  # the worst outcome of an id wins, so the verdict does not depend on the project order
                    if tid not in tests or merge_rank(rec) > merge_rank(tests[tid]):
                        tests[tid] = rec
        finally:
            shutil.rmtree(scratch, ignore_errors=True)
        return {"ran": bool(tests), "tests": tests, "note": "" if tests else "dotnet test produced no test report"}


ADAPTERS = {"node": NodeAdapter, "native": NativeAdapter, "python": PythonAdapter, "pypackage": PyPackageAdapter, "gradle": GradleAdapter, "dotnet": DotnetAdapter}


def detect_adapter(repo, changed, head=None):
    """The adapter this repo needs for a range: node for a package.json repo, python for a range that only touches
    tooling (scripts/, .claude/hooks/), native for a test/unit repo. With `head`, the tree of that commit is read, so
    the answer does not depend on what is checked out. None when nothing decides.
    pypackage: a pyproject.toml repo with tests/ (and no test/unit), whatever the range touches."""
    def has(path):
        if head:
            return subprocess.run(["git", "-C", repo, "cat-file", "-e", "%s:%s" % (head, path)], capture_output=True).returncode == 0
        return os.path.exists(os.path.join(repo, path))
    if has("package.json"):
        return "node"
    if has("pyproject.toml") and has("tests") and not has("test/unit"):
        return "pypackage"
    if (has("build.gradle.kts") or has("build.gradle")) and has("src/test"):
        return "gradle"
    if head:
        root = git(repo, "ls-tree", "--name-only", head, check=False).splitlines()
        tests = git(repo, "ls-tree", "-r", "--name-only", head, "--", *DotnetAdapter.test_dirs, check=False).splitlines()
    else:
        root = os.listdir(repo) if os.path.isdir(repo) else []
        tests = [f for d in DotnetAdapter.test_dirs for dp, dn, fn in os.walk(os.path.join(repo, d)) for f in fn]
    if any(f.endswith((".sln", ".slnx")) for f in root) and any(f.endswith(".csproj") for f in tests):
        return "dotnet"
    native_paths = ("src/", "include/", "test/")
    if changed and not any(under(f, native_paths) for f in changed) and any(under(f, PythonAdapter.roots) for f in changed):
        return "python"
    return "native" if has("test/unit") else None


def dotnet_sdk_version(dotnet, cwd):
    """`dotnet --version` as the repo would run it (a global.json may pin the SDK); "" when there is no dotnet."""
    try:
        p = subprocess.run([dotnet or "dotnet", "--version"], cwd=cwd, capture_output=True, text=True, timeout=120)
    except (OSError, subprocess.SubprocessError):
        return ""
    return p.stdout.strip() if p.returncode == 0 else ""


def pick_adapter(repo, name, changed=None, head=None):
    detected = detect_adapter(repo, changed, head)
    if name == "auto":
        if not detected:
            raise SystemExit("check-tdd: cannot pick an adapter for %s (use --adapter node|native|python|pypackage|gradle|dotnet)" % repo)
        return ADAPTERS[detected]()
    if detected and detected != name:
        raise SystemExit("check-tdd: --adapter %s contradicts the detection: this repo and range need %s. Running %s here would "
                         "measure the wrong suite." % (name, detected, name))
    return ADAPTERS[name]()


# ---------------------------------------------------------------------------------------------
# the rules (pure: parent result, commit result, facts -> verdict)
# ---------------------------------------------------------------------------------------------
def parse_tag(msg, label):
    """Names in every `[<label>: a, b]` of the message. The tag ends at its matching `]`: brackets inside names
    (`@[schema]`) nest. An unbalanced tag takes the rest of the line."""
    names = []
    for m in re.finditer(r"\[%s:" % re.escape(label), msg):
        depth, i, body = 1, m.end(), []
        while i < len(msg) and depth:
            c = msg[i]
            if c == "[":
                depth += 1
            elif c == "]":
                depth -= 1
                if depth == 0:
                    break
            elif c == "\n" and depth:
                break
            body.append(c)
            i += 1
        parts, cur, d = [], [], 0
        for c in "".join(body):
            if c == "[":
                d += 1
            elif c == "]":
                d -= 1
            if c == "," and d <= 0:
                parts.append("".join(cur))
                cur = []
            else:
                cur.append(c)
        parts.append("".join(cur))
        for k, x in enumerate(parts):
            if x.strip():
                names.append(Frag(x.strip(), parts, k))
    return names


class Frag(str):
    """One name of a tag, stripped as ever, that remembers the exact text of the tag it came from (`group`, every comma-separated
    fragment unstripped, and its place `pos`): join_names re-joins neighbours from that text, whitespace included."""
    def __new__(cls, text, group, pos):
        o = str.__new__(cls, text)
        o.group, o.pos = group, pos
        return o


def parse_tests_tag(msg):
    return parse_tag(msg, "tests")


def parse_correction(msg):
    """A RED's declared correction of pending tests: `[corrects: a, b]` (same syntax as `[tests: ...]`) and the
    reason, the text of every `Reason: ...` line of the message. {"names": [...], "reason": "..."}."""
    region = trailer_region(msg)
    return {"names": parse_tag(region, "corrects"), "reason": " ".join(REASON_LINE.findall(region))}


def parse_enabling(msg):
    """A GREEN's declared enabling shape: `[enabling]` and the reason, the text of every `Reason: ...` line. Both are read only from
    the subject line and the trailer paragraphs, as `[corrects: ...]` is. {"declared": bool, "reason": "..."}."""
    region = trailer_region(msg)
    return {"declared": "[enabling]" in region, "reason": " ".join(REASON_LINE.findall(region))}


def trailer_region(msg):
    """The text a correction is read from: the subject line and the final paragraph, plus the paragraph before it when the
    final one is only attribution lines (Co-Authored-By, Signed-off-by). Earlier prose never declares a correction, so an
    example of the syntax written in the body is only an example. ([tests: ...] is still read anywhere in the message.)"""
    paras = [p for p in re.split(r"\n[ \t]*\n", msg.strip("\n")) if p.strip()]
    if not paras:
        return ""
    region = [paras[0].splitlines()[0]]
    if len(paras) > 1:
        region.append(paras[-1])
        if all(ATTRIBUTION_LINE.match(ln) for ln in paras[-1].splitlines()) and len(paras) > 2:
            region.append(paras[-2])
    return "\n".join(region)


def has_pytest(py):
    try:
        return subprocess.run([py, "-c", "import pytest"], capture_output=True).returncode == 0
    except OSError:
        return False


def resolve_pytest_python(repo, given):
    """--python if given (it must have pytest), else the repo's own .venv, else this interpreter; None if none has pytest.
    The path is not resolved: a venv's python is a symlink and only works under its own name."""
    if given:
        return given if has_pytest(given) else None
    for c in (os.path.join(repo, ".venv", "bin", "python"), sys.executable):
        if has_pytest(c):
            return c
    return None


def resolve_testbit(repo, given, fallbacks=()):
    """--testbit if given (it must exist), else ../testbit beside the repo, else the fallbacks; None if absent."""
    if given:
        return given if os.path.isdir(given) else None
    for c in [os.path.join(os.path.dirname(repo), "testbit")] + list(fallbacks):
        if os.path.isdir(c):
            return c
    return None


def native_make_cmd(unit, suite, opts):
    return ["make", "-C", unit, "test_" + suite, "TESTBIT=" + opts.testbit] + list(opts.make_var)


def cache_key(adapter_name, sha, opts, repo_id=""):
    """Everything that changes what a run measures is in the key, so a bad-setup run cannot poison later ones."""
    parts = [adapter_name, "v" + ADAPTER_VERSION, "s" + source_hash()]
    if adapter_name == "native":
        h = hashlib.sha1(("\0".join([os.path.realpath(opts.testbit or "")] + list(opts.make_var))).encode()).hexdigest()[:10]
        parts.append("m" + h)
    elif adapter_name == "pypackage":
        parts.append("y" + hashlib.sha1((getattr(opts, "python", None) or "").encode()).hexdigest()[:10])
    elif adapter_name == "gradle":
        env = [os.environ.get(v, "") for v in ("JAVA_HOME", "GRADLE_OPTS", "GRADLE_USER_HOME")]  # the toolchain and its memory settings
        h = hashlib.sha1(("\0".join([getattr(opts, "gradle", None) or "", getattr(opts, "gradle_task", "test")] + list(getattr(opts, "gradle_arg", [])) + env)).encode()).hexdigest()[:10]
        parts.append("g" + h)
    elif adapter_name == "dotnet":
        env = ["%s=%s" % (k, v) for k, v in sorted(os.environ.items()) if k.startswith(("DOTNET_", "NUGET_"))]  # where the SDK and the packages come from
        h = hashlib.sha1(("\0".join([getattr(opts, "dotnet", None) or "", getattr(opts, "dotnet_sdk", "")] + list(getattr(opts, "dotnet_arg", [])) + env)).encode()).hexdigest()[:10]
        parts.append("d" + h)
    elif getattr(opts, "no_compat", False):
        parts.append("nc")
    if repo_id:
        parts.append("r" + hashlib.sha1(repo_id.encode()).hexdigest()[:10])
    return "-".join(parts) + "-" + sha


def summarize(ids, cap=4):
    ids = sorted(ids)
    s = "; ".join(i if len(i) < 90 else i[:87] + "..." for i in ids[:cap])
    return s + (" (+%d more)" % (len(ids) - cap) if len(ids) > cap else "")


def test_names(tid, dotnet=False):
    """What `[tests: ...]` may call a test: its full id, its own name, or its test file's path (all its tests). `dotnet`: the id is one
    of the dotnet adapter's, which adds `Class.Method` and its kin (a JUnit or a native id of the same shape does not get them)."""
    base = re.sub(r" #\d+$", "", tid)
    names = {tid, base}
    if " > " in base:
        names |= {base.split(" > ", 1)[0], base.rsplit(" > ", 1)[-1]}
    elif "::" in base:
        file, rest = base.split("::", 1)
        if file.endswith(".py") and rest.endswith("]") and "[" in rest:
            # a parametrised pytest id `Class.test[p-1]`: the parameters may hold dots, so the function name is cut first.
            # It is named whole, as `test[p-1]` or `Class.test[p-1]`, or by its function (all its parameters): `test` or `Class.test`.
            func, _, params = rest.partition("[")
            last = func.rsplit(".", 1)[-1]
            names |= {file, rest, func, last, last + "[" + params}
        else:
            names |= {file, rest, rest.rsplit(".", 1)[-1]}
            if "/" not in file and not file.endswith((".py", ".js")):
                # a JUnit id `pkg.Class::<name>`: the simple class name always (all its tests: a parameterised, dynamic or
                # @DisplayName test is reported by display name, its method is not in the XML), and for a plain `method()` also
                # `Class::method()`, `method()` and `method`
                simple = file.rsplit(".", 1)[-1]
                names |= {simple}
                if rest.endswith(")"):
                    names |= {simple + "::" + rest, re.sub(r"\(.*\)$", "", rest)}
                if dotnet:
                    # a dotnet id `Ns.Class::Method` or `Ns.Class::Method(a: 1, b: 2)` (a theory row; MSTest rows have a space before
                    # the arguments): also `Class.Method` and `Ns.Class.Method`, with the row's arguments or not, and a nested
                    # class (`Outer+Inner`) by its own name
                    method = re.sub(r"\s*\(.*\)$", "", rest)
                    inner = simple.rsplit("+", 1)[-1]
                    names |= {inner, method, simple + "::" + rest}
                    for cls in (simple, file, inner):
                        names |= {cls + "." + method, cls + "." + rest}
    return names


def join_names(parts, tests, dotnet=False):
    """`[tests: a, b]` splits on commas, but a test name may hold commas (a theory row's arguments, a record's ToString with
    empty members: `Locator { NameHint = , Key = k }`). Join neighbouring parts while the joined text is the name of a test, the
    longest join first. The join is tried on the tag's own text first (whitespace around every comma exactly as written, so two ids
    that differ only in whitespace stay two names), then, for a hand-written tag, with ', ' between the stripped parts."""
    known = set()
    for t in tests:
        known |= test_names(t, dotnet)
    out, i = [], 0
    while i < len(parts):
        for j in range(len(parts), i, -1):
            exact = None
            a, b = parts[i], parts[j - 1]
            if isinstance(a, Frag) and isinstance(b, Frag) and a.group is b.group and a.pos <= b.pos:
                exact = ",".join(a.group[a.pos:b.pos + 1]).strip()
            if exact is not None and exact in known:
                out.append(exact)
                i = j
                break
            if ", ".join(parts[i:j]) in known:
                out.append(", ".join(parts[i:j]))
                i = j
                break
        else:
            out.append(parts[i])
            i += 1
    return out


def name_matches(name, tid, dotnet=False):
    return name in test_names(tid, dotnet)


def judge(kind, parent, cur, facts, state, opts):
    """Return (reasons, notes, data). `parent`/`cur` are {"ran", "tests"}; `facts` has changed test
    files, product diff size, tests named, gate record. `state["open_reds"]` is updated."""
    reasons, notes, data = [], [], {}
    pt, ct = parent["tests"], cur["tests"]
    p_pass = {t for t, r in pt.items() if r["s"] == "pass"}
    p_fail = {t for t, r in pt.items() if r["s"] == "fail"}
    c_fail = {t for t, r in ct.items() if r["s"] == "fail"}
    c_pass = {t for t, r in ct.items() if r["s"] == "pass"}
    skipped_now = {t for t in p_pass if t in ct and ct[t]["s"] == "skip"}  # passed at the parent, skipped now: it no longer proves anything
    regress = {t for t in p_pass if t not in ct or ct[t]["s"] == "fail"} | skipped_now
    removed = {t for t in pt if t not in ct}
    newfail = {t for t in c_fail if t not in pt or pt[t]["s"] != "fail"}
    flipped = {t for t in p_fail if t in ct and ct[t]["s"] == "pass"}
    c_skip = {t for t, r in ct.items() if r["s"] == "skip"}
    data.update(newly_failing=len(newfail), flipped=len(flipped), regressed=len(regress), skipped=len(c_skip),
                product_lines=facts["product_lines"], test_files=len(facts["test_files"]))

    if c_skip:
        notes.append("%d test(s) skipped at this commit (never a pass): %s" % (len(c_skip), summarize(c_skip)))

    if kind in ("RED", "GREEN", "PERF", "REFACTOR") and not cur["ran"]:
        reasons.append("the suite did not run at this commit (%s)" % cur.get("note", ""))
        return reasons, notes, data

    corr = facts.get("correction") or {"names": [], "reason": ""}
    if corr["names"] and kind != "RED":
        reasons.append("[corrects: ...] is only for a RED commit (a %s may not correct a pending test)" % kind)

    enab = facts.get("enabling") or {"declared": False, "reason": ""}
    if enab["declared"] and kind != "GREEN":
        reasons.append("[enabling] is only for a GREEN commit (a %s may not be enabling)" % kind)

    if kind == "RED":
        # A declared correction (`[corrects: a, b]` and a `Reason:` line): the named pending tests of open REDs may pass, change,
        # be renamed or be removed. Every name must match a pending test; any other pending test still may not weaken.
        corrected = set()
        if corr["names"]:
            dotnet = facts.get("adapter") == "dotnet"
            pend = {t for r in state["open_reds"] for t in r["pending"]}
            names = join_names(corr["names"], pend, dotnet)
            stray = [n for n in names if not any(name_matches(n, t, dotnet) for t in pend)]
            for n in names:  # one name, one test: a file or class name would correct a whole set at once
                many = [t for t in pend if name_matches(n, t, dotnet)]
                if len(many) > 1:
                    reasons.append("[corrects: ...] %s names %d pending tests: name each test" % (n, len(many)))
            if stray:
                reasons.append("[corrects: ...] names a test that is not a pending test of an open RED: %s" % ", ".join(stray))
            if not corr["reason"]:
                reasons.append("[corrects: ...] needs a Reason: line in the commit body")
            corrected = {t for t in pend if any(name_matches(n, t, dotnet) for n in names)}
            unchanged = {t for t in corrected if t in ct and ct[t]["s"] != "pass"}
            if unchanged:  # a correction makes a wrong test pass or removes it: a test that still fails (or is skipped) was not corrected
                reasons.append("[corrects: ...] %d named test(s) still fail or are skipped, so they are not corrected: %s" % (len(unchanged), summarize(unchanged)))
            # No collateral: a test that passed at the parent must still exist and pass, and only the test files that contain the
            # corrected tests may change (a new test file may be added). The checker sees outcomes, so a passing test weakened inside a
            # corrected test's own file is for the reviewer: the notes name the files.
            if regress:
                reasons.append("a correcting RED may not remove or fail a passing test: %d of them: %s" % (len(regress), summarize(regress)))
            allowed = set(facts.get("added_files", ()))
            for r in state["open_reds"]:
                for t in r["pending"] & corrected:  # the file that holds the test (a file-prefixed id says which), else every file of its RED
                    holds = {f for f in r["files"] if t.startswith(f + " > ") or t.startswith(f + "::")}
                    allowed |= holds or set(r["files"])
            other = sorted(f for f in facts["test_files"] if f not in allowed)
            if other:
                reasons.append("a correcting RED may change only the test files of the pending tests it corrects (and add new ones): %s" % ", ".join(other[:4]))
            if corrected:
                data.update(corrected=sorted(corrected), correction_reason=corr["reason"])
                notes.append("RED corrects %d pending test(s) of an open RED: %s; reason: %s" % (len(corrected), summarize(corrected, 20), corr["reason"] or "(none)"))
        if not facts["test_files"] and not facts["input_files"]:
            reasons.append("RED changes no test file")
        elif not facts["test_files"]:
            notes.append("RED moves a vendored test input (%s), no test file" % ", ".join(facts["input_files"]))
        if not newfail and not corrected:
            reasons.append("no test newly fails (all tests that passed or were new still pass)")
        bad = {t for t in newfail if ct[t].get("k") != "assertion"}
        if bad:
            kinds = sorted({ct[t].get("k", "?") for t in bad})
            ex = "; ".join("%s [%s]" % (t if len(t) < 70 else t[:67] + "...", ct[t].get("m", "")[:70]) for t in sorted(bad)[:3])
            reasons.append("%d newly failing test(s) do not fail on an assertion (%s): %s" % (len(bad), "/".join(kinds), ex))
        if removed:
            notes.append("RED replaces tests: %d from the parent no longer run: %s" % (len(removed), summarize(removed)))
        if facts["product_lines"]:
            notes.append("product code changed (%d lines): stubs only?" % facts["product_lines"])
        # Every pending test of an open RED must still exist and still fail. A pending test that now passes (its assertion
        # emptied, `assertTrue(True)`) is as good as deleted. A pending test that still fails with a different expectation
        # is allowed on purpose: the checker sees outcomes, not intent, and a RED may correct a wrong expectation; the test
        # diff is what the reviewer reads. A RED that weakens a test that already passes is out of scope (it is no open RED's).
        weakened = {t for r in state["open_reds"] for t in r["pending"] if t not in ct or ct[t]["s"] != "fail"} - corrected
        if weakened:
            reasons.append("RED weakens an open RED: %d of its still failing test(s) are gone, renamed or now pass: %s" % (len(weakened), summarize(weakened)))
        if newfail and not bad:
            state["open_reds"].append({"sha": facts["sha"], "files": set(facts["test_files"]), "pending": set(newfail)})

    if kind in ("GREEN", "PERF") and removed:
        reasons.append("%s reduces the test set: %d test(s) gone: %s" % (kind, len(removed), summarize(removed)))

    if kind == "GREEN":
        if regress:
            reasons.append("%d test(s) that passed at the parent fail, are skipped or are gone: %s" % (len(regress), summarize(regress)))
        if not flipped:
            reasons.append("no test that failed at the parent passes now")
        locked = set()
        for r in state["open_reds"]:
            locked |= {f for f in facts["test_files"] if f in r["files"]}
        if locked:
            reasons.append("test file(s) of an open RED changed: %s" % ", ".join(sorted(locked)))
        if facts.get("strict_green") and facts["test_files"]:
            reasons.append("GREEN changes test file(s): %s (a GREEN changes product code only)" % ", ".join(sorted(facts["test_files"])[:4]))
        dotnet = facts.get("adapter") == "dotnet"
        names = join_names(facts["named"], ct, dotnet)
        if not names:
            msg = "no [tests: ...] named"
            if opts.lenient_tests:
                notes.append(msg)
            else:
                reasons.append(msg)
        else:
            unmatched = [n for n in names if not any(name_matches(n, t, dotnet) for t in flipped)]
            if unmatched:
                reasons.append("named test(s) did not flip: %s" % ", ".join(unmatched))
            extra = {t for t in flipped if not any(name_matches(n, t, dotnet) for n in names)}
            data["flipped_beyond_named"] = len(extra)
            if extra:
                reasons.append("batch: %d test(s) flipped beyond the named: %s" % (len(extra), summarize(extra)))
        if enab["declared"]:
            # The enabling shape: more than batch_limit tests may flip when the product diff is small (max_enabling_lines) and a reason is
            # given. Every flipped test must have been pending in an open RED (none was added here), and no test file changes.
            pending = {t for r in state["open_reds"] for t in r["pending"]}
            stray = flipped - pending
            if not enab["reason"]:
                reasons.append("[enabling] needs a Reason: line in the commit body")
            if facts["test_files"]:
                reasons.append("an enabling GREEN changes no test file: %s" % ", ".join(sorted(facts["test_files"])[:4]))
            if stray:
                reasons.append("enabling: %d flipped test(s) were not pending in an open RED: %s" % (len(stray), summarize(stray)))
            changed = facts.get("enabling_lines", facts["product_lines"])
            rule = "limit %d; every non-test file counts, long lines count per 120 chars" % opts.max_enabling_lines
            if facts.get("binary_files"):
                reasons.append("enabling: a binary change is refused in an enabling GREEN: %s" % ", ".join(facts["binary_files"][:4]))
            if facts.get("gitlinks"):
                reasons.append("enabling: a gitlink (submodule pin) change is refused in an enabling GREEN: %s (a pin bump is an ordinary GREEN)" % ", ".join(facts["gitlinks"][:4]))
            if changed > opts.max_enabling_lines:
                reasons.append("enabling: changed lines %d (%s) for %d flipped test(s)" % (changed, rule, len(flipped)))
            data["enabling"] = {"flipped": len(flipped), "changed_lines": changed, "reason": enab["reason"]}
            notes.append("GREEN is enabling: %d test(s) flipped, changed lines %d (%s); reason: %s" % (len(flipped), changed, rule, enab["reason"] or "(none)"))
        else:
            if len(flipped) > opts.batch_limit:  # naming a whole test file does not escape the batch rule
                reasons.append("batch: %d tests flipped at once (limit %d)" % (len(flipped), opts.batch_limit))
            if facts["product_lines"] > opts.max_green_lines:
                reasons.append("batch: product diff of %d lines (limit %d) for %d flipped test(s)" % (facts["product_lines"], opts.max_green_lines, len(flipped)))
        notes.append("flipped %d, product diff %d lines" % (len(flipped), facts["product_lines"]))

    elif kind == "PERF":
        if p_fail or any(r["s"] == "fail" for r in pt.values()):
            reasons.append("suite not green at the parent (%d failing)" % len(p_fail))
        if c_fail:
            reasons.append("suite not green at the commit (%d failing)" % len(c_fail))
        if skipped_now:
            reasons.append("%d test(s) that passed at the parent are skipped: %s" % (len(skipped_now), summarize(skipped_now)))
        if facts["test_files"]:
            reasons.append("test file(s) changed: %s" % ", ".join(sorted(facts["test_files"])[:4]))
        g = facts["gate"]
        if not g["path"]:
            reasons.append("no [gate: path] named")
        elif not g["exists"]:
            reasons.append("gate record %s not found" % g["path"])
        elif g["verdict"] != "fail->pass":
            reasons.append("gate record %s does not say fail -> pass (%s)" % (g["path"], g["verdict"] or "unreadable"))

    elif kind == "REFACTOR":
        if p_fail or c_fail:
            reasons.append("suite not green (parent %d, commit %d failing)" % (len(p_fail), len(c_fail)))
        if facts["test_files"]:
            reasons.append("test file(s) changed: %s" % ", ".join(sorted(facts["test_files"])[:4]))
        if skipped_now:
            reasons.append("%d test(s) that passed at the parent are skipped: %s" % (len(skipped_now), summarize(skipped_now)))
        if set(pt) != set(ct):
            reasons.append("the test set differs (%d removed, %d added)" % (len(set(pt) - set(ct)), len(set(ct) - set(pt))))

    # update the open REDs: a RED stays open until every test it made fail passes
    for r in state["open_reds"]:
        r["pending"] = {t for t in r["pending"] if t in ct and ct[t]["s"] == "fail"}
    state["open_reds"] = [r for r in state["open_reds"] if r["pending"]]
    return reasons, notes, data


def judge_untagged(facts):
    out = []
    if facts["product_files"]:
        out.append("touches product code without a RED/GREEN/PERF/REFACTOR tag: %s" % summarize(facts["product_files"], 3))
    if facts["test_files"]:
        out.append("touches test files without a RED tag: %s" % summarize(facts["test_files"], 3))
    return out


def read_gate(text):
    """A gate record says fail -> pass: JSON {before|parent: fail, after|commit: pass}, or text with 'fail -> pass'."""
    try:
        d = json.loads(text)
        if isinstance(d, dict):
            b = d.get("before", d.get("parent"))
            a = d.get("after", d.get("commit"))
            if str(b).lower() == "fail" and str(a).lower() == "pass":
                return "fail->pass"
            return "%s->%s" % (str(b).lower(), str(a).lower())
    except ValueError:
        pass
    if re.search(r"fail\w*\s*(->|=>|→)\s*pass", text, re.I):
        return "fail->pass"
    return "no fail->pass"


# ---------------------------------------------------------------------------------------------
# the run
# ---------------------------------------------------------------------------------------------
class Runner:
    def __init__(self, repo, adapter, opts, scratch):
        self.repo, self.adapter, self.opts, self.scratch = repo, adapter, opts, scratch
        self.work = os.path.join(scratch, "work")
        self.cache = opts.cache
        self.started = time.time()
        self.cloned = False
        self.runs = 0
        self.hits = 0      # results read from files of an earlier invocation, in --cache
        self.reused = 0    # results computed or read earlier in this invocation (a commit's parent, mostly)
        self.memo = {}
        self.repo_id = os.path.realpath(git(repo, "rev-parse", "--path-format=absolute", "--git-common-dir").strip())

    def _clone(self):
        if self.cloned:
            return
        subprocess.run(["git", "clone", "-q", "--shared", "--no-checkout", self.repo, self.work], check=True, capture_output=True)
        self.cloned = True

    def _submodule_source(self, sha):
        for c in (os.path.join(self.repo, ".git", "modules", "vendor", "anvil"), os.path.join(self.repo, "vendor", "anvil"),
                  os.path.join(os.path.dirname(self.repo), "anvil")):
            if os.path.isdir(c) and subprocess.run(["git", "-C", c, "cat-file", "-e", sha + "^{commit}"], capture_output=True).returncode == 0:
                return c
        return None

    def _populate_submodule(self, sha):
        """vendor/anvil is a gitlink: fill it offline, as a shared clone (a real git checkout, as some tests read its history)."""
        out = git(self.work, "ls-tree", sha, "vendor/anvil", check=False).split()
        if len(out) < 3 or out[0] != "160000":
            return ""
        src = self._submodule_source(out[2])
        dest = os.path.join(self.work, "vendor", "anvil")
        os.makedirs(dest, exist_ok=True)
        if not src:
            return ("vendor/anvil pin %s not available: give the repo a pin source, either by copying the owner's .git/modules "
                    "(cp -r <anvil>/.git/modules <repo>/.git/modules, so .git/modules/vendor/anvil exists) or by putting a "
                    "checkout of anvil beside it as ../anvil" % out[2][:7])
        shutil.rmtree(dest, ignore_errors=True)
        c = subprocess.run(["git", "clone", "-q", "--shared", "--no-checkout", src, dest], capture_output=True)
        if c.returncode == 0:
            c = subprocess.run(["git", "-C", dest, "checkout", "-q", "--detach", out[2]], capture_output=True)
        if c.returncode != 0:
            return "vendor/anvil pin %s not found in %s" % (out[2][:7], src)
        return ""

    def result(self, sha):
        if sha in self.memo:
            self.reused += 1
            return self.memo[sha]
        key = os.path.join(self.cache, cache_key(self.adapter.name, sha, self.opts, self.repo_id) + ".json")
        if os.path.exists(key):
            self.hits += 1
            with open(key) as f:
                self.memo[sha] = json.load(f)
            return self.memo[sha]
        if self.opts.budget and time.time() - self.started > self.opts.budget:
            raise BudgetReached()
        self._clone()
        git(self.work, "checkout", "-q", "-f", "--detach", sha)
        git(self.work, "clean", "-fdxq")
        miss = self._populate_submodule(sha)
        t0 = time.time()
        try:
            res = self.adapter.run(self.work, self.opts)
        except subprocess.TimeoutExpired:
            res = {"ran": False, "tests": {}, "note": "suite timed out (%ds)" % self.opts.run_timeout}
        if miss:
            raise SetupError("%s (at %s)" % (miss, sha[:7]))
        res["seconds"] = round(time.time() - t0, 1)
        res["sha"] = sha
        self.runs += 1
        self.memo[sha] = res
        if res["ran"]:  # a bad-setup result (suite did not run, pin missing) must not poison later runs
            os.makedirs(self.cache, exist_ok=True)
            with open(key + ".tmp", "w") as f:
                json.dump(res, f)
            os.replace(key + ".tmp", key)
        return res


class BudgetReached(Exception):
    pass


class SetupError(Exception):
    """The checker cannot measure here (a missing pin or suite input): no verdict, exit 2."""


def diff_weights(repo, base, sha):
    """The weight of every changed file between base and sha: {path: weight}. Each changed line (added or deleted; a rename is an add
    plus a delete) weighs max(1, ceil(characters / 120)), and a bare CR is a line break (a CRLF ends one line). A binary file has no
    text lines and weighs 0. Shared by the enabling limit (every non-test file) and the ordinary GREEN limit (the adapter's product files)."""
    weights, path, in_header, old = {}, None, False, ""
    # Read as bytes and split on \n only: universal newlines would turn a bare CR inside a content line into a line break, and the
    # pieces would carry no +/- prefix (hiding lines, or forging a header). Here every content line has its prefix.
    patch = subprocess.run(["git", "-C", repo, "diff", "-U0", "--no-renames", "--no-ext-diff", "--no-color", base, sha], capture_output=True, check=True).stdout
    for raw in patch.split(b"\n"):
        ln = raw.decode("utf-8", "replace")
        if ln.startswith("diff --git "):
            in_header, path, old = True, None, ""
        elif in_header:  # the header ends at the first hunk; content lines of a hunk may start with --- or +++
            if ln.startswith("--- "):
                old = ln[4:].split("	")[0]
            elif ln.startswith("+++ "):
                new = ln[4:].split("	")[0]
                path = (old if new == "/dev/null" else new)[2:]
                weights.setdefault(path, 0)
            elif ln.startswith("@@"):
                in_header = False
        elif ln.startswith(("+", "-")) and path is not None:
            pieces = ln[1:].split("\r")  # a bare CR is a line break too; a CRLF ends one line, not two
            if len(pieces) > 1 and pieces[-1] == "":
                pieces.pop()
            weights[path] += sum(max(1, -(-len(p) // 120)) for p in pieces)
    return weights


def enabling_size(repo, adapter, base, sha):
    """What an enabling GREEN's size limit counts: (changed lines, binary files, gitlinks). Every changed line of every non-test file counts
    (not only the adapter's product paths), a long line counts max(1, ceil(characters / 120)), and a rename is an add plus a delete.
    A binary file and a gitlink (a submodule pin) are listed, not counted: the judge refuses both."""
    binary, gitlinks = [], []
    for ln in git(repo, "diff", "--raw", "--no-renames", "--no-ext-diff", base, sha).splitlines():
        meta, _, path = ln.partition("\t")
        if "160000" in meta.lstrip(":").split()[:2]:
            gitlinks.append(path)
    for ln in git(repo, "diff", "--numstat", "--no-renames", "--no-ext-diff", base, sha).splitlines():
        a, d, path = (ln.split("\t") + ["", "", ""])[:3]
        if a == "-" and d == "-" and path not in gitlinks:
            binary.append(path)
    weights = diff_weights(repo, base, sha)
    lines = sum(w for p, w in weights.items() if not adapter.is_test(p) and p not in gitlinks)
    return lines, binary, gitlinks


def commit_facts(repo, adapter, sha, parent):
    base = parent if parent else git(repo, "hash-object", "-t", "tree", "/dev/null").strip()  # the empty tree
    files = [f for f in git(repo, "diff", "--name-only", "--no-renames", base, sha).splitlines() if f]
    test_files = [f for f in files if adapter.is_test(f)]
    input_files = [f for f in files if adapter.is_input(f)]
    product_files = [f for f in files if adapter.is_product(f)]
    lines = 0
    if product_files:
        # weighed as an enabling GREEN's lines are (BR-2612-anvl-tooling-010), over the adapter's product files only
        lines = sum(w for p, w in diff_weights(repo, base, sha).items() if adapter.is_product(p))
        if lines == 0:
            lines = 1  # a binary change (no text lines)
    msg = git(repo, "log", "-1", "--format=%B", sha)
    size = enabling_size(repo, adapter, base, sha) if parse_enabling(msg)["declared"] else (0, [], [])
    named = []
    named = parse_tests_tag(msg)
    gm = GATE_TAG.search(msg)
    gate = {"path": gm.group(1) if gm else None, "exists": False, "verdict": None}
    return {"sha": sha, "test_files": test_files, "input_files": input_files, "product_files": product_files, "product_lines": lines,
            "enabling_lines": size[0], "binary_files": size[1], "gitlinks": size[2],
            "named": named, "gate": gate, "strict_green": adapter.strict_green_tests, "adapter": adapter.name, "subject": msg.splitlines()[0] if msg else ""}


def resolve_gate(repo, sha, gate, gate_root):
    if not gate["path"]:
        return
    p = subprocess.run(["git", "-C", repo, "show", "%s:%s" % (sha, gate["path"])], capture_output=True, text=True)
    text = p.stdout if p.returncode == 0 else None
    if text is None:
        for root in (gate_root, repo):
            if root and os.path.isfile(os.path.join(root, gate["path"])):
                with open(os.path.join(root, gate["path"])) as f:
                    text = f.read()
                break
    if text is not None:
        gate["exists"] = True
        gate["verdict"] = read_gate(text)


CHECKER_VERSION = "2"


def pass_dir(repo):
    """<git-common-dir>/check-tdd/pass: shared by every worktree of the repo, outside the working tree."""
    common = git(repo, "rev-parse", "--path-format=absolute", "--git-common-dir").strip()
    return os.path.join(common, "check-tdd", "pass")


def has_pass(repo, ref):
    """0 if a pass record exists for the commit `ref` names, else 1. Reads no suite and no history."""
    try:
        sha = git(repo, "rev-parse", "--verify", "-q", ref + "^{commit}").strip()
        return 0 if sha and os.path.isfile(os.path.join(pass_dir(repo), sha + ".json")) else 1
    except RuntimeError:
        return 1


def write_pass_record(repo, base_sha, head_sha, opts, adapter, count, corrections=(), enabling=()):
    try:
        commit = subprocess.run(["git", "-C", HERE, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip() or "unknown"
    except OSError:
        commit = "unknown"
    rec = {"head": head_sha, "base": base_sha, "range": opts.range, "adapter": adapter.name, "checker_version": CHECKER_VERSION,
           "checker_commit": commit, "corrections": list(corrections), "enabling": list(enabling), "date": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "commits": count, "result": "pass",
           "options": {"lenient_tests": bool(opts.lenient_tests), "batch_limit": opts.batch_limit,
                       "max_green_lines": opts.max_green_lines, "max_enabling_lines": opts.max_enabling_lines, "no_compat": bool(opts.no_compat), "first_parent": bool(opts.first_parent)}}
    d = pass_dir(repo)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, head_sha + ".json.tmp"), "w") as f:
        json.dump(rec, f, indent=1)
    os.replace(os.path.join(d, head_sha + ".json.tmp"), os.path.join(d, head_sha + ".json"))


def corrections_of(records):
    """Every declared correction of the run, for the pass record: the commit, the corrected tests and the reason."""
    return [{"sha": r["sha"], "subject": r["subject"], "tests": r["data"]["corrected"], "reason": r["data"].get("correction_reason", "")}
            for r in records if r.get("data", {}).get("corrected")]


def enabling_of(records):
    """Every enabling GREEN of the run, for the pass record: the commit, the number of tests it flipped, its product diff and the reason."""
    return [dict(sha=r["sha"], subject=r["subject"], **r["data"]["enabling"]) for r in records if r.get("data", {}).get("enabling")]


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv[:1] == ["--has-pass"]:
        if len(argv) != 3:
            print("usage: check-tdd.py --has-pass <repo> <sha>", file=sys.stderr)
            return 2
        return has_pass(os.path.realpath(argv[1]), argv[2])
    ap = argparse.ArgumentParser(prog="check-tdd", description="Mechanical checker of the strict-TDD protocol (STANDARDS section 3).")
    ap.add_argument("repo")
    ap.add_argument("range", help="<base>..<head>: the commits reachable from head and not from base")
    ap.add_argument("--adapter", default="auto", choices=["auto", "node", "native", "python", "pypackage", "gradle", "dotnet"])
    ap.add_argument("--first-parent", action="store_true", help="walk first-parent commits only (default: every non-merge commit in the range, oldest first)")
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    ap.add_argument("--cache", default=os.path.join(tempfile.gettempdir(), "check-tdd-cache-%d" % os.getuid()))
    ap.add_argument("--scratch", help="parent directory for the scratch clone (default: a fresh temp dir, removed afterwards)")
    ap.add_argument("--budget", type=int, default=0, help="stop starting new suite runs after this many seconds (exit 3; rerun resumes from the cache)")
    ap.add_argument("--run-timeout", type=int, default=900, help="per suite run, seconds")
    ap.add_argument("--no-compat", action="store_true", help="node: skip `npm run compat` (anvil-node's tests against anvil.js)")
    ap.add_argument("--lenient-tests", action="store_true", help="a GREEN without [tests: ...] is a note, not a FAIL (for history that predates the syntax)")
    ap.add_argument("--batch-limit", type=int, default=10, help="GREEN with no [tests:] fails when more than this many tests flip")
    ap.add_argument("--max-green-lines", type=int, default=150, help="an ordinary GREEN whose product diff is larger than this is a batch; a changed line counts max(1, ceil(characters / 120)), a bare CR is a line break (CRLF is one), binary files weigh 0")
    ap.add_argument("--max-enabling-lines", type=int, default=30, help="an enabling GREEN (declared [enabling], with a Reason:) whose product diff is larger than this is a batch")
    ap.add_argument("--make-var", action="append", default=[], metavar="NAME=VALUE", help="native: extra make variable, repeatable (e.g. BUILD_NUM=500)")
    ap.add_argument("--testbit", default=None, help="native: testbit checkout (default: ../testbit beside the repo, then ~/Projects/repos/testbit; not found is an error)")
    ap.add_argument("--python", default=os.environ.get("CHECK_TDD_PYTHON"), help="pypackage: a python that has pytest")
    ap.add_argument("--gradle", default=os.environ.get("CHECK_TDD_GRADLE"), help="gradle: a gradle binary for a repo without ./gradlew")
    ap.add_argument("--gradle-arg", action="append", default=[], help="gradle: extra argument, repeatable (e.g. --gradle-arg=--offline)")
    ap.add_argument("--gradle-task", default="test", help="gradle: the repo's test task")
    ap.add_argument("--dotnet", default=os.environ.get("CHECK_TDD_DOTNET"), help="dotnet: the dotnet binary (default: dotnet on the PATH)")
    ap.add_argument("--dotnet-arg", action="append", default=[], help="dotnet: extra argument of `dotnet test`, repeatable (e.g. --dotnet-arg=-c --dotnet-arg=Release)")
    ap.add_argument("--gate-root", default=None, help="directory to look for [gate: path] records not committed to the repo")
    opts = ap.parse_args(argv)

    repo = os.path.realpath(opts.repo)
    if ".." not in opts.range or opts.range.count("..") != 1:
        print("check-tdd: range must be <base>..<head>", file=sys.stderr)
        return 2
    base, head = opts.range.split("..")
    try:
        base_sha = git(repo, "rev-parse", base + "^{commit}").strip()
        adapter = pick_adapter(repo, opts.adapter, git(repo, "diff", "--name-only", base_sha, head).split(), git(repo, "rev-parse", head + "^{commit}").strip())
        walk = ["rev-list", "--reverse"] + (["--first-parent"] if opts.first_parent else ["--no-merges", "--topo-order"]) + ["%s..%s" % (base_sha, head)]
        shas = git(repo, *walk).split()
    except (RuntimeError, SystemExit) as e:
        print("check-tdd: %s" % e, file=sys.stderr)
        return 2
    if adapter.name == "native":
        opts.testbit = resolve_testbit(repo, opts.testbit, [os.path.expanduser("~/Projects/repos/testbit")])
        if not opts.testbit:
            print("check-tdd: testbit not found (looked beside the repo and in ~/Projects/repos/testbit); pass --testbit DIR", file=sys.stderr)
            return 2
        opts.testbit = os.path.realpath(opts.testbit)
    if adapter.name == "pypackage":
        opts.python = resolve_pytest_python(repo, opts.python)
        if not opts.python:
            print("check-tdd: no python with pytest found (looked at --python, CHECK_TDD_PYTHON, <repo>/.venv, this interpreter); pass --python PATH", file=sys.stderr)
            return 2
    if adapter.name == "dotnet":
        opts.dotnet_sdk = dotnet_sdk_version(opts.dotnet, repo)
    if adapter.name == "node" and opts.no_compat:
        shown = subprocess.run(["git", "-C", repo, "show", head + ":package.json"], capture_output=True, text=True).stdout
        try:
            has_compat = "compat" in json.loads(shown or "{}").get("scripts", {})
        except ValueError:
            has_compat = False
        if has_compat:
            print("check-tdd: --no-compat is refused: package.json has a compat script, and skipping it can hide a failure", file=sys.stderr)
            return 2
    os.makedirs(opts.cache, exist_ok=True)

    for sig in (signal.SIGTERM, signal.SIGHUP):  # run the finally blocks: remove the scratch clone, kill the suite
        signal.signal(sig, lambda signum, frame: sys.exit(128 + signum))
    scratch = tempfile.mkdtemp(prefix="check-tdd-", dir=opts.scratch)
    runner = Runner(repo, adapter, opts, scratch)
    state = {"open_reds": []}
    records, incomplete = [], False
    t_start = time.time()
    try:
        for sha in shas:
            parents = git(repo, "rev-list", "--parents", "-n", "1", sha).split()[1:]
            msg = git(repo, "log", "-1", "--format=%B", sha)
            subject = msg.splitlines()[0] if msg else ""
            rec = {"sha": sha[:7], "subject": subject}
            m = TAG.match(subject)
            kind = m.group("kind") if m else None
            parent = parents[0] if parents else None
            facts = commit_facts(repo, adapter, sha, parent)
            facts["correction"] = parse_correction(msg)
            facts["enabling"] = parse_enabling(msg)
            facts["added_files"] = set(git(repo, "diff", "--name-only", "--diff-filter=A", "--no-renames", parent, sha).split()) if parent else set()
            if len(parents) > 1:
                rec.update(status="PASS", kind="MERGE", reasons=[], notes=["merge commit, not classified"])
                records.append(rec)
                continue
            if kind is None:
                reasons = judge_untagged(facts)
                rec.update(status="FAIL" if reasons else "PASS", kind="-", reasons=reasons, notes=[] if reasons else ["no product code touched"])
                records.append(rec)
                continue
            try:
                pres = runner.result(parent) if parent else {"ran": True, "tests": {}}
                cres = runner.result(sha)
            except BudgetReached:
                incomplete = True
                break
            resolve_gate(repo, sha, facts["gate"], opts.gate_root)
            reasons, notes, data = judge(kind, pres, cres, facts, state, opts)
            if not pres.get("ran", True) and kind != "RED":
                notes.append("parent suite did not run")
            rec.update(status="FAIL" if reasons else "PASS", kind=kind, reasons=reasons, notes=notes, data=data,
                       seconds=cres.get("seconds"))
            records.append(rec)
    except SetupError as e:
        print("check-tdd: setup error, no verdict: %s" % e, file=sys.stderr)
        return 2
    except (OSError, UnicodeError, RuntimeError, subprocess.SubprocessError) as e:  # the checker's own failure: exit 2, never the FAIL code
        print("check-tdd: %s while running the suite, no verdict: %s" % (type(e).__name__, e), file=sys.stderr)
        return 2
    finally:
        shutil.rmtree(scratch, ignore_errors=True)

    fails = [r for r in records if r["status"] == "FAIL"]
    summary = {"repo": repo, "range": opts.range, "adapter": adapter.name, "commits": len(shas), "checked": len(records),
               "pass": len(records) - len(fails), "fail": len(fails), "incomplete": incomplete,
               "suite_runs": runner.runs, "cache_hits": runner.hits, "reused": runner.reused, "seconds": round(time.time() - t_start, 1)}
    if opts.json:
        json.dump({"summary": summary, "commits": records}, sys.stdout, indent=1)
        print()
    else:
        for r in records:
            detail = "; ".join(r["reasons"] + ([] if r["status"] == "FAIL" else r["notes"]))
            print("%s %s %-8s %s%s" % (r["status"], r["sha"], r["kind"], r["subject"][:70], (" | " + detail) if detail else ""))
        print("-- %(pass)d PASS, %(fail)d FAIL of %(checked)d/%(commits)d commits; %(suite_runs)d suite runs, %(cache_hits)d from --cache, %(reused)d reused in the run, %(seconds)ss%(inc)s" %
              dict(summary, inc="; INCOMPLETE (budget reached, rerun)" if incomplete else ""))
    if fails:
        try:  # a FAIL at this head withdraws any earlier pass record for it
            os.remove(os.path.join(pass_dir(repo), git(repo, "rev-parse", head + "^{commit}").strip() + ".json"))
        except OSError:
            pass
        return 1
    if incomplete:
        return 3
    if records:
        write_pass_record(repo, base_sha, git(repo, "rev-parse", head + "^{commit}").strip(), opts, adapter, len(records),
                          corrections_of(records), enabling_of(records))
    return 0


if __name__ == "__main__":
    sys.exit(main())
