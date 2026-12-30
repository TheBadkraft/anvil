#!/usr/bin/env bash
# check-v015.sh core <extracted-core-dir>   (v0.15.0-rc "Lockdown" additions, run on the PACKAGED shared library)
#   probe-core-v015.c      behaviour, through calls that 0.14.1-rc also has (so it fails there on assertions): text in
#                          memory refuses includes, comments after :=, a bare //... value, the nesting limit, and the
#                          hash-flooding shapes (80,000 keys) loading in linear time.
#   probe-core-v015-api.c  the new surface: ABI level 5 / min 5, the include setting, include reader, folder reader.
# Every probe runs under `timeout`: a quadratic load is a FAIL, not a wait.
set -u
kind=${1:?core}; [ "$kind" = core ] || { echo "unknown kind: $kind" >&2; exit 2; }
pkg=$(cd "${2:?package}" && pwd); here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d /tmp/anvl-release-v015.XXXXXX); trap 'rm -rf "$work"' EXIT
rc=0
for probe in probe-core-v015 probe-core-v015-api; do
  mkdir "$work/$probe"
  if ! cc -O2 "$here/probes/$probe.c" -I"$pkg/include" -L"$pkg/lib" -lanvil -Wl,-rpath,"$pkg/lib" -o "$work/$probe.bin" 2>"$work/cc.log"; then
    echo "FAIL v015 core: $probe does not build"; head -3 "$work/cc.log"; rc=1; continue
  fi
  timeout 180 "$work/$probe.bin" "$work/$probe"; r=$?
  [ $r -eq 0 ] || { echo "FAIL v015 core: $probe exit $r (124 is the time limit)"; rc=1; }
done
exit $rc
