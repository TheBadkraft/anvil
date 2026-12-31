# ANVL

**ANVL** — *Attributed · Node · Variadic · Language*

A text format with two dialects — **AML** for declarative modelling and configuration, and
**AMP** for restricted, scalar-only messaging payloads. Anvil Native, the reference
implementation, is one C parser with no runtime dependencies. **Bindings** (.NET and Python today) wrap it, and
**ports** (anvil.js, pure JavaScript for Node and browsers, today) read the same documents with no native library. At
the same version, a document parses to the same objects, or fails with the same error, no matter which one reads it;
[Bindings and ports](Bindings-and-Ports.md) says which variants are behind the current C library.

> **Status:** release-candidate software. The grammar and public API are stable enough to build
> against, but the surface may still move before a 1.0 release.

## Quick start

```anvl
#!aml
server := {
    host := "localhost";
    port := 8080;
};
```

```c
#include "anvil_flat.h"

const char *source = "#!aml\nserver := { host := \"localhost\"; port := 8080; };\n";
size_t source_len = strlen(source);
anvil_document doc = anvil_load_buffer(source, source_len);
anvil_statement stmt = anvil_document_find_statement(doc, "server");
```

The same document parses the same way through every binding and port — see [Bindings](Bindings-Guide.md)
for the .NET, Python, JavaScript and native-C equivalents of the snippet above.

## Documentation

- **[Getting Started](getting-started.md)** — task-oriented C API walkthrough: load a document,
  read what's in it, clean up. Every example compiled and run against the real parser.
- **[Language Reference](language-reference.md)** — the full grammar: dialects, statement/value
  forms, attributes, inheritance, includes, weak typing, errors, and the public C API/bindings
  surface.
- **[Types](types-reference.md)** — the opt-in type system: native primitives, `enum`,
  constraints, cross-file `types.X` resolution.
- **[Schema](schema/README.md)** — AnvilSchema: why it isn't a bolt-on the way XSD/XSLT or JSON
  Schema are, and what's actually implemented.
- **[AML Guide](AML-Guide.md)** — objects, arrays, tuples, attributes, inheritance, `$` VarRefs, blobs
- **[AMP Guide](AMP-Guide.md)** — the restricted messaging dialect and what it forbids
- **[Bindings and ports](Bindings-and-Ports.md)** — the two ways to use ANVL from your language, how to choose, and how
  every variant is held to the same valid objects and the same errors
- **[Bindings guide](Bindings-Guide.md)** — native C library, anvil.js, .NET, Python (and the Node.js and WebAssembly builds, **Unsupported**\*: frozen at v0.11.0-rc, replaced by anvil.js): usage guides and downloads

## Why not just JSON?

JSON is a fine wire format. It's a rough config format — no comments, no way to reference a
value you already defined, no restricted subset for contexts where a payload shouldn't be able
to grow arbitrary structure. See the [home page](/) for the full comparison.

## License

The ANVL Software Licence (terms still in progress, not final): free for personal and educational use; free for commercial use up to 3 developer seats; no redistribution. Every download includes the `LICENSE.txt`.
