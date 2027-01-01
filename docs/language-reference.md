# ANVL Language Reference

Status: **covers what's actually implemented and tested.** Schema (§10) is fully implemented —
see `docs/schema/README.md` for the introduction and `notes/native-schema.md` for the full
technical record; this page's own §10 stays a short pointer rather than duplicating either.
Every code example on this page has been verified against the real parser
(`anvil_load_buffer`), not just written to look right.

**This page describes the C library, v0.15.0-rc.** anvil.js and the .NET and Python downloads are behind it and do
not have everything here; see §13.

The formal grammar of core ANVL (AML and AMP) is in [`spec/grammar/`](../spec/grammar/): [`anvl.ebnf`](../spec/grammar/anvl.ebnf) is a PEG written in
W3C-EBNF, and every way an input is rejected carries its error code and position; [`canonical.md`](../spec/grammar/canonical.md) gives the canonical
and the shortest spellings and the hazards of hand-writing. It is the precise reference for what this page says is accepted
or refused. It was written from the Native parser and where the two differ the parser is the source of truth and the grammar
is corrected, so treat it as the exact companion to this page, not as a replacement for the parser's own tests.

## 1. What ANVL Is

ANVL (Attributed Node Variadic Language) is one grammar, one parser, answering three different
problems most stacks solve with three different tools: declarative data modeling, structured
messaging, and (eventually) embedded scripting. Which problem a given document solves is
declared once, on the first line, and enforced from that point on — not inferred, not mixed.

The parser's own internal state is integers — byte offsets and lengths into the buffer you hand
it. No string is copied during parsing, and blob payloads are skipped entirely (the parser
records where a blob starts and how long it is, then moves on without reading its content). This
isn't a performance detail — it means the parser cannot expose payload data under adversarial
conditions (heap dump, memory probe, fuzzer), because it never held any.

## 2. Dialects

| Dialect | Shebang | Problem It Solves |
|---|---|---|
| **AML** | `#!aml` | Declarative data modeling and configuration |
| **AMP** | `#!amp` | Structured messaging and transport |
| **ASL** | `#!asl` | Embedded scripting *(design only — not implemented)* |

The shebang on the first line selects the dialect; the parser enforces that dialect's rules
immediately, not as a post-hoc check. See [`dialect-ownership-matrix.md`](dialect-ownership-matrix.md)
for the full per-feature ownership table (which dialect owns which grammar construct).

**How the dialect is chosen.** The shebang, when there is one: exactly `#!aml`, `#!amp`, `#!asl` or `#!anvs` (an AnvilScript
library; the dialect token is three or four bytes, and nothing need follow it, so `#!anvsx := 1;` is `#!anvs` then `x := 1;`).
Any other `#!...` is `ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT` (2011). Native does not read AnvilScript, so `#!asl` and `#!anvs`
are `ANVL_ERR_HEADER_ASL_NOT_SUPPORTED` (2012), and so is a file named `*.asl` or `*.anvs` with no shebang (the extension alone
selects ASL; see below); a refused library reports dialect ASL, as `#!asl` does. With no shebang, a file is read by its path: the
text after the **last** `.` of the whole path is compared exactly, and case-sensitively, with `.amp` (AMP), `.asl` and `.anvs`
(ASL), `.aml` and `.anvl` (AML). Anything else (`.AMP`, `.ANVS`, `.txt`, no `.` at all) is AML, and so is a buffer or standard
input. It is the whole path that counts, not the file name: `dir/a.amp` is AMP, but `a.amp/f` is AML, because the text after
its last `.` is `amp/f`. A shebang always wins over the extension, so `#!aml` in a file named `a.asl` or `a.anvs` is AML and
loads. A file named `*.asl` or `*.anvs` with no shebang is 2012, like `#!asl`; `dir.asl/x.anvl` and `x.ASL` are not `.asl`
files, and an included `.asl` or `.anvs` file is refused the same way.

## 3. Document Structure

A document is a flat or nested sequence of **statements**. A statement has an optional
inheritance base (only a top-level statement may have one; see §6), optional attributes, a name, and a value — in one of two forms (assignment or block, below):

```anvl
#!aml
name := David;

label {
   field := 1;
   other := "value";
};
```

The formal grammar of the header, statements, values and comments is [`anvl.ebnf`](../spec/grammar/anvl.ebnf); its constraints C01 to C39 give the
code and position of each rejected input.

There are two statement forms for an object, and they are not the same statement:

- **Assignment form, `ident := { ... };`.** An ordinary statement whose value is an object. It can be
  a base (§6) and a `$ident` reference to it resolves (§4).
- **Block form, `ident { ... };`.** An **anonymous block**: read-only, and it cannot be inherited.
  Using one as a base is `ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS` (4052). A `$ident` reference to
  one resolves like any other statement, because a reference is a read. A top-level block can still *have* a base (`d : b { ... };`), it just can't *be* one.
  The parser records it as its own statement kind (`OBJECT_BLOCK`, against `ASSIGN`), which
  `anvil-dump` prints.

What the two share: both read as an object value (`anvil_statement_get_value` returns an
`ANVIL_VALUE_OBJECT` for either), and a statement's value can contain further statements, to any
depth, in both.

**The `;` stays on the value's line.** A statement ends with `;`, and between a finished value and its
`;` only spaces and tabs are allowed: `x := hello ;` is fine, but `x := hello` followed by a newline and
then `;` (or a comment, or a block comment in between) is an error, "Expected ';' to end the statement".
This is deliberate and applies to every kind of value. Between statements, and inside object bodies,
newlines, blank lines and comments are unrestricted, and a comment after the `;` is the usual place for
one: `x := 1; // note`. A `/* ... */` comment that is never closed swallows the rest of the document, so
it is `ANVL_ERR_PARSER_UNTERMINATED_COMMENT` (4016, "Unterminated block comment"). In the body it is reported at the line and
column where the comment opens. In the header (before the first statement, module attributes included) it is reported at the
end of the file, with category `ANVIL_ERR_HEADER`. Between `:=` and the value, a block comment that runs past the line is
2003 at the line break instead, even when it is never closed (below). After a base, the code is 4020.

**Not in every package yet.** Comments between `:=` and the value, and the rule that a bare word cannot start with `//`
or `/*`, are in the C library from v0.15.0-rc. **anvil.js does not yet skip comments after `:=`** (v0.14.2-rc reports
4017 for `x := /* note */ 1;`, and reads an unquoted `//host/share` as text). The .NET and Python downloads (v0.14.1-rc)
do not have the change either.

