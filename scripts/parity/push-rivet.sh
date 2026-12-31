#!/bin/sh
# Push ANVL's parity grid to Rivet (FR-2612-anvl-007): the datasets `parity` and `parity-changes` of project anvil.
#
#   scripts/parity/push-rivet.sh [--dry-run] [parity-matrix.py options]     (with RIVET_CREDENTIALS_FILE set)
#
# The credentials come only from the caller's environment. --dry-run prints the datasets and the commands and pushes
# nothing (it needs no credentials). Both datasets are written before anything is pushed, into a temporary folder that
# is deleted on exit. See scripts/parity/README.md.
set -eu

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
dry=
if [ "${1-}" = "--dry-run" ]; then
   dry=yes
   shift
fi
if [ -z "$dry" ] && [ -z "${RIVET_CREDENTIALS_FILE-}" ]; then
   echo "push-rivet: set RIVET_CREDENTIALS_FILE to your own credentials file (or use --dry-run)" >&2
   exit 2
fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/parity-rivet.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM

python3 -B "$here/parity-matrix.py" --anvl summary "$@" >"$tmp/parity.anvl"
python3 -B "$here/parity-matrix.py" --anvl detail "$@" >"$tmp/parity-changes.anvl"

for name in parity parity-changes; do
   if [ -n "$dry" ]; then
      echo "# would run: rivet data push anvil $name --from $tmp/$name.anvl"
      cat "$tmp/$name.anvl"
   else
      rivet data push anvil "$name" --from "$tmp/$name.anvl"
   fi
done
