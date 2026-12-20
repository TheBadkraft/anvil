# Bindings and ports

ANVL can be read from your own language in two ways, and both are first-class options.

- A **binding** is a bridge from your language to **Anvil Native**, the reference C parser. Your code calls the same
  parser that every other ANVL tool uses.
- A **port** is the whole of ANVL written in one language, with no native library. You download one thing and it works.

Pick the one that suits you. Whichever you pick, you get the same valid objects for a document that parses, and the same
error notification (code, name, message, line and column) for one that does not. The second half of this page says how
that is checked.

## Choosing

**A binding gives you the C parser itself.** Everything it reports is what Anvil Native reports, because Anvil Native is
doing the reading: its exact behaviour, its speed, and each new Native change as soon as the binding moves to it. The API is
shaped for your language (a `with` block in Python, `using` in C#, `try`-with-resources in Java) and bridges to the paradigm
you already work in. In return it carries a native library for each platform, so it is built per platform.

**A port gives you a single download that works.** It is pure Python, pure Java or pure JavaScript, with no native library,
no per-platform build and no foreign-function permission to grant. It runs wherever the language does, and anvil.js
already runs in the browser. In return it is a second implementation of the grammar rather than the same code, so it is held
to Anvil Native by tests (below) and can trail Native by a few changes between releases.

Neither is the faster choice in every case: the answer depends on the size of your documents and on the runtime. Measure with
your own data if speed decides it.

| | Kind | Language | Native library | Today |
|---|---|---|---|---|
| Anvil Native | the reference | C and C++ | itself | [downloadable](/download) |
| anvil.js | port | JavaScript: Node 18+ and browsers | none | [downloadable](/download) |
| anvil.py | port | Python 3.14+, `import anvil` | none | **coming** |
| anvil.java | port | Java 21+, package `dev.badkraft.anvil` | none | **coming** |
| .NET (`anvil.net`) | binding | C# and any CLR language, .NET 9+ | yes | [downloadable](/download) |
| Python (`anvil-py`, `anvl-py-binding`) | binding | Python 3.11+ (`ctypes`) | yes | [downloadable](/download) |
| `anvl-java-binding` | binding | Java 25 (built with JDK 25; its foreign function API needs 22 or later) | yes | **coming** |

**Coming** means built and tested, and not published yet. There is no install command for it on this site until it is.

Two earlier bindings, Node.js and WebAssembly, are **Unsupported**: frozen at v0.11.0-rc and replaced by anvil.js. Their
v0.11.0-rc downloads stay available at their addresses, as the record. See [Why there is no JavaScript or WebAssembly
binding](#why-there-is-no-javascript-or-webassembly-binding) below.

**Plans.** The priority now is ports for the major language ecosystems, ahead of other work. More bindings will follow,
including Rust and others on request, as the schedule allows. The .NET binding is available today. No dates are promised.

How to use each downloadable one is in the [Bindings guide](Bindings-Guide.md).

The ports and the bindings for the same language share a public API, name for name: anvil.py has the API of the Python binding,
and anvil.java has the API of the Java binding. You can start with one and move to the other without rewriting your calls.
(The Python binding's import name changes in its next release, from `anvil` to `anvl_py_binding`, because `anvil` is the
port's name. The published downloads keep the old name.)

## Why there is no JavaScript or WebAssembly binding

There used to be two: a Node.js native add-on and a WebAssembly build, both wrapping the C parser. Each parse result had to
cross from C into JavaScript as a JSON string that JavaScript then rebuilt, value by value. That copy and rebuild cost more
than parsing the same document in pure JavaScript, and the ANVL team's verdict was that it is not worth deploying ANVL on the
web if JSON is natively faster. So the bridge was dropped and a **port** was written instead.

anvil.js runs in Node and in the browser with no add-on, no `.wasm` file to serve and no platform limit (the native add-on
was Linux x64 only). It is held to Anvil Native by the same shared tests as every other variant. Measured against the last
add-on (anvil.js v0.13.1-rc vs anvil-node v0.10.0-rc, time taken, lower is faster), parsing took 0.09x to 0.20x of the time
and parsing plus reading every value 0.11x to 0.44x; small documents are the exception, where anvil.js is slower, and the
[Bindings guide](Bindings-Guide.md#known-performance-gaps-backlogged-not-fixed) lists those gaps.

The Node.js add-on and the WebAssembly build are frozen at v0.11.0-rc. Their downloads stay published as the record. A native
JavaScript route could be reconsidered if a real need appears, such as running a future scripting engine from Node; nothing is
promised.

## How every variant produces the same results

Anvil Native is the authority. The grammar is fixed, and a binding or port that disagrees with Native is the one that is
wrong, whatever its own tests say. Six mechanisms keep them in step.

### 1. One shared set of test cases with the exact expected output

Anvil Native holds a corpus of test documents (about 4,700 expected outputs at the time of writing): reader cases, writer
scripts, builder scripts, and schema and type-registry scripts. For each, Native's own test tool printed the exact expected
result in a fixed text format: what was parsed, with source positions, or the error that was raised. The format is
versioned, and a change to it is a deliberate act, never a side effect.

Every variant runs the whole corpus and must reproduce each expected result **byte for byte**. A document that fails to load
is compared too: the error code, its name, the message text, the line and column, and which included document it was in,
plus what a failed load still lets you read. The reader is compared through each library's public API, and each port is
also compared through a byte-exact internal dump of everything it parsed.

A case may be left out only when a language cannot express it: for example, a string that is not valid UTF-8 in a language
whose strings cannot hold it, or a null passed where the language's type does not allow one. Each variant keeps that list
in a file, and a test fails if a case on the list can be expressed, if an inexpressible case is missing from it, or if the
list grows. Every other kind of skip is a failure.

### 2. Drift tables for codes, names and enums

Native publishes one table file of everything that must never differ between implementations: every error code with its
name and number, the public enums (value types, dialects, writer, schema and type codes), the keywords, the dialect
declarations and file extensions, and the formats a typed value must have. The error codes are stable public numbers.
Every variant has tests that compare its own enums and codes to that file. A new table in the file fails every variant
until it is either covered or listed with the reason it cannot be. The message text of each error is held by the corpus
above, which records it exactly.

### 3. Differential fuzzing against Native

A fuzzer generates documents, include trees, value fragments, writer and builder scripts, schema scripts and hostile bytes,
runs each through Native's test tool and through the variant, and compares the results. Case N of seed S is always the same
input, so any difference can be replayed. A difference is shrunk to the smallest input that still shows it, and that input
becomes a new corpus case before the bug is fixed, so no variant can regress on it silently. A release needs zero
differences on the recorded seeds and on a fresh run.

The fuzzer is itself tested: the Python and Java ports' suites plant known faults in a scratch copy (a wrong column, a lost digit, an
error code one too high) and requires the fuzzer to find and shrink every one.

### 4. Surface tests that hold a port to its binding's public API

A port that is a drop-in alternative must offer the same names and signatures as the binding it stands for. A
checked-in description of the binding's public types is compared with the port's, name for name and signature for
signature, and the test fails on any difference that is not a listed, reasoned addition of the port's own (there are none
today). anvil.js is held to the API of the Node.js binding
it replaced, by running that binding's own tests against it.

### 5. A pin per variant, and a ledger of what each Native change needs

Each binding and port records the one Native version it matches (a binding's pin is the Native library it is built on).
That pin is its parity claim, and it moves only after the variant passes everything above at the new version and has
mirrored every public change on the way: new calls, new error codes, changed behaviour. A Native change a variant has not
mirrored yet blocks that variant's pin; it never ships behind a skipped test.

Native keeps a **parity ledger**: one line for every change that users can see (behaviour, public API, error codes, new test
modes). Internal refactors and speed work are not listed. A **parity matrix** is generated from the ledger and each
variant's pin. It shows, for each variant, exactly which listed changes it lacks.

### 6. A work item for every variant, whenever Native changes

When a change is added to the ledger, each variant that lacks it gets its own work item. A variant that is
behind therefore has visible, open work, never a silent gap.

### An example

This document nests a base inside an object. Only a top-level statement may have a base.

<!-- example: error 4022 -->
```anvl
#!aml
Base := { a := 1; };
Outer := { Inner : Base := { b := 2; }; };
```

Anvil Native, anvil.js and anvil.py each report the same error for it, at the same place: code `4022`
(`ANVL_ERR_PARSER_NESTED_BASE`), message "Only a top-level statement can have a base", line 3, column 20. The shared corpus
holds cases of this kind, so every other variant has to report the same.

## Where each variant stands

This table is read from the parity matrix on 2026-12-20. It counts the 34 changes in the ledger, which goes back to
v0.11.0-rc and includes changes that are in Anvil Native's development line and not yet in a release.

| Variant | Kind | Ledger changes it lacks |
|---|---|---|
| anvil.py | port | none |
| anvil.java | port | none |
| `anvl-py-binding` | binding | none |
| `anvl-java-binding` | binding | none |
| anvil.js | port | 6 of 34 |
| `anvil.net` | binding | 9 of 34 |

The downloads of the current release, v0.14.1-rc, all match Anvil Native at that release: the C library, anvil.js, .NET and
Python.

Ahead of that release, anvil.js has not yet claimed six listed changes: the optional limit on how large a document may
expand (error 4055), sharing an included file by file identity rather than by identical content, what a failed load still
exposes, looking up a statement in a failed document, element identity, and the order in which a builder reports bad bases.
Some of its work on them is done and waits for its next release; until its pin moves past them, they are not part of its
parity claim. An update of anvil.js is in progress. `anvil.net` is at v0.14.1-rc and has not claimed nine: those six, plus naming the error code in the public API,
the nesting limit of 256 levels (error 4023), and an include cycle found by file identity. Each variant's pin moves only after
it passes everything at the newer version.

A binding behaves like the Native library it is built on: until its pin moves, it behaves like that older Native.

## What is not guaranteed

- **What the corpus does not pin.** If a difference turns up in something no corpus case covers, the fix starts with a new
  Native corpus case, so that every variant is held to it from then on.
- **Speed.** Each port is measured against Native, but speed alone does not hold back a release.
- **AnvilScript.** It is not part of any variant yet. Ports and Native builds without AnvilScript refuse a `#!asl` document
  with the same error, code 2012 (`ANVL_ERR_HEADER_ASL_NOT_SUPPORTED`).