**The value starts on the line of `:=`.** Spaces, tabs and comments may stand between `:=` and the value, on that line. A line
break there is `ANVL_ERR_PARSER_EXPECTED_VALUE` (2003), reported at the break. A line comment there runs to the break, so it is
2003 too, and so is a block comment that holds a line break. After a base, the code for these line breaks is
`ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT` (4020). A formatter or generator that wraps long lines must not break between `:=` and the value; break inside a
collection or an object instead.

```anvl
#!aml
x := /* note */ 1;
share := "//host/share";
path := /a;
```

Because `//` and `/*` open a comment where a value starts, a bare word cannot start with either: write such text as a string.
A single leading `/` is an ordinary bare word. Unquoted, the share above is a line comment, and the value is missing:

<!-- example: error 2003 -->
```anvl
#!aml
share := //host/share;
```

<!-- example: error 2003 -->
```anvl
#!aml
x :=
   1;
```

**The last `;` is required, at every depth.** Every statement ends with `;`: the last statement of the document, and the last
field of every object. A JSON-style minifier that drops the final `;` of an object produces a document that does not load
(`ANVL_ERR_PARSER_UNTERMINATED_STATEMENT`, 4017, at the `}`):

<!-- example: error 4017 -->
```anvl
#!aml
x := { a := 1 };
```

**Comments and bare words: leave a space.** A bare word or a number runs until a character that cannot be part of it, and `/`
can be part of a bare word (`https://example.org` and `a//b` are bare words, which is why). So a `//` or `/*` written
directly against a bare word or a number is not a comment: it becomes part of the word. Inside a collection this is silent.
The first array below loads with the elements `a//note` and `b`; the second, with a space before the comment, with `a` and `b`:

<!-- example: setup glued -->
```anvl
#!aml
x := [a//note
, b];
y := [a //note
, b];
```

<!-- example: uses glued -->
```js
console.log(doc.get('x').at(0).asString());
console.log(doc.get('y').at(0).asString());
```

<!-- example: output -->
```
a//note
a
```

At statement level the same glue is an error: `x := 1//c`, a line break and `;` reads `1//c` as a bare word and stops at the line
break (`ANVL_ERR_PARSER_UNTERMINATED_STATEMENT`, 4017). A comment after the `;` is always fine. Put a space before a comment that
follows a bare word or a number; a string, a blob or a closing bracket needs none.

**Names are unique, and keywords are not names.** A name repeated inside one object is an error
(`ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT`, 4001), at every depth and in either form: `x := 1; x { ... };`
counts as a repeat. A name repeated at the top level of the merged document is still
`ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER` (4053, category `ANVIL_ERR_RESOLVE`), which also catches a collision with an
included file. A statement may still *override* a field it inherits (§6); that is not a repeat. The reserved
words `include`, `import`, `vars`, `true`, `false` and `null` (lower case only, and only as a whole word, so `Vars`,
`vars2` and `True` are fine) are refused as a statement name or object field at every depth
(`ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD`, 4003), and as an attribute key (§5, 4004). `import` and `vars` belong to
AnvilScript; with the AML reader they are simply reserved.

## 4. Value Kinds

| Kind | Example | Notes |
|---|---|---|
| `null` | `empty := null;` | |
| Bool | `flag := true;` | `true` / `false`, reserved keywords |
| Numeric | `n := -1285;` / `n := 3.14;` / `n := 1.7976931348623157e+308;` | Grammar `-?digits(.digits)?([eE][+-]?digits)?`: optional leading `-`, a decimal point only when digits follow it, optional `e`/`E` exponent whose sign is optional (`1e3`, `1E3`, `1e+3` and `1e-3` are all numbers). `5.`, `-5.`, `5.e3`, `1e`, `1e+` and `1e-` are parse errors (`ANVL_ERR_PARSER_INVALID_NUMBER` / `ANVL_ERR_PARSER_INVALID_EXPONENT`) at every depth. A number must end at a value boundary; otherwise the token is a bare word (`007x`, `1ex`, `1.5.5`, `09-02-2026`). A document that wrote `1e5` as a bare word now reads a number; quote it (`"1e5"`) to keep it text. No hex literal form today. |
| String | `s := "line1\nline2 \"quoted\"";` | Double-quoted. Five escapes are resolved: `\n` (newline), `\t` (tab), `\r` (carriage return), `\"` (a quote) and `\\` (a backslash). **Any other backslash sequence is kept as written, both characters**: `"a\qz"` reads back as the four bytes `a\qz`. There is no `\u` and no `\x`: `"a\u00e9z"` and `"a\x41z"` keep their backslash and every following character, so a program that writes `\u00e9` expecting an e-acute stores six literal characters, and the document still parses cleanly. To store a non-ASCII character, write its UTF-8 bytes directly. A backslash always protects the character after it while the string is being scanned, so `"a\"` does not parse (the quote is escaped, so the string is unterminated: `ANVL_ERR_PARSER_UNTERMINATED_STRING`, 5002). A string is delimited by its length in bytes, not by a terminator, and may carry any bytes: invalid UTF-8, control characters and NUL are all kept. The writer (`anvil_writer_string`) emits exactly the five escapes above for the bytes that need them and passes every other byte through. |
| Blob | ``created := @date`2026-07-07`;`` | `` @tag`content` `` with a tag, or `` `content` `` without one: the tag is optional, and an untagged blob is the bare backtick pair. `@` followed directly by a backtick (`` @`content` ``) is `ANVL_ERR_PARSER_INVALID_BLOB_TAG` (4019) in a document. Content is a raw span, never interpreted by the parser; it ends at the first backtick, and a blob cannot contain one |
| Array | `tags := [ alpha, beta, gamma ];` | Variable length; empty arrays (`[]`) are invalid |
| Tuple | `coords := (10, 20);` | At least 2 elements; `(1)` is invalid |
| Object | `config := { host := localhost; port := 8080; };` | Nested statements |
| Bare/identifier literal | `status := active;` | An unquoted symbol — a literal string value, no implicit resolution |
| `$identifier` (VarRef) | `alias := $name;` | Resolve-once static alias in AML — see §7's note below. Transparent through the public API: reading `alias`'s value reports whatever `name` itself resolved to, never a distinct "this was a reference" kind. A reference that leads back to a value containing it is error 4054 (below). |

**Blobs: tagged and untagged.** A tag is `@` and an identifier (at most 31 bytes) directly followed by the opening backtick. An
untagged blob is the backtick pair on its own. `@` followed straight away by a backtick names no tag, and is an error:

```anvl
#!aml
tagged := @t`bytes`;
untagged := `bytes`;
```

<!-- example: error 4019 -->
```anvl
#!aml
bad := @`bytes`;
```

A value fragment (`anvil_parse_value_fragment`) is as strict as a document (since v0.15.0-rc): `` @`bytes` `` is 4019
there too, and an unterminated `/*` after a complete value is 4016.

