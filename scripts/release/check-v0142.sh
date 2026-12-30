#!/usr/bin/env bash
# check-v0142.sh js <anvil.js-tarball>
#   (v0.14.2-rc additions; run on the PACKAGED file, installed into an empty directory, under `timeout`.)
#   In each of the four builds (require, import, dist/anvil.mjs, dist/anvil.global.js): refuseIncludes refuses an include
#   with 4207 and calls no reader; getIo() returns the reader setIo() installed, or null; nesting past 256 levels is 4023;
#   a chain of 4000 inheriting statements loads inside the time limit (it took minutes before the fix).
set -u
kind=${1:?js}; [ "$kind" = js ] || { echo "unknown kind: $kind" >&2; exit 2; }
tgz=$(readlink -f "${2:?anvil.js tarball}"); here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d /tmp/anvl-release-v0142.XXXXXX); trap 'rm -rf "$work"' EXIT
mkdir "$work/proj" && cd "$work/proj" && npm init -y >/dev/null 2>&1
npm install --no-audit --no-fund "$tgz" >npm.log 2>&1 || { cat npm.log; echo "FAIL v0142 js: npm install"; exit 1; }
cp "$here/probes/probe-js-v0142.mjs" probe.mjs
timeout 60 node probe.mjs || { echo "FAIL v0142 js: probe exit $? (124 is the time limit)"; exit 1; }
