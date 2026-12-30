# Anvil — The Final Data Language
**ANVL · Version 0.9.0-rc**

**Public Repository (Non-Open Source) · Reference Implementation in Pure C**

![ANVL Wordmark](site/images/ANVL_wordmark_light.png)

**A**ttributed **N**ode **V**ariadic **L**anguage

> "JSON exists so ANVL could live."

Anvil is not another config format. Anvil is a single language, one grammar, one parser, that
answers three problems most stacks solve with multiple tools: 
- declarative data modeling
- structured messaging
- and, embedded scripting (in design).

---

## Status, honestly

This README used to claim more than the codebase actually did - hypothetical, theoretical, planned. That is fixed. What is now reality — everything below
reflects what's real and verified today, not what's planned.

| Piece | Status |
|---|---|
| **AML** (`#!aml`) — declarative data modeling | ✅ Complete |
| **AMP** (`#!amp`) — structured messaging: no objects, attributes, inheritance or includes | ✅ Complete |
| **Resolution** — `$identifier` VarRef, `base`/inheritance, field-merging | ✅ Complete |
| **Public C API** — `anvil_flat.h` (flat) + `anvil_vtable.h` (vtable) | ✅ Complete |
| **Opt-in type system** (`@[types]`, `anvil_types.c`) | ✅ Implemented |
| **AnvilSchema** (`@[schema]`, validating a document's shape, full constraint checking) | ✅ Implemented |
| **Streaming writer & document builder** (`anvil_writer.h`, `anvil_builder.h` — emit canonical AML/AMP; separate add-on from the reader) | ✅ Implemented |
| **Distributable library** (static `.a` + shared `.so`, debug/release, functional/e2e tests against all four) | ✅ Implemented |
| **ASL** (`#!asl`) — embedded scripting | 📝 Design only — nothing implemented, not required for "ANVL proper" |

## The Case for Anvil

### One Parser. Multiple Problems.

| Dialect | Shebang | Problem It Solves | Replaces |
|---------|---------|--------------------|----------|
| **AML** | `#!aml` | Declarative data modeling and configuration | JSON, YAML, TOML, XML |
| **AMP** | `#!amp` | Structured messaging and transport | MQTT, AMQP, protobuf wire formats |
| **ASL** | `#!asl` | Embedded scripting and behavior automation *(design stage)* | Lua, inline eval loops |

The dialect is declared on the first line and enforced immediately — no runtime modes, no flags,
no separate parsers (**AnvilScript** requires a separate parser to aleviate AST creation by the ANVL (Native) parser).

### Text You Do Not Trust

The parser keeps byte offsets and lengths into its copy of the source, and makes no per-value string copies while
parsing. A blob is recorded as a span and is not decoded.

That does not make untrusted text safe to load by default. An `include` makes the reader open the file that the text
names, with the rights of your process, and the errors it causes can show what was read or whether a file exists.
**So text loaded from memory refuses includes by default** (`anvil_load_buffer`): an include declaration fails with
`ANVL_ERR_INCLUDE_REFUSED` (4207), and no file is opened or looked up for it (ANVL Language Specification, section 6.8).
A load by path (`anvil_load`) follows them, so for a file you do not trust set `anvil_load_options.includes` to
`ANVIL_INCLUDES_REFUSE`. To let text in memory include files, set `ANVIL_INCLUDES_FOLLOW`, and give it
`anvil_folder_reader_new`'s reader to keep it inside one folder.

AMP forbids objects, attributes, inheritance and includes, rejected at parse time. The text chooses its own dialect
with its shebang, so expecting AMP does not replace refusing includes.

### Weakly Typed by Default. Strongly Typed When You Opt In.

AML/AMP's default is a weak type system — `foo := 42;` is just a numeric value with no declared
shape. On top of that, Anvil now has a native, opt-in type system: define a reusable, named,
constrained type once (`VIN := { type := String; size := 17; };`), reference it from anywhere
that includes the file that defines it. Nothing about opting in changes the default for anyone who
doesn't. See [`docs/types-reference.md`](docs/types-reference.md) for the full reference.

Schema (validating a *data* document's shape against declared field types) builds on the same
type system and is fully implemented, including constraint checking (`size`/`min`/`max`/`values`),
nested objects and arrays, `nullable`, `integer`, `format`, blobs, diagnostics, introspection,
and type inheritance — see [`notes/native-schema.md`](notes/native-schema.md) for the design
record. "ANVL proper" (core + types + schema) now builds as a real static library and is the
project's current milestone before AnvilScript starts — see
[`notes/distributable-library.md`](notes/distributable-library.md).

---

## Repository Structure

```
anvil/
├── include/
│   ├── anvil.h                  ← internal umbrella header
│   ├── anvil_flat.h             ← public API — flat function calls
│   ├── anvil_vtable.h           ← public API — vtable convenience layer
│   ├── anvil_types.h            ← public ABI types (opaque handles, stable enums)
│   ├── anvil_type_registry.h    ← public API — opt-in type registry
│   ├── anvil_schema.h           ← public API — AnvilSchema
│   ├── anvil_error_codes.h      ← public ABI — the specific error codes (`anvl_err_code`), stable:
│   │                               a shipped number is never changed or reused
│   ├── errors.h                 ← internal — includes anvil_error_codes.h and adds the internal
│   │                               error-recording helpers
│   ├── internal/                ← internal-only headers (module, parser, source, ...)
│   └── sigma/                   ← vendored Sigma collections subset (types, allocator, list, map, ...)
├── src/
│   ├── core/                    ← parser, resolver, document, module, source, errors
│   ├── sigma/                   ← vendored Sigma collections implementation
│   ├── anvil_types.c            ← opt-in type registry — part of ANVL proper, not an add-on
│   └── schema/schema.c          ← AnvilSchema — the real add-on, layered on top of types
├── lib/                         ← built by the root Makefile, not checked in — debug/release
│   ├── debug/                   ← libanvil.a + libanvil.so, full DWARF info
│   └── release/                 ← libanvil.a + libanvil.so, no debug symbols (stripped)
├── test/
│   ├── unit/                    ← TestBit-based unit suites (the supported quality gate)
│   ├── functional/              ← links only against the built lib/, proves the artifact itself
│   ├── sigma/                   ← Sigma-subset unit suites
│   └── fixtures/                ← .anvl test fixtures
├── docs/                        ← language/API reference, user-facing docs
├── notes/                       ← design-thread records (internal, not user-facing)
├── Makefile                     ← builds the real distributable library
└── README.md
```

Official language bindings (Node.js via N-API, browser via WebAssembly) live in their own
repositories (`anvil.node`, `anvil.wasm`), each vendoring this repo as a pinned git submodule
rather than living inside it.

## Core Principles

Above all, we live by "Primitives Over Policy". Whenever possible, we simply provide the primitives for users to work with - tools. We don't tell users how to use them by baking policy into the code. We'll provide conventional implementation, and that's it.

| Principle | Status |
|---|---|
| One copy of the input at load; every value is a span into that copy, never copied again | ✅ Locked |
| Lexerless, forward-only parsing | ✅ Locked |
| No per-value string copies while parsing | ✅ Locked |
| No external dependencies | ✅ Locked |
| C23 (`-std=c2x`) | ✅ Locked |
| Strict TDD | ✅ Practiced throughout |  

> RED build before GREEN, then Valgrind-clean.

## Building and Testing

The root `Makefile` builds the real distributable library — core + types + schema bundled into
one static archive for now (see [`notes/distributable-library.md`](notes/distributable-library.md)
for why, and what's still open about that choice):

```sh
make lib            # both lib/debug/libanvil.a and lib/release/libanvil.a
make so             # both lib/debug/libanvil.so and lib/release/libanvil.so
make lib-release     # release only — no debug symbols, verified via readelf/objdump
```

Each unit-test suite is still its own Makefile target, compiling `src/*.c` directly rather than
linking the library (faster iteration during TDD):

```sh
cd test/unit
make all      # build every suite
make test_anvil_native val   # build, run under Valgrind, one suite
```

`test/unit/Makefile` lists the mandatory core sources (`ANVIL_SRCS`) plus opt-in module sources
(e.g. `TYPES_SRCS` for `src/anvil_types.c`) per binary that needs them.

`test/functional/` is different on purpose: it links only against the *built* library
(`lib/debug/libanvil.a` or `lib/release/libanvil.a`), never a `src/*.c` file directly, to prove
the shipped artifact itself works end to end for a real consumer:

```sh
cd test/functional
make debug     # build the lib (if needed) and run against lib/debug/libanvil.a
make release   # same, against the stripped lib/release/libanvil.a
```

## What is Sigma?

`src/sigma/` is a vendored subset of **Sigma** — a separate collections/allocator library
(`List`, `Map`, `farray`/`parray`/`slotarray`, a `Stack`, an arena/bump allocator, a
generic `Query` iterator, ...) that Anvil's core is built directly on top of: every growable
list, every identifier map, every arena allocation in `src/core/` goes through Sigma, not a
hand-rolled equivalent. It's vendored in-repo (not a separate dependency) as an R&D sandbox —
new capability gets tried here first, against Anvil's own real usage, before it lands in the
real, separate Sigma repos. `test/sigma/` is Sigma's own dedicated test suite, independent of
whatever subset Anvil itself happens to exercise.

## Test Coverage

A manually-updated snapshot, not a CI-generated badge — this repo has no CI pipeline yet, so a
live badge would just be one more thing to trust without a way to verify it. Regenerate anytime
with `make coverage` (needs `gcov`, plus `lcov`/`genhtml` for the HTML report;
`test/unit/Makefile` and `test/sigma/Makefile` also have their own `coverage` targets for a
single directory's suites). Combined `test/unit` + `test/sigma` run, most recent regen:

| | Line | Function |
|---|---|---|
| **Overall** (26 source files: core + types + schema + sigma) | **81.2%** | **90.9%** |
| Core (`src/core/`) | 60–100%, mostly 80–92% | mostly 100% |
| `anvil_types.c` / `schema/schema.c` | 92.3% / 89.0% | 100% / 100% |
| Sigma (`src/sigma/`) | 51–100%, wide spread | 58–100%, wide spread |

Sigma's spread is real and expected, not a gap to close on a schedule: `test/unit` only
exercises the slice Anvil's core actually calls, and `test/sigma` covers real functions Anvil
never touches at all (`parray`/`slotarray`, most of `strings.c`) — the combined number already
reflects both suites together, which is why it's higher than either alone. Nothing here is
enforced by CI; it'll drift out of date as new code lands until someone reruns `make coverage`
and updates this table by hand. That's a deliberate, accepted tradeoff for now, not an oversight.

## Performance

Another manually-updated snapshot, same caveat as Test Coverage above. Reproduce with
`make -C bench throughput` (builds the release library first if needed, then runs
`bench/throughput.c` against it — a realistic, hand-authored-style AML config: inheritance,
attributes, nested objects, arrays, mixed scalar kinds, not a synthetic one-value stress shape).
Measures `anvil_load_buffer` end to end (parse + resolve), warmed, against the exact release
artifact this repo ships:

| Document | Size | Throughput |
|---|---|---|
| Small app config, 5 services | 1.6 KB | 103 MB/s |
| Moderate microservice fleet, 100 services | 30 KB | 123 MB/s |
| Large generated environment config, 1,000 services | 308 KB | 125 MB/s |

Throughput holds steady across two orders of magnitude of document size — no scaling cliff
between a small hand-written config and a large generated one. This is a different, narrower
measurement than `notes/flywire-parse-scaling-benchmark.md`'s investigation (a real consumer's
message-shaped workload compared across backends/JSON) — this one is just "how fast does Anvil
Native parse a typical config," in isolation.

## Documentation

- [`docs/getting-started.md`](docs/getting-started.md) — practical, task-oriented walkthrough of
  the C API: load a document, read what's in it, clean up.
- [`docs/language-reference.md`](docs/language-reference.md) — the full language reference:
  dialects, document/value grammar, attributes, inheritance, includes, weak typing, errors, and
  the public C API/bindings surface.
- [`docs/types-reference.md`](docs/types-reference.md) — the opt-in type system: how to define
  types, the native primitive vocabulary, enums, cross-file resolution.
- [`docs/schema/README.md`](docs/schema/README.md) — why AnvilSchema exists, and why it isn't a
  bolt-on the way XSD/XSLT or JSON Schema are. `schema.c` is implemented — the *why* was written
  before the code because it doesn't change once the code lands, and it hasn't.
- [`docs/dialect-ownership-matrix.md`](docs/dialect-ownership-matrix.md) — which dialect owns
  which language feature.
- [`notes/`](notes/) — design-thread records for anyone picking up active work; not user-facing,
  but the most current, accurate source of "why" for anything still in progress.

---

## License

**Copyright © 2026 Quantum Override. All rights reserved.**

This software is proprietary and confidential. Unauthorized copying, distribution, modification,
or use of this software, via any medium, is strictly prohibited without express written
permission from the copyright holder.

See [`LICENSE.txt`](LICENSE.txt) for terms.