Anvil's default is a **weak type system** — nothing above requires or infers a declared shape.
`foo := 42;` is simply a numeric value.

**Optional properties: write `name := null;`.** `null` is valid for any statement: at the top level, nested in an object, and in
AMP. When a model has an optional property, write it with the value `null` rather than leaving it out. A reader then knows the
property is there and cannot miss it by accident. This is a convention, not a rule the parser enforces: a document without the
statement is valid ANVL, and it is a different document. The convention also holds when you shorten a document, which may drop
whitespace, comments and trailing commas but never a statement (see [`canonical.md`](../spec/grammar/canonical.md), section 5).

```anvl
#!aml
server := {
   host := localhost;
   proxy := null;
};
```

### References that lead back (error 4054)

A `$` reference may not lead back to a value that contains it. The load fails with `ANVL_ERR_RESOLVER_REFERENCE_CYCLE` (4054, public
category `ANVIL_ERR_RESOLVE`, "A reference leads back to a value that contains it"), and nothing but the error is reported:

<!-- example: error 4054 -->
```anvl
#!aml
s1 := { a := $s1; };
```

The rule follows what reading the document reaches. From a value you reach the members of an object, array or tuple, the fields a
statement inherits from its base (unless it declares a field of that name itself), and, through a `$` reference, the value of the
statement it names. A document is refused when some value can reach a value it is already inside. All of these are 4054:

<!-- example: error 4054 -->
```anvl
#!aml
a := { x := $b; };
b := { y := $a; };
```

<!-- example: error 4054 -->
```anvl
#!aml
a := [ $a ];
```

<!-- example: error 4054 -->
```anvl
#!aml
a := { x := $b; };
b : a := { z := 1; };
```

The last one closes the loop through inheritance: `b` inherits `x` from `a`, and `x` refers to `b`. A cycle closed through an
`include` is refused the same way.

These stay valid:

- A reference to a scalar never loops: `n := 1; m := { v := $n; };`.
- A plain chain cycle, `a := $b; b := $a;`, has no value to walk into. Both names stay unresolved and read as `null`, as before.
- A reference with nothing behind it (`x := $missing;`) is `null`, as before.
- An override that breaks the loop keeps the document valid, because the inherited field is replaced:

```anvl
#!aml
a := { x := $b; };
b : a := { x := 1; z := 2; };
```

**Where it is reported.** The error is at the `$` of the first reference that lies on a cycle, in source order (the root document
first, then its includes in load order). A reference whose target cannot get back to the statement holding it is not on a cycle,
however early it is written. The writer and builder side is in §13: the builder refuses the same documents with writer code 24; the
streaming writer cannot see a cycle, so it can write a document the reader then refuses.

### The expansion budget (error 4055)

Shared references are cheap to parse and expensive to expand. `w0 := { a := 1; }; w1 := { and := [ $w0, $w0 ]; };` and so on up to
`where := $w20;` is under 800 bytes and acyclic (so 4054 does not apply), yet a walker that visits every value it reaches visits
2^22 of them, and doubles with each statement added. A caller that loads documents it does not trust can set a limit on that size.

The limit is a **load option**, off by default. `anvil_load_ex(path, &opts)` and `anvil_load_buffer_ex(source, length, &opts)` take an
`anvil_load_options` (`anvil_types.h`): `size` is the caller's `sizeof`, and `max_expanded_nodes` is the limit; `0`, a `NULL` options pointer
or a `size` that ends before the member mean no limit. (The other member, `includes`, is in §7.) Without a limit the resolver does no extra work. A document over the limit fails to load with `ANVL_ERR_RESOLVER_EXPANSION_LIMIT` (4055, public category
`ANVIL_ERR_RESOLVE`, "The document expands to more values than the load option allows"), and nothing but the error is reported. A
vtable caller uses `Anvil.load_ex` and `Anvil.load_buffer_ex`. Value fragments take no option: they hold no `$` reference, so their size is
the size of the text.

**The expanded size** is the number of value nodes a walker visits when every `$` reference is replaced by a copy of the value it
refers to and every statement with a base holds a copy of the fields it inherits. It is a sum over the document (the root document
and every included document), one term per top-level statement, and the terms are:

- a scalar (a number, a string, a boolean, `null`, a blob) counts 1;
- an array, a tuple or an object counts 1 plus the sizes of its elements or of the values of its fields. Field names and statements
  are not values and count nothing, so `a := { x := 1; y := [1, 2]; };` is 5 (the object, `1`, the array, `1`, `2`);
- a `$` reference counts as the value it refers to, at the end of its chain of references: **the reference itself counts nothing
  extra**. With `a := [1, 2]; b := $a;` the size of `b` is 3. A reference with nothing behind it (a missing name, a plain chain
  cycle) counts 1, as a `null` leaf;
- a statement with a base counts as the object it would be if the inherited fields were written into it: its own fields, and each
  inherited field that it does not override, once. A field that is a reference counts as that reference does.

*Why a reference is its target.* The budget exists to bound the work of a walker that follows references. A walker that follows a
reference arrives at the target's value, and that value is what it visits. Counting the reference as well would make the size depend on
whether a value is written inline or through a name (`x := $a` against `x := [1, 2]`). With "a reference is its target" the two
spellings have the same size, which is what "expanded" means. Counting only the references, or only the containers, would not bound
the walk.

*Counting is not walking.* The size is computed by counting over the graph of top-level statements, each statement's total
computed once, so the cost is the size of the document plus the number of members its statements have, inherited ones included, however large the expansion. The sizes
are 64-bit and **saturate** at 18446744073709551615 (2^64 - 1): a size of 2^64 - 1 or more is "saturated", and a saturated size is over every
limit, including 18446744073709551615 itself. Every port reproduces the count exactly.

*Where it is reported.* The statements are taken in source order, the root document first and then its includes in load order, and
a running total of their sizes is kept. The error is at the first statement that takes the running total over the limit (the line and
column of its name, in the document that holds it, so `source` names an included document when it is there). It is not reported
at a `$`: the size belongs to the whole document, and a statement is the smallest place that is the same in every
implementation. The limit is checked after the reference cycle check, so a document that is both cyclic and over the limit is refused
with 4054: a cycle has no finite expansion, so its size means nothing, and 4054 names the cause where 4055 would only name the symptom.

```anvl
#!aml
w0 := { a := 1; };
w1 := { and := [ $w0, $w0 ]; };
w2 := { and := [ $w1, $w1 ]; };
where := $w2;
```

`w0` is 2, `w1` is 6, `w2` is 14 and `where` is 14, so the size is 36: it loads with `max_expanded_nodes = 36` and is refused with 35 or less, at line 5 (`where`). Loaded without the option it always loads.

