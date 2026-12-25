#!/bin/sh
# check-abi-level.sh [--refresh] <libanvil.so> <include dir> <stamp file>
#
# FR-2612-anvl-api-006. The stamp records the public ABI as of the last time ANVL_ABI_LEVEL was set:
# the level, a hash of the public headers (include/anvil_*.h) and the sorted export list of the
# shared object. The check compares the tree with the stamp; --refresh rewrites the stamp.
set -eu
LC_ALL=C; export LC_ALL
mode=check
if [ "${1:-}" = "--refresh" ]; then mode=refresh; shift; fi
so="$1"; inc="$2"; stamp="$3"
[ -f "$so" ] || { echo "FAIL: $so not found"; exit 1; }

level=$(sed -n 's/^#define ANVL_ABI_LEVEL[[:space:]][[:space:]]*\([0-9][0-9]*\).*/\1/p' "$inc/anvil_flat.h")
# The header hash ignores C comments and whitespace: each header is run through the preprocessor in
# its comment-stripping mode (no includes or macros expanded), then every blank is dropped.
hash=$(for h in "$inc"/anvil_*.h; do
   printf '%s:' "$(basename "$h")"
   gcc -w -fpreprocessed -dD -E -P -x c "$h" | tr -d ' \t\r\n'
   printf '\n'
done | sha256sum | awk '{print $1}')
exports=$(nm -D --defined-only "$so" | awk '{print $3}' | grep -v '^_' | sort -u | sed 's/^/export /')
current=$(printf 'level %s\nheaders %s\n%s\n' "$level" "$hash" "$exports")

# --refresh may not skip a bump. With a stamp present it writes only when the level is exactly the
# stamp's plus 1 (one bump per merged change set), or the level is unchanged and so is the ABI.
# Anything else falls through to the check below, which says why; the stamp stays as it was.
if [ "$mode" = refresh ]; then
   write=yes
   if [ -f "$stamp" ]; then
      write=no
      stamp_level=$(sed -n 's/^level //p' "$stamp")
      if [ "$level" -eq $((stamp_level + 1)) ]; then
         write=yes
      elif [ "$level" -eq "$stamp_level" ] && [ "$(tail -n +2 "$stamp")" = "$(printf '%s\n' "$current" | tail -n +2)" ]; then
         write=yes
      fi
   fi
   if [ "$write" = yes ]; then
      printf '%s\n' "$current" > "$stamp"
      echo "abi stamp refreshed: level $level"
      exit 0
   fi
   echo "refresh refused: it would record an ABI change without the single level bump that goes with it."
fi
if [ ! -f "$stamp" ]; then
   echo "FAIL: no stamp at $stamp; create it with: sh scripts/check-abi-level.sh --refresh $so $inc $stamp"
   exit 1
fi
if [ "$(cat "$stamp")" = "$current" ]; then
   echo "abi level OK: level $level"
   exit 0
fi
stamp_level=$(sed -n 's/^level //p' "$stamp")
if [ "$level" = "$stamp_level" ]; then
   echo "FAIL: the public ABI changed but ANVL_ABI_LEVEL is still $level (the level of the stamp)."
   echo "To fix it, bump ANVL_ABI_LEVEL in include/anvil_flat.h (by exactly 1 per merged change set), then refresh the stamp:"
   echo "   sh scripts/check-abi-level.sh --refresh $so $inc $stamp"
   printf '%s\n' "$current" | diff "$stamp" - | grep '^[<>] export' | sed 's/^</   removed:/; s/^>/   added:/; s/ export / /' || true
   [ "$(sed -n 's/^headers //p' "$stamp")" = "$hash" ] || echo "   the public headers (include/anvil_*.h) changed"
   exit 1
fi
if [ "$level" -lt "$stamp_level" ]; then
   echo "FAIL: ANVL_ABI_LEVEL is $level but the stamp was taken at $stamp_level: the level never falls."
   exit 1
fi
if [ "$level" -gt $((stamp_level + 1)) ]; then
   echo "FAIL: ANVL_ABI_LEVEL jumped from $stamp_level to $level: it rises by exactly 1 per merged change set."
   exit 1
fi
echo "FAIL: ANVL_ABI_LEVEL was bumped from $stamp_level to $level but the stamp is stale; refresh the stamp:"
echo "   sh scripts/check-abi-level.sh --refresh $so $inc $stamp"
exit 1
