# Anvil Types — Language Reference

Status: **implemented**, with the few items listed under "What's not built yet" still open. The
grammar and semantics below are settled design (see `notes/native-schema.md` for the full design
record); the runtime support note in each section says what `src/anvil_types.c`
(`include/anvil_type_registry.h`) does today. AnvilSchema (`@[schema]`, validating a *data*
document's shape against a type-annotated field list, `src/schema/schema.c`,
`include/anvil_schema.h`) is implemented on top of it; this reference covers the type vocabulary
and the schema behavior that depends on it (nested shapes, `nullable`, `integer`, `format`,
diagnostics, introspection). The schema side is introduced, with a worked example, in
[`schema/README.md`](schema/README.md).

**This page describes the C library, v0.15.0-rc.** anvil.js and the .NET and Python downloads are behind it and do
not have everything here; see §13 of the language reference.

## What this is

Anvil's native type system is opt-in, strong typing layered on top of AML's own default — a weak,
untyped model where `foo := 42;` is simply a numeric value with no declared shape. Types let you
name a reusable, constrained shape (`VIN`, `AssetStatus`) once and reference it by name wherever
you need it, instead of repeating the same constraints inline everywhere. Nothing about this
changes AML's own default behavior — a document that never opts in never has to think about it.

## Opting in — `@[types]`

A document that *defines* types carries the `@[types]` module attribute, at the top of the file,
before any statements:

<!-- example: setup vehicle_types.anvl -->
```anvl
#!aml
@[types]

VIN := {
   type := String;
   size := 17;
};
```

`@[types]` has exactly one meaning: **every top-level statement in this document is a type
definition, no exceptions.** There's no such thing as an ordinary data statement at the top level
of a `@[types]` document — if you want plain data alongside custom types, that data goes in a
different, unattributed document.

The conventional file extension is `.types.anvl` — not enforced by the parser (nothing about the
filename is special), just a naming convention so a `.types.anvl` file is recognizable at a
glance, the same way `.schema.anvl` already is.

**Consuming** a type — referencing `types.VIN` from some other document — needs no attribute of
its own. Access to the `types.` namespace comes entirely from what a document `include`s: if a
document includes a file whose header carries `@[types]`, every type that file defines becomes
available as `types.<Name>` inside the including document.