## 5. Attributes

`@[key]` (a flag) or `@[key=value]` (comma-separated, mix freely) attach to *any* statement, at
any nesting depth, in AML:

```anvl
#!aml
server @[env=production, active] := {
   host := localhost;
};
```

Attributes are AML-only — AMP forbids them entirely (see §11). Module-level attributes (in the
document header, before any statements) use the identical `@[...]` syntax and are read the same
way through the public API (`anvil_document_get_attribute*` vs. `anvil_statement_get_attribute*`).

**Whitespace inside an attribute list is free.** Spaces, tabs and newlines are all allowed
anywhere between the tokens of an attribute list, so a multi-line list is valid, and splitting one
over several lines is purely a matter of style:

```anvl
ticket @[
   type=bug,
   status="open"
] {
   title := "Login fails";
};
```

An attribute's value never includes the whitespace around it: in `@[status="open" ]` the value is
`"open"`, and in `@[type=bug ,` it is `bug`. This is the opposite of the one place a newline *is*
significant, a statement's `;`, which must stay on its value's line (§3).

**Attribute rules.** (Formal grammar: `anvl.ebnf`, constraints C07 and C08.)

- A key may appear once per statement, and once across the module header's attribute blocks. A repeat is
  `ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY` (4013), reported at the repeated key (category `ANVIL_ERR_SYNTAX` on a
  statement, `ANVIL_ERR_HEADER` in the module header).
- A key must be an identifier, and not a keyword or reserved word (§3): `@[include]`, `@[true]` and `@[null=1]` are
  `ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD` (4004). A key that is not an identifier (`@[1a]`) is
  `ANVL_ERR_PARSER_INVALID_ATTRIBUTE` (4012).
- A value is a single scalar: `null`, a bool, a number, a quoted string or a bare word. Quoting is never required:
  `@[env=production]` and `@[env="production"]` are both valid, and the first reads as the bare word `production`.
  Anything else is refused. A value that starts with `[`, `(` or `{` (an array, tuple or object) or with a
  backtick or `@` (a blob, tagged or not) is `ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE` (2006), at the value,
  wherever a `,` or `]` falls: `@[k={a}]`, `@[k=(1)]`, `@[k=[x]]` and `@[k=@t`z`]` are all 2006. A blob is refused
  because attributes are metadata about a statement and must stay small; anything as large as a blob belongs in
  the statement's value (`x @[a=1] := @t`z`;`). A quoted string may hold any of those characters
  (`@[k="{a}"]`). A `$` reference is refused too (2009). The writer and the builder refuse the same values
  (`ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE`).
- `@[]` is `ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK` (2008).
- **A value is raw text up to the next `,` or `]`.** The parser does not look inside it, so a missing comma after a value is not
  noticed: `@[k=1 b=2]` is **one** attribute, `k`, whose value is the text `1 b=2`, and not two. Comments are not skipped inside the
  value either (`@[k=a//b]` keeps `a//b`). Write the comma yourself; nothing catches one that is missing after a value.

- Two keys with no comma between them are `ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES` (3014), but only when the first is a flag,
  a key with no `=`: `@[a b]` and `@[k b=2]` are 3014. After a value there is nothing to detect (the bullet above).
- An `@` that does not open `@[` is `ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK` (4011).
- Module attributes must come before the first statement; `@[...]` on its own line after a statement is
  `ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES` (3015).

**A based statement inherits its base's attributes** (§6). Its attributes are those it writes, in the order written, then every
attribute of the base whose key it does not write, in the base's order. Keys are compared by name only: a flag and a valued
attribute with the same key are the same key. In a chain the nearest statement that writes a key wins. To hide an inherited
attribute, write the key with `null` (`@[k=null]`): it is then the statement's own attribute with the value null. A statement with
no attribute block has its base's attributes. Module attributes, a field's attributes (they travel with the field; an override
replaces both) and `$` references pass nothing on. A reader reports, for each attribute, whether the statement writes it or, if
not, which statement does (`anvil_statement_get_attribute_from`). The writer and the builder write what you give them: a program
that copies a loaded statement writes only its own attributes, or every child gets a copy of its base's.

<!-- example: setup inherited -->
```anvl
#!aml
a @[k=1, p] := { x := 1; };
b : a @[k=2, q] := { y := 2; };
c : b @[r] := { z := 3; };
```

`c` has `r`, then `k` (2) and `q` from `b`, then `p` from `a`.

The attribute below is one attribute, `k`, with the value `1 b=2`:

<!-- example: setup rawattr -->
```anvl
#!aml
x @[k=1 b=2] := 1;
```

<!-- example: uses rawattr -->
```js
console.log(doc.statement('x').attributes.length);
console.log(doc.statement('x').findAttribute('k').value);
```

<!-- example: output -->
```
1
1 b=2
```

## 6. Inheritance

A statement can declare a base with `: base`, merging the base's own fields and attributes (§5) into its own:

```anvl
#!aml
base := {
   x := 1;
};
derived : base := {
   y := 2;
};
```

`derived` ends up with both `x` (inherited) and `y` (its own) — fields are merged by aliasing the
ancestor's real field objects, not by copying them, and a closer override always wins over a
farther one in a transitive chain (`c : b : a`). Inheriting from an anonymous block (`name { ... };`) is a hard error, and an inheritance
cycle is rejected — both checked before any merge happens.

A base must be an **assignment-form object statement**, `name := { ... }`. A base whose value is a scalar, array,
tuple, string, blob or bare word is an error, and so is a `$` reference, even one that points at an object
(`ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT`, 4020, which has two sources, below). A base that doesn't exist is 4051, an inheritance
cycle 4050, and a base declared in the block form `name { ... }` is 4052 (an anonymous block cannot be inherited; see §3).
A top-level `name { ... }` statement can still *have* a base: `d : b { ... }` is fine, but that `d` is itself an
anonymous block and so can't be a base in turn.

**4020 has two sources**, with one code and name but not one category or place. The **parser** reports it as a syntax error
(`ANVIL_ERR_SYNTAX`, category 4) at the first byte of the value, when a based statement's value is not an object
(`b : a := 1;`), before any base is looked up. The **resolver** reports it as a resolve error (`ANVIL_ERR_RESOLVE`, category 5) at
the base name, when the base it found is not an object (`a := 1; b : a := { y := 2; };`). A program that branches on the
category sees both, so match on the code and read the position from the error.

<!-- example: error 4020 -->
```anvl
#!aml
a := { x := 1; };
b : a := 1;
```

<!-- example: error 4020 -->
```anvl
#!aml
a := 1;
b : a := { y := 2; };
```

