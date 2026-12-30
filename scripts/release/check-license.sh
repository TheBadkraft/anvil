#!/usr/bin/env bash
# check-license.sh <staging-dir> <release-version>
# LICENSE.txt is present in every tarball of the release (core, py, net, anvil.js) and byte-identical to
# templates/LICENSE.txt, hence identical across all four. CORE_ONLY=1: the core tarball alone.
set -eu
[ "${CORE_ONLY:-0}" = 1 ] && KINDS=
dir=$(cd "${1:?staging dir}" && pwd); ver=${2:?version}; here=$(cd "$(dirname "$0")" && pwd)
want=$(sha256sum < "$here/templates/LICENSE.txt" | cut -d' ' -f1); rc=0
files="anvil-v$ver-linux-x86_64"; [ "${CORE_ONLY:-0}" = 1 ] || files="$files anvil.js-v$ver"; for k in ${KINDS-py net}; do files="$files anvil-$k-v$ver-linux-x64"; done
for f in $files; do
  got=$(tar -xzOf "$dir/$f.tar.gz" "$(tar -tzf "$dir/$f.tar.gz" | grep -E '^[^/]+/LICENSE\.txt$' | head -1)" 2>/dev/null | sha256sum | cut -d' ' -f1)
  if [ "$got" = "$want" ]; then echo "PASS license: $f.tar.gz has LICENSE.txt $want"; else echo "FAIL license: $f.tar.gz LICENSE.txt missing or different"; rc=1; fi
done
exit $rc
