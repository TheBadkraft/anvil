#!/usr/bin/env bash
# check-js-package.sh <tarball> [js-repo] [core-repo] [core-tag]
#
# Release checks for anvil.js that need the tarball *installed*, not just extracted:
#   1. contents: the packed tree holds package.json (name anvil.js), src/, node/, dist/anvil.mjs, dist/anvil.global.js,
#      BUILD_INFO.json (implementation anvil.js), README.md, LICENSE.txt, and no test/, bench/, vendor/, scripts/, js/;
#   2. `npm install <tarball>` in an empty directory with no sibling checkouts; require('anvil.js') and a dynamic
#      import() both work, `implementation` is 'anvil.js', getVersion() equals BUILD_INFO's version+build;
#   3. the conformance corpus (taken from the core tag, vendor/ is not shipped) runs through the INSTALLED copy: the binding
#      commit named in BUILD_INFO supplies only the dump driver (js/dump.js, scripts/conformance.js); src/ and node/
#      are the installed package's. Every case must pass, and the count must equal the corpus size.
set -eu
tgz=$(readlink -f "${1:?tarball}"); repo=${2:-$HOME/Projects/repos/anvil.js}
core=${3:-$HOME/Projects/repos/anvil}; tag=${4:-}
work=$(mktemp -d /tmp/anvl-release-js.XXXXXX); trap 'rm -rf "$work"' EXIT
fail() { echo "FAIL js: $*"; exit 1; }
tar -tzf "$tgz" | sed 's#^[^/]*/##' | grep -v '^$' > "$work/list"
for f in package.json BUILD_INFO.json README.md LICENSE.txt dist/anvil.mjs dist/anvil.global.js node/index.js node/index.mjs src/index.js src/build-info.js; do
  grep -qx "$f" "$work/list" || fail "tarball has no $f"; done
