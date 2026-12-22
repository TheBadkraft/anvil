# Counted (length-prefixed) blobs, FR-2612-anvl-grammar-010

Status: implemented in Native on `feat/FR-2612-anvl-grammar-010`. The form is the ticket's "SETTLED FORM" comment (ANVL
Engineer with the Grammarian, 2026-12-22); the grammar section (EBNF, constraint C40, canonical rows) is the Grammarian's, in
`spec/grammar/`. This note records what Native does, the evidence that the form was free, the integer audit, and the decisions
the ticket left open.

## The form

`@tag#N` + backtick + N bytes + backtick, and `@#N` + backtick + N bytes + backtick (untagged). Nothing sits between `@`, the
tag, `#`, the digits and the opening backtick. N is `0 | [1-9][0-9]*`, at most 2147483647 (`ANVL_COUNTED_BLOB_MAX`), checked
after every digit. The payload may hold any byte. The tree is a plain blob's: `ANVIL_VALUE_BLOB`, the same tag, the same bytes;
the payload is a zero-copy slice of the input (`text.start .. text.end`), the tag a slice too.

| Code | Name | Position |
|---|---|---|
| 5013 | `ANVL_ERR_PARSER_INVALID_BLOB_COUNT` | the byte after `#` (no digit, or a leading zero) |
| 5014 | `ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE` | the first digit |
| 5005 | `ANVL_ERR_PARSER_EXPECTED_BACKTICK` (reused) | the byte after the digits, EOF included |
| 5015 | `ANVL_ERR_PARSER_BLOB_COUNT_PAST_END` | the opening backtick: fewer than N+1 bytes follow it (payload and closing backtick) |
| 5016 | `ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH` | the byte after the N bytes (it fits, but is not a backtick) |

All are category `ANVIL_ERR_SYNTAX`. 5013 to 5016 were free (grep of every header, table, doc and corpus dump before the
change). 5015 is a pure length check made before any payload byte is read; exactly N bytes then EOF is 5015.

Positions: LFs inside the payload count toward line and column exactly as in a plain blob, so the position after a counted
blob equals the position after a plain blob with the same payload (on the blob's own line the columns differ by the length
of `#N`, which the counted text has and the plain text does not). Spans are byte offsets.

Valid wherever a blob is valid: statement values, object fields (both forms), array and tuple elements, value fragments,
AMP. Attribute values still refuse it (2006); `@[k=#5]` is still the raw text `#5`.

## Additivity, on main 69bb1239 (before the RED)

anvil-dump built from 69bb1239, 28 inputs (`additivity.sh` in the task scratchpad). No counted form parsed:

- statement, object field, array and tuple element, AMP statement: `@png#5` + backtick form is 5005 at the `#`
  (`x:=@png#5...` is 1:8); the untagged `@#5...` is 4019 at the `#` (1:5); `@png#2` in an AMP object is 3100;
- attribute values: `@[k=@png#5]` and `@[k=@#5]` are 2006 at 1:5, and `@[k=#5]` is **accepted** (the raw text `#5`);
- `x:=#5;` is 2003 at 1:4;
- value fragments: `@png#5...` 5005 at 1:5, `@#5...` 4019 at 1:2, `#5` 2003.

So the new form only turns errors into values, except that 5005's position for `@png#...` moves to the byte after the digits when
the count is well-formed (the code is unchanged). `test_counted_blob` CB01 pins the plain forms and the attribute cases.

## Size audit

| What | Type | Verdict |
|---|---|---|
| source buffer length, cursor, line, column (`anvl_source`) | `usize` (`size_t`) | 64-bit on LP64: no overflow at 2 GiB or several hundred MB; `consume`/`consume_until` do `pos += span` with `span <= length - pos` |
| value text and tag slices (`anvl_slice`) | `const char *` start/end pointers | no offsets, no 32-bit length |
| `Source.slice_length`, `anvil_value_get_bytes` | `usize`, `size_t` | exact for any payload |
| the count accumulator (`parse_counted_blob`) | `uint64_t`, checked against 2147483647 after every digit | never exceeds 21474836479; overflow impossible whatever the digit count |
| past-end check | `uint64_t after_open < count + 1` | no wrap (`count <= 2^31-1`) |
| dump span offsets (anvil-dump) | `size_t` printed as unsigned | exact |
| load budgets (`anvil_load_options.max_expanded_nodes`) | `uint64_t`, counts value nodes | a blob is one node whatever its size; no byte budget exists |
| arena size hint (`mod_ctx_arena_size_hint`) | `usize * ANVL_ARENA_SIZE_MULTIPLIER (2)` | 64-bit fine; on a 32-bit `size_t` it wraps for inputs over 2 GiB (existing limit, not new) |
| file read (`files.c`) | `long` from `st_size` | 64-bit on LP64; 32-bit on LLP64 or 32-bit targets (existing; a file over 2 GiB is not a supported input there) |
| writer length arithmetic (`put`) | `size_t`; `w->len + n + 1`, capacity doubled | fine on 64-bit; on a 32-bit `size_t` the doubling loop can wrap past 2 GiB of output (existing limit; counted `n` is at most 2147483647) |
| `anvil_writer_blob_counted` length | `size_t`, refused above 2147483647 with `(uint64_t)length` | the cast keeps the test meaningful on 32-bit `size_t` (`make check-32bit` style) |
| count text (`snprintf "%u"`) | `unsigned` | the count is at most 2147483647, 10 digits, 16-byte buffer |

Tests: CB13 (48 MiB payload with LFs and backticks, line count after it, bytes identical) and CB14 plus the
5014/5015 cases for 2147483647 and 2147483648 (short crafted inputs that fail early).

## Writer, builder, schema

- `anvil_writer_blob` is unchanged and refuses a backtick (`ANVIL_WRITER_ERR_INVALID_BLOB`).
- New `anvil_writer_blob_counted(w, tag, data, length)`: always the counted form; NULL or empty tag is untagged; refuses a bad
  tag with `ANVIL_WRITER_ERR_INVALID_BLOB` (as `anvil_writer_blob`), `length > 2147483647` with the new `ANVIL_WRITER_ERR_BLOB_TOO_LARGE` (25, appended), NULL data with a length with
  `ANVIL_WRITER_ERR_INVALID_ARGUMENT`. In the public header, `Writer.blob_counted` (vtable slot appended), `libanvil.exports`
  (`anvil_*` already global; `check-exports` passes).
- The schema's text of an extra whose blob holds a backtick is the counted form, so it reads back as the same value.
- The builder's `anvil_builder_blob` still refuses a backtick (`B06`, corpus `builder/envelope/payload_backtick`), so its emit
  never meets a backtick and keeps writing the plain form. See "Decisions" in the report: relaxing it is a behaviour change to
  a public call and a corpus case.

## Other variants

The ports and bindings read the corpus from their own pinned `vendor/anvil`, so the new cases reach a variant only when it
moves its pin; STANDARDS section 10 rule 1 and section 9 rule 4 hold the pin until it mirrors the change. There is no
known-divergence list to extend. The ledger line and the mirror tickets are the Principal Engineer's at merge.
