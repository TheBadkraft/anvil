#!/bin/sh
# Proves the valgrind gate of `make test_<suite> val` (BR-2612-anvl-tooling-006): through the shared
# run_test_bin recipe, a clean binary must pass and a leaking one and an erroring one must FAIL. Usage:
# check-valgrind-gate.sh (from the repo root, or via `make check-valgrind-gate`).
cd "$(dirname "$0")/../test/infra/valgrind-gate" || exit 2
bad=0
expect() { # <want: pass|fail> <target>
   make -s "$2" val > "bin.$2.out" 2>&1
   rc=$?
   if { [ "$1" = pass ] && [ $rc -ne 0 ]; } || { [ "$1" = fail ] && [ $rc -eq 0 ]; }; then
      echo "check-valgrind-gate: $2 val exited $rc, wanted $1"; tail -5 "bin.$2.out"; bad=$((bad + 1))
   else
      echo "check-valgrind-gate: $2 val exited $rc (wanted $1) ok"
   fi
   rm -f "bin.$2.out"
}
rm -rf bin
expect pass test_clean
expect fail test_leak
expect fail test_error
rm -rf bin
if [ $bad -ne 0 ]; then echo "check-valgrind-gate FAILED: $bad of 3"; exit 1; fi
echo "check-valgrind-gate OK: clean passes, leak and error fail"