if bad=$(grep -E '^(test|tests|test-browser|bench|vendor|scripts|js|notes|node_modules|\.git)(/|$)' "$work/list"); then fail "tarball holds: $(echo "$bad" | head -3 | tr '\n' ' ')"; fi
echo "PASS js: contents (no tests, bench, vendor, scripts)"
mkdir "$work/proj" && cd "$work/proj" && npm init -y >/dev/null 2>&1
npm install --no-audit --no-fund "$tgz" >npm.log 2>&1 || { cat npm.log; fail "npm install"; }
pkg=$work/proj/node_modules/anvil.js
[ "$(node -p "require('anvil.js/package.json').name")" = anvil.js ] || fail "installed package name"
node - <<'JS' || fail "require/import"
const assert = require('assert');
const a = require('anvil.js');
const info = require('anvil.js/BUILD_INFO.json');
assert.strictEqual(a.implementation, 'anvil.js');
assert.strictEqual(a.getVersion(), `${info.native_version}+${info.build}`);
assert.strictEqual(a.parse('#!aml\nname := "David";\n').get('name').asString(), 'David');
(async () => {
  const m = await import('anvil.js');
  assert.strictEqual((m.default || m).implementation, 'anvil.js');
  assert.strictEqual(typeof (m.parse || m.default.parse), 'function');
  console.log(`PASS js: require and import work, implementation anvil.js, version ${a.getVersion()}`);
})().catch((e) => { console.error(e); process.exit(1); });
JS
cat > "$work/proj/esm.mjs" <<'JS'
import anvl, { parse, parseRawValue, lastError, getVersion, implementation, AnvilWriter, AnvilDialect, WriterErrorCode, AnvilWriterError, AnvilBuilder, AnvilNode, AnvilMember, TypeRegistry, Schema, setIo, SchemaErrorCode, TypeErrorCode } from 'anvil.js';
const names = { parse, parseRawValue, lastError, getVersion, AnvilWriter, AnvilDialect, WriterErrorCode, AnvilWriterError, AnvilBuilder, AnvilNode, AnvilMember, TypeRegistry, Schema, setIo, SchemaErrorCode, TypeErrorCode };
for (const [k, v] of Object.entries(names)) if (typeof v === 'undefined') { console.error('missing named export ' + k); process.exit(1); }
if (implementation !== 'anvil.js' || anvl.implementation !== 'anvil.js' || anvl.AnvilWriter !== AnvilWriter || anvl.AnvilBuilder !== AnvilBuilder || anvl.Schema !== Schema || anvl.setIo !== setIo) process.exit(1);
if (typeof Schema !== 'function' || typeof TypeRegistry !== 'function' || typeof AnvilBuilder.create !== 'function') { console.error('Schema/TypeRegistry/AnvilBuilder are not usable'); process.exit(1); }
console.log('PASS js: ESM named imports (parse, AnvilWriter, AnvilBuilder, AnvilNode, AnvilMember, TypeRegistry, Schema, setIo, ...) and the default import work');
JS
node "$work/proj/esm.mjs" || fail "ESM named imports from the installed package"
node -e "const e=require('anvil.js/package.json').exports['.']; if(!e.import||!/index\.mjs$/.test(e.import)||!e.require) process.exit(1)" || fail "package.json exports lacks the import (node/index.mjs) and require conditions"
echo "PASS js: package.json exports carry the import and require conditions"
node - <<'JS' || fail "lastError code / K&C writer"
const assert = require('assert');
const a = require('anvil.js');
assert.strictEqual(a.parse('#!aml\no := { x := 1; x := 2; };\n'), null);
const e = a.lastError();
assert.strictEqual(e.code, 4001, 'lastError().code'); assert.strictEqual(typeof e.name, 'string'); assert.ok(e.line >= 1 && e.column >= 1);
console.log(`PASS js: lastError() for a duplicate key is code ${e.code} (${e.name})`);
assert.strictEqual(a.Schema.loadFile('/nonexistent-anvl-release-check/missing.anvl'), null);
const m = a.lastError(); assert.strictEqual(m.code, 1002, 'lastError().code for a missing file'); assert.ok(m.message && m.message.length > 0, 'message');
console.log(`PASS js: lastError() for a missing file is code ${m.code} (${m.name})`);
assert.strictEqual(m.name, 'ANVL_ERR_IO_FILE_NOT_FOUND', 'IO name equals the identifier');
assert.strictEqual(a.Schema.load('#!aml\nx := 1;\n'), null);
const sm = a.lastError(); assert.strictEqual(sm.code, 11); assert.strictEqual(sm.name, 'ANVIL_SCHEMA_ERR_ATTRIBUTE_MISSING');
assert.strictEqual(a.TypeRegistry.load('#!aml\nx := 1;\n'), null);
const tm = a.lastError(); assert.strictEqual(tm.code, 1); assert.strictEqual(tm.name, 'ANVIL_TYPE_ERR_ATTRIBUTE_MISSING');
assert.strictEqual(a.SchemaErrorCode.ATTRIBUTE_MISSING, 11); assert.strictEqual(a.TypeErrorCode.ATTRIBUTE_MISSING, 1);
const isch = a.Schema.load('#!aml\n@[schema]\nn { integer := true; };\n');
assert.strictEqual(isch.validate('#!aml\nn := 1e-999;\n').valid, false, 'integer rejects 1e-999');
assert.strictEqual(isch.validate('#!aml\nn := 1e3;\n').valid, true, 'integer accepts 1e3');
console.log('PASS js: IO name ANVL_ERR_IO_FILE_NOT_FOUND, Schema.load without @[schema] is code 11, TypeRegistry.load without @[types] is code 1, integer rejects 1e-999 and accepts 1e3');
const w = a.AnvilWriter.create(a.AnvilDialect.AMP);
const text = w.statement('utid').blob('utid', 'u-1').statement('seq').value(9007199254740991)
  .statement('payload').beginTuple().value(1).string('a"b\\c\n').bare('ok').blob('t', 'x := 1;').endTuple().finish();