**Only a top-level statement may have a base.** A base (`: base`) on any statement nested inside an object, in
either form and at any depth, is `ANVL_ERR_PARSER_NESTED_BASE` (4022, "Only a top-level statement can have a
base"), reported at the base name. It wins over 4051, 4020 and 4052, so a nested base is 4022 whether or not its
name exists or is a usable base. A `:` with no name after it in a nested statement is still 2001.

<!-- example: error 4022 -->
```anvl
#!aml
base := { x := 1; };
outer := {
   inner : base := { y := 2; };
};
```

The writer and builder refuse the same thing with `ANVIL_WRITER_ERR_NESTED_BASE` (23; §12): the writer at
`statement` / `statement_block`, and the builder at once at `set_base`, not when the document is written.

## 7. Includes

<!-- example: fragment names a file that is not part of the example -->
```anvl
include "path/to/file.anvl";
```

One quoted path per include, no aliasing and no namespaces — an included document's statements
merge flat into the including document's own namespace. A name collision between an include and
the including document (or between two includes) is a hard error, not a silent override. Diamond
includes (the same file reached via two different paths, however each is spelled) are loaded once
and shared, by file, not by content: distinct files are distinct documents even when their bytes are
identical; include cycles are rejected. `$identifier` VarRefs (§4) resolve across the whole
merged include graph, not just within one file.

Two rules about the include path. An `include` that names a **directory** is `ANVL_ERR_INCLUDE_FILE_NOT_FOUND` (4204)
(since v0.13.0-rc; it used to load as an empty document). And a cycle is found however the path is spelled (since
v0.15.0-rc): `a.anvl`, `./a.anvl`, `d/../a.anvl`, an absolute path and a symbolic or hard link to the same file are one
document, so a document that includes itself by any of these spellings is `ANVL_ERR_INCLUDE_CYCLIC` (4206).

**`include` comes first.** The module header holds, in order, the shebang, then `include` declarations and module
attributes; the first statement ends it. An `include` after any statement is
`ANVL_ERR_INCLUDE_NOT_FIRST` (4201), reported at the line and column where the word `include` starts (category
`ANVIL_ERR_SYNTAX`, or `ANVIL_ERR_HEADER` when only header lines precede it). A second `#!` after an opening shebang,
wherever it is, is `ANVL_ERR_PARSER_MULTIPLE_SHEBANG` (2004); a `#!` that comes after a comment or
statement, when no shebang opened the document, is `ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS` (2005).

**Whether a load follows includes** (a breaking change: memory text used to follow them) depends on how its text reached the reader:

| Load | Includes by default |
|---|---|
| by path: `anvil_load`, `anvil_load_ex` | followed |
| text in memory: `anvil_load_buffer`, `anvil_load_buffer_ex` (a schema or type registry loaded from text is loaded this way) | refused |

An include path can name any file the process can read, and a document may be able to show what it read, or whether a
file exists, in the errors it causes. Text in memory often comes from outside the program, so it refuses includes unless the
caller allows them. The caller chooses for one load with `anvil_load_options.includes`: `ANVIL_INCLUDES_DEFAULT` (0, so a
zeroed struct or a `size` that ends before the member), `ANVIL_INCLUDES_REFUSE` (1) or `ANVIL_INCLUDES_FOLLOW` (2); any other
value refuses. **Do not load a file you do not trust with includes followed.** This is the C library's rule from v0.15.0-rc:
anvil.js and the .NET and Python downloads still follow includes in text loaded from memory (anvil.js has a
`refuseIncludes` option that you have to turn on).

A refused include is `ANVL_ERR_INCLUDE_REFUSED` (4207, category `ANVIL_ERR_HEADER`), reported at the word `include`, and
nothing after the word is read: no file is opened or looked up, so the result is the same whether the named file exists or
not. Memory text that follows includes resolves a relative path against the working directory of the process. A value
fragment holds no include. The rules are in section 6.8 of the ANVL Language Specification.

```c
const char *text = "x := 1;"; // text you trust
anvil_load_options opts = {.size = sizeof opts, .includes = ANVIL_INCLUDES_FOLLOW};
anvil_document doc = anvil_load_buffer_ex(text, strlen(text), &opts);
anvil_dispose(doc);
```

**Include readers.** A caller can give one load its own way to included files: `anvil_load_options.reader`, a function
`bool (*)(void *user, const char *path, size_t path_length, const char **bytes, size_t *length)`, and `reader_user`,
passed back to it. The reader is then the only way the load reaches a file. It is given paths relative to the root
document (as written in the root; joined by the include rule in an included document; a path that starts with `/` as
written), never the root's own path, and answers with the bytes or `false` for no such file. The library copies the
bytes; they need to stay valid only until the reader's next call or the end of the load. A path the reader refuses is
reported as a missing file is (4204). The reader is never called while includes are refused, and giving one does not
allow them. To a reader of your own a document's identity is its path with `.` and `..` collapsed.

**The folder reader** comes with the library: the files under one folder and nothing else. It refuses an absolute path,
a `..` that leads above the folder, a symbolic link that leads outside it, and anything that is not a regular file, all
as 4204. A hard link inside the folder to a file outside it cannot be told apart by its path and is served; keep the folder
free of hard links where that matters. A file reached by two spellings is one document. One handle may serve concurrent loads. POSIX only.

<!-- example: fragment uses a folder and a file that are not part of the example -->
```c
anvil_folder_reader folder = anvil_folder_reader_new("config");
anvil_load_options opts = {.size = sizeof opts, .includes = ANVIL_INCLUDES_FOLLOW,
                           .reader = anvil_folder_reader_read, .reader_user = folder};
anvil_document doc = anvil_load_buffer_ex(text, length, &opts);
anvil_folder_reader_dispose(folder);
```

**The shebang comes first.** When a document has a shebang, it is the first thing in the file; only white space may
precede it. A comment before it is 2005, the same as a statement before it (message: "Shebang must come first; put
comments after it"). Header comments (a licence, a copyright line, an author, a date, a description) go after the shebang:

```anvl
#!aml
// Copyright (c) 2026 Example Co.
// Settings for the build service.
/* author: A. Writer, 2026-12-21 */
name := "build";
```

A comment before the shebang is refused:

<!-- example: error 2005 -->
```anvl
// Copyright (c) 2026 Example Co.
#!aml
name := "build";
```

A file with no shebang at all may start with comments; its dialect then comes from the file's extension (above).

The header scan reads the word `include` at the start of a document as an include declaration, so `include := 1;` before any
statement is `ANVL_ERR_PARSER_UNEXPECTED_TOKEN` (3100), at the byte after `include`. It is not 4003 and not 4201. As an object
field name it is 4003 (a keyword), and as a statement name after the first statement it is 4201.

<!-- example: error 3100 -->
```anvl
#!aml
include := 1;
```

## 8. Weak Typing (the Default)

Nothing in §3–§7 requires a value to declare its shape. A document that never needs more than
"here's some structured data" never has to think about types at all — that's the default, and it
never changes for anyone who doesn't opt into more.

## 9. The Opt-In Type System

Layered on top of the weak-typing default: name a reusable, constrained shape once
(`VIN := { type := String; size := 17; };`, in a document carrying the `@[types]` module
attribute), then reference it — `type := types.VIN;` — from anywhere that includes the file
defining it. Full reference, including the native primitive vocabulary, enums, and cross-file
resolution: [`types-reference.md`](types-reference.md).

## 10. Schema

AnvilSchema validates a *data* document's shape against declared, type-annotated fields,
building on the type system above. Implemented: `@[schema]` loading; required-field presence;
type-kind validation; nested `Object` and `Array` shapes (`fields`, `items`, `min_items`,
`max_items`) with full-path violations; `nullable`, `integer`, `format` and the `Blob` primitive
with `tag`; exact `size`/`min`/`max`/`values` checking (inherited from a resolved `types.X` custom
type when a field doesn't declare its own); validation of a bare object value; load diagnostics;
and read-back introspection with extension keys. Every violation is collected in one pass rather
than fail-fast. For why it's designed the way it is (same parser, zero new grammar, not a bolt-on
the way XSD/XSLT or JSON Schema are) and a worked example, see
[`schema/README.md`](schema/README.md). Full technical design record:
[`notes/native-schema.md`](../notes/native-schema.md).

## 11. AMP's Restrictions

AMP forbids objects, attributes, inheritance, and includes outright — rejected at parse time, no
separate runtime guard layer. AMP exists for structured messaging/transport, where the sender and
receiver already agree on shape out of band; the restrictions keep the wire format flat, keep the
parser's own security property (§1) simple to reason about, and make AMP equally at home on any
transport, including connectionless ones like UDP, since there's no session-level state a stricter
grammar would otherwise need.

Every refusal, with the code the parser reports (only the first error of a document is reported; formal grammar: `anvl.ebnf`,
constraint C26):

| Refused | Code |
|---|---|
| a module attribute block, or a statement attribute block | 3100 `ANVL_ERR_PARSER_UNEXPECTED_TOKEN` |
| a base clause (`x : b := ...`) | 3100 |
| the block form `x { ... };` | 3100 |
| an object as a statement's value (`x := { ... };`) | 3100 |
| a `$` reference, as a statement's value or as an element | 3100 |
| an object, array or tuple as an element of an array or tuple (`[ { ... } ]`, `[[1]]`, `[(1, 2)]`) | 4401 `ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR` |
| `include` in the header | 4202 `ANVL_ERR_INCLUDE_AMP_FORBIDDEN` |
| `include` after the first statement | 4003 `ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD` (a keyword, as in AML) |

What AMP keeps: scalars (a string, a blob, a bare word, a number, a bool or `null`), flat arrays and tuples of scalars (the same
minimum counts, trailing commas allowed), comments, CR and LF, and the value-fragment form. The lexical rules are AML's. A file
named `*.amp` with no shebang is AMP.

## 12. Errors

A failed operation reports two things. The **category** is one of a small set of stable values, the coarse phase
that failed. The **specific code** is the exact reason (see "Specific error codes" below). Both are stable public API.

| Category | Meaning |
|---|---|
| `ANVIL_ERR_IO` | Couldn't read the source at all |
| `ANVIL_ERR_HEADER` | Shebang/include/attribute header scan failed |
| `ANVIL_ERR_INCLUDE` | Include graph loading failed |
| `ANVIL_ERR_SYNTAX` | Body/grammar error |
| `ANVIL_ERR_RESOLVE` | Identifier/base/inheritance resolution failed |
| `ANVIL_ERR_MEMORY` | Allocation failure |
| `ANVIL_ERR_INVALID_ARGUMENT` | Bad call into the API itself |

A failed `anvil_load`/`anvil_load_buffer` still returns a real, non-NULL document handle
(`anvil_has_errors`/`anvil_get_error` report the failure) — `NULL` is reserved for the one truly
foundational case, the handle itself failing to allocate. Where available, `anvil_document_get_error`
gives a richer detail object (message text, line, column, specific code and name) beyond the stable category alone.

### Specific error codes

The categories above say which phase failed. Underneath, the reader records one specific code per reason. The codes are
public and stable (`anvl_err_code`, declared in `include/anvil_error_codes.h`, which `anvil_types.h` includes), so a
caller can compare against `ANVL_ERR_*` and a binding can mirror the table.

Each code's position and the input that triggers it are the constraints of [`anvl.ebnf`](../spec/grammar/anvl.ebnf).

**Stability rule.** A code that has shipped keeps its number for ever. It is never renumbered, never reused for another
reason and never removed. New codes are only appended, inside the range of their category (100x file I/O, 2xxx to 3xxx
parsing, 4xxx semantic and resolver, 41xx vars, 42xx include, 43xx import, 44xx AMP, 45xx serializer, 46xx schema, 47xx
AnvilScript functions, 50xx lexer, 51xx AnvilScript, 70xx memory, 90xx generic). A code may be reserved (declared, but no
input produces it); it stays declared. A committed table of every number and name is checked by the test suite, so a
change to one fails the build. The category above is separate and equally stable.

**Reading the code and the name.** Get the error from a failed document, then ask it:

- Flat calls: `anvil_error_get_code(error)` returns the `anvl_err_code` value, for example 4054, or `ANVL_ERR_NONE` (0)
  when no specific reason was recorded. `anvil_error_get_name(error, buf, buflen)` copies the symbolic name, exactly the
  enum identifier, for example `ANVL_ERR_RESOLVER_REFERENCE_CYCLE` (`"ANVL_ERR_NONE"` when there is no code). The name
  follows the buffer convention of `anvil_error_get_message`: it always returns the full length of the name, copies at
  most `buflen - 1` bytes and NUL-terminates, and writes nothing when `buf` is `NULL` or `buflen` is 0. A `NULL` error
  gives `ANVL_ERR_NONE`, an empty string and a length of 0.
- Vtable: `Error.get_code` and `Error.get_name`, the same functions, appended after `get_source` in `anvil_error_i`.
- anvil.js: `lastError().code` and `lastError().name`.

The other bindings do not expose the code yet.

The codes below were made specific for the grammar rules in §3 to §7 (a rejected input keeps its category and place; only
the code is sharper). The three IO codes are a behaviour change in v0.13.0-rc: a file that cannot be loaded used to report
code 0 and an empty message; the category is unchanged. The names were spelled `ANVL_ERR_FILE_READ`, `ANVL_ERR_FILE_NOT_FOUND` and `ANVL_ERR_FILE_INVALID_PATH` until v0.13.1-rc, which changed them to the identifiers below (the codes did not change), so every error name now equals its identifier:

| Code | Name | Reported for |
|---|---|---|
| 1001 | `ANVL_ERR_IO_FILE_READ` | loading a path that is a directory, or a file that cannot be read (category `ANVIL_ERR_IO`) |
| 1002 | `ANVL_ERR_IO_FILE_NOT_FOUND` | loading a path that does not exist (category `ANVIL_ERR_IO`) |
| 1003 | `ANVL_ERR_IO_INVALID_PATH` | loading an empty path (category `ANVIL_ERR_IO`) |
| 2003 | `ANVL_ERR_PARSER_EXPECTED_VALUE` | a missing value after `:=`, including a line break right after it, or one that ends or is inside a comment there (§3) |
| 2004 | `ANVL_ERR_PARSER_MULTIPLE_SHEBANG` | a second `#!` after an opening shebang |
| 2005 | `ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS` | a `#!` that is not first: a comment or statement comes before it, with no opening shebang (put comments after the shebang) |
| 2006 | `ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE` | an attribute value that is an array, tuple, object or blob (starts with `[`, `(`, `{`, a backtick or `@`) |
| 2008 | `ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK` | `@[]` |
| 3001 | `ANVL_ERR_PARSER_EXPECTED_OBJECT_FIELD` | a missing field name in an object body |
| 3004 | `ANVL_ERR_PARSER_TRAILING_COMMA_IN_OBJECT` | a comma before `}` in an object body |
| 3014 | `ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES` | two attribute keys with no comma |
| 3015 | `ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES` | `@[...]` after a statement |
| 3100 | `ANVL_ERR_PARSER_UNEXPECTED_TOKEN` | a token that fits no rule where it stands: `include := 1;` before any statement (§7), or a construct AMP refuses (§11) |
| 4001 | `ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT` | a field repeated in one object |
| 4002 | `ANVL_ERR_PARSER_INVALID_KEY_IN_OBJECT` | a token that cannot be a field name in an object body |
| 4003 | `ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD` | a keyword as a statement name, object field or base |
| 4004 | `ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD` | a keyword as an attribute key |
| 4007 | `ANVL_ERR_PARSER_EMPTY_TUPLE_ELEMENT` | an empty tuple element, `(1,,2)` or `(,1)` |
| 4011 | `ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK` | an `@` that does not open `@[` |
| 4012 | `ANVL_ERR_PARSER_INVALID_ATTRIBUTE` | an attribute key that is not an identifier |
| 4013 | `ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY` | an attribute key repeated on a statement or in the module header |
| 4016 | `ANVL_ERR_PARSER_UNTERMINATED_COMMENT` | a `/*` that is never closed: at the opener in the body, at the end of the file (category `ANVIL_ERR_HEADER`) in the header; between `:=` and the value, one that runs past the line is 2003 (4020 after a base) |
| 4017 | `ANVL_ERR_PARSER_UNTERMINATED_STATEMENT` | a statement that is not followed by `;` on the value's line, including a missing last `;` in an object and a comment glued to a bare word or number |
| 4019 | `ANVL_ERR_PARSER_INVALID_BLOB_TAG` | `@` followed by a byte that cannot start a tag, such as a backtick: `` @`x` `` is not an untagged blob |
| 4020 | `ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT` | a based statement whose value is not an object (category `ANVIL_ERR_SYNTAX`, at the value), or a base that is not an object (category `ANVIL_ERR_RESOLVE`, at the base name); §6 |
| 4022 | `ANVL_ERR_PARSER_NESTED_BASE` | a base on a statement nested inside an object, in either form and at any depth; wins over 4051, 4020 and 4052 |
| 4023 | `ANVL_ERR_PARSER_NESTING_TOO_DEEP` | arrays, tuples and objects nested more than 256 levels (`ANVIL_BUILDER_MAX_DEPTH`), at the opening bracket of level 257; a reader limit, not a grammar rule |
| 4053 | `ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER` | a top-level name repeated (including across includes) |
| 4054 | `ANVL_ERR_RESOLVER_REFERENCE_CYCLE` | a `$` reference that leads back to a value that contains it (category `ANVIL_ERR_RESOLVE`; §4) |
| 4055 | `ANVL_ERR_RESOLVER_EXPANSION_LIMIT` | a document whose fully expanded size is over the `max_expanded_nodes` load option; only a load that sets the option can report it, and a cycle (4054) wins over it (category `ANVIL_ERR_RESOLVE`; §4) |
| 4201 | `ANVL_ERR_INCLUDE_NOT_FIRST` | `include` after a statement |
| 4204 | `ANVL_ERR_INCLUDE_FILE_NOT_FOUND` | an `include` of a file that does not exist, or of a directory |
| 4202 | `ANVL_ERR_INCLUDE_AMP_FORBIDDEN` | `include` in an AMP document (§11) |
| 4206 | `ANVL_ERR_INCLUDE_CYCLIC` | an include cycle, however the path is spelled (§7) |
| 4207 | `ANVL_ERR_INCLUDE_REFUSED` | `include` in a load that refuses includes: text in memory by default, or by the `includes` load option (§7) |
| 4401 | `ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR` | an AMP array or tuple element that is not a scalar (§11) |
| 5001 | `ANVL_ERR_PARSER_UNEXPECTED_CHAR` | a control character where a token belongs |

**Reserved, never reported.** These codes are declared in `include/anvil_error_codes.h` and have names, but no input produces
them, so a consumer can't see one:

- 2007 `ANVL_ERR_PARSER_INVALID_IDENTIFIER`: an invalid attribute key is now 4012, and an empty block 2008.
- 4015 `ANVL_ERR_ANON_BLOCK_REDECLARATION` and 4203 `ANVL_ERR_INCLUDE_DUPLICATE_ALIAS`: the language defines no such
  rule (a block and a name repeated at the top level is 4053; includes have no aliases). They stay reserved and
  unused.
- 3011 and 4005 (synonyms of 4009, an empty array, and 3013, a one-element tuple) and 3016 (no input fits; a missing
  `:=` is 2002).
- The AnvilScript-only codes (4101-4105, 4305-4307, 4701-4703, 5101-5106), which need the AnvilScript build.
- Leftover codes that the AML reader never reaches: 4008, 4010, 4014, 4501, 5004, 5006, 5007, 5011, 5012, 9001 and
  9999. A later change may report them; until then each mistake they name is reported under another code, or accepted.

The full table, with the first conformance case that reaches each code, is in `notes/conformance-error-coverage.md`.

## 13. The Public API and Language Bindings

### This repo's own public C surface

Anvil Native exposes two equivalent ways to call into it:

- **`anvil_flat.h`** — plain function calls (`anvil_load`, `anvil_statement_get_value`,
  `anvil_document_get_statements`, ...). This is the primary, most-used surface.
- **`anvil_vtable.h`** — the same functions grouped into `const` struct-of-function-pointers
  (`Anvil.load`, `Statement.get_value`, `Document.get_statements`, ...), for a caller that prefers
  a vtable-style call convention. Every field is pointer-identical to its flat counterpart —
  there are never two implementations to keep in sync.

A reader sees how a statement is written: `anvil_statement_get_form` gives the assign form, the block form or an AnvilScript
kind, and `anvil_statement_get_base` the base name as written (empty when there is none), with `_get_base_span` and
`_get_base_position` for where it is written.

Every public handle (`anvil_document`, `anvil_statement`, `anvil_value`, `anvil_attribute`,
`anvil_type_registry`, `anvil_type_def`, ...) is opaque — never dereferenced by the caller, only
ever passed to an accessor function. The guiding design principle throughout: **primitives, not
policy** — Anvil Native's job is to expose correct, general-purpose primitives; how a particular
language binding's runtime paradigm (garbage collection, RAII, reference counting, ...) adapts
those primitives idiomatically is that binding's own problem to solve, not something the core
library bends its own contracts to accommodate.

The core parser/resolver is mandatory; the opt-in type system (`anvil_types.c`) ships as part of
ANVL proper alongside it. AnvilSchema (`anvil_schema.h`) is a separate, optional add-on built
entirely on the same public API, and so are the streaming writer and document builder
(`anvil_writer.h`, `anvil_builder.h`), which emit canonical AML and AMP.

**The writer and builder refuse what the reader refuses.** Anything either of them accepts loads back without error.
Their error codes (`anvil_writer_err_code` in `anvil_writer_types.h`) are their own set, and the first error is sticky.
These cover the grammar rules above:

| Code | Value | Refused |
|---|---|---|
| `ANVIL_WRITER_ERR_RESERVED_WORD` | 6 | a keyword as a statement name, base, object field or attribute key |
| `ANVIL_WRITER_ERR_DUPLICATE_NAME` | 15 | a top-level name declared twice (the reader's 4053) |
| `ANVIL_WRITER_ERR_DUPLICATE_FIELD` | 17 | a field name repeated in one object, at any depth (the reader's 4001) |
| `ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY` | 18 | an attribute key repeated on one statement, or in the module header (the reader's 4013) |
| `ANVIL_WRITER_ERR_INHERITANCE_CYCLE` | 19 | the builder's top-level statements' bases loop back (a statement based on itself, `a` on `b` on `a`; the reader's 4050) |
| `ANVIL_WRITER_ERR_MISSING_BASE` | 20 | the builder holds a base that names no top-level statement and the builder holds no `include` that could supply it (the reader's 4051) |
| `ANVIL_WRITER_ERR_BLOCK_REQUIRES_OBJECT` | 21 | a block-form statement, `name { ... };`, whose value is not an object |
| `ANVIL_WRITER_ERR_BASE_IS_BLOCK_FORM` | 22 | a base that names a block-form statement (the reader's 4052) |
| `ANVIL_WRITER_ERR_NESTED_BASE` | 23 | a base on a statement inside an object, at any depth; the writer refuses it at `statement` / `statement_block`, the builder at `set_base` (the reader's 4022) |
| `ANVIL_WRITER_ERR_REFERENCE_CYCLE` | 24 | the builder's `$` references lead back to a container that holds them (`s := { a := $s; };`, `a := [ $a ];`, two members that refer to each other; the reader's 4054). Checked when the builder is written or emitted, after the base checks |

**A double reads back as a double.** Since v0.15.0-rc the writer and the builder write a double with no fractional part
with `.0` (`1.0`, `1000000.0`, `-0.0`). Earlier releases of the C library wrote `1.0` as `1`, which reads back as an integer.

Codes 17 to 24 were appended (24 is the newest), so the existing values keep their numbers. The builder reports 19 and 20 when it is written or emitted; with any `include` a base that names nothing in the document is accepted, because the included file may declare it. The writer can't see names that an
`include` brings in, so a collision with an included name is found only when the document is read.

The same holds for reference cycles. The builder follows the members it holds, so it cannot see a cycle that is closed only through an `include` (it does not hold the included names), and the streaming writer (`anvil_writer_varref`) holds no document at all, so it writes `s := { a := $s; };` without complaint and the reader then refuses it with 4054. A reference to a scalar, a plain chain cycle (`a := $b; b := $a;`) and a name the builder does not hold are not refused.

### Bindings and ports

Two kinds of library read ANVL besides Anvil Native itself. A **binding** wraps this library through a language
bridge; a **port** is a complete implementation in one language and needs no native library. Parity across all of
them is owned by STANDARDS section 10 (the ledger, the matrix, the pins); the user-facing account is the site's
Bindings-and-Ports page.

| Name | Kind | Runtime | Status |
|---|---|---|---|
| `anvil.net` | binding | .NET 9 (C#, or any CLR language) | downloadable |
| `anvl-py-binding` | binding | CPython 3.11+ (`ctypes`; imports as `anvl_py_binding` from its next release) | downloadable (as `anvil-py`, imports `anvil`) |
| `anvl-java-binding` | binding | Java 25 (FFM) | not distributed |
| `anvil.js` | port | Node.js 18+ and browsers | downloadable |
| `anvil.py` | port | CPython 3.14+ (`import anvil`) | not distributed |
| `anvil.java` | port | Java 21+ (package `dev.badkraft.anvil`) | not distributed |
| `anvil.node`, `anvil.wasm` | binding | Node.js (N-API), browsers | retired; the v0.11.0-rc downloads stay |

Each binding builds on this library at a pinned version and wraps the public C API in its own
language's idiom. anvil.py and anvil.java have exactly the public API of the Python and Java bindings; anvil.js keeps the API of the retired Node.js binding. All of them read documents, statements and
attributes (raw and decoded values) and provide the type registry, schema validation, and the writer and builder.
Additional bindings can be added the same way, without requiring any change to Anvil Native itself.

## 14. Where to Go Next

- [`types-reference.md`](types-reference.md) — the full opt-in type system reference.
- [`schema/README.md`](schema/README.md) — AnvilSchema, why it exists and how it's built.
- [`getting-started.md`](getting-started.md) — loading a document, walking statements, reading
  values end to end.
- `notes/` (in the main repo, not user-facing) — design-thread records for anything still in
  progress; the most current source of "why," even ahead of this page.
