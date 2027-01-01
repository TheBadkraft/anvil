# Canonical and shortest ANVL spellings

For agents who write or review ANVL and want to know (a) the canonical readable layout, (b) the shortest correct spelling, and
(c) which rewrites are safe. Everything here traces to `anvl.ebnf` (production names, constraint C-numbers) or to a document run
through `anvil-dump` (parser of commit `f1eadcf`, dump format 2, AML build without ASL). Each outcome quoted below is what the
tool printed. A position is `line:column` as the dump prints it; the resolver errors 4050, 4051 and 4052 print `0:0` (category 5, the root as the source) in this tool. The other resolver errors
have a position: 4053 (duplicate top-level name) is at the repeated statement name, category 5 (across an include, in the
included document); a resolver 4020 (the base is not an object) is category 5 at the base name, while the syntax 4020
(`y:b:=1;`) is category 4 at the start of the value.

Changing the spelling of a document can change what the API reports. **Every rewrite below states the equivalence level it
keeps.** Pick the level first, then the spelling.

## 1. Equivalence levels

How a level was checked: both spellings were dumped and the dumps compared after removing the position fields (every
`*span=` field and `bytes=`).

### L1 - same tree

Same statements, kinds, names, bases, attributes, scalar `text` and typed values. Only spans differ.

Two fields are *verbatim source slices* and so change with any spelling change, even at L1: the `text=` of an ARRAY, TUPLE or
OBJECT value, and the `decl=` of an include. `anvil_value_get_text` returns that raw slice for a collection (the header calls it
"rarely what you want"), so a consumer that reads the text of a collection sees the whitespace and comments. **L1 here means
equal after removing spans and those two slices.** Whitespace inside `[...]`, `(...)` and `{...}` is therefore L1 for the
structure and values, and not byte-identical for the collection's own `text`.

