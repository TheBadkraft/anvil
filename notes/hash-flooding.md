# Hash flooding (BR-2612-anvl-core-001)

Name tables are hashed with FNV-1a until the names are seen to collide, then with a keyed hash.

## The rule

- A table hashed with FNV-1a keeps every entry within `ANVL_PROBE_LIMIT` (64) slots of its home slot.
- An insert, or a resize, that would break that moves the whole table to the keyed hash, for good.
- So a lookup in an unkeyed table stops after 65 probes. That matters: names placed on consecutive homes build a
  long run without any long insert, and unbounded lookups of absent names would walk it.
- The switch is made only by inserts. Lookups never change a table, so shared schemas stay safe to read from
  several threads.

It applies to the three name tables: `src/sigma/map.c` (identifiers, schema fields, type registry, source
registry), the writer and builder name set (`src/writer/grammar.c`) and the inheritance merge table
(`src/core/resolver.c`).

## The keyed hash

`include/internal/keyed_hash.h`: `anvl_keyed_hash(data, len)` is SipHash-1-3 (64-bit) under a 16-byte key drawn once
per process (`pthread_once`): `getrandom`, else `/dev/urandom`, else clock, pid and addresses. anvil.js uses
HalfSipHash-1-3 because it has 32-bit arithmetic; Native stores 64-bit hashes, so it uses the 64-bit function.
HF01 pins it to the SipHash paper's vector and to CPython's SipHash13.

Nothing observable depends on the key: no code walks a hash table to produce output.

## Object members (BR-2612-anvl-parser-006)

`name_set` in `src/core/parser.c` follows the same rule. Its cheap hash is FNV-1a over the whole name, with the
high half folded into the low one. The first version hashed only the first 8 bytes and the length, and took the slot
from little more than a shared prefix, so ordinary families (`field01`.., `f0`.., `service_0`..) switched to SipHash
and cost up to 1.17x in time; test_dup_flood's MF03/MF04 keep such families on the cheap hash
(`anvl_name_set_keyed_switches` counts the switches, for the tests).

## Attribute keys (BR-2612-anvl-parser-007)

- The parser's two checks (a statement's `@[...]`, and the module header across all its blocks) use the same
  `name_set` as object members: a scan up to 16 keys, then the table above.
- The builder's member and module attribute checks scan up to 64 entries (at 32 keys a set cost 9% more
  instructions than the scan), then keep the keys in a `wg_nameset`
  (the writer's set), built when first needed. If that allocation fails they go on scanning.
- AnvilScript's duplicate-parameter check (4701, `src/core/asl_parser.c`) is still a list scan.
