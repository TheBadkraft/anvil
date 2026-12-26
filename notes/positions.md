# Source positions (FR-2612-anvl-api-005)

Status: implemented on `feat/FR-2612-anvl-api-005`. Design: owner-approved 2026-12-25 (the ticket's comment 2233). ABI level 2.

A consumer that maps a document onto its own types (a markup loader, a font reader, an input-binding document) needs to say *where* a
statement, a value or an attribute is written when its own checks fail. Before this, only `anvil_error` had a line and a column. This adds the
position of any node, at no cost to a program that never asks.

## The API

Eleven functions, all additive: declared in `include/anvil_flat.h` (block "Source positions", with the full contract), exported (`anvil_*`), and
appended to the `Value`, `Statement` and `Attribute` vtables. `ANVL_ABI_LEVEL` goes 1 to 2 (the minimum stays 1).

| call | answers |
|---|---|
| `anvil_value_get_span(v, &offset, &length)` | where the value's token is written |
| `anvil_value_get_position(v, &offset, &line, &column)` | where it starts |
| `anvil_value_get_source(v, buf, buflen)` | the document it is written in (as `anvil_error_get_source`) |
| `anvil_value_get_target_position(v, &offset, &line, &column)` | for a `$name` reference, where its target value is written; for any other value, the same as `get_position` |
| `anvil_value_get_target_source(v, buf, buflen)` | the document of that target |
| `anvil_statement_get_span`, `_get_position`, `_get_source` | the same three, for a statement |
| `anvil_attribute_get_span`, `_get_position`, `_get_source` | the same three, for an attribute (statement and document level) |

Every getter returns `false` (or length 0 and an empty string) for a NULL handle and writes nothing; any out pointer may be NULL.

### The convention

Shared with the AnvilScript body positions (owner ruling 2026-12-25), and exactly the count of `anvil_error_get_line` and `_get_column`:

- an offset is a byte count from 0 at the start of the document's source;
- a line is 1-based, and only LF starts one: a bare CR is an ordinary byte, the CR of CRLF ends its line, a form feed is a byte;
- a column is 1-based, in bytes since the previous LF: a tab is one column, a two-byte character two; no UTF-8 or BOM awareness.

### What a span covers

The token as written:

| node | from | through |
|---|---|---|
| string | opening quote | closing quote |
| blob | the tag's `@` (also the `@` of an untagged counted blob `@#3`), else the opening backtick | closing backtick |
| array, tuple | `[` or `(` | `]` or `)` |
| object (`:= { }` and block form) | `{` | `}` |
| reference | `$` | end of the name |
| number, bool, null, bare word | first byte | last byte |
| statement | first byte of the name | end of the value, or the `}` of a block form; never the `;`. Base and attributes lie inside |
| attribute | the key | end of the value (a flag: the key; a quoted value: its closing quote) |

An inherited field is the base statement's own node (nodes are shared), so it reports where its text is written: the base's text, possibly in another
document, and its source says which. The deriving statement's own position is the other location. A fragment is its own source: offsets relative to the
fragment text, source `""`.

A reference handle reports the `$name` site; `get_target_*` reports the target. A reference with no target (a name not declared, or a loop of
references) gives `false` and an empty source from the target getters. A chain `a := $b; b := $c;` gives the end of the chain, the value the
accessors already see through to.

### An example (executed)

```c
#include "anvil_flat.h"
#include <stdio.h>
#include <string.h>

int main(void) {
   const char *src = "#!aml\nport := 8080;\nhost := $name;\nname := \"db\";\n";
   anvil_document doc = anvil_load_buffer(src, strlen(src));
   if (!doc || anvil_has_errors(doc)) {
      return 1;
   }
   anvil_statement host_stmt = anvil_document_find_statement(doc, "host");
   anvil_value host = anvil_statement_get_value(host_stmt);

   size_t offset, length, line, column;
   anvil_statement_get_span(host_stmt, &offset, &length);
   printf("statement  offset %zu length %zu\n", offset, length);

   anvil_value_get_span(host, &offset, &length);
   anvil_value_get_position(host, &offset, &line, &column);
   printf("reference  offset %zu length %zu at %zu:%zu\n", offset, length, line, column);

   anvil_value_get_target_position(host, &offset, &line, &column);
   printf("target     offset %zu at %zu:%zu\n", offset, line, column);

   char source[64];
   size_t n = anvil_value_get_source(host, source, sizeof source);
   printf("source     \"%s\" (%zu bytes: the root document)\n", source, n);
   anvil_dispose(doc);
   return 0;
}
```

Built against this branch's `lib/release/libanvil.a` (`gcc -std=c2x -Iinclude sample.c lib/release/libanvil.a`), it prints:

```
statement  offset 20 length 13
reference  offset 28 length 5 at 3:9
target     offset 43 at 4:9
source     "" (0 bytes: the root document)
```

## How it costs nothing when unused

- The parser, the tree and the arena are untouched: no node grows (`anvl_value_t` stays 64 bytes, the document 56), and nothing is recorded while
  loading. The offset is a pointer difference of slices the nodes already hold (`text`, `name`, `key`, ...).
- **Reaching the source from a bare node.** The design said "the document comes from the pointer-range search over the context's documents
  (`rc_doc_of`)". That search needs a context, and a public handle (`anvil_value`, `anvil_statement`, `anvil_attribute`) carries none, so a getter
  that receives only the handle cannot run it. Instead the source's text is allocated behind a **64-byte head** (32 bytes of fields and 32 of layout padding, see "Speed") (`anvl_source_head`,
  `include/internal/source.h`) holding the `anvl_source` and the line index. Every slice's `data` is the address of the text, so
  `anvl_source_head_of(data)` reaches the head with no search, and from the source its `owner` document and the document's context
  (`anvl_source_name` gives the name). The head is the only change on the load path: 64 more bytes per source, one allocation as before
  (`Source.from_buffer`, `source_dispose`). The rejected alternative was a process-wide registry of sources, which brings back a lock and a shared structure the
  per-context registry (BR-2610-anvl-registry-001) removed.