| Rewrite | Example (A -> B) | Dump outcome |
|---|---|---|
| Remove optional whitespace and newlines between tokens | `x := 1;\ny := "s";\n` -> `x:=1;y:="s";` | both ok, same tree |
| Same, inside attribute blocks | `x @[ k = v , j ] := 1;` -> `x@[k=v,j]:=1;` | both ok, same tree |
| Same, in a base and block form (`S` after name/base/attrs, C31) | `y:={q:=1;};x : y @[k] {a:=1;};` -> `y:={q:=1;};x:y@[k]{a:=1;};` | both ok, same tree |
| Same, across a collection or object | `x := {\n a := 1;\n b := 2;\n};` -> `x:={a:=1;b:=2;};` | both ok, same tree (collection `text=` differs) |
| Newline or space inside a tuple or attribute list | `x := (1,\n 2);` -> `x:=(1,2);`; `x@[a=1,\n b=2]:=1;` -> `x@[a=1,b=2]:=1;` | both ok, same tree |
| Spaces or tabs before the `;` | `x := 1 ;` -> `x := 1;` | both ok, same tree |
| CRLF line ends | `x:=1;\r\ny:=2;\r\n` -> `x:=1;y:=2;` | both ok, same tree |
| Trailing whitespace at the end of the file | `x:=1;\n\n\n` -> `x:=1;` | both ok, same tree |
| Remove comments (where `S` is skipped, and not glued to a word, section 5) | `// top\nx := 1; // c\n/* b */ y := 2;\n` -> `x := 1;\ny := 2;\n` | both ok, same tree |
| Remove a comment after the last `;` | `x:=1;//end` -> `x:=1;` | both ok, same tree |
| Remove a comment between elements | `x := [1, /*c*/ 2];` -> `x := [1, 2];` | both ok, same tree (collection `text=` differs) |
| Remove a comment after a string element | `x := ["a" /*c*/, "b"];` -> `x := ["a", "b"];` | both ok, same tree (collection `text=` differs) |
| Remove a comment inside an attribute block (not inside the raw value) | `x @[ /*c*/ k /*d*/ = v ] := 1;` -> `x@[k=v]:=1;` | both ok, same tree |
| Remove a trailing comma in an array or tuple | `x := [1, 2,];` -> `x := [1, 2];`; `x := (1, 2,);` -> `x := (1, 2);` | both ok, same tree (collection `text=` differs) |
| Drop the LF after the shebang | `#!aml\nx:=1;` -> `#!amlx:=1;` | both ok, same tree |
| Drop the shebang when the file or buffer is read as AML anyway (C04) | `#!aml\nx:=1;` -> `x:=1;` | both ok, same tree, dialect AML |
| Spacing and comments inside `include` | `include "inc.anvl";\nx:=1;` -> `include"inc.anvl";x:=1;`; `include  /*c*/  "inc.anvl"  ;x:=1;` | all ok, same tree (the include's `decl=` slice differs) |
| Header attribute blocks on one line, or merged | `@[a=1]\nx:=1;` -> `@[a=1]x:=1;`; `@[doc]@[version=2]x:=1;` -> `@[doc,version=2]x:=1;` | both ok, same tree |
| Blob: no space around the tag | `x := @t\`a b\`;` -> `x:=@t\`a b\`;` | both ok, same tree |
| Counted blob <-> plain blob with the same tag and bytes (no backtick in the content; C40) | `x:=@t#3\`a b\`;` -> `x:=@t\`a b\`;` | both ok, same tree (`bytes=` identical; spans shift, and columns later on the blob's own line differ by the length of `#N`) |

Two things I expected to be L1 and are not unconditional: whitespace removal changes the raw `text=` of collections and includes
(stated above), and a comment removal is only L1 where the comment is a real comment, not text glued to a number or bare word
(section 5).

Drop the shebang only if the reader will pick AML anyway. Dialect is the shebang, else the file extension (`.amp`, `.asl`;
exact, case-sensitive), else AML (C04). An AMP document needs its `#!amp` unless it is a `.amp` file. A `.asl` file never
drops its shebang: without one the file is ASL, and a build without AnvilScript refuses it with 2012 at 1:1 (C27), so an AML
document in a `.asl` file keeps its `#!aml`.

### L2 - same typed value, different text

The typed value (kind and number, or decoded string) is the same, but the text the API exposes is not. `anvil_value_get_text`,
`anvil_value_get_bytes` and the dump's `text=` show what was written, so this is **not free**: a consumer that compares or
displays the text sees the change.

| Rewrite | Dump outcome |
|---|---|
| `1.50` -> `1.5` | `text="1.50"` vs `text="1.5"`; both `kind=float f64=0x3ff8000000000000` |
| `1E3` -> `1e3` | `text` differs; both `kind=float f64=0x408f400000000000` |
| `1e+3` -> `1e3` | `text` differs; same `f64` |
| `1e-7` -> `1e-07` (the writer's spelling, section 2 rule 8) | `text` differs; both `kind=float f64=0x3e7ad7f29abcaf48` |
| `007` -> `7` | `text="007"` vs `"7"`; both `kind=integer i64=7` |
| `-0` -> `0` | `text` differs; both `kind=integer i64=0` |
| String escape written as `\t` (backslash, t) -> a raw TAB byte | `text` differs (the escape is kept as written); `decoded="a<TAB>b"` for both. `\n`, `\r`, `\\`, `\"` behave the same way |
| An unknown escape such as `\q` is **not** decoded | `text="a\qb"` and `decoded="a\qb"`: the backslash stays. Rewriting `\q` -> `q` changes the decoded string, so it is L3 |

**Not L2, although it looks like it:** `1e3` -> `1000` and `1.0` -> `1` change the numeric *kind* (`kind=float f64=...` becomes
`kind=integer i64=...`). Those are L3.

### L3 - different kind or meaning (only the author may choose these)

| Rewrite | What the dump shows |
|---|---|
| Quoted string <-> bare word: `x:="abc";` / `x:=abc;` | `type=STRING` vs `type=BARE`. **Convention (owner): prefer bare; quote only when required (section 5).** The kind is what the API reports (`anvil_value_get_type`, `ValueType` in the bindings) |
| `"1"` <-> `1`, `"true"` <-> `true`, `"null"` <-> `null` | STRING vs NUMERIC, BOOL, NULL |
| Block form <-> assign form: `a{x:=1;};` / `a:={x:=1;};` | `stmt kind=OBJECT_BLOCK` vs `kind=ASSIGN`. The block form is read-only and **cannot be a base**: `a{x:=1;};b:a:={y:=2;};` is **4052** `ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS`, while `a:={x:=1;};b:a:={y:=2;};` is ok. A `$a` reference to a block-form statement still resolves (`a{x:=1;};c:=$a;` is ok, `public=OBJECT`). A block-form statement may itself have a base (`a:={x:=1;};b:a{y:=2;};` is ok). Owner ruling (O18): a block-form statement is anonymous and read-only, and inheriting implies its properties may be overridden, so it cannot be a base; `c:=$a;` is assignment, not inheritance, and makes `c` a read-only reference to `a` |
| Array <-> tuple: `[1,2]` / `(1,2)` | `type=ARRAY` vs `type=TUPLE`. Counts also differ at the edges: `[1]` is ok, `(1)` is 3013 |
| Attribute flag <-> `k=true`: `x@[k]:=1;` / `x@[k=true]:=1;` | `attr key="k" raw="" flag=1` vs `raw="true" flag=0` with a BOOL value. `x@[k=]:=1;` is also a flag; `x@[k="true"]:=1;` is a STRING |
| `null` <-> absent: `x:=null;y:=1;` / `y:=1;` | `x` is a statement with `type=NULL`; in the other document it does not exist. **Convention (owner): write an optional property as `name := null;`; never drop it. An explicit null tells the reader the property exists (section 5).** |
| `1e3` <-> `1000`, `1.0` <-> `1` | `kind=float` vs `kind=integer` |
| Changing a bare word's characters, or an escape `\q` -> `q` | different `text` and `decoded` |

## 2. Canonical readable form

The layout the Native writer emits (`src/writer/writer.c`); the builder drives the same writer, so it emits the same text. The
writer has **no layout options**: indentation is 3 spaces per level (`INDENT_WIDTH`), and what follows is the default and only
layout. Rules:

1. The document starts with `#!aml` (or `#!amp`), LF, and one blank line.
2. Header: each `include "path";` on its own line, **then** each module attribute **in its own block** (`@[k=v]`, one per
   line). If the header is not empty, one blank line follows it.
3. A statement is `name`, then ` : base` if any, then ` @[a=1, b, c="v w"]` if any (attributes joined with `, `; only the
   attributes the statement writes, never those it inherits from its base, Part I 9.1), then
   ` := `, then the value, then `;` and LF. The block form is `name`, attributes, then ` {` ... `}` with no `:=`.
4. Indent: 3 spaces times the nesting depth, before every statement and before the closing `}`.
5. Object: `{` LF, one statement per line at depth+1, then `}` at the statement's indent. An object is never written on one line.
6. Array or tuple: `[a, b, c]` and `(a, b)`, elements separated by `, `, never a trailing comma. **Once an object element is
   written**, every later element goes on its own line at depth+1, and the closer goes on its own line at the statement's indent
   (corpus: `a := [1, 2,\n   {\n      x := 1;\n   },\n   3,\n   "y"\n];`). An array whose first element is an object starts with
   `[` LF.
7. `anvil_writer_string` writes a string in double quotes with exactly these escapes: `\"`, `\\`, `\n`, `\t`, `\r`. Every other byte (UTF-8
   included) is written as is. Tagged blobs are `@tag` + backtick + bytes + backtick; untagged blobs are a bare backtick pair.
   Content that holds a backtick needs the counted form, `@tag#N` + backtick + N bytes + backtick (`@#N` untagged; C40):
   `anvil_writer_blob` refuses such content and `anvil_writer_blob_counted` writes it. The builder is unchanged:
   `anvil_builder_blob` still refuses a backtick, so the builder emits only plain blobs. The schema writes an extra's blob
   in the counted form only when it holds a backtick. The canonical form is the plain blob whenever it can be.
   Varrefs are `$name`. (`anvil_writer_bare` writes a bare literal unquoted; the house convention prefers it where the text is a valid
   bare literal, section 5. The writer emits whatever the caller chose.)
8. Numbers: an integer is written in decimal. A double goes through `wg_format_double` (`src/writer/grammar.c:257`): `%.15g`,
   then 16, then 17 digits, the first that reads back to the same double. So `0.3` is `0.3`, `0.1+0.2` is
   `0.30000000000000004`, and large or small ones use C's exponent form (`1e+15`, `1e-05`, `1e+21`, `1e+308`,
   `9.223372036854776e+18`). The exponent always has a sign and at least two digits: `1e-07`, `5e-05`, `1e+21`, never
   `1e-7` or `1e21`. A hand-written `1e-7` is the same double (L2).
   **An integral double keeps `.0`** when the `%g` text has no `.` and no exponent: `1.0`, `10.0`,
   `100.0`, `1000000.0`, `-1.0`, `-25000000000.0`, `9007199254740992.0`, and `-0.0` with its sign (writer fix W6,
   BR-2612-anvl-writer-001, merged in 25d3915). NaN and the infinities are refused. (Corpus:
   `conformance/cases/writer/scalars/double_*.wscript.dump`, `conformance/cases/writer/blockform/value_double.wscript.dump`.)
   The reader decides a number's kind from its spelling (`is_integral` = no `.` and no exponent, `anvil_types.h`), and every
   form above has a `.` or an exponent, so **a double written by the writer reads back as a double** (`-0.0`, `100.0`, `1e+21`
   and `9007199254740994.0` all read as `kind=float` with the same bits). A hand-written document should do the same: spell a
   double with a `.` or an exponent (`16.0`, not `16`, for a double field).
   A schema `values` list on a Numeric field or type compares by number, not by spelling, so `90`, `90.0` and `9e1` match one
   another and `-0` matches `0`. A non-numeric member is MALFORMED_CONSTRAINT and voids the list; String and enum `values`
   still compare text (BR-2612-anvl-schema-004, merged in 82ae941; corpus: `conformance/cases/schema/numeric/values_*`).
9. The order of the statements and of the attributes is whatever the caller emitted; the writer sorts nothing.

One representative document in this form (the example was dumped: `status ok`, 9 fields in `server` counting the 2 inherited
from `limits`, `$z0` resolved through the include, `notes` is `OBJECT_BLOCK`; `inc.anvl` in the same directory is `z0:=0;`):

```
#!aml

include "inc.anvl";
@[doc]
@[version=2]

limits := {
   max := 10;
   ratio := 0.5;
};
server : limits @[env=production, region="eu west"] := {
   host := example.org;
   tags := [a, "b\n", c];
   point := (1, 2);
   weights := [1.5, -2, 2.25];
   nested := [1,
      {
         k := true;
      },
      null
   ];
   key := @tag`raw bytes`;
   copy := $z0;
};
notes {
   about := "read-only block";
};
```

The pieces of this layout were also dumped from the writer's own corpus outputs (`conformance/cases/writer/...`): the array
with an object element, an array that begins with an object, include plus module attributes, attributes on a block-form
statement, and a block-form statement with a base. All parse ok. The document above was written from these rules, not by running
the writer.

The quotes that remain are required (section 5): `"eu west"` and `"read-only block"` contain a space, and `"b\n"` needs an escape.
`host` and the first tag are bare (`type=BARE`); a dump of this document and of the same document with those two values quoted
differs only in `type=STRING` vs `type=BARE` on them.

A writer-emitted attribute value is raw text up to the next `,` or `]` outside double quotes. The writer quotes a value only
when the caller used `attribute_string`; with `anvil_writer_attribute` the value is emitted as given.

AMP documents use the same layout, restricted to what AMP has (`#!amp\n\na := 1;\nb := [1, 2];\nc := (1, "s");\n` parses ok).

## 3. Shortest form (minified)

**Verdict:** a document with every optional space, tab and newline removed parses. Whitespace is never *required* by the
grammar (`anvl.ebnf` header): the parser skips it at fixed places and tokens end at their own character class.

Rules:

1. **No whitespace is required anywhere.** The only separators are `;` and `,`.
2. **`;` ends every statement, including the last statement and every nested one.** `,` separates collection elements and
   attributes. Nothing else may stand in for them (`x:=1y:=2;` is 4017 at 1:7).
3. Comments are allowed only where `S` or `SV` is skipped (C31, C13): after a `;`, after a name, base or attribute block,
   between `[` `(` `,` and an element, after a string, blob or closer, in the header, and between `:=` and the value on the
   `:=` line (a `/* */` there must not hold a line break; a `//` there is always an error, as its LF comes before the value).
   Never after a number or bare word, never between a value and its `;`.
4. A one-line document may end with a `//` comment only as its **last item**: the comment runs to the next LF or EOF and swallows
   everything after it. `/* */` comments can be followed by more text.
5. The shebang is exactly five bytes (`#!aml`, `#!amp`); nothing has to follow it (`#!amlx:=1;` is the shebang then `x:=1;`).
6. In the header the order is includes first, then module attributes, and `include"x";` needs no space (`"` is not an
   identifier character). Merge module attributes: `@[a,b=2]` is the same tree as `@[a]@[b=2]`.
7. **Shortening changes spelling only** (whitespace, comments, trailing commas). It never removes a statement: a
   `name := null;` property stays (section 5).

The document of section 2, minified (287 bytes against 411; both dumped `status ok`, **same tree as the canonical form** at L1: the two dumps are equal after removing spans and the raw `text=` of collections and `decl=` of the include):

```
#!amlinclude"inc.anvl";@[doc]@[version=2]limits:={max:=10;ratio:=0.5;};server:limits@[env=production,region="eu west"]:={host:=example.org;tags:=[a,"b\n",c];point:=(1,2);weights:=[1.5,-2,2.25];nested:=[1,{k:=true;},null];key:=@tag`raw bytes`;copy:=$z0;};notes{about:="read-only block";};
```

The AMP form is the same: `#!ampa:=1;b:=[1,2];c:=(1,"s");` parses ok.

## 4. Hazards when compacting or hand-writing

All rows were run. "Silent" means the document still parses, but the data is not what was meant.

| # | Input | Outcome | Why |
|---|---|---|---|
| H1 | `x :=\n1;` | error **2003** at 1:5 (the LF) | The value must start on the `:=` line. Only spaces, tabs and comments are skipped after `:=`, all on the `:=` line (C13). `x:=\r1;` is 2003 at 1:4 |
| H2 | `x:=//c\n1;` | error **2003** at 1:7 (the LF) | A comment after `:=` is skipped, but a line comment ends at a LF and the value must start on the `:=` line (C13) |
| H3 | `x:=/*c*/1;` | ok: NUMERIC `1` | A block comment after `:=` is skipped. `x:=/*a\nb*/1;` is 2003 at 1:7 (the LF inside the comment) |
| H4 | `x:=1\n;` | error **4017** at 1:5 | A newline before `;` (C14). `x:=[1]\n;` and `x{a:=1;}\n;` are the same |
| H5 | `x:=1/*c*/;` | error **4017** at 1:6 | A comment before `;` (C14, C31). `x:="s"/*c*/;` is 4017 at 1:7 too |
| H6 | `x:={a:=1};` | error **4017** at 1:9 | The last nested field needs its `;` too. Not JSON-minifiable. `x{a:=1;}` (no final `;`) is 4017 at 1:9; `x:={a:=1;};y:=1` is 4017 at EOF |
| H7 | `x:={a:=1;,};` | error **3004** at 1:10 | Fields are not separated by `,` |
| H8 | `x:=[1/*c*/,2];` | error **3007** at 1:7 | `1/` is not a number and not a boundary, so the run is the bare word `1/`; the `*` is then not a `,` (C31). `x:=[a/*c*/,b];` is 3007 at 1:7; `x:=[1,2/*c*/];` is 3007 at 1:9 |
| H9 | `x:=[a//note\n,b];` | **ok, SILENT**: elements are the bare words `a//note` and `b` | The comment glues to the bare word and becomes data (O5). `x:=[1//c\n,2];` is also ok, the first element is the bare `1//c` |
| H10 | `x:=1;//end y:=2;` | **ok, SILENT**: one statement (`x`); `y` is lost | A line comment runs to LF/EOF. Never put a `//` comment in the middle of a one-line document |
| H11 | `x:=[a /*c*/,b];`, `x:=[a //c\n,b];` | ok: elements BARE `a` and `b` | The safe spelling: one space between the word and the comment makes it a real comment. Strings, blobs and closers need no space: `x:=["a"/*c*/,"b"];` is ok |
| H12 | `x@[k=1 b=2]:=1;` | **ok, SILENT**: **one** attribute `k`, `raw="1 b=2"` | An attribute value is raw text up to the next `,` or `]` (`attr-raw`); a missing comma is not detected (O6). Compare `@[a b]`, two keys, which is 3014 |
| H13 | `x@[k=1 // note\n, j]:=1;` | ok: `k` has `raw="1 // note"`, `j` is a flag | There are no comments inside the raw value |
| H14 | `x@[k=//v\n]:=1;` | **ok, SILENT**: `k` is a **flag** (`raw=""`) | A comment right after `=` is skipped and swallows `v`. `x@[k=//v]:=1;` is 3100 at 1:14. `x@[k=/*c*/v]:=1;` is ok, `raw="v"`. `x@[k=a//b]:=1;` keeps `raw="a//b"` |
| H15 | `x:=@`abc`;` | error **4019** at 1:5 | `@` followed directly by a backtick is not an untagged blob; write the bare backtick pair, or give a tag (`x:=@t`abc`;` is ok). `x:=@ `a`;` is 4019 too; `x:=@t\n`a`;` is 5005. A value fragment is the same since BR-2612-anvl-parser-001: `@`abc`` is 4019 at 1:2 |
| H16 | `x:=a@b;`, ``x:=a`b`;``, `x:=1@t`b`;` | error **4021** at 1:5 | A bare word or number run into `@` or a backtick is an error, not a terminator. Put a `,` or `;` before it |
| H17 | `x:=//host/share;` | error **2003** at 1:17 (EOF) | A bare word cannot start with `//`: after `:=` it opens a line comment that eats the `;` (C13, C20). Write `x:="//host/share";`. Inside a collection `//` **is** a comment: `x:=[//host/share];` is 3008 at 1:19 (the comment eats `];`), and `x:=[//host/share\n,1];` is 2003 at 2:1 |
| H18 | `x:=[];` | error **4009** | Empty array. Write `x:=null;` (O17). Allowing `[]` is parked as FR-2612-anvl-grammar-003, after the .NET port |
| H19 | `x:=();` | error **3012** | Empty tuple. By design: a tuple has at least two elements (owner ruling O17) |
| H20 | `x:=(1);`, `x:=(1,);` | error **3013** | A tuple needs two elements (owner ruling O17). `x:=[1];` (one-element array) is ok |
| H21 | `x:={};`, `x{};` | error **3010** | Empty object (block form too). Write `x:=null;` (O17). Allowing `{}` is parked with `[]` (FR-2612-anvl-grammar-003) |
| H22 | `x:=[1,,2];`, `x:=(1,,2);` | error **2003** at 1:7, error **4007** at 1:7 | An empty slot: array 2003, tuple 4007 |
| H23 | `x:=a"b";` | error **4017** at 1:5 | A bare word stops at `"`; the string is not a continuation |
| H24 | `x:={a:b:={c:=1;};};` | error **4022** at 1:7 | Only a top-level statement may have a base |
| H25 | `x:=1.;`, `x:=1e;` | error **5009**, error **5008** at 1:4 | Malformed numbers are errors, not bare words (C18) |
| H26 | `include:=1;` | error **3100** at 1:8 | `include` as a name before any statement is read by the header scanner (O7); `true:=1;` is **4003** |
| H27 | `// c\n#!aml\nx:=1;` | error **2005** at 2:1 | The shebang comes first (owner ruling, O16, C03): only whitespace may precede it. Put header comments after it (`#!aml\n// c\nx:=1;` is ok); a document with no shebang may start with comments |
| H28 | `x:=.5;` | ok, but **BARE** `".5"`, not a number | A missing digit is never filled in (owner ruling O18). Write `0.5`; `-.5` is **2003** and `5.` is **5009** |
| H29 | `x:=True;`, `x:=Null;` | ok, but **BARE** `"True"`, `"Null"` | Reserved literals are lower-case only; case-sensitive by design (owner ruling O18) |
| H30 | `x:=1_000;` | ok, but **BARE** `"1_000"`, not a number | No digit separators (owner ruling O18). Write `1000` |
| H31 | `x@[a]@[b]:=1;` | error **4011** at 1:6 | One attribute block per statement (owner ruling O18). Write `x@[a,b]:=1;`, one key per line if needed; a module header may have several blocks |
| H32 | `vars:=1;`, `import:=1;`, `mode:=import;` | error **4003** at 1:5 / 1:7, error **4018** at 1:13 | Reserved for AnvilScript (owner ruling O19). Pick another name, or quote the value: `mode:="import";` |
| H33 | `x@[k=1.]:=1;` | ok, `k` is `raw="1."`, decoded as **BARE** (C07) | An attribute value never fails as a malformed number, while `x:=1.;` is **5009** (owner ruling O19). Write `1.0` or `1` |
| H34 | `x:=@png#012\`...\`;`, `x:=@png#\`\`;` | error **5013** at 1:9 | A count has no leading zero and at least one digit (C40). `#0` alone is an empty blob |
| H35 | `x:=@png#5 \`abcde\`;` | error **5005** at 1:10 | Nothing may stand between the count and the backtick (C40) |
| H36 | `x:=@png#2\`abc\`;` | error **5016** at 1:13 | The count must be the exact number of bytes; the byte after them must be the closing backtick. A count larger than what is left is **5015** at the opening backtick |
| H37 | `x@[k=@png#3\`abc\`]:=1;` | error **2006** | No blob is an attribute value, counted or not (C07) |

## 5. Choosing the most efficient spelling

**House convention: bare literals** (owner, 2026-12-20): "always opt for `bare.literals` to reduce punctuation noise. use `"`
when necessary to ensure a string is properly parsed due to characters that might otherwise invalidate a bare literal token."
So bare is the default spelling of text in new ANVL, and quotes appear only where the list in "When are quotes required?" below
says they are needed. A bare value and a quoted one are different kinds (BARE vs STRING), not two spellings of one value. The
kind is visible in `anvil_value_get_type`, in the dump's `type=`, and in the bindings' value types. The text accessors agree:
`anvil_value_get_bytes` returns the raw span for both, and `anvil_value_get_text` returns the same bytes for a bare word and for
the quoted string without escapes (`include/anvil_flat.h`, `src/core/anvil_flat.c:634,681`). AnvilSchema does not tell them apart for
text: a `String` rule, an `enum` rule and the `uuid`, `iso8601_date` and `iso8601_datetime` formats accept both (`src/schema/schema.c:823-825,1019`; conformance
cases `schema/format/uuid_bare` and `uuid_kinds`, `schema/strings/enum_membership`, `schema/kinds/matrix_string`). No check requires one
kind. The exception is text that would read back as a number, bool or null: `x:=12;` is NUMERIC and fails a `String` rule, while
`x:="12";` passes (`schema/kinds/matrix_string`).

**House convention for optional properties** (owner, 2026-12-20): "`null` is a valid value for *any* statement. In the event
of an optional value in a model, always opt to include the property: `optional := null;`. This ensures that a reader knows the
property is there and won't inadvertently miss it." `x:=null;` parses at the top level, nested in an object
(`m:={optional:=null;};`) and in AMP (`#!amp` then `optional:=null;`), each read as `type=NULL`. The owner reconfirmed this
convention on 2026-12-22 (README.md O17). The same `null` is also how to write an empty collection: `tags := null;`, not `[]` or
`{}`, which are errors until FR-2612-anvl-grammar-003 (parked until after the .NET port) allows them. A tuple always has at
least two elements.

**House convention: constant objects use the block form** (owner, 2026-12-22): "if an object is expected to be constant - that
is, none of its values edited - then it should be an anonymous block." A block-form statement is anonymous and read-only (README.md
O18): nothing may inherit from it and override its properties. So a review asks, of every assign-form object, whether it is
ever modified or inherited. If neither, suggest the block form:

```anvl
#!aml

error := {
   kind := usage;
   message := "--resolution <file|-> is required";
};
```

should be questioned; if `error` is never a base, it is

```anvl
#!aml

error {
   kind := usage;
   message := "--resolution <file|-> is required";
};
```

What the parser does (main `f5cf01d1`):
- Both parse. The statement's kind differs: `stmt kind=OBJECT_BLOCK` for the block form, `kind=ASSIGN` for the assign form. So the
  change is L3 (section 1): a question for the author, never an automatic rewrite (item 3 below).
- A base that names a block-form statement is **4052** `ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS`:
  `error{kind:=usage;};fatal:error:={code:=2;};`. Before converting, check every document that includes this one. One that
  inherits from the statement stops parsing.
- A reference still works: `error{kind:=usage;};last:=$error;` is ok, and `last` is a read-only reference to `error` (O18).
- Blocks nest: `limits{http{max:=10;};};` is ok.
- AML only. AMP has no objects, so it has no block form (`#!amp` then `error{kind:=usage;};` is 3100).
- The block form also leaves out the `:=`, so the read-only form is the shorter one.

Decide in this order:

1. **Always keep L1.** Remove whitespace, comments, trailing commas, the shebang's LF and spacing inside `include`. Do it with
   the section 3 rules; check that no comment is glued to a number or bare word (H8, H9, H10), and keep any `//` comment out of
   a one-line document unless it is last.
2. **Take L2 only if the consumer does not read the text.** `1.50` -> `1.5`, `007` -> `7` and escape normalisation change the
   text the API returns. Keep the numeric kind: `1e3` -> `1000` and `1.0` -> `1` are not L2.
3. **Never take L3 without the author's intent.** That includes block form -> assign form (or the reverse; the constant-object
   convention above is a question to ask, not a rewrite), array <-> tuple,
   flag <-> `k=true`, `null` <-> absent, and quoted string <-> bare word. An optional property stays as `name := null;`, even
   when shortening. For text, the house convention above applies: bare is the default spelling for new text, and quotes are used
   only when required. Converting an existing quoted value is still a kind change (STRING -> BARE), observable as described
   above. The verified result: a value checked by a `String` rule, an `enum` rule or a `format` passes in both spellings, so the
   schema outcome does not change for text that is a valid bare literal; it does change for text that reads as a number, bool or
   null, which therefore stays quoted. If the author quoted a string, keep what the author wrote. Bare literals are the canonical
   preference: the spelling to recommend when someone asks, and to use when writing new ANVL. Existing quoted values are not
   unquoted on revision. (owner, 2026-12-20)