*Runtime support: implemented — `@[types]` detection and the every-statement-is-a-definition
rule (`anvil_type_registry_load` rejects any document without the attribute; `anvil_type_registry_load_ex` also says why, with `ANVIL_TYPE_ERR_ATTRIBUTE_MISSING` (1), new in v0.13.1-rc), and cross-file
`types.X` resolution via `include` (`anvil_type_registry_load_from_includes`, see "Using a type
from another document" below).*

## Defining a type

A type definition is a flat, standalone object — a name, a `type :=` field naming what it's built
on, and whatever constraints it needs:

```anvl
@[types]

VIN := {
   type := String;
   size := 17;
};

AssetId := {
   type := Numeric;
};
```

Type definitions never extend or inherit from one another. This isn't a missing feature — it's a
deliberate design choice: a type is an **anonymous, immutable** definition (a frozen shape, not a
mutable class with subclassable state), so "extending" one is a category error, not something to
add later. Each type stands alone.

*Runtime support: implemented. `anvil_type_registry_load` walks every top-level statement and
reads its `type :=` field.*

## The native primitives

Every type definition's `type :=` field names one of seven native primitives, or the special
`enum` kind:

| Primitive | Meaning |
|---|---|
| `Numeric` | Any ANVL numeric value |
| `String` | Textual content, however it is written: a quoted string, a bare word, or a backtick blob |
| `Blob` | A backtick blob only; may require a tag with `tag := png;` |
| `Bool` | A boolean value |
| `Object` | A nested object shape |
| `Tuple` | A tuple; it may bound its length with `min_items` / `max_items` and type every element with `items`, as for `Array` (no per-position types), in a schema rule or in the type definition (see "Array and Tuple types") |
| `Array` | A variable-length array; the same three keys apply, in a rule or in the type definition |
| `enum` | An engine-understood enumeration — see below |

**Blob.** A blob is structurally a string with a tag, so both readings are supported. `String`
accepts a blob, which makes `type := String` mean "textual content" for a multi-line description or
comment body written between backticks. `Blob` is stricter: it accepts only blobs, rejecting a
quoted string or a bare word, and may declare `tag := png;` (an identifier or a string), in which
case the data blob's `@tag` must equal it exactly. An untagged blob, or a different tag, is a
`ANVIL_SCHEMA_ERR_VALIDATION_TAG` violation. For both, `size` counts the blob's **payload bytes**
(the tag is not payload). An `enum` does not accept a blob.

*Runtime support: implemented (`anvil_type_kind` / `anvil_type_def_get_kind`, with
`ANVIL_TYPE_BLOB` appended last) for all eight kinds listed above.*

## Constraints

Beyond `type :=`, a definition can declare additional constraints — `size`, `values`, `min`,
`max` — the same vocabulary FlyWire's own real, production `.meta.anvl` schema files already use
for individual fields, now available on a named, reusable type instead of repeated inline:

```anvl
VIN := {
   type := String;
   size := 17;
};
```

`min` and `max` may be fractional or in exponent form (`min := 0.25;`, `max := 1e+3;`), and
comparisons are exact (an integer near 2^63 does not round). On a Numeric type, `values` is a list of numbers compared by value, so `values := [0, 90];` accepts `90.0`, `9e1` and `-0`; a member that is not a number is a `MALFORMED_CONSTRAINT` diagnostic and the list is treated as not declared (for any other kind, `values` stays a list of text labels). `size` counts **bytes** of the value's
text, not characters, and must be a non-negative integer: `"héllo"` is 5 characters but 6 bytes
(`é` is two in UTF-8), so it exceeds `size := 5`. (For a blob, `size` counts the payload bytes.) A constraint that is not a valid number is reported as a
`MALFORMED_CONSTRAINT` diagnostic and treated as not declared, never as `0`.

`integer := true` requires a numeric value to be whole. It is judged by the exact decimal value of the
literal's *text*, not by the parsed double (changed in v0.13.1-rc): a decimal or exponent literal is whole only if its
exact value has no nonzero digit after the point. `2`, `2.0`, `1e+3`, `1e3` and zero in any spelling (`0.0e-999`, `0e5`) pass;
`2.5`, `1e-1`, `1.000001`, `1e-999`, `0.5e-400` and `1.0000000000000001` fail (with a `TYPE_MISMATCH` violation saying
"value must be an integer"). Before v0.13.1-rc, the last three passed because they rounded to a whole double. The check
reads the text in one bounded pass, so an absurd exponent costs no more than the literal's length. A field referencing the
type inherits the rule, and may override it with its own `integer := false`. A decimal or exponent literal beyond double range, such as `1e400`,
is rejected as a `TYPE_MISMATCH` (changed in v0.13.0-rc); a digits-only literal past 64 bits is a whole number and
still passes.

*Runtime support: implemented (`anvil_type_def_get_size`/`get_min`/`get_max`, plus
`anvil_type_def_get_min_numeric`/`get_max_numeric` for fractional and exponent bounds). Each
returns whether the constraint was actually declared, not just a default — a type with no `min` and
one whose `min` happens to be 0 are distinguishable. The `long long` getters return false for a
bound that is not a whole number rather than truncating it; use the `_numeric` ones for those.*

## Enums

An enum type declares its membership as a plain array of **bare, unquoted** identifiers — no
`label`/`value` pairs needed for the common case:

```anvl
AssetStatus := {
   type := enum;
   values := [ active, maintenance, out_of_service ];
};
```

Each entry gets both a string label (its own text) and an implicit numeric ordinal (its position
in the array, starting at 0) — `active` is ordinal 0, `maintenance` is 1, `out_of_service` is 2.
Non-sequential ordinals (matching a database enum with intentional gaps) and flag-style
(bitmask) enums are real, flagged future work, deliberately deferred rather than front-loaded.

*Runtime support: implemented (`anvil_type_def_get_value_count`/`get_value`) — each member's own
label text is readable by its ordinal (array index).*

## Object types with `fields`

An `Object` type may describe its own shape, reusable by every schema field that references it:

```anvl
@[types]

Person := {
   type := Object;
   fields := {
      id   := { type := Numeric; required := true; };
      name := { type := String; size := 40; };
   };
};
```

A schema field `owner := { type := types.Person; };` then validates the nested contents of `owner`
(`owner.id` is required, `owner.name` is size-checked, any other member is an unknown field).
The nested rules use the same vocabulary as top-level rules (and nest further, including
`type := Array` with `items := { ... }`, `min_items` and `max_items`). If the schema field declares
its own `fields`, they replace the type's; the two are never merged. A type whose `fields` refer back
to itself (directly or through another type) is reported by the schema as a `SELF_REFERENCE`
diagnostic and is not expanded. Violations name the full path, e.g. `links[2].target`.

## Array and Tuple types

An `Array` or `Tuple` type may declare `items := { <rule> }`, `min_items` and `max_items`, so a shape is
written once and reused:

```anvl
@[types]

Vec3d := { type := Tuple; items := { type := Numeric; }; min_items := 3; max_items := 3; };
Ids   := { type := Array; items := { type := String; size := 3; }; max_items := 2; };
```

A schema field `pos := { type := types.Vec3d; };` is a numeric triple: `(1, 2)` is an `ITEM_COUNT` violation
and `(1, "x", 3)` is a `TYPE_MISMATCH` at `pos[1]`. A field inherits the type's kind **and** its constraints, now
including `items`, `min_items` and `max_items`: whatever the field leaves unset comes from the type, and the field's
own declaration wins, key by key (`min_items` and `max_items` are inherited independently; a field's own `items`
replaces the type's and is never merged with it). The type's `items` rule is an ordinary rule: it may reference
other types (`items := { type := types.Vec3d; }`) and expands the same way. A type whose `items` refer back to the
type itself (directly or through another type) is a `SELF_REFERENCE` diagnostic on the schema and is not
expanded. `min_items` and `max_items` must be non-negative integers and `items` must be an object, or the
registry reports `MALFORMED_CONSTRAINT` and treats the key as not declared; `min_items` greater than `max_items`
is `CONFLICTING_CONSTRAINTS` ("no value can satisfy it"). `required` is not a type constraint: it belongs on the
field rule (see "Warnings").

## Formats

A `String` can be required to be a well-known lexical format with `format := <name>`. The set is
small and closed on purpose, checked by hand-written validators (no regular-expression engine, no
time-zone database):

| Format | Accepts |
|---|---|
| `iso8601_date` | `YYYY-MM-DD`, with a real calendar check (month 01-12, the month's length, leap years) |
| `iso8601_datetime` | RFC 3339: `YYYY-MM-DDTHH:MM:SS[.fraction](Z\|+HH:MM\|-HH:MM)`. The offset is required, so a timestamp is never ambiguous; `T` and `Z` are upper case; seconds may be 60 (leap second) |
| `uuid` | 8-4-4-4-12 hexadecimal digits, either case, any version |

```anvl
@[types]

Timestamp := { type := String; format := iso8601_datetime; };
```

`iso8601_datetime` is the strict RFC 3339 profile: an upper-case `T` between date and time, and
either `Z` or a full `+HH:MM` / `-HH:MM` offset (`fmt_datetime` and `fmt_time_offset` in
`src/anvil_types.c`). These are rejected: a space separator (`2026-10-29 12:30:00Z`), a short
`+HH` offset (`2026-10-29T12:30:00+05`), a missing offset, and lower-case `t` or `z`. PostgreSQL's
default text output uses a space and a short offset, so **normalize a database timestamp to
RFC 3339 before validating it**. The date part gets the same calendar check as `iso8601_date`.

A mismatch is an `ANVIL_SCHEMA_ERR_VALIDATION_FORMAT` violation naming the field. `format` is
inherited like the other constraints (a field's own `format` replaces the type's) and applies at
every depth. It is checked on string, bare-word and blob values (a blob's payload is the text); a
number is not a format target. An unknown format name is a load-time diagnostic
(`UNKNOWN_FORMAT` on a schema field, `MALFORMED_CONSTRAINT` on a type) and the constraint is
treated as not declared, not silently passed. `anvil_type_def_get_format` reads a type's format.

## Closed schemas

A schema is closed by default: a field in the data that the schema doesn't declare is an
`UNKNOWN_FIELD` violation, at every depth. A caller that wants an open shape opts out per call with
`anvil_schema_options.allow_unknown` (see `anvil_schema_validate_value`); a patch that omits
required fields uses `skip_required`. Rule keys the *schema* doesn't know are the opposite case and
are always allowed - see "Reading a schema back".

## Nullable values

A field with a declared type rejects an explicit `null` (`note := null;`) as a type mismatch, the
same as any other wrong-kind value. `nullable := true` makes `null` a legal value for it, and a
`null` then skips every other constraint (`size`, `min`/`max`, `values`, nested `fields`). Absent and
null stay different things: an absent field is governed only by `required`, so
`required := true; nullable := true;` means "must be present, and may be null". `nullable` can be
declared on a type, is inherited by a field that references it (a field's own `nullable := false`
overrides it), and applies at every depth, array items included. A field with no declared type has
nothing for `null` to violate, so it accepts it either way.

## Reading a schema back

A loaded schema can be inspected, read-only: `anvil_schema_get_field_count` / `get_field` /
`find_field` list the top-level rules in declaration order, and `anvil_schema_field_get_*` report each
rule's effective settings - the kind, the `type :=` as written (`types.Id32`), `required`,
`nullable`, `integer`, and every constraint (`size`, `min`/`max`, `min_items`/`max_items`,
`values`, `format`, `tag`) with the usual "declared, not a default" return - exactly what
validation enforces, with anything the rule left out filled in from its `types.X`. Nested rules are
reachable through `get_nested` / `find_nested` (an Object's `fields`) and `get_items` (an Array's
element rule).

Rule keys the schema doesn't consume (a consumer's own annotations, such as FlyWire's `pooled` and
`mask`) are exposed as **extras**: `get_extra_count`, `get_extra_name` and `get_extra_value`, in
declaration order, on any rule at any depth. They are never diagnostics, but each extra produces one
`UNKNOWN_RULE_KEY` warning (`anvil_schema_get_warning`). Each value is a copy
owned by the schema, readable with the ordinary `anvil_value` accessors, and stays valid after the
source document is disposed (until the schema is disposed). A value containing a `$variable`
reference can't be copied and reads as NULL.

## Using a type from another document

A schema, or any other document, brings a type into scope by including the file that defines it,
then referencing it by its `types.` — prefixed name:

<!-- example: uses vehicle_types.anvl -->
```anvl
include "vehicle_types.anvl";

vin_serial := { type := types.VIN; required := true; };
```

`types.` is a namespace the engine exposes once a document has included a `@[types]` file — it
has nothing to do with that file's own name. Two different `.types.anvl` files could both define
types reachable as `types.X`, `types.Y` regardless of which physical file each include came from.

Includes are followed **transitively**. If `ticket.types.anvl` includes `common.types.anvl`, a
schema that includes only `ticket.types.anvl` still sees `types.Timestamp` from `common.types.anvl`;
it does not have to repeat the chain. A document without `@[types]` in the middle of a chain is
walked through (its own includes may be types files) but contributes no definitions.

*Runtime support: implemented (`anvil_type_registry_load_from_includes`) — walks `doc`'s include
graph depth-first in include order, visiting each document once, and merges every
`@[types]`-carrying document's definitions into a single combined registry, keyed by bare name.
Deeper includes merge first and the including document's own definitions after, so a definition
closer to the consumer overrides a deeper one. `types.` really is a flat namespace, regardless of
which file each name actually came from. Any name collision resolves last-write-wins, and is
reported (see Diagnostics below). An include cycle is a load error in the core
(`ANVL_ERR_INCLUDE_CYCLIC`) and its bodies are never parsed, so a cyclic graph yields no
definitions; the walk itself still terminates.*

The bindings' `TypeRegistry` `fromIncludes` does the same and, since v0.13.0-rc, merges the **root document's own
`@[types]` last**, so the root's definitions override included ones.

## Diagnostics

Loading a registry never fails on a bad definition; it records what it noticed, and the consumer
decides whether that is fatal. `anvil_type_registry_get_diagnostic_count` /
`anvil_type_registry_get_diagnostic` list them in the order found, and each diagnostic has a
category, the type's name, the path of the document it came from, and a message
(`anvil_type_diagnostic_get_*`, snprintf-style buffers). Diagnostics are copied out at load time,
so they stay readable after the source documents are disposed.

| Category | Meaning | Effect on the registry |
|---|---|---|
| `ANVIL_TYPE_DIAG_NAME_COLLISION` | a name was defined more than once; the message names both documents | the later definition wins |
| `ANVIL_TYPE_DIAG_UNKNOWN_BASE_TYPE` | `type :=` is missing or names no recognized kind | not registered |
| `ANVIL_TYPE_DIAG_MALFORMED_CONSTRAINT` | `size`/`min`/`max` isn't a valid number (`size` must be a non-negative integer), `min_items`/`max_items` isn't a non-negative integer, `items` isn't an object, or a Numeric type's `values` has a member that is not a number | that constraint is treated as not declared, never as `0` |
| `ANVIL_TYPE_DIAG_MALFORMED_ENUM_VALUES` | `values` is not an array | no labels are declared |
| `ANVIL_TYPE_DIAG_CONFLICTING_CONSTRAINTS` (6) | `min_items` is greater than `max_items`: no value can satisfy it | the type stays registered; a field that uses it gets the schema's own `CONFLICTING_CONSTRAINTS` too |

**Warnings.** A key a type definition does not consume (`pattern`, `default`, `description`, a typo) is not a
diagnostic: it is a warning, `ANVIL_TYPE_DIAG_UNKNOWN_KEY` (5), listed by `anvil_type_registry_get_warning_count` /
`anvil_type_registry_get_warning` (the same handle type as a diagnostic, read with `anvil_type_diagnostic_get_*`).
`required` is one of them, with its own message: it is a field-level property, so put it on the field rule; in a
type it is never enforced. A warning changes nothing the type enforces, so a gate on
`anvil_type_registry_get_diagnostic_count` being 0 still holds; a strict gate checks both counts. A schema repeats the
registry's warnings in its own list as `UNKNOWN_RULE_KEY` (code 8), named by the type, whether or not a field uses it.

A schema that includes types files reports these too: `anvil_schema_load` copies the registry's
diagnostics into the schema's own list (`anvil_schema_get_diagnostic`, category
`ANVIL_SCHEMA_DIAG_TYPE_REGISTRY`, with the registry's category under
`anvil_schema_diagnostic_get_type_category`), followed by the schema's own: `UNKNOWN_TYPE` (a typo
such as `types.Prority`), `MALFORMED_CONSTRAINT`, `RULE_NOT_OBJECT`, and `CONFLICTING_CONSTRAINTS`
(`min` greater than `max`). An unknown rule key (a typo, `pattern`, or FlyWire's `pooled` or `mask`) is
not a diagnostic: it is a warning, `UNKNOWN_RULE_KEY` (code 8), listed by `anvil_schema_get_warning_count` /
`anvil_schema_get_warning`; the key stays readable as an extra and validation does not change. A schema with diagnostics still loads and validates, but a field whose `type` is an
`UNKNOWN_TYPE` fails closed: every present value of it (an explicit `null` too, even with
`nullable`) is an `ANVIL_SCHEMA_ERR_VALIDATION_UNRESOLVED_TYPE` violation, and an absent field is
judged only by `required`. A CI gate is simply "`anvil_schema_get_diagnostic_count` is 0".

## What's not built yet

For a complete picture, the pieces of this design that are settled but not yet implemented:

- Inline strong-typing on an arbitrary value via `@[type=types.VIN]` (already legal grammar —
  attributes are valid on any AML statement, at any nesting depth — but nothing interprets it
  yet).
- Type inference through inheritance (`base`) — architecturally free once built, since inherited
  fields already alias their ancestor's real statement object, attributes and all.

See `notes/native-schema.md` for the full design record, including the reasoning behind each
decision above.