assert.strictEqual(text, '#!amp\n\nutid := @utid`u-1`;\nseq := 9007199254740991;\npayload := (1, "a\\"b\\\\c\\n", ok, @t`x := 1;`);\n');
assert.strictEqual(a.parse(text).get('seq').asInt(), 9007199254740991);
let code = -1; try { a.AnvilWriter.create(a.AnvilDialect.AMP).statement('x').beginObject(); } catch (er) { code = er.code; }
assert.strictEqual(code, a.WriterErrorCode.DIALECT);
console.log('PASS js: the writer produces the K&C envelope byte for byte from the installed package, and round-trips');
JS
# conformance through the installed copy
commit=$(node -p "require('$pkg/BUILD_INFO.json').binding_commit")
mkdir "$work/conf" && cp -r "$pkg/src" "$pkg/node" "$pkg/package.json" "$pkg/BUILD_INFO.json" "$work/conf/"
git -C "$repo" archive "$commit" js scripts/conformance.js | tar -x -C "$work/conf" || fail "no driver at binding commit $commit in $repo"
# the drivers' pending list (scripts/pending.js, from parity b78a6256 on); older binding commits have none. A release
# skips no corpus case: each count check below compares against the whole corpus.
pend=$(git -C "$repo" ls-tree --name-only "$commit" scripts/pending.js scripts/pending-corpus.json)
[ -z "$pend" ] || git -C "$repo" archive "$commit" $pend | tar -x -C "$work/conf" || fail "no pending list at $commit"
ntag=${tag:-v$(node -p "require('$pkg/BUILD_INFO.json').version")}
mkdir -p "$work/conf/vendor/anvil" && git -C "$core" archive "$ntag" conformance | tar -x -C "$work/conf/vendor/anvil"
# the reader corpus: cases/writer (.wscript) and cases/builder (.bscript) are other contracts with their own drivers
total=$(find "$work/conf/vendor/anvil/conformance/cases" -path '*/cases/writer' -prune -o -path '*/cases/builder' -prune -o -path '*/cases/schema' -prune -o -type f ! -name '*.dump' -print | wc -l)
# the expected size comes from the core tag's own tree, with the same exclusions, not from a number kept here
expected=$(git -C "$core" ls-tree -r -z --name-only "$ntag" -- conformance/cases | tr '\0' '\n' | grep -v -e '^conformance/cases/writer/' -e '^conformance/cases/builder/' -e '^conformance/cases/schema/' -e '\.dump$' | wc -l)
[ "$expected" -gt 0 ] && [ "$total" -eq "$expected" ] || fail "reader corpus size $total != $expected in the core tag $ntag (cases/writer, cases/builder and cases/schema excluded)"
out=$(cd "$work/conf" && node scripts/conformance.js 2>&1) || { echo "$out" | tail -8; fail "conformance through the installed copy"; }
echo "$out" | grep -q "^conformance (all): $total/$total passed, 0 failed" || { echo "$out"; fail "conformance count != corpus size $total"; }
echo "PASS js: conformance through the installed copy: $total/$total"
# the writer corpus through the installed copy (the driver comes from the binding commit; the corpus from the core tag)
git -C "$repo" archive "$commit" test/writer-c-api-only.json scripts/writer-conformance.js | tar -x -C "$work/conf" || fail "no writer driver at $commit"
git -C "$repo" archive "$commit" js | tar -x -C "$work/conf"
wtotal=$(find "$work/conf/vendor/anvil/conformance/cases/writer" -type f -name '*.wscript' | wc -l)
wout=$(cd "$work/conf" && node scripts/writer-conformance.js 2>&1) || { echo "$wout" | tail -8; fail "writer corpus through the installed copy"; }
echo "$wout" | grep -Eq "^writer corpus: .* = $wtotal; (0 pending; )?0 differ, 0 unlisted, 0 bad list entries" || { echo "$wout" | tail -3; fail "writer corpus count != $wtotal"; }
echo "PASS js: writer corpus through the installed copy: $(echo "$wout" | tail -1 | sed 's/^writer corpus: //')"
# the builder and schema corpora through the installed copy
git -C "$repo" archive "$commit" test/builder-c-api-only.json test/schema-c-api-only.json scripts/builder-conformance.js scripts/schema-conformance.js | tar -x -C "$work/conf" || fail "no builder/schema driver at $commit"
btotal=$(find "$work/conf/vendor/anvil/conformance/cases/builder" -type f -name '*.bscript' | wc -l)
bout=$(cd "$work/conf" && node scripts/builder-conformance.js 2>&1) || { echo "$bout" | tail -8; fail "builder corpus through the installed copy"; }
echo "$bout" | grep -Eq "^builder corpus: .* = $btotal; (0 pending; )?0 differ, 0 unlisted, 0 bad list entries" || { echo "$bout" | tail -3; fail "builder corpus count != $btotal"; }
echo "PASS js: builder corpus through the installed copy: $(echo "$bout" | tail -1 | sed 's/^builder corpus: //')"
stotal=$(find "$work/conf/vendor/anvil/conformance/cases/schema" -type f -name '*.sscript' | wc -l)
sout=$(cd "$work/conf" && node scripts/schema-conformance.js 2>&1) || { echo "$sout" | tail -8; fail "schema corpus through the installed copy"; }
echo "$sout" | grep -Eq "^schema corpus: $stotal match native byte for byte of $stotal; (0 pending; )?0 differ, 0 script errors, 0 bad list entries" || { echo "$sout" | tail -3; fail "schema corpus count != $stotal"; }
echo "PASS js: schema corpus through the installed copy: $(echo "$sout" | tail -1 | sed 's/^schema corpus: //')"