- **Line and column** come from a per-source index of the LF offsets, built by the first position request of that source (one `memchr` pass), freed with the
  source, searched by binary search. The index is in the head, not in the pinned structs. A program that never asks never builds it.
- Text getters follow the API's buffer convention (full length returned, copy cut at `buflen - 1`, NUL-terminated), so a source name holding a NUL is
  not a case: a path never does.

## Speed

Measured 2026-12-25 on P-core 3 (`taskset -c 3`, nothing else on it), `bench/parse_validate.c` (10 rounds) and `bench/include_load.c` (40 rounds), release `libanvil.a`
built from each commit, interleaved A/B/A2 with the order rotating and reversing every round (both orders), medians per round, geometric mean over the rounds.
**Subject = this branch (`feat/FR-2612-anvl-api-005`, the tip of the commits listed in the ticket) vs baseline = main dc22ff8b: time ratio, lower is faster.** The control column is the baseline binary copied and run
against itself (self vs self, same arms and order): it is the noise floor.

| workload | subject vs baseline | [per-round min..max] | control: baseline vs itself |
|---|---|---|---|
| parse_floats | 0.999x | 0.961..1.051 | 1.020x |
| parse_ints | 0.998x | 0.962..1.033 | 1.026x |
| parse_mixed | 0.998x | 0.979..1.014 | 1.006x |
| validate_floats | 1.014x | 0.988..1.031 | 1.006x |
| validate_small | **1.038x** | 1.028..1.057 | 0.998x |
| refs_chain_100k | 0.992x | 0.952..1.019 | 1.012x |
| refs_ladder_100k | 1.006x | 0.985..1.042 | 1.014x |
| refs_hub_100k | 1.005x | 0.962..1.030 | 1.010x |
| refs_inherit_20k | 1.009x | 0.970..1.035 | 1.008x |
| refs_inherit_wide_array_5k | 0.997x | 0.987..1.006 | 1.000x |
| refs_inherit_wide_object_5k | 0.993x | 0.980..1.003 | 1.002x |
| refs_inherit_refs_5k | 1.001x | 0.993..1.011 | 1.000x |
| refs_plain_chain_3k | 1.013x | 0.993..1.027 | 1.002x |
| parse_mixed_refs | 1.006x | 0.962..1.035 | 1.002x |
| refs_ring_100k | 0.989x | 0.890..1.023 | 0.998x |
| load_no_include | 0.995x | 0.963..1.027 | 0.998x |
| load_10_includes | 0.998x | 0.981..1.033 | 1.006x |
| load_100_includes | 0.998x | 0.978..1.010 | 1.004x |
| load_chain_20_deep | 1.000x | 0.985..1.026 | 1.004x |

