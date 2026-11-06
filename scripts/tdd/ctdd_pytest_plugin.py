"""check-tdd pytest plugin: one JSON line per test event, appended to the file named by CTDD_PYTEST_OUT.

Loaded by the pypackage adapter with `-p ctdd_pytest_plugin` (scripts/tdd on PYTHONPATH); never imported by a repo.
  {"id": "tests/test_x.py::test_a[1]", "s": "start|pass|fail|skip", "k": "assertion|error|crash", "m": "..."}
A line is written and flushed per event, so a test that kills the process (a crash in a native library) is still
known: it has a start and no outcome.
"""
import json
import os


def _emit(tid, s, k=None, m=""):
    dest = os.environ.get("CTDD_PYTEST_OUT")
    if not dest:
        return
    rec = {"id": tid, "s": s}
    if k:
        rec["k"] = k
    if m:
        rec["m"] = m[:200]
    with open(dest, "a") as f:
        f.write(json.dumps(rec) + "\n")


def _message(report):
    crash = getattr(report.longrepr, "reprcrash", None)
    text = crash.message if crash else str(report.longrepr or "")
    return text.splitlines()[0] if text else ""


def pytest_runtest_logstart(nodeid, location):
    _emit(nodeid, "start")


def pytest_runtest_logreport(report):
    if report.failed:
        _emit(report.nodeid, "fail", "assertion", _message(report))
    elif report.skipped:
        _emit(report.nodeid, "skip")
    elif report.when == "call":
        _emit(report.nodeid, "pass")

