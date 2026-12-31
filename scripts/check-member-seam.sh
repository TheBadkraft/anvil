#!/bin/sh
# check-member-seam.sh [FILE...]
#
# BR-2612-anvl-resolve-001: an object's member array (anvl_value.object.statements, anvl_statement.body) is touched only by
# include/internal/members.h, and so is anvl_value.collection.items, which shares its place in the value's union. Each file is compiled (syntax only) with those fields marked deprecated, so an access
# through any variable name or alias is an error. No FILE: every library, tool and bench source. A probe first
# proves the check can fail. Test sources are not checked: they look inside on purpose.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root" || exit 2
CC=${CC:-gcc}
FLAGS="-fsyntax-only -std=c2x -Iinclude -I/usr/local/include -D_POSIX_C_SOURCE=200809L -DANVL_BUILD=0 \
-DANVL_CHECK_MEMBER_SEAM -Werror=deprecated-declarations"
marker='read members through internal/members.h'
tmp=$(mktemp -d) || exit 2
trap 'rm -rf "$tmp"' EXIT
trap 'exit 2' HUP INT TERM

printf '%s\n' '#include "internal/module.h"' \
   'usize probe(anvl_value v, anvl_statement s) { return (usize)(v->object.statements == s->body) + (usize)!v->collection.items; }' > "$tmp/probe.c"
$CC $FLAGS -DWITH_ASL=0 "$tmp/probe.c" > "$tmp/probe.log" 2>&1
if [ "$(grep -c "error:.*$marker" "$tmp/probe.log")" -ne 3 ]; then
   echo "FAIL: the probe's three raw accesses were not refused, so this check proves nothing"
   cat "$tmp/probe.log"
   exit 1
fi

if [ $# -eq 0 ]; then
   set -- src/*.c src/core/[!_]*.c src/schema/*.c src/writer/*.c src/asl/*.c tools/*.c bench/*.c
fi
status=0
for f in "$@"; do
   modes="0 1"
   case $f in src/asl/*) modes=1 ;; esac # the AnvilScript sources exist only in a WITH_ASL=1 build
   for asl in $modes; do
      if ! $CC $FLAGS -DWITH_ASL=$asl "$f" > "$tmp/out.log" 2>&1; then
         echo "FAIL: $f (WITH_ASL=$asl)"
         grep 'error' "$tmp/out.log" | head -40
         status=1
      fi
   done
done
[ $status -eq 0 ] && echo "check-member-seam OK: $# file(s)"
exit $status
