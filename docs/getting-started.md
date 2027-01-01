# Getting Started with Anvil Native

A practical, task-oriented walkthrough of the C API — load a document, read what's in it,
clean up. Every example below has been compiled and run against the real parser, not just
written to look right. For the grammar itself (what's legal to write in a `.anvl` file), see
[`language-reference.md`](language-reference.md); this page is about the C side.

## 1. Prerequisites

Anvil Native has zero external dependencies and builds with a C23 compiler (`-std=c2x`). A real
distributable (static and shared, Linux x86_64) is built by `make lib` and published with each
release; this walkthrough compiles the core sources directly into your own binary instead (see the
main [`README.md`](../README.md)'s "Building and Testing"), the same way every test suite in this
repo does, which works identically either way once you have the headers and either the library or
the sources:

```sh
gcc -std=c2x -Iinclude your_program.c \
  src/core/*.c src/sigma/*.c \
  -o your_program
```

Add `src/anvil_types.c` to that list if you're using the opt-in type system (§9).

## 2. Your First Parse

```c
#include "anvil_flat.h"
#include <string.h>

int main(void) {
   const char *source = "#!aml\nname := David;\n";
   anvil_document doc = anvil_load_buffer(source, strlen(source));

   if (!doc) {
      return 1; // the handle itself failed to allocate
   }
   if (anvil_has_errors(doc)) {
      // handle the failure — see §3
   }

   anvil_dispose(doc);
   return 0;
}
```

One detail worth internalizing early: `anvil_load_buffer`'s `length` is read literally — exactly
that many bytes, nothing inferred. Passing `strlen(source)` (as above) is what you want for a
NUL-terminated C string; passing `0` parses an *empty* buffer, not "figure out the length
yourself" — an easy mistake to make once, since an empty parse never reports an error either.

**Includes:** text loaded from memory refuses them: `anvil_load_buffer` fails on an `include` with error 4207 and opens
no file. A load by path follows them. `anvil_load_options.includes` chooses for one load
(`ANVIL_INCLUDES_FOLLOW` or `ANVIL_INCLUDES_REFUSE`); refuse them for a file you do not trust.

## 3. Loading a Document

Two ways in, otherwise identical. Given a `config.anvl` file:

<!-- example: setup config.anvl -->
```anvl
#!aml
name := David;
```

<!-- example: uses config.anvl -->
```c
const char *source = "#!aml\nname := David;\n";
anvil_document from_file   = anvil_load("config.anvl");
anvil_document from_buffer = anvil_load_buffer(source, strlen(source));
```

A **failed** parse still gives you a real, usable handle — `anvil_load`/`anvil_load_buffer` only
return `NULL` for the one truly foundational failure (the handle itself couldn't be allocated).
Check `anvil_has_errors`, and read the detail with `anvil_document_get_error`:

<!-- example: setup bad-doc -->
```c
const char *bad = "#!aml\nname David;\n";   // the ':=' is missing
anvil_document doc = anvil_load_buffer(bad, strlen(bad));
```

<!-- example: uses bad-doc -->
```c
if (anvil_has_errors(doc)) {
   anvil_error err = anvil_document_get_error(doc);
   char message[256] = {0};
   anvil_error_get_message(err, message, sizeof(message));
   size_t line = anvil_error_get_line(err);
   size_t column = anvil_error_get_column(err);
   fprintf(stderr, "parse failed at %zu:%zu — %s\n", line, column, message);
}
```

The error also carries the specific reason. `anvil_error_get_code` returns its number and `anvil_error_get_name`
its symbolic name (both are in `anvil_error_codes.h`'s stable set). This document refers to itself, which is a reference
cycle:

<!-- example: setup cycle-doc -->
```c
const char *cyclic = "#!aml\ns := { a := $s; };\n";
anvil_document doc = anvil_load_buffer(cyclic, strlen(cyclic));
```

<!-- example: uses cycle-doc -->
```c
anvil_error err = anvil_document_get_error(doc);
char name[64] = {0};
anvil_error_get_name(err, name, sizeof(name));
printf("%d %s\n", (int)anvil_error_get_code(err), name);
if (anvil_error_get_code(err) == ANVL_ERR_RESOLVER_REFERENCE_CYCLE) {
   printf("category %d\n", (int)anvil_error_get_category(err));
}
```

<!-- example: output -->
```
4054 ANVL_ERR_RESOLVER_REFERENCE_CYCLE
category 5
```

A name buffer that is too small is safe: the call still returns the full length, and copies as much as fits, NUL-terminated.

`anvil_get_error(doc)` alone gives you the stable category (`ANVIL_ERR_SYNTAX`,
`ANVIL_ERR_INCLUDE`, ...) without the detail object — see `language-reference.md`'s §12 for the
full category table.

The examples below assume this document, loaded once:

<!-- example: setup config -->
```c
const char *config =
   "#!aml\n"
   "@[env=production]\n"
   "\n"
   "host := localhost;\n"
   "port := 8080;\n"
   "tags := [ alpha, beta ];\n";
anvil_document doc = anvil_load_buffer(config, strlen(config));
```

## 4. Walking Statements

`anvil_document_get_statements` returns a heapless iterator over a document's own top-level
statements, in declaration order:

<!-- example: uses config -->
```c
anvil_statement_iterator it = anvil_document_get_statements(doc);
anvil_statement stmt = NULL;
while (anvil_statement_iterator_next(it, &stmt)) {
   char name[64] = {0};
   anvil_statement_get_name(stmt, name, sizeof(name));
   printf("statement: %s\n", name);
}
anvil_statement_iterator_dispose(it);
```

<!-- example: output -->
```
statement: host
statement: port
statement: tags
```

`anvil_statement_get_name` follows the same buffer-sizing convention used throughout the public
API: it always returns the full length, regardless of whether it fit — call once with `buf` `NULL`
to size a buffer first if you don't already know a safe upper bound.

## 5. Reading Values

Every statement has a value; every value has a kind (`anvil_value_get_type`). Scalars
read as the exact bytes of their source via `anvil_value_get_bytes` (the primitive: no escape
resolution, no NUL terminator, safe for a blob), or as text via `anvil_value_get_text` — the string
view, which resolves a string's escape sequences (`anvil_value_get_numeric` reads a number exactly);
arrays and tuples are indexed via `anvil_value_get_count`/`anvil_value_get_element`; objects are
walked the same way `anvil_statement`s are (`anvil_value_get_count`/`anvil_value_get_statement`):

<!-- example: setup print_value -->
```c
void print_value(anvil_value val, int depth) {
   switch (anvil_value_get_type(val)) {
   case ANVIL_VALUE_ARRAY:
   case ANVIL_VALUE_TUPLE: {
      size_t count = anvil_value_get_count(val);
      for (size_t i = 0; i < count; i++) {
         print_value(anvil_value_get_element(val, i), depth + 1);
      }
      break;
   }
   case ANVIL_VALUE_OBJECT: {
      size_t count = anvil_value_get_count(val);
      for (size_t i = 0; i < count; i++) {
         anvil_statement field = anvil_value_get_statement(val, i);
         print_value(anvil_statement_get_value(field), depth + 1);
      }
      break;
   }
   default: { // NULL, BOOL, NUMERIC, STRING, BLOB, BARE — all scalar; text is the string view
      char text[128] = {0};
      anvil_value_get_text(val, text, sizeof(text));
      printf("%*s%s\n", depth * 2, "", text);
      break;
   }
   }
}
```

Call it on each of `config`'s three statements:

<!-- example: uses config print_value -->
```c
anvil_statement_iterator it = anvil_document_get_statements(doc);
anvil_statement stmt = NULL;
while (anvil_statement_iterator_next(it, &stmt)) {
   char name[64] = {0};
   anvil_statement_get_name(stmt, name, sizeof(name));
   printf("%s:\n", name);
   print_value(anvil_statement_get_value(stmt), 1);
}
anvil_statement_iterator_dispose(it);
```

It prints:

<!-- example: output -->
```
host:
  localhost
port:
  8080
tags:
    alpha
    beta
```

A resolved `$identifier` VarRef needs no special case here — `anvil_value_get_type` reports
whatever the reference resolved *to*, transparently (see `language-reference.md`'s §4).
A document whose references lead back to a value that contains them is refused at load (error 4054), so a walk
through references always ends.

### Telling shared values apart

Several references can lead to one value (`a := $t; b := $t;`), and a walk that expands each of
them does the work again every time: `w1 := { and := [ $w0, $w0 ]; };` repeated to depth 20 is a
746-byte document with over a million paths. Two calls let a walker notice that it has been here:

- `anvil_value_same_as(a, b)` is true exactly when both handles denote the same resolved value of
  the same loaded document. Two references to one target are the same, and so is each of them with
  the target's own handle; a field inherited from a base is one value in the base and in every
  derived object. Equal but distinct values (`a := 5; b := 5;`), values of two documents, and two
  loads of the same text are not the same.
- `anvil_value_get_id(val, &id)` writes a 64-bit identity, so a walk can keep visited values in a
  hash table. Handles of one load have equal ids exactly when `same_as` is true, and live documents never
  share an id. The number is opaque: it is a keyed scramble, not an address, so it reveals nothing about
  memory and can be handed to an untrusted client. It is not dense, not ordered and different on every
  run, and it is valid only while its document lives: never store one, compare one across processes or
  compute with one. Use it as a key and nothing more. It returns `false` and writes nothing for a handle with no value to identify (an
  unresolved reference) and for a `NULL` handle or `NULL` `out`.

Both are error-free: a `NULL` argument gives `false`, and neither allocates. In this document `$t` is
shared three times:

```c
const char *text = "#!aml\nt := { k := 1; };\nu := [ $t, $t, { x := $t; } ];\n";
anvil_document d = anvil_load_buffer(text, strlen(text));
anvil_value u = anvil_statement_get_value(anvil_document_find_statement(d, "u"));
anvil_value first = anvil_value_get_element(u, 0);
anvil_value second = anvil_value_get_element(u, 1);
uint64_t id1 = 0, id2 = 0;
anvil_value_get_id(first, &id1);
anvil_value_get_id(second, &id2);
printf("same: %d, ids equal: %d\n", anvil_value_same_as(first, second), id1 == id2);
printf("not the object: %d\n", !anvil_value_same_as(first, anvil_value_get_element(u, 2)));
anvil_dispose(d);
```

<!-- example: output -->
```
same: 1, ids equal: 1
not the object: 1
```

## 6. Looking Up a Statement by Name

When you know what you want, skip the walk:

<!-- example: uses config -->
```c
anvil_statement port = anvil_document_find_statement(doc, "port");
if (port) {
   char text[32] = {0};
   anvil_value_get_text(anvil_statement_get_value(port), text, sizeof(text));
   printf("port = %s\n", text); // port = 8080
}
```

## 7. Reading Attributes

Module-level attributes (in the document header) and statement-level ones (`@[...]` on an
individual statement) are read the same shape of way, just off a different handle:

<!-- example: uses config -->
```c
anvil_attribute env = anvil_document_find_attribute(doc, "env");
if (env) {
   char value[32] = {0};
   anvil_attribute_get_value(env, value, sizeof(value));
   printf("env = %s\n", value); // env = production
}
```

A statement with a base (`b : a`) has its own attributes and then those it inherits from the base, so `_count`, `_get` and
`_find` include both. `anvil_statement_get_attribute_from` tells them apart: it copies the name of the statement that writes the
attribute and returns 0 for the statement's own. The statement's form and base are readable too:

```c
int main(void) {
   const char *text = "#!aml\nbase @[env=test] := { x := 1; };\nderived : base @[active] := { y := 2; };\n";
   anvil_document d = anvil_load_buffer(text, strlen(text));
   anvil_statement derived = anvil_document_find_statement(d, "derived");
   char base[32] = {0};
   anvil_statement_get_base(derived, base, sizeof(base));         // "base", or empty
   anvil_statement_form form = anvil_statement_get_form(derived); // ANVIL_STATEMENT_ASSIGN or ANVIL_STATEMENT_OBJECT_BLOCK
   printf("base=%s form=%d\n", base, (int)form);
   for (size_t i = 0; i < anvil_statement_get_attribute_count(derived); i++) {
      anvil_attribute a = anvil_statement_get_attribute(derived, i);
      char key[32] = {0}, from[32] = {0};
      anvil_attribute_get_key(a, key, sizeof(key));
      bool inherited = anvil_statement_get_attribute_from(derived, a, from, sizeof(from)) > 0;
      printf("%s%s%s\n", key, inherited ? " from " : "", from);
   }
   anvil_dispose(d);
   return 0;
}
```

<!-- example: output -->
```
base=base form=1
active
env from base
```

A **flag** attribute (`@[active]`, no `=value`) is present the same way — `find_attribute` still
returns a real handle, `anvil_attribute_get_value` just reports zero length for it. Use
`anvil_document_find_attribute`/`anvil_statement_find_attribute` when you know the key you're
after (as above); use the `_count`/indexed-`_get` pair on either level to enumerate every
attribute a document or statement carries.

`anvil_attribute_get_value` returns the value's **raw source text**, exactly as written: for
`@[status="done"]` that is `"done"` with its quotes, and a quoted value's escapes stay escaped. To read
the value itself, use the value handle: `anvil_attribute_get_value_handle(attr)` returns an
`anvil_value` (or NULL for a flag attribute), so the ordinary value calls apply:

<!-- example: uses config -->
```c
anvil_attribute attr = anvil_document_find_attribute(doc, "env");
char buf[32] = {0};
anvil_value v = anvil_attribute_get_value_handle(attr);
if (v) {
   anvil_value_get_type(v);    // ANVIL_VALUE_STRING for "done", BARE for production, NUMERIC for 42, ...
   anvil_value_get_text(v, buf, sizeof(buf)); // done  (quotes stripped, escapes resolved)
   anvil_value_get_numeric(v); // for @[retries=3]
}
```

A value that isn't a single scalar (`@[range=1..5]`) reads as a BARE value of its raw text.

## 8. Walking Includes

`anvil_document_get_includes` walks a document's own *direct* includes (not the whole transitive
graph) — useful any time you need to reach into what a document pulled in, the same iterator
shape as statements:

For example, a document that includes `base.anvl`:

<!-- example: setup base.anvl -->
```anvl
#!aml
base_name := common;
```

<!-- example: uses base.anvl -->
```c
const char *src = "#!aml\ninclude \"base.anvl\";\nmain := 1;\n";
// Text in memory refuses includes by default. This text is the program's own, so it asks to follow them.
anvil_load_options opts = {.size = sizeof opts, .includes = ANVIL_INCLUDES_FOLLOW};
anvil_document doc = anvil_load_buffer_ex(src, strlen(src), &opts);

anvil_document_iterator it = anvil_document_get_includes(doc);
anvil_document includeed = NULL;
while (anvil_document_iterator_next(it, &includeed)) {
   anvil_statement_iterator sit = anvil_document_get_statements(includeed);
   anvil_statement s = NULL;
   while (anvil_statement_iterator_next(sit, &s)) {
      char name[32] = {0};
      anvil_statement_get_name(s, name, sizeof(name));
      printf("includeed statement: %s\n", name);
   }
   anvil_statement_iterator_dispose(sit);
   anvil_dispose(includeed); // see §10 — this is safe, and yours to do
}
anvil_document_iterator_dispose(it);
```

## 9. Opting Into Types

A brief taste — full reference at [`types-reference.md`](types-reference.md). Given a document
carrying the `@[types]` module attribute:

```c
const char *types_doc = "#!aml\n@[types]\n\nVIN := {\n   type := String;\n   size := 17;\n};\n";
anvil_document tdoc = anvil_load_buffer(types_doc, strlen(types_doc));

anvil_type_registry reg = anvil_type_registry_load(tdoc);
anvil_type_def vin = anvil_type_resolve(reg, "VIN");
if (vin) {
   long long size = 0;
   anvil_type_def_get_size(vin, &size);
   printf("VIN is kind %d, size %lld\n", anvil_type_def_get_kind(vin), size); // kind 2, size 17
}
anvil_type_registry_dispose(reg);
anvil_dispose(tdoc);
```

`anvil_type_resolve` also recognizes the native primitives (`Numeric`, `String`, ...) and `enum`
directly, with no registry needed at all — pass `NULL` as the first argument for that case.

## 10. Cleaning Up

- `anvil_dispose(doc)` on every handle you got from `anvil_load`/`anvil_load_buffer` — this tears
  down the whole underlying parse context, including every statement/value reached from it.
- A document yielded by `anvil_document_get_includes`'s iterator is real and fully usable, but
  shares its owner's underlying context. Dispose it with `anvil_dispose` like any other document
  when you're done with it (as §8 does) — safe, since it only ever frees the small handle itself,
  never the shared context the owner still needs.
- Iterators (`anvil_statement_iterator`, `anvil_document_iterator`) are disposed separately from
  whatever they yielded, and don't need to outlive what they produced — dispose one as soon as
  you're done walking it.
- `anvil_type_registry_dispose` is separate again — it owns the type definitions it loaded, not
  the document it read them from; dispose the document and the registry independently.

## 11. Where to Go Next

- [`language-reference.md`](language-reference.md) — the full grammar: dialects, statement/value
  forms, attributes, inheritance, includes, errors, and the public API/bindings surface.
- [`types-reference.md`](types-reference.md) — the full opt-in type system.
- [`schema/README.md`](schema/README.md) — AnvilSchema, fully implemented: loading, nested
  shapes, constraints, formats, diagnostics and introspection.