### When are quotes required?

Bare is the default; text needs quotes when it cannot be a bare literal that the reader reads back as a bare word with the same
text. (Writing a valid bare literal without quotes changes the kind, STRING -> BARE, and nothing else.) This is the rule that
was previously stated as "when can a string be written bare?", stated as its inverse. The Native writer's check is `wg_check_bare`
(`src/writer/grammar.c:197`); it is the same rule as the reader's (`bare`, `bare-start`, `bare-part`, `reserved`, `number` in
`anvl.ebnf`). Quote the text if **any** of the following holds:

1. Any byte is outside the bare set: ASCII letters, digits, `_`, `-`, `.`, `/`, `:` and `$` (`bare-part`). That means a space,
   `,`, `;`, a quote, `@`, a backtick, a bracket, `+`, `=`, `#`, or a non-ASCII byte such as `café`.
2. The first byte is not a letter, `_`, `.`, `/` or a digit (`bare-start`).
3. The text needs an escape (a newline, a tab, `\` or `"`).
4. The text would read back as a number, bool or null: `"1"`, `"1e5"`, `"007"`, `"1.5"`, `"true"`, `"false"`, `"null"` (complete
   numbers read back as NUMERIC; a malformed digit-led text such as `1.`, `1e`, `1e+`, `1.e3` is an error, 5009 or 5008).
   Digit-led text that is not a number reads back as bare and needs no quotes: `1-2`, `1x`, `1_000`, `1.2.3`, `09-02-2026`.
5. The text is `include`, `import` or `vars` (4018 as a value).
6. The text starts with `//` or `/*`: always quote it. Wherever a value is expected, a leading `//` or `/*` opens a comment
   (C13, C20), and the Native writer refuses the bare form.
7. The bare text would be followed directly by `@` or a backtick (4021, H16): put a `,` or `;` there, or quote the text.

Dumped, each as `x:=<text>;`:

| Text, written unquoted | Reads back as |
|---|---|
| `abc`, `a-b`, `a_b1`, `a.b`, `a/b`, `a:b`, `a$b`, `_x`, `.x`, `/x`, `.5` | BARE, same text |
| `1-2`, `1x`, `1_000`, `1.2.3`, `09-02-2026`, `true-`, `true1`, `nullable`, `Null` | BARE, same text |
| `1e5`, `1.5`, `007`, `-1` | NUMERIC |
| `true` | BOOL |
| `1.` , `1e` | error 5009, 5008 |
| `include`, `import`, `vars` | error 4018 |
| `a b`, `café`, `a+b`, `a,b` | error 4017 |
| `x@y` | error 4021 |
| `/*a;` | error 4017 at 1:5 (and `x:=[/*a,1];` is 4016: it opens a comment) |

Removing the quotes from a valid bare literal saves two bytes and is an L3 change (STRING -> BARE). For new text the convention
prefers it; an author's quoted string is kept as written (section 5, item 3).