One row is above 1.02x beyond the control: **validate_small, 1.038x**, in the full `parse_validate` run. That workload times `anvil_schema_validate` over an already loaded
schema and document in a tight loop (about 0.13 microseconds a call): it calls no position code and no load code. Run alone (a copy of the workload as its own program, 30 rounds, both
orders, the same control) it is **0.996x** (0.979..1.010; control 0.999x), so what moved is where the heap put the documents after the earlier workloads (the text now sits behind a
32-byte head), the layout effect `notes/source-identity-registry.md` already records for the document struct. It is reported, not accepted: the owner decides.

**Second measurement** (after the verifier's fix, `buffer.block` keeping the block start; branch vs main dc22ff8b, time ratio, lower is faster, same method, core 3, both orders, self-vs-self control):
`parse_validate` 10 rounds: every row 0.987x to 1.016x (controls 0.994x to 1.006x) except **validate_small 1.040x** (1.032..1.052; control 1.000x); `include_load` 40 rounds: 0.993x to 1.000x (controls 0.999x to 1.002x);
validate_small run alone, 30 rounds: **1.000x** (0.978..1.017; control 1.003x). Callgrind instructions for validate_small alone: main 1,817,535,153 Ir, branch 1,817,535,209 Ir, 1.00000003x (branch vs main, instructions, lower is fewer).
The instruction counts are equal and the isolated time is equal, so the full-run 1.04x is the heap layout that the head gives the documents the earlier workloads leave behind.

### Investigation and attempt (speed gate, owner policy of 2026-12-26: above 1.02x investigate, above 1.05x needs the owner)

- **Ratio:** validate_small 1.038x and 1.040x (branch vs main dc22ff8b, time, lower is faster) with the 32-byte head, above 1.02x and below 1.05x.
- **More work?** No. Callgrind Ir for the workload alone equals main (1.00000003x), and alone its time is 1.000x. It calls no position or load code.
- **Cause:** heap and allocation layout. The head in front of each source's text moves where the text and the arena of the documents it validates end up, after the earlier workloads of the same process have shaped the heap.
- **Attempt (one):** pad the head from 32 to **64 bytes** (a cache line's worth, a multiple of 16 so the text keeps the allocation's 16-byte alignment; the allocator gives 16, so this is not a promise of 64-byte alignment).
- **Result: kept.** With the 64-byte head, `parse_validate` (10 rounds, core 3, both orders, control = baseline vs itself), branch vs main dc22ff8b, time ratio, lower is faster:

| workload | subject vs baseline | [per-round min..max] | control |
|---|---|---|---|
| parse_floats | 0.995x | 0.969..1.030 | 1.010x |
| parse_ints | 0.993x | 0.972..1.021 | 1.004x |
| parse_mixed | 0.990x | 0.976..1.011 | 0.995x |
| validate_floats | 1.009x | 1.000..1.019 | 0.994x |
| validate_small | **0.988x** | 0.974..1.018 | 1.003x |
| refs_chain_100k | 0.982x | 0.966..0.995 | 0.997x |
| refs_ladder_100k | 0.993x | 0.974..1.018 | 0.996x |
| refs_hub_100k | 0.987x | 0.961..1.018 | 0.996x |
| refs_inherit_20k | 0.981x | 0.967..1.001 | 0.993x |
| refs_inherit_wide_array_5k | 1.006x | 0.984..1.035 | 0.999x |
| refs_inherit_wide_object_5k | 1.005x | 0.991..1.022 | 0.997x |
| refs_inherit_refs_5k | 1.003x | 0.985..1.014 | 1.004x |
| refs_plain_chain_3k | 1.006x | 0.982..1.020 | 1.001x |
| parse_mixed_refs | 0.931x | 0.904..0.948 | 1.000x |
| refs_ring_100k | 0.985x | 0.961..1.026 | 1.002x |
| load_no_include (40 rounds) | 0.997x | 0.973..1.028 | 1.003x |
| load_10_includes | 0.990x | 0.977..1.001 | 1.002x |
| load_100_includes | 0.997x | 0.979..1.013 | 0.998x |
| load_chain_20_deep | 0.997x | 0.976..1.020 | 1.000x |

  (`include_load` from the first run of the attempt; `parse_validate` from a second run on a quieter machine. The first run, on a machine at load 16, gave validate_small 0.989x, control 1.001x, and no row above 1.019x.)
  Callgrind Ir for validate_small alone with the padded head: 1,820,559,350 against main's 1,817,535,119, 1.0017x. That is about 16 instructions a validation that the 32-byte head did not have; the time did not
  move. My reading is that the string and memory routines' instruction counts depend on alignment; I did not confirm it.
- **Memory cost:** 64 bytes per loaded source (each document and each include), 32 more than the first head. The line index is separate and built only on request.

No row is above 1.02x, so nothing needs the owner.

## Decisions and what the code showed

- **Blob starts.** The blob slice is the payload only, and the tag slice excludes the `@`. A tagged blob starts one byte before the tag slice (the `@`). An
  untagged blob starts at its backtick, one byte before the payload, unless a count precedes it (`@#3` then the backtick; the digits, `#` and `@` are walked back over),
  so a counted blob spans `@tag#3`, the payload and the closing backtick. A plain untagged blob can never be preceded by `@#digits`, so the walk is exact.
  The design's "from the tag" is read as "from the `@` of the tag".
- **Strings** widen the content slice by its two quotes; an attribute's decoded string value (`@[s="a b"]`) is the same kind of node and widens the same way.
- **Statements.** The statement `span` field of `anvl_statement_t` is never filled by the parser, and still is not: the span is computed from the name's start and
  the value's end. A block form's synthesized object value is the `{ ... }` text, so its statement ends at the `}`; the `;` is never reached because a value's
  text stops before it. A statement with no name (`vars`, `import`) falls back to its value.
- **References.** `deref_varref` stays in every other getter. The position getters read the node itself (`value_extent`), so a reference handle reports its own `$name`;
  `get_target_*` reads `varref.resolved`, which the resolver set to the end of a chain, and for a non-reference the node itself.
- **A reference to a value in another document** keeps that document's offsets and source; there is no mixing of offsets and sources, because every answer names its source.
- **Not in the API (a possible follow-up):** `get_target_span`; positions on schema violations and type diagnostics; the end line and column of a span (offset plus length gives the end offset only).
- **Thread safety.** Documents are used from one thread at a time, as every handle; the lazy index is a write on the first request, so two threads reading positions of one
  document at once need the caller's lock (the header says so). Independent loads share nothing. `make check-tsan` is unchanged.

## The corpus mode

`anvil-dump --positions [--fragment] <file | ->` prints every node's span, position, source and target, built on the public API only (`tools/positions-dump.c`). Format
`anvil-positions 1`, specified in `conformance/FORMAT.md`, "The positions mode"; the corpus is `conformance/cases/positions/` (29 inputs). It is a new mode: the plain
dump (`anvil-dump 2`) and every existing `.dump` are unchanged. A variant mirrors it by printing the same records from its own getters:

```
anvil-positions 1
mode document
input-bytes 35
status ok
doc 0 path="<root>"
  stmt name="a" span=0+6 pos=0:1:1 source=""
    value type=NUMERIC span=5+1 pos=5:1:6 source="" target=5:1:6 target-source=""
  stmt name="b" span=8+25 pos=8:2:1 source=""
    attr key="k" span=12+5 pos=12:2:5 source=""
      value type=STRING span=14+3 pos=14:2:7 source="" target=14:2:7 target-source=""
    value type=ARRAY span=22+11 pos=22:2:15 source="" target=22:2:15 target-source=""
      value type=STRING span=24+3 pos=24:2:17 source="" target=24:2:17 target-source=""
      value type=NUMERIC span=29+2 pos=29:2:22 source="" target=5:1:6 target-source=""
```

(`a := 1;` then `b @[k="v"] := [ "x", $a ];`; the last record is the reference `$a`: its site is 29, its target the `1` at 5.)

## Tests

`test/unit/test_positions.c` (36 cases): V01 to V11 values, S01 to S10 statements and attributes, C02 to C04 sources and includes, T01 to T07 references and targets, D01 to D05 the corpus mode (exact
output, worked out by hand from the input bytes). `test_anvil_vtable` VT11 covers the eleven vtable members, and `test_abi_level` ABL19 holds the tree to its stamp.

## For the variants (STANDARDS section 10)

Mirror the eleven getters, the convention and the span table above, and the `--positions` corpus mode. A port that holds every node's offsets already needs only the line
index and the source name; the corpus is the check.
