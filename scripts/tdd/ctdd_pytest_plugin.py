"""check-tdd pytest plugin: one JSON line per test event, appended to the file named by CTDD_PYTEST_OUT.

Loaded by the pypackage adapter with `-p ctdd_pytest_plugin` (scripts/tdd on PYTHONPATH); never imported by a repo.
  {"id": "tests/test_x.py::Class.test_a[1]", "s": "start|pass|fail|skip", "k": "assertion|error|crash", "m": "..."}

- id: pytest's node id with `::` between a class and its method turned into `.` (before the parameters, which are left
  as pytest prints them): `tests/test_x.py::TestC.test_a[1-2]`, the shape the python adapter uses for unittest ids.
- k "assertion": the test body (the call phase) raised AssertionError, which is what `assert` raises, or pytest's Failed, which is
  what `pytest.fail` and a `pytest.raises` that does not raise raise (unittest's assertRaises and self.fail raise AssertionError,
  and are assertions for the tooling adapter). Anything else is "error": any other exception in the body, an exception
  in a fixture or its teardown, a strict XPASS. A test file that cannot be collected (import error, syntax error, a crash at
  module level) is one "crash" record named by the file.
- A line is written and flushed per event, so a test that kills the process (a crash in a native library) is still known:
  it has a start and no outcome.
"""
import json
import os

import pytest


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


def _tid(nodeid):
    file, sep, rest = nodeid.partition("::")
    if not sep:
        return nodeid
    head, bracket, params = rest.partition("[")
    return file + "::" + head.replace("::", ".") + bracket + params


def _message(report):
    crash = getattr(report.longrepr, "reprcrash", None)
    text = crash.message if crash else str(report.longrepr or "")
    return text.splitlines()[0] if text else ""


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    outcome = yield
    report = outcome.get_result()
    report.ctdd_assertion = call.when == "call" and call.excinfo is not None and call.excinfo.errisinstance((AssertionError, pytest.fail.Exception))


def pytest_runtest_logstart(nodeid, location):
    _emit(_tid(nodeid), "start")


def pytest_runtest_logreport(report):
    tid = _tid(report.nodeid)
    if report.failed:
        _emit(tid, "fail", "assertion" if getattr(report, "ctdd_assertion", False) else "error", _message(report))
    elif report.skipped:
        _emit(tid, "skip")
    elif report.when == "call":
        _emit(tid, "pass")


def pytest_collectreport(report):
    if report.failed:
        _emit(report.nodeid or "<collection>", "fail", "crash", _message(report))
