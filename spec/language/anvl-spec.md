# ANVL Language Specification

Part I: the core language.

Status: Part I was verified against the reference parser at main commit b78a6256 on 2026-12-25:
every probe passes and every error code in scope is covered (tools/spec_check.py, MATCH 100%).
From the merge of this document onward, Part I is the authority over the parser for AML and AMP
documents: changes are made here first, and a parser that disagrees with it has a bug. Part II,
AnvilSchema and @[types] documents, is to follow. AnvilScript is outside this document.

The syntax is defined by spec/grammar/anvl.ebnf, which this document cites and does not repeat.
Bracketed IDs such as [LEX-004] name the conformance probes under spec/language/probes/.

<!-- catalogue-scope: 2000-4499,5000-5099,9002-9002 -->

## 1. Scope and conformance

### 1.1 What this part covers

Part I defines the core language: the documents of the two dialects AML and AMP. It covers the text of a document, its tokens, its statements and values, and the errors a reader reports. It names a third dialect, AnvilScript (ASL), only to say how a reader without AnvilScript treats it (section 2.5). The body grammar of AnvilScript is outside this part.

The syntax is given by the grammar file `anvl.ebnf`. This document does not repeat its productions. It cites them by name (for example `bare-word`) and cites its constraints by number (for example C14). Where the grammar and this document both speak, they agree. This document adds what a grammar cannot say: which error code is reported, and where.

### 1.2 Terms

- A **document** is a sequence of bytes that a reader is asked to read as ANVL.
- A **statement** is a name, an optional base and attribute blocks, `:=` or a block, a value, and a closing `;`.
- A **value** is a scalar (bare word, string, number, bool, null, blob), an array, a tuple, an object or a variable reference.
- A **reader** is a program that takes a document and either produces its statements and values or reports one error.
- A **dialect** is the rule set a document is read under: AML, AMP or ASL (section 2.5).
- A **position** is the line and column printed with an error, written `line:column` (section 2.2).

### 1.3 Conformance

A conforming reader must accept every document this specification accepts and must produce the values it describes. It must refuse every document this specification refuses, with the error code and position stated here. [SRC-036, SRC-042]

When a document has several faults, the reader reports one error. Within the text of one document it is the first fault met, reading from the start, and a fault in the header comes before any fault in the body. [SRC-079, SRC-080] Across a module the order is: the loading of included documents (6.3), then the bodies in load order (6.3), then the faults found when names are resolved, such as 4053 (4.4), 4020, 4050 to 4052 (9.6, 9.7) and 4054 (10.4). The order among the resolver errors is given in 9.8. [INC-028, INC-029, DOC-052]

A reader built without AnvilScript refuses every ASL document and every AnvilScript library (2.5) with `2012 ANVL_ERR_HEADER_ASL_NOT_SUPPORTED`, before it reads the body. A reader with AnvilScript is not required to do so. [SRC-047, SRC-050, SRC-064, SRC-081, SRC-100, SRC-104]

### 1.4 Probes and citations

Each normative sentence ends with the identifiers of the probes that show it, in square brackets, for example `[LEX-008]`. A probe is a small input with an expected result. It is either a valid document with lines pinning the values it produces, or a document with the one error code and the position it must give. The probes are in the directory `probes/` next to this document, in one folder per area: `SRC` (section 2), `LEX` (3), `DOC` (4), `ATT` (5), `INC` (6), `AMP` (7), `VAL` (8), `INH` (9), `REF` (10) and `EQV` (11).

Values in probes are pinned with the output of the reference dump tool. Its `value type=` field names the kind of a value: `BARE`, `STRING`, `NUMERIC` (with `kind=integer` or `kind=float`), `BOOL`, `NULL`, `BLOB`, `ARRAY`, `TUPLE`, `OBJECT` or `VARREF`. Its `dialect` line names the dialect the document was read under. An attribute that a statement inherits from its base (9.1) is printed after the attributes the statement writes, and its line ends with `from=` and the name of the statement that writes it.

Error codes are written as number and name on first use in a subsection, then by number. A position is the one the reader reports. Positions are counted as section 2.2 says.

## 2. Source text and dialects

### 2.1 Bytes

A document is a sequence of bytes. The reader does not decode it and does not check that it is UTF-8. A byte of 0x80 or above is never a letter, a digit or part of a name or bare word. Such bytes may appear inside a string, inside a blob and inside a comment. [SRC-001, SRC-065, SRC-066]

A byte of 0x80 or above where a top-level statement name is expected is `2001 ANVL_ERR_PARSER_EXPECTED_IDENTIFIER`, reported at that byte. After a statement name it is `2002 ANVL_ERR_PARSER_EXPECTED_ASSIGN` at that byte. Where a value is expected it is `2003 ANVL_ERR_PARSER_EXPECTED_VALUE` at that byte. After a bare word it ends the word, and the statement then fails with `4017 ANVL_ERR_PARSER_UNTERMINATED_STATEMENT` at that byte. [SRC-002, SRC-003, SRC-076, SRC-088, LEX-100]

```anvl
x := "café";
```
[SRC-001]

A UTF-8 byte order mark (EF BB BF) is not skipped. At the start of a document it is a byte of 0x80 or above and gives 2001 at 1:1. [SRC-004]

A NUL byte is an ordinary byte inside a string, a blob and a comment (a line comment or a block comment). A control byte is also an ordinary byte in the text of an attribute value. [SRC-005, SRC-006, SRC-007, SRC-070, SRC-071]

Elsewhere, a control byte (a byte below 0x20 other than tab, LF and CR, or the byte 0x7F, NUL included) is not whitespace. Where the reader expects a statement name, `:=` or a value and meets such a byte, it reports `5001 ANVL_ERR_PARSER_UNEXPECTED_CHAR` at that byte instead of the usual "expected" error. In other places it is an ordinary stray byte; for example NUL right after a value gives 4017. [SRC-008, SRC-009, SRC-010, SRC-011, SRC-012, SRC-074]

### 2.2 Line ends and positions

A line ends at LF. CR LF is one line end. A bare CR (a CR not followed by LF) is not a line end: it does not start a new line, and it counts as one column. [SRC-014, SRC-015, SRC-016]

A reported position is `line:column`. Both start at 1. The line number grows by one after each LF, including an LF inside a string or a blob, or at the end of a line comment or inside a block comment, and the column then returns to 1. [SRC-016, SRC-019, SRC-024, SRC-075, LEX-090, LEX-104]

The column counts bytes, not characters. A byte of 0x80 or above takes one column, so a two-byte character takes two. A tab takes one column. [SRC-017, SRC-018]

Where an error is reported at "the end of the input", the position is the one just after the last byte. When the input ends in LF this is column 1 of the next line. [SRC-034, LEX-041, LEX-042, LEX-043]

### 2.3 Whitespace

Whitespace is exactly space, tab, CR and LF. Form feed, vertical tab and every other control byte are not whitespace (section 2.1). [SRC-010, SRC-012, SRC-013, SRC-074]

Whitespace may stand between statements and between a statement name and `:=`. [SRC-013]

The value of a statement must start on the line of its `:=`, and the `;` must stand on the line where the value ends. Only spaces, tabs and comments may come between `:=` and the value (2.4), and only spaces and tabs between the value and `;`. Any other byte there, a LF or a CR, is an error: `2003 ANVL_ERR_PARSER_EXPECTED_VALUE` at that byte before the value, 4017 at that byte after the value. See constraints C13 and C14. [SRC-067, SRC-069, SRC-072, SRC-073]

### 2.4 Comments

A line comment starts with `//` and runs up to, but not including, the next LF, or to the end of the input. A CR is part of the comment, so a bare CR does not end it. [SRC-020, SRC-021, SRC-022]

A block comment starts with `/*` and ends at the first `*/` after the opener. It may span lines. Block comments do not nest: in `/* a /* b */ c */` the comment ends at the first `*/`, and the rest is read as source text. The text `/*/` does not close itself. `/**/` is a complete comment. [SRC-023, SRC-025, SRC-026, SRC-027]

A comment may stand before the first statement, between statements, between a name and `:=`, between `:=` and the value, inside arrays, tuples and object bodies, and after a shebang. [SRC-023, SRC-025, SRC-028, SRC-029, SRC-030, SRC-041, SRC-068]

Between `:=` and the value, comments are skipped like spaces, in AML and in AMP, at any depth and in a value fragment. The value must still start on the line of the `:=` (2.3), so a comment there must not hold a line break. [SRC-031, SRC-096, AMP-048, DOC-123, VAL-115]

A line comment there ends at a LF or at the end of the input, so it is `2003 ANVL_ERR_PARSER_EXPECTED_VALUE` at that LF, or at the end of the input. A block comment there that holds a LF is 2003 at its first LF, also when the comment is never closed. A block comment there that is never closed and holds no LF is 4016, reported where it opens. After the comments the rules of 2.3 apply to the byte found: a `;` is 2003 there, and so is a LF. After a base, 4020 is given instead of 2003 (4.5). [SRC-092, SRC-093, SRC-094, SRC-095, SRC-097, SRC-098, SRC-099]

A comment is not allowed between the value and `;`. The comment opener there gives 4017 at its first byte. [SRC-032]

A comment cannot start directly after a bare word or a number, because `/` is part of both. See section 3.1. [LEX-008, LEX-011, LEX-060]

A block comment that is never closed is `4016 ANVL_ERR_PARSER_UNTERMINATED_COMMENT`. Before the first statement (in the header, also after a shebang) it is reported at the end of the input. Anywhere later it is reported at the byte where the comment opens, for example after a statement, inside an object or inside an array. Between `:=` and the value, an unclosed comment that holds a LF is 2003 at that LF instead (see above). [SRC-033, SRC-034, SRC-035, SRC-087, SRC-091, SRC-093, SRC-094]

An unterminated line comment is not an error. [SRC-021]

### 2.5 Shebang and dialect

A document may start with a shebang: `#!` followed by a dialect token. The token is `aml`, `amp` or `asl`, three bytes, or `anvs`, four bytes, in lower case. Only whitespace may come before the shebang. Nothing is required after it: `#!amlx := 1;` is the shebang `#!aml` followed by the statement `x := 1;`, and `#!anvsx := 1;` is the shebang `#!anvs` followed by `x := 1;`. [SRC-036, SRC-037, SRC-038, SRC-039, SRC-040, SRC-054, SRC-078, SRC-101]

One LF directly after the shebang is part of it. A CR is not. This shows in the position of 2012, below. [SRC-047, SRC-049]

```anvl
#!amlx := 1;
```
[SRC-038]

A `#!` that is not followed by one of the four tokens is `2011 ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT`, reported at the `#` of the shebang. This covers `#!xyz`, `#!AML`, `#! aml`, `#!am` followed by LF, `#!am` at the end of the input, `#!anv` followed by LF or at the end of the input, `#!anvl` and `#!ANVS`. For `#!xyz` the dump reports the dialect as ERROR. [SRC-042, SRC-043, SRC-044, SRC-045, SRC-046, SRC-077, SRC-105, SRC-106, SRC-107, SRC-112]

A comment may follow the shebang. [SRC-041]

A `#!` that does not start the document (after any whitespace) is an error at top level, whatever follows the `#!`. It is `2004 ANVL_ERR_PARSER_MULTIPLE_SHEBANG` when the document opened with a shebang, even if a comment, whitespace or statements come between. It is `2005 ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS` when the document did not open with a shebang, including when only a comment came first. Both are reported at the `#`. [SRC-051, SRC-052, SRC-053, SRC-054, SRC-055, SRC-082]

```anvl
// c
#!aml
x := 1;
```
[SRC-054]

The dialect of a document is chosen as follows. [SRC-036, SRC-056]

1. If the document has a shebang, the shebang decides: `#!aml` is AML, `#!amp` is AMP, `#!asl` is ASL, and `#!anvs` is an AnvilScript library, whose dialect is ASL. [SRC-036, SRC-037, SRC-100]
2. Otherwise the extension of the file name decides. The extension is the text from the last `.` of the file name to its end. It is compared byte for byte, so case matters: `.amp` is AMP, `.asl` is ASL, `.anvs` is an AnvilScript library (dialect ASL), `.aml` and `.anvl` are AML. Any other extension, a different case such as `.AMP`, `.ASL` or `.ANVS`, and a name with no `.` are AML. An inner `.amp` does not count: `x.txt.amp` is AMP and `x.amp.txt` is AML. [SRC-050, SRC-056, SRC-057, SRC-058, SRC-059, SRC-060, SRC-083, SRC-084, SRC-085, SRC-089, SRC-090, SRC-104, SRC-111]

A shebang always beats the extension. `#!aml` in an `.amp` or `.asl` file is AML. `#!amp` in an `.anvl` file is AMP. `#!asl` in an `.amp` file is ASL. `#!aml` in an `.anvs` file is AML, and `#!anvs` in an `.amp` file is a library. [SRC-061, SRC-062, SRC-063, SRC-064, SRC-108, SRC-109]

A reader built without AnvilScript refuses an ASL document and an AnvilScript library with `2012 ANVL_ERR_HEADER_ASL_NOT_SUPPORTED`. For `#!asl` and `#!anvs` the position is the byte after the shebang and its optional LF: 2:1 when an LF follows, and 1:6 for `#!asl` or 1:7 for `#!anvs` when no LF follows: CR LF, other text, or the end of the input. For a `.asl` or `.anvs` file with no shebang the position is 1:1. That check comes before every other header check, so a `.anvs` file that starts with a comment and then `#!aml` is 2012 at 1:1, not 2005. A library is what an AnvilScript document imports; the AnvilScript Companion Specification defines what it holds. [SRC-047, SRC-048, SRC-049, SRC-050, SRC-086, SRC-100, SRC-102, SRC-103, SRC-104, SRC-109, SRC-110]

## 3. Lexical elements

A scalar value is read from the first byte of its text. The reader tries, in this order: `true`, `false` and `null` as whole words; a number; a string (starts with `"`); a blob (starts with `` ` `` or `@`); a bare word. The grammar productions are `scalar`, `reserved`, `number`, `string`, `blob` and `bare-word` in `anvl.ebnf`. [LEX-001, LEX-014, LEX-025, LEX-026, LEX-036, LEX-044, LEX-061, LEX-062]

Nothing is skipped inside a token. Whitespace and comments are skipped only between tokens (section 2.4). [LEX-060, LEX-068, LEX-072, LEX-085]

### 3.1 Bare words

A bare word starts with a letter, `_`, `.`, `/` or a digit. Later bytes are letters, digits, and `_`, `-`, `.`, `/`, `:` and `$`. Letters and digits are ASCII only. The word ends at the first byte that is not one of these. [LEX-001, LEX-002, LEX-100, SRC-002]

```anvl
x := [a, _a, .a, /a, 1a];
```
[LEX-001]

A bare word value has kind `BARE`. [LEX-001, LEX-002]

A bare word cannot start with any other byte. Where a value is expected, a byte that starts no kind of value is `2003 ANVL_ERR_PARSER_EXPECTED_VALUE`, reported at that byte. Examples are `-` not followed by a digit, `*`, `#` and a byte of 0x80 or above. [LEX-003, LEX-004, LEX-005, LEX-100]

After the bare word of a statement value, the reader skips spaces and tabs and then needs `;`. Any other byte is `4017 ANVL_ERR_PARSER_UNTERMINATED_STATEMENT`, reported at that byte: the `+` in `a+b`, the `b` in `a b`. Inside an array the same situation is `3007 ANVL_ERR_PARSER_MISSING_COMMA_IN_ARRAY`, reported at that byte. [LEX-006, LEX-007, LEX-012, LEX-115]

Because `/` is part of a bare word, `//` and `/*` do not start a comment inside one or right after it. `a//b` is one bare word, in a statement and in an array. A bare word cannot start with `//` or `/*`: where a value is expected, those bytes open a comment (2.4). So text such as `//host/share` is written as a string. A bare word may start with a single `/`, as in `/a`. [LEX-008, LEX-009, LEX-010, LEX-122]

```anvl
x := a//b;
```
[LEX-008]

In `a/*b` the bare word is `a/`. The `*` ends it. It is 4017 in a statement, at the `*`, and 3007 in an array, at the `*`. [LEX-011, LEX-012]

Inside an array, a bare word followed by a space and then `//` starts a comment. [LEX-013]

Text that starts like a number but does not end where a number must end is a bare word: `1_000`, `0x10`, `09-02-2026`, `1.2.3`, `5.x`, `1ex` and `1e5.5`. So is `.5`, which starts with `.`. Section 3.3 gives the number rule. [LEX-014, LEX-119]

A bare word immediately followed by `@` or a backtick is `4021 ANVL_ERR_PARSER_INVALID_BARE_LITERAL`, reported at that byte. [LEX-015, LEX-016]

### 3.2 Reserved words

Two groups of words have a fixed meaning.

The words `true`, `false` and `null` are the values bool true, bool false and null, when they stand alone as a whole word. They have kind `BOOL` (with `bool=true` or `bool=false`) and `NULL`. They are lower case only. A longer word that starts with one of them, or a different case, is a bare word: `True`, `NULL`, `nullable`, `true-` and `false.x`. [LEX-025, LEX-026]

The words `include`, `import` and `vars` are keywords. As a bare value, in a statement or in an array, each is `4018 ANVL_ERR_PARSER_VALUE_IS_KEYWORD`, reported at the byte after the word. A word that only starts with one (`includes`, `vars_x`, `import2`) and a quoted keyword (`"include"`) are ordinary values. [LEX-017, LEX-018, LEX-019, LEX-020, LEX-106]

None of the five words `true`, `false`, `null`, `import` and `vars` may be a statement name at top level: that is `4003 ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD`, reported at the byte after the word. [LEX-021, LEX-022, LEX-091, LEX-092, LEX-093]

Inside an object, none of the six words `true`, `false`, `null`, `include`, `import` and `vars` may be a statement name: the code and the position are the same. [LEX-023, LEX-094, LEX-096, LEX-097, LEX-098, LEX-099]

At top level `include` has its own results, given in section 4.3. [LEX-095]

An attribute value is raw text and is not checked for keywords. [LEX-024]

A blob tag is not checked for keywords: all six words are valid tags. [LEX-065]

### 3.3 Numbers

A number is an optional `-`, one or more digits, an optional fraction (`.` and one or more digits) and an optional exponent (`e` or `E`, an optional sign, one or more digits). The text must be followed by a boundary: whitespace, `;`, `,`, `]`, `)`, `}` or the end of the input. Otherwise it is not a number. If it started with a digit it is read as a bare word (section 3.1). If it started with `-` it is `2003 ANVL_ERR_PARSER_EXPECTED_VALUE` at the `-`, as in `-1x`. See constraint C18. [LEX-044, LEX-045, LEX-014, LEX-060, LEX-101, LEX-110, LEX-111, LEX-112]

A number has kind `NUMERIC`. It is `kind=integer` when it has no fraction and no exponent, and `kind=float` otherwise. Leading zeros are allowed and have no effect: `007` is 7. `-0` is the integer 0. [LEX-044, LEX-045]

```anvl
x := [0, 12, -7, 007, -0];
```
[LEX-044]

The text of a number that does not fit its kind is still a number. Its `overflow` field is 1 and it has no value. An integer outside the range of a signed 64-bit integer overflows, and so does a float that is too large (`1e999`). The limits are 9223372036854775807 and -9223372036854775808 for integers. Reading such a document is not an error. [LEX-046, LEX-047, LEX-103]

A float that is too small (`1e-999`) does not overflow: its `overflow` field is 0 and its value is 0. [LEX-121]

A leading `+` is not part of a number. `+1` is `2003`, at the `+`. A `-` that is not followed by a digit is `2003` at the `-`; `-.5` and `-a` are the same. [LEX-003, LEX-048, LEX-049]

A `.` that is not followed by a digit is `5009 ANVL_ERR_PARSER_INVALID_NUMBER` when what follows the `.` is a boundary or an exponent mark. An exponent mark here is `e` or `E` followed by a digit, a sign or a boundary. The error is reported at the first byte of the number, including a `-`. This covers `1.`, `1.}`, `5.e3`, `1.e`, `1.e+` and `-5.`, in a statement and in an array. When a letter follows the `e`, as in `1.ex`, the text is a bare word. [LEX-050, LEX-051, LEX-052, LEX-053, LEX-113, LEX-116, LEX-117, LEX-102]

An `e` or `E` after the digits (and the fraction, if any) that is followed by a sign or by a boundary, with no digit after the sign, is `5008 ANVL_ERR_PARSER_INVALID_EXPONENT`, reported at the first byte of the number, including a `-`. This covers `1e`, `1e+`, `1.5e`, `1e+x` and `-1e`, in a statement and in an array. When a letter follows the `e`, as in `1ex` and `1.5ex`, the text is a bare word. [LEX-054, LEX-055, LEX-056, LEX-057, LEX-058, LEX-109, LEX-119, LEX-120]

Attribute values never raise 5008 or 5009. A malformed number in an attribute value is kept as raw text. [LEX-059]

Text that must stay a string when it would read back as a number, bool or null must be quoted. `"12"`, `"1.5"`, `"true"`, `"false"` and `"null"` have kind `STRING`. [LEX-027, LEX-028, LEX-029, LEX-030, LEX-031]

### 3.4 Strings

A string starts and ends with `"`. Single quotes do not quote. [LEX-035, LEX-040]

The string holds every byte up to the first `"` that is not escaped. A backslash escapes the next byte, whatever it is, so that `\"` does not end the string. A string may hold line breaks and any byte. [LEX-036, LEX-038, LEX-042, SRC-001, SRC-005]

A string value has kind `STRING`. It has two forms: the text as written, and the decoded value. In the decoded value `\n`, `\t`, `\r`, `\\` and `\"` become LF, tab, CR, backslash and quote. Any other backslash pair (`\q`, `\u0041`, `\x41`, `\0`, `\/`, `\'`) is kept as the two bytes written. A backslash before a line break is kept with the line break. [LEX-036, LEX-037, LEX-039]

```anvl
x := "a\nb";
```
[LEX-036]

An empty string is valid. [LEX-035]

A bare word and a string with the same characters are two different kinds, `BARE` and `STRING`. [LEX-032, LEX-033, LEX-034]

A string that is never closed is `5002 ANVL_ERR_PARSER_UNTERMINATED_STRING`, reported at the end of the input. A backslash as the last byte, and an escaped quote as the last byte, leave the string open in the same way. [LEX-041, LEX-042, LEX-043]

### 3.5 Blobs

A raw blob is a backtick, any bytes that are not a backtick, and a closing backtick. It has kind `BLOB`, an empty tag, and the bytes between the backticks. There are no escapes. Line breaks are kept as bytes. Any byte other than a backtick may stand in it, NUL and bytes of 0x80 or above included. [LEX-061, LEX-063, SRC-007, SRC-066]

A tagged blob is `@`, a tag and a raw blob, with nothing between the three parts. The tag starts with an ASCII letter or `_` and then has ASCII letters, digits and `_`. It has at most 31 bytes. [LEX-062, LEX-064, LEX-065, LEX-072, LEX-107, LEX-118]

```anvl
x := @png`ab`;
```
[LEX-062]

A counted blob is `@`, an optional tag, `#`, a count, a backtick, exactly that many bytes, and a closing backtick. The payload may hold backticks, line breaks and any other byte. The count is decimal, has no sign and no leading zero, and is at most 2147483647. `#0` is an empty blob. A counted blob has the same tree as a plain blob with the same tag and bytes. [LEX-077, LEX-078, LEX-079, LEX-090, LEX-105, LEX-080, LEX-081, LEX-087]

```anvl
x := @png#5`ab`cd`;
```
[LEX-077]

The errors of a blob are as follows.

- `4019 ANVL_ERR_PARSER_INVALID_BLOB_TAG`: `@` is followed by a byte that cannot start a tag and is not `#`. The cases are `@` alone, `@` then space, `@1` and ``@` ``. It is reported at the byte after `@`. [LEX-067, LEX-068, LEX-069, LEX-070]
- `5005 ANVL_ERR_PARSER_EXPECTED_BACKTICK`: a tag is not followed by a backtick or `#`. It is reported at the byte after the tag (`@a;`, `@a b`, `@a-b`). For a tag longer than 31 bytes it is reported at the 32nd byte of the tag. The same code is reported at the byte after the count of a counted blob when that byte is not a backtick (`@t#2 ` and `@t#2;`). [LEX-071, LEX-072, LEX-073, LEX-066, LEX-085, LEX-086]
- `5003 ANVL_ERR_PARSER_UNTERMINATED_BLOB`: no closing backtick. It is reported at the end of the input. [LEX-074, LEX-075]
- `5013 ANVL_ERR_PARSER_INVALID_BLOB_COUNT`: `#` is not followed by a digit, or the count has a leading zero. It is reported at the byte after `#`. [LEX-080, LEX-081, LEX-082]
- `5014 ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE`: the count is above 2147483647 or has more than ten digits. It is reported at the first digit. [LEX-083, LEX-084]
- `5015 ANVL_ERR_PARSER_BLOB_COUNT_PAST_END`: fewer than count plus one bytes follow the opening backtick. It is reported at the opening backtick. [LEX-087, LEX-108]
- `5016 ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH`: the byte after the counted payload is not a backtick. It is reported at that byte. [LEX-088, LEX-089]

After a blob the next byte is read as at the end of any value. A byte other than whitespace, `;`, `,`, `]`, `)` or `}` gives 4017 in a statement. [LEX-076]

Line and column after a counted blob that holds an LF are counted as for a plain blob with the same bytes. [LEX-090, LEX-104]

## 4. Documents and statements

This section gives the shape of a module: the header, the body, and the statements of the body. The grammar is in anvl.ebnf (`header`, `body`, `top-statement`, `nested-statement`, `tail`); constraints C05, C10 to C14, C33 and C34 are the ones that apply here. Attribute blocks are section 5, includes are section 6, the AMP dialect is section 7, and the meaning of a base is section 9. Everything in this section describes a document read as AML; where AMP differs, section 7 says so.

### 4.1 Module structure

A module is one document, or one document plus the documents it includes. A document has an optional shebang, then the header, then the body. The header holds the include declarations first and then the module attribute blocks. The body holds the statements. An include declaration after a module attribute block is an error (5.5). [DOC-004, ATT-087]

```anvl
#!aml
include "a.anvl";
@[k=1]
x := 1;
```
[DOC-004]

An empty document, and a document that holds only comments, are valid and hold no statements. [DOC-002, DOC-003]

Blanks, line breaks and comments may stand between the pieces of the header (the include declarations and the module attribute blocks) and between statements. A statement ends at its `;`, and the blanks and comments after the `;` are skipped. Statements need no separator other than the `;`. [DOC-105, DOC-005, DOC-006, DOC-070, DOC-071]

### 4.2 Statement forms

A statement has a name, then an optional base, then an optional attribute block, then a tail. The tail is `:=` and a value followed by `;`, or an object in braces followed by `;`. [DOC-001]

```anvl
x := 1;
```
[DOC-001]

The assign form `name := value;` binds the name to a value. The block form `name { ... };` has no `:=` and binds the name to an object. A statement of the block form has kind `OBJECT_BLOCK`; the same object written with `:=` has kind `ASSIGN`. [DOC-010, DOC-011]

```anvl
o { a := 1; };
```
[DOC-010]

```anvl
o := { a := 1; };
```
[DOC-011]

Blanks, line breaks and comments may stand between the name and `:=`, between the name, the base, the attribute block and the opening `{` of a statement, and between the nested statements of an object. No blank is required between these parts. Two places are stricter: only blanks may stand between the value and the `;`, and no line break or comment may stand between `:=` and the value (4.5). [DOC-007, DOC-106, DOC-107, DOC-005]

```anvl
b := { k := 1; };
o /*c*/ : /*d*/ b /*e*/ @[a] /*f*/ { /*g*/ a := 1; /*h*/ };
```
[DOC-106]

A top-level statement may have a base. The base is written after the name as `:` and a second name. A base is allowed on the assign form with an object value and on the block form. The attribute block, when present, comes after the base. A base on an assign statement whose value is not an object is `4020 ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT`, reported at the first byte of the value (9.6). What the base means is section 9. [DOC-012, DOC-013, DOC-014, DOC-015, DOC-108]

```anvl
b := { k := 1; };
o : b := { j := 2; };
```
[DOC-012]

```anvl
b := { k := 1; };
o : b { j := 2; };
```
[DOC-013]

An attribute block placed before the base is an error: after the attribute block the reader expects `:=` or `{`, and reports `2002 ANVL_ERR_PARSER_EXPECTED_ASSIGN` at the `:`. [DOC-016]

A statement may carry an attribute block between its name (and base) and its tail, in both forms. [DOC-017, DOC-018]

```anvl
x @[a] := 1;
```
[DOC-017]

A `:` that is not followed by a base name is `2001 ANVL_ERR_PARSER_EXPECTED_IDENTIFIER`, reported at the byte after the blanks that follow the `:`. [DOC-019, DOC-080, DOC-081]

A reader reports the form of every statement, at top level and nested: the assign form (`ASSIGN`) or the block form (`OBJECT_BLOCK`). [DOC-010, DOC-011, DOC-096] Part I defines these two forms only. A reader with AnvilScript reports the statements of an ASL document as the AnvilScript companion specification says. The keywords `import` and `vars` are reserved (3.2) and make no statement.

### 4.3 Names

A name starts with an ASCII letter or `_` and continues with ASCII letters, digits and `_`. Names are case-sensitive. [DOC-020, DOC-022]

A statement that starts with another byte (a digit, `-`, `"`, `=`, a byte of 0x80 or above) is `2001 ANVL_ERR_PARSER_EXPECTED_IDENTIFIER`, reported at that byte. The exceptions are `@` (4.8) and a control byte, which is `5001 ANVL_ERR_PARSER_UNEXPECTED_CHAR` at that byte (section 2.1). [SRC-008, DOC-023, DOC-024, DOC-025, DOC-112, DOC-113, DOC-114, DOC-115, DOC-119]

A byte that cannot continue a name ends it. `-` and `.` end a name, and the next token must then be `:=`, a base, an attribute block or `{`; otherwise the error is `2002 ANVL_ERR_PARSER_EXPECTED_ASSIGN`, reported at that byte. [DOC-026, DOC-027]

The words `true`, `false`, `null`, `vars`, `import` and `include` are keywords. The match is on the whole word, in this exact case. A keyword must not be used as a statement name, as the name of a nested statement, or as a base. The error is `4003 ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD`, reported at the byte after the word, except for `include` as a top-level statement name, which has the results given below. [DOC-028, DOC-029, DOC-030, DOC-031, DOC-032, DOC-038, DOC-039, DOC-040, DOC-041, DOC-042]

```anvl
vars := 1;
```
[DOC-031]

A name that only begins with a keyword, or differs from it in case, is an ordinary name. [DOC-021, DOC-037]

```anvl
Include := 1; includes := 2; include_x := 3; vars2 := 4; nullable := 5; truex := 6; True := 7;
```
[DOC-021]

`vars` and `import` after the first statement are `4003` like the other keywords. [DOC-033, DOC-034]

`include` as a statement name has two further results at top level. As the first thing in a document, `include` is read as an include declaration (section 6); when the declaration is malformed the error is `3100 ANVL_ERR_PARSER_UNEXPECTED_TOKEN`, reported at the first byte after the word and the blanks that follow it (the `:` of `include := 1;`). After the first statement, `include` as a statement name is `4201 ANVL_ERR_INCLUDE_NOT_FIRST`, reported at the word. [DOC-036, DOC-104, DOC-035]

```anvl
include := 1;
```
[DOC-036]

```anvl
x := 1;
include := 2;
```
[DOC-035]

### 4.4 Duplicate names

Two statements of one object, in either form, must not have the same name. This holds for an object at the top level and for objects nested two and three levels deep. The error is `4001 ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT`, reported at the second name. [DOC-043, DOC-044, DOC-045, DOC-046, DOC-122]

```anvl
o := { a := 1; a := 2; };
```
[DOC-043]

The same name in different objects, or at different depths, is not a duplicate. Names that differ in case are different names. A nested name does not clash with a top-level name. Two sibling objects may each hold the same name. [DOC-047, DOC-048, DOC-049, DOC-117]

Two top-level statements of a module must not have the same name, in either form. The error is `4053 ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER`, reported at the second statement (line and column of its name, so the column is not 1 when the name is indented). The rule holds across included documents; section 6 says where the error is reported then. [DOC-050, DOC-051, DOC-121, INC-038]

```anvl
x := 1;
x := 2;
```
[DOC-050]

A duplicate inside an object (4001) is found while a document is read. A duplicate at top level (4053) is found after every document has been read. When a module has both, the 4001 is reported. [DOC-052]

### 4.5 Termination

After the value of an assign statement, only blanks (space and tab) may stand before the `;`. This holds for a number, a string, an array and an object value. After the closing `}` of a block statement, the same rule holds. Any other byte there is `4017 ANVL_ERR_PARSER_UNTERMINATED_STATEMENT`, reported at that byte. [DOC-063, DOC-068, DOC-053, DOC-066, DOC-109, DOC-110]

The bytes that give 4017 include:

- the end of the document (the position is the end); [DOC-054]
- a line feed, so the `;` must be on the line where the value ends; [DOC-053, DOC-055, DOC-067]
- a carriage return; [DOC-062]
- a comment, block or line; [DOC-056, DOC-057]
- a `}` that closes the enclosing object, or a `}` at top level; [DOC-058, DOC-059, DOC-095]
- a `,` after a value, as in `{a := 1, b := 2;}`, is `4017`, reported at the `,`; the one exception is a `,` that is followed only by blanks and line breaks and then the closing `}` of an object, which is `3004 ANVL_ERR_PARSER_TRAILING_COMMA_IN_OBJECT`, reported at the `,` (section 8). A `,` after a `;`, where a nested statement should start, is not this error: it is `3001`, as in `{a := 1;, b := 2;}`, or `3004` when only blanks and line breaks and then `}` follow it (8.4); [DOC-064, DOC-065, DOC-111, VAL-049, VAL-045]
- another token glued to or following the value, such as `=` or a second value; [DOC-060, DOC-061]
- the start of the next statement when the `;` is missing. [DOC-069]

```anvl
x := 1
```
[DOC-053]

```anvl
x := 1 /*c*/ ;
```
[DOC-056]

A comment after a `;` is skipped. [DOC-070]

The value must start on the line of the `:=`. A line break there is `2003 ANVL_ERR_PARSER_EXPECTED_VALUE`, reported at the line break. [DOC-074]

A comment between the `:=` and the value is skipped, on the line of the `:=` (2.4). A line comment there runs to the line break, so it is 2003 at that LF. A block comment there that holds a LF is 2003 at the LF. This holds in nested statements too. [DOC-072, DOC-073, DOC-123]

```anvl
x := /*c*/ 1;
```
[DOC-073]

```anvl
x := //c
1;
```
[DOC-072]

After a base the value must be an object (9.6). A comment before its `{` is skipped. A line break right after the `:=`, or after the comments, is 4020 at that LF, not 2003. [DOC-124, DOC-125, DOC-126]

A `;` where a statement should start, as in `x := 1;;`, is `2001`, reported at the second `;`. [DOC-075, DOC-076]

### 4.6 Missing name, `:=` or value

`2001 ANVL_ERR_PARSER_EXPECTED_IDENTIFIER` is reported where a top-level statement should start and the byte is not the start of a name: a `;`, a `}`, a digit, `-`, `"`, `=`, a byte of 0x80 or above, a `:` with no name before it, or a `{` (a top-level object has no name). The position is that byte. The exceptions are `@` (4011, section 4.8) and a control byte (5001, section 2.1). [SRC-008, DOC-076, DOC-077, DOC-023, DOC-024, DOC-025, DOC-112, DOC-113, DOC-114, DOC-115, DOC-078, DOC-079, DOC-119]

`2002 ANVL_ERR_PARSER_EXPECTED_ASSIGN` is reported when the byte after a name (and its base and attributes) is not `:=`, `:` and a base, `@[` or `{`. This includes `=`, `->`, `(`, a base with no `:=` or `{`, and the end of the document. The position is that byte, or the end of the document. A control byte there is `5001` (section 2.1). [SRC-010, DOC-082, DOC-083, DOC-086, DOC-085, DOC-084, DOC-101]

```anvl
x = 1;
```
[DOC-082]

`2003 ANVL_ERR_PARSER_EXPECTED_VALUE` is reported where a value must start and none can. The position is that byte. The cases are: a `;` right after `:=`; the end of the document after `:=`; a line break after `:=`, also the one that ends a line comment there or one inside a block comment there (2.4); a byte that cannot start a value, such as `,` or `}`; and an empty slot in an array, which is a `,` that follows `[`. A control byte there is `5001` (section 2.1). [SRC-012, DOC-087, DOC-088, DOC-074, DOC-089, DOC-090, DOC-091, DOC-118]

```anvl
x := ;
```
[DOC-087]

### 4.7 Nested statements

The braces of an object hold nested statements. A nested statement has the assign form or the block form and may carry an attribute block. It must not have a base: a `:` and a name after a nested name is `4022 ANVL_ERR_PARSER_NESTED_BASE`, reported at the base name, whether the statement is of the assign form or the block form. [DOC-096, DOC-097, DOC-116]

```anvl
o := { p @[a] := 1; q @[b] { r := 2; }; };
```
[DOC-096]

Objects nest in both forms, to the depth that section 8.5 allows. [DOC-098, DOC-099, VAL-066]

The rules of 4.5 and 4.6 hold in an object: a nested statement needs its `:=` (2002), its value (2003) and its `;` (4017), with the positions of the byte found. [DOC-092, DOC-093, DOC-094, DOC-095]

```anvl
o := { a := 1; b = 2; };
```
[DOC-092]

A nested statement that does not start with a name, a `,` after the last nested statement, and an empty object have their own errors (`3001`, `3004`, `4002`, `3010`), which are given in section 8. [VAL-039, VAL-049, VAL-043, VAL-056]

### 4.8 Statements that are not allowed at top level

A module attribute block after the first statement is `3015 ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES`, reported at the `@`. [DOC-100]

An `@` where a statement should start that is not followed by `[` is `4011 ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK`, reported at the `@`. [DOC-102]

A missing include file (`4204 ANVL_ERR_INCLUDE_FILE_NOT_FOUND`, reported at the `include` of its declaration) is reported before any error of the body: both a syntax error of a statement and `4201` of a later `include` are masked by it. [DOC-120, DOC-103]

```anvl
include "nope.anvl";
x := 1;
include "a";
```
[DOC-103]

## 5. Attributes

An attribute block is `@[`, one or more attributes separated by commas, and `]`. Everything in this section describes a document read as AML. A block follows the name (and base) of a statement, or stands in the header of a module. The grammar is `attr-block`, `attribute`, `attr-key` and `attr-raw` in anvl.ebnf; constraints C07 and C08 apply. Blocks are refused in the AMP dialect (section 7).

### 5.1 Attributes in a block

An attribute is a key, and optionally `=` and a value. An attribute with no `=`, or with `=` and an empty value, is a flag: it has a key and no value. [ATT-001, ATT-017]

```anvl
x @[a] := 1;
```
[ATT-001]

An attribute with a value has a key and the text of the value, and the value is read as one scalar. Several attributes are separated by commas. [ATT-002, ATT-003]

```anvl
x @[a=1, b=2] := 1;
```
[ATT-003]

Blanks, line breaks and comments may stand between the pieces of a block: after `@[`, around the key, around `=`, and around the commas. A comment right after `=` is skipped; the value then starts after it. [ATT-004, ATT-089, ATT-090, ATT-018, ATT-019]

A block comment that is not closed, where comments are skipped (after `@[`, after a key, after a comma, after `=`), is `4016 ANVL_ERR_PARSER_UNTERMINATED_COMMENT`, reported at the byte where the comment opens. [ATT-091, ATT-092, ATT-020]

A key is a name as in 4.3: it starts with an ASCII letter or `_` and continues with ASCII letters, digits and `_`. Keys are case-sensitive. [ATT-021, ATT-093]

### 5.2 Values

A value is raw text. It runs from the first byte after `=` and its blanks to the first `,` or `]` that is not inside a double-quoted string, and the blanks at its end are not part of it. A `,` or `]` inside a quoted string is part of the string, whether the string starts the value or follows other text, and a `\"` inside the string does not end it. Comments are not recognised in the value: the bytes `//` and `/*` are part of its text. [ATT-012, ATT-095, ATT-096, ATT-013, ATT-014]

The text is then read as one scalar:

- `true` and `false` give a bool, `null` gives null; [ATT-005, ATT-094, ATT-006]
- a double-quoted string gives a string; [ATT-007, ATT-096]
- a number gives a number, with the integer or float kind that it has as a statement value; [ATT-008, ATT-009]
- anything else gives a bare word whose text is the raw text. This includes text with blanks in it, text that starts like a number but is not one (`1.`), and text that starts with a string but has more after it (`"s" x`). The words `include`, `import` and `vars` are bare words here, not errors (3.2). Such a value is not an error. [LEX-024, ATT-010, ATT-011, ATT-015, ATT-097]

```anvl
x @[a=1 2] := 1;
```
[ATT-011]

A value runs to the next `,` or `]`, so `a=1 b=2` is one attribute whose value is the text `1 b=2`. [ATT-016]

A value must not start with `[`, `(`, `{`, a backtick or `@`. The error is `2006 ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE`, reported at the first byte of the value. [ATT-022, ATT-023, ATT-024, ATT-025, ATT-026, ATT-027]

```anvl
x @[a=[1]] := 1;
```
[ATT-023]

A value must not start with `$`. The error is `2009 ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_ATTRIBUTE`, reported at the `$`. [ATT-028, ATT-029]

```anvl
x @[a=$b] := 1;
```
[ATT-028]

A double-quoted value that is not closed before the end of the document runs to the end, and the block is then `3100 ANVL_ERR_PARSER_UNEXPECTED_TOKEN`, reported at the end of the document. [ATT-056]

### 5.3 Keys, commas and empty blocks

A block must hold at least one attribute. An empty block is `2008 ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK`, reported at the `]`. Blanks and comments do not count as an attribute. [ATT-035, ATT-036]

```anvl
x @[] := 1;
```
[ATT-035]

A key must start with an ASCII letter or `_`. A digit, a quote, `-` or `=` where a key is expected is `4012 ANVL_ERR_PARSER_INVALID_ATTRIBUTE`, reported at that byte. [ATT-037, ATT-038, ATT-039, ATT-098]

Attributes are separated by one comma. A comma before the first attribute, a comma after the last, and two commas in a row are `4012`, reported at the byte where a key was expected: the leading comma, the second comma of a pair, or the `]`. [ATT-030, ATT-031, ATT-032]

```anvl
x @[a=1,] := 1;
```
[ATT-030]

Two attributes with no comma between them are `3014 ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES`, reported at the start of the second key. This holds when the first attribute is a flag; after a value, the next key is part of the value (5.2). [ATT-033, ATT-034, ATT-076]

```anvl
x @[a b] := 1;
```
[ATT-033]

A key that is a keyword (`true`, `false`, `null`, `vars`, `import`, `include`) is `4004 ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD`, reported at the key. A key that merely starts with a keyword, or that differs from one in case, is allowed. [ATT-041, ATT-042, ATT-099, ATT-043, ATT-044, ATT-045, ATT-021, ATT-100]

A key must not repeat in one block. The error is `4013 ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY`, reported at the repeated key. A flag and a valued attribute count the same. [ATT-046, ATT-047, ATT-101]

After a key, and the blanks and comments that follow it, the next byte must be `=`, `,`, `]` or the start of a key. Any other byte (such as `-`, which ends the key) is `3100`, reported at that byte. [ATT-040]

A block that is not closed before the end of the document is `3100`, reported at the end of the document. [ATT-054, ATT-055]

### 5.4 Attribute blocks on statements

A statement takes at most one attribute block. A second block is `4011 ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK`, reported at the `@` of the second block. This holds for the assign form, the block form, and a nested statement. [ATT-048, ATT-049, ATT-050, ATT-085]

```anvl
x @[a] @[b] := 1;
```
[ATT-048]

An `@` after a statement name (or its base) that is not directly followed by `[` is `4011`, reported at the `@`. This includes an `@` that ends the document. [ATT-051, ATT-052, ATT-053, ATT-102, ATT-103]

The block comes after the base and before the tail. Once the block has been read, the next byte must start the tail; otherwise the error is `2002 ANVL_ERR_PARSER_EXPECTED_ASSIGN` at that byte (at the end of the document when the document ends). [ATT-057, ATT-058]

A nested statement takes an attribute block in the same place, with the same rules, and the errors are reported at the same bytes. This is shown for `2006`, `2008`, `2009`, `3014`, `3100` (a byte after a key), `4004`, `4011` (an `@` without `[`), `4012`, `4013`, `4016` and `2002` (the byte after the block). [ATT-059, ATT-060, ATT-061, ATT-062, ATT-104, ATT-105, ATT-106, ATT-107, ATT-108, ATT-109, ATT-110, ATT-111]

```anvl
o := { p @[a=1,b=2] := 1; };
```
[ATT-059]

An attribute block before a nested statement name is not part of the statement, and is rejected as an invalid start of a nested statement (`4002 ANVL_ERR_PARSER_INVALID_KEY_IN_OBJECT`, reported at the `@`). [ATT-063]

The attributes of one statement do not interact with those of another, except that a based statement inherits the attributes of its base (9.1). The same key may appear on different statements. [ATT-088, INH-058]

### 5.5 Module attributes

A module attribute block stands in the header, after the includes and before the first statement. It has the grammar and the rules of 5.1 to 5.3. [ATT-064, ATT-065]

```anvl
@[a]
x := 1;
```
[ATT-064]

A header may hold several blocks. Their attributes are all attributes of the module. [ATT-066]

A header may hold attributes and no statements, and no blank is needed between the block and the first statement. [ATT-067, ATT-068]

A key must not repeat across the blocks of one header, or inside one block. The error is `4013`, reported at the repeated key. A flag and a valued attribute count the same. [ATT-069, ATT-070, ATT-116]

The errors of 5.1 to 5.3 are reported for a module block with the same codes. The positions are those of the byte found, for a block that starts at the first byte of the document: `2008` at the `]`, `2006` and `2009` at the first byte of the value, `4004` and `4012` at the byte where a key was expected (the key itself, a leading comma, a second comma, or the `]` after a trailing comma), `3014` at the second key, `4016` at the opening of the comment, and `3100` at the end of the document or at the byte after a key that cannot follow it. [ATT-071, ATT-072, ATT-073, ATT-074, ATT-075, ATT-076, ATT-077, ATT-112, ATT-113, ATT-114, ATT-115, ATT-078]

A module attribute block after the first statement is `3015 ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES`, reported at the `@`. [ATT-079, ATT-080, ATT-081]

```anvl
x := 1;
@[a]
y := 2;
```
[ATT-079]

An `@` at the start of a statement that is not followed by `[` is `4011`, reported at the `@`. [ATT-082, ATT-083, ATT-084]

Module attributes are per document. An included document may have module attributes, and a key that is in the including document is not a duplicate. [ATT-086]

A module attribute block after an include declaration is allowed; an include declaration after a module attribute block is `4201 ANVL_ERR_INCLUDE_NOT_FIRST`, reported at the `include` keyword. [DOC-004, ATT-087]

## 6. Includes

An include declaration names another document whose statements join the module. The grammar is `include-decl` in anvl.ebnf; constraints C05 and C06 apply. Includes are not allowed in the AMP dialect (section 7). Whether a load follows them depends on how its text reached the reader (6.8), and a load may reach the included files through a reader that the caller gives it (6.9).

### 6.1 Syntax and position

An include declaration is the word `include`, a path in double quotes, and a `;`. Blanks and comments may stand between the pieces, and no blank is needed between the word and the quote. [INC-001, INC-020, INC-021]

```anvl
include "a.anvl";
x := 1;
```
[INC-001]

A header may hold any number of include declarations. They stand after the shebang (if any) and before the module attribute blocks and the statements. [INC-022, DOC-004]

An include declaration that comes after a module attribute block, or after the first statement, is `4201 ANVL_ERR_INCLUDE_NOT_FIRST`, reported at the word `include`. [INC-027, ATT-087, DOC-035]

```anvl
x := 1;
include "a.anvl";
```
[INC-027]

The word `include` is read as a declaration only at the start of the header. A name that merely starts with it, such as `includes`, is a statement name. `include` used as a name is covered in 4.3. [DOC-021, DOC-036]

The path is the raw bytes up to the next double quote. It has no escapes: a backslash is an ordinary byte and does not protect a quote, so `include "a\"b.anvl";` ends the path at the second quote and the `b` after it is `3100 ANVL_ERR_PARSER_UNEXPECTED_TOKEN`, reported at the `b`. [INC-062]

A declaration whose path does not start with a double quote is `3100 ANVL_ERR_PARSER_UNEXPECTED_TOKEN`, reported at the byte after the word `include` and its blanks. A single quote does not start a path. [INC-024, INC-025, INC-053]

A declaration with no `;` after the path is `3100`, reported at the first byte after the path and its blanks; at the end of the document the position is the end. [INC-023, INC-054]

A path whose closing quote is missing runs to the end of the document and is `5002 ANVL_ERR_PARSER_UNTERMINATED_STRING`, reported at the end of the document. [INC-026]

### 6.2 Path resolution

A path that starts with `/` is used as written. It is not joined with the directory of the including document, in the root or in an included document. [INC-003, INC-052]

Any other path is resolved against the directory of the document that holds the declaration, not against the working directory of the reader. In a file `sub/a.anvl`, the path `b.anvl` names `sub/b.anvl`. [INC-001, INC-002]

The joined path is the directory of the including document, a `/`, and the path. The directory of the root document is the part of the root's own path, as the reader was given it, before its last `/`. When that path has no `/`, the directory is `.`. A document reached by an include has the joined path as its own path (for example `./sub/a.anvl`), and its directory is taken from that path. [INC-001, INC-002, INC-048, INC-050]

A joined path of 1024 bytes or more is `9002 ANVL_ERR_INVALID_ARGUMENT`, reported at the word `include` of the including document. A path used as written is held to the same limit. A path one byte shorter is resolved normally. [INC-016, INC-017, INC-018, INC-019]

The directory counts toward the limit, so the longest path that can be written depends on the path of the including document, not on where the files lie on disk. A relative path of 1022 bytes is too long in a root `main.anvl` (the directory is `.`), a path of 1020 bytes is too long in a root `sub/main.anvl`, and a path of 1018 bytes is too long in an included document `./sub/a.anvl`; each is one byte longer than the longest path that is resolved. [INC-017, INC-016, INC-049, INC-048, INC-051, INC-050]

An empty path, and a path that names a directory, are `4204 ANVL_ERR_INCLUDE_FILE_NOT_FOUND`. [INC-014, INC-015]

### 6.3 Load order

All included documents are loaded before any body is read. The order is depth first, in the order the declarations are written: a document, then each document it includes, in turn. The root document is document 0. In a root that includes `a` and `b`, where `a` includes `c`, the order is root, `a`, `c`, `b`. [INC-005]

```anvl
include "a.anvl";
include "b.anvl";
```
[INC-005]

Bodies are then read in the same order, and the first error ends the load. An error in the body of the root hides an error in an included document. An error in an included document earlier in the order hides one in a later document. An error in a document hides an error in a document that it includes. [INC-029, INC-030, INC-055]

An error found while loading (a missing file, a cycle, a path that is too long, or an error in the header of an included document) is reported before any body error, including a body error in the root. [INC-028, INC-047, INC-056, INC-057]

### 6.4 Identity, repeats and cycles

A document is identified by the file, not by the text of the path. Including the same file again, by the same path or by another spelling of it, uses the document that is already loaded; no second document is made and no error is reported. [INC-007, INC-008]

A file included from two documents, a diamond, is loaded once. [INC-006]

A document that includes, directly or through other documents, a file that is still being loaded is a cycle. The error is `4206 ANVL_ERR_INCLUDE_CYCLIC`, reported at the word `include` of the document whose declaration closes the cycle. A document that includes itself is a cycle. [INC-009, INC-010, INC-011]

```anvl
include "main.anvl";
```
[INC-010]

### 6.5 Missing files and where errors are reported

An include whose file cannot be found is `4204`. [INC-004, INC-012] A file that exists but cannot be read (permissions) is also `4204` (not probed: file permissions cannot be kept in the probe tree).

The loading errors (4204, 4206 and 9002) are reported at the word `include` of the document that holds the declaration, and the error names that document as its source. For an include in the root, the source is the root. For an include in an included document, the source is that document and the position is in that document. [INC-012, INC-013, INC-009, INC-010, INC-011, INC-017, INC-051]

An error in the header or the body of an included document is reported in that document, at the byte where it is found, and the error names that document as its source. A header error such as an invalid shebang is at the first byte of the included document. [INC-031, INC-032, INC-034]

### 6.6 The dialect of an included file

The dialect of an included file is chosen by that file alone: its shebang if it has one, otherwise its extension. It does not depend on the extension or the dialect of the including document. [INC-033, INC-035, INC-036]

A root in AML may include a file in AMP. The AMP rules (section 7) then apply to the included file, and an error is reported in that file. [INC-033, INC-034]

A shebang in the included file decides over its extension. [INC-035, INC-036]

An included file whose shebang names no dialect is `2011 ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT`, reported at the first byte of the included file. [INC-032]

An included file that is AnvilScript (by its extension `.asl` or `.anvs`) is `2012 ANVL_ERR_HEADER_ASL_NOT_SUPPORTED` in a reader built without AnvilScript, reported at the first byte of the included file. [INC-037, INC-098]

An AMP document must not hold an include declaration; see section 7. [INC-046]

### 6.7 Merged top-level names

The top-level names of the root and of all included documents form one set, and the order of documents does not matter. A base or a variable reference may name a statement in another document, in either direction. [INC-042, INC-043, INC-044, INC-058]

```anvl
include "a.anvl";
b := { j := 1; };
```
with `a.anvl` holding `o : b := { k := 2; };`. [INC-042]

An included document with no statements is valid. [INC-045]

A top-level name that is held by two statements of the module is `4053 ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER`, whichever documents hold them. This is found after all bodies have been read, so a body error anywhere hides it. The error is reported in the document that holds the repeat: the statement that comes later in the order of 6.3. It is reported at the name of that statement, and it names that document as its source. [INC-038, INC-039, INC-040, INC-041, INC-059, INC-060]

- A name in the root and the same name in an included document: the repeat is in the included document. [INC-038]
- The same name in two included documents: the repeat is in the one that is later in the order. [INC-039]
- The same name twice in one included document: the repeat is its second statement. [INC-040]
- An included document that is later in the order than its includer: the repeat is in the included document. [INC-041]

A module attribute key in an included document is not compared with the keys of other documents (5.5). Both keys are kept. [ATT-086, INC-061]

### 6.8 When includes are followed

Whether a load follows includes depends on how its text reached the reader:

- A load of a file by its path follows includes, as sections 6.1 to 6.7 say. [INC-001]
- A load of text that the caller holds in memory (a buffer or a string, with no file path) refuses includes. This holds for every load of text from memory, whatever the text is for: a document, a schema or a type registry. [INC-077, INC-078]

Text in memory often comes from outside the program, from a network or a user. If it were followed by default, such text could make the program open any file that the program can open.

The caller may choose for either kind of load: to follow includes or to refuse them. The choice replaces the default for that load only. The probes load a file's bytes as text in memory with `--from-memory`, and choose with `--allow-includes` and `--refuse-includes`. [INC-079, INC-080, INC-063, INC-081]

When text in memory follows includes, the directory of the root document is `.`, as for a root path with no `/` (6.2). So a relative path is resolved against the working directory of the reader, and the documents it reaches have the joined path as their own path. [INC-079]

When includes are refused, by default or by the caller's choice, the word `include` where an include declaration may stand (6.1) is `4207 ANVL_ERR_INCLUDE_REFUSED`, reported at the word. With several declarations, the first is refused. Blanks, comments and a shebang may come before it. [INC-063, INC-067, INC-071, INC-077]

```anvl
include "a.anvl";
x := 1;
```
[INC-063, INC-077]

Nothing after the word is read. The path is not resolved and no file is opened or looked up, so the result is the same whether the named file exists or not, for a path used as written and for a path that names a directory. A declaration that would be malformed, such as one with a single-quoted path, `:=` after the word, or a path with no closing quote, is refused in the same way, at the word. [INC-063, INC-064, INC-065, INC-066, INC-068, INC-069, INC-070]

An error earlier in the text is reported first (1.3): an invalid shebang is still 2011. [INC-072]

Refusal changes nothing else, whether it is the default or the caller's choice:

- `include` after a module attribute block or after the first statement is still 4201 (6.1). [INC-073, INC-074, INC-082]
- An include declaration in an AMP document is still 4202 (7.2). An AMP document cannot hold an include, so there is nothing to refuse. [INC-075]
- A document with no include declaration is read as it is without refusal. This covers a name that starts with the word, such as `includes`, and the word in a string or a comment. [INC-076, INC-078]

### 6.9 Include readers

A caller may give a load an include reader. The reader is then the only way the load reaches an included file. For each include declaration that is followed, in the root and in every included document, the reader is given a path and returns either the bytes of the file or the answer that there is no such file. The path is relative to the root document: [INC-083, INC-084]

- for a declaration in the root, the path as written; [INC-083]
- for a declaration in an included document, the path of that document as the reader was given it, joined with the declaration's path by the rule of 6.2, so that `sub/a.anvl` including `b.anvl` gives `sub/b.anvl`; [INC-096]
- for a path that starts with `/`, the path as written, in the root and in an included document. [INC-085]

The reader is never given the root's own path. So what it is asked does not depend on how the root was named (relative, with folders, or absolute) or on whether the root came from memory. [INC-095, INC-097, INC-093]

A reader is given for one load and does not change any other load. When the caller gives none, the files are read from the file system: these paths are resolved against the directory of the root, which is `.` for text in memory, and the results are those of 6.2. A host may replace the file system for every load of a program, for example to read files from a bundle in a browser. Such a replacement stands in for the file system and is not an include reader: it is asked for the joined paths of 6.2, and like the file system it is never asked while includes are refused. The probes give the folder reader below with `--include-folder <folder>`, where the folder is relative to the probe's directory, and load the root by its absolute path with `--absolute-root`. [INC-001, INC-079, INC-095]

When the reader answers that there is no such file, the include is `4204`, reported as for a missing file (6.5): at the word `include` of the document that holds the declaration, and with that document as the source. [INC-094, INC-090]

A reader may refuse a path that names a file it could read. A refused path is reported exactly as a missing one, with the same code, position and source, so a document cannot tell a file that was refused from a file that does not exist. [INC-085, INC-086, INC-094]

While includes are refused (6.8), the reader is never asked: the word `include` is `4207`, and nothing after it is read. Giving a reader does not by itself make a load follow includes, so text in memory with a reader and no choice by the caller still refuses them. [INC-091, INC-092, INC-093]

The folder reader comes with every ANVL implementation. The caller gives it one folder. It treats the root document as standing at the top of that folder, so it reads each path it is given relative to the folder, and it refuses (with `4204`, as above):

- a path that starts with `/`, or any other path that the host treats as absolute; [INC-085]
- a path whose `..` segments lead above the folder; a `..` that stays inside the folder, as in `sub/../a.anvl`, is allowed; [INC-086, INC-090, INC-087]
- a path that reaches a file outside the folder through a symbolic link; the `..` check is made after symbolic links are followed; [INC-088]
- a path that names anything other than a regular file, such as a directory or a device. [INC-089, INC-085]

A file next to the root document but outside the folder cannot be reached: the folder reader does not look anywhere else. [INC-084, INC-097]

```anvl
include "../outside.anvl";
x := 1;
```
[INC-086]

## 7. The AMP dialect

AMP is a restricted dialect of the module language. A document is AMP when its shebang is `#!amp`, or when it has no shebang and its file name ends in `.amp`. A shebang decides over the extension: a `.anvl` file with `#!amp` is AMP, and a `.amp` file with `#!aml` is AML. The syntax of AMP is that of AML (anvl.ebnf), with the refusals of constraint C26 given below. Section 6 and the section on dialect selection say how a dialect is chosen. [AMP-001, AMP-003, INC-036]

```anvl
x := 1;
```
(as a `.amp` file). [AMP-001]

### 7.1 What AMP accepts

An AMP document holds statements of the assign form. A value is a scalar (string, blob, bare word, number, bool or null), or a flat array or tuple whose elements are scalars. The lexical rules, the trailing comma, comments and line breaks of both kinds are those of AML. [AMP-002]

The element count rules of AML apply: an empty array is `4009 ANVL_ERR_PARSER_ARRAY_CANNOT_BE_EMPTY` and a tuple of one element is `3013 ANVL_ERR_PARSER_TUPLE_TOO_FEW_ELEMENTS`, as in 8.2 and 8.3. [AMP-041, AMP-042]

Three name rules are the same as in AML: a name that is a keyword is `4003 ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD`, a name that does not start as a name is `2001 ANVL_ERR_PARSER_EXPECTED_IDENTIFIER`, and a top-level name that is held by two statements is `4053 ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER`, at the name of the second. [AMP-039, AMP-040, AMP-037]

```anvl
// c
/* d */ x := [1, `ab`, "s", true, null, bare, 1.5,];
y := (1, 2,);
z := 3;
```
[AMP-002]

### 7.2 What AMP refuses

Attribute blocks, bases, the block form, objects as values, variable references and collections as elements, as refused below, are accepted in AML. The paired probes read such inputs as AML. The include declaration, a module attribute block after the first statement and an empty array as an element are not accepted in AML either; they give other errors there (as said below). [AMP-026, AMP-027, AMP-028, AMP-029, AMP-045]

**Include declarations.** An include declaration in the header is `4202 ANVL_ERR_INCLUDE_AMP_FORBIDDEN`, reported at the word `include`. This holds for a declaration with a valid path and for the text `include := 1;`. [AMP-004, AMP-005, INC-046]

```anvl
include "a.amp";
x := 1;
```
[AMP-004]

After the first statement, the word `include` is `4003 ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD`, reported at the byte after the word, both for a declaration (`include "a.amp";`) and for a statement name (`include := 2;`). In AML the same declaration is `4201 ANVL_ERR_INCLUDE_NOT_FIRST` at the word. [AMP-006, AMP-046, AMP-030]

**Attribute blocks.** A module attribute block at the start of the document is `3100 ANVL_ERR_PARSER_UNEXPECTED_TOKEN`, and a statement attribute block (after the name) is `3100`. Each is reported at the `@`. [AMP-007, AMP-008]

```anvl
x @[a] := 1;
```
[AMP-008]

A module attribute block after the first statement is `2001 ANVL_ERR_PARSER_EXPECTED_IDENTIFIER` in AMP; in AML it is `3015 ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES`. [AMP-015, AMP-031]

**Bases and the block form.** A base is `3100`, reported at the `:` that starts it, for both the assign form and the block form. The block form `x { ... };` is `3100`, reported at the `{`. [AMP-009, AMP-010, AMP-011]

```anvl
x { a := 1; };
```
[AMP-011]

**Objects.** An object as the value of a statement is `3100`, reported at the `{`. [AMP-012, AMP-038]

```anvl
x := { a := 1; };
```
[AMP-012]

An object as an element of an array or tuple is `4401`, not `3100` (below). [AMP-018, AMP-021]

**Variable references.** A `$` where a value starts is `3100`, reported at the `$`, for the value of a statement, for an element of an array and for an element of a tuple. [AMP-013, AMP-014, AMP-025, AMP-044]

**Elements that are not scalars.** An element of an array or of a tuple must be a scalar. An element that is itself an array, a tuple or an object is `4401 ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR`, reported at the first byte of that element. This holds for the first element of an array or tuple, for a later element, for an empty array as an element, and in a statement other than the first. [AMP-016, AMP-017, AMP-018, AMP-019, AMP-020, AMP-021, AMP-022, AMP-043, AMP-023, AMP-024]

```anvl
x := [1, 2, [3]];
```
[AMP-022]

In AML, the same collections are valid elements. An empty array as an element is the exception: in AML `[[]]` is `4009` at the inner `]`. [AMP-028, AMP-047]

### 7.3 Fragments

A value fragment that starts with `#!amp` is read with the rules above. A flat array is accepted. An object is `3100` at the `{`, a variable reference is `3100` at the `$`, and an array or tuple element that is not a scalar is `4401` at that element. Each position is on the line after the shebang. [AMP-032, AMP-033, AMP-034, AMP-035, AMP-036]

```anvl
#!amp
[1, 2]
```
(read as a fragment). [AMP-032]

## 8. Values and collections

This section describes the kinds of value a statement can hold, the three collections (array, tuple, object), the nesting limit, and standalone value fragments. Section 3 gives the spelling of each scalar. The productions are `value`, `array`, `tuple`, `object-value`, `object-body` and `fragment` in anvl.ebnf; the constraints are C14 to C17, C33 and C39.

### 8.1 Value kinds

A value has one of ten kinds. The dump names them `NULL`, `BOOL`, `NUMERIC`, `STRING`, `BARE`, `BLOB`, `ARRAY`, `TUPLE`, `OBJECT` and `VARREF`. [VAL-001, VAL-002, VAL-005, VAL-006, VAL-012]

```anvl
n := null;
b := true;
i := 12;
f := 2.5;
s := "s";
w := word;
k := @png`ab`;
```
[VAL-001]

The first value byte decides the kind: `[` starts an array, `(` a tuple, `{` an object, `$` a variable reference, and a byte that can start a scalar starts a scalar (`value` in anvl.ebnf). A collection holds values of any kind, in any mixture, including other collections and objects. [VAL-002, VAL-003, VAL-004, VAL-005, VAL-006, INC-043]

```anvl
a := [1, "s", true, null, word, @png`ab`];
```
[VAL-002]

A variable reference is allowed as an array element and as a tuple element in a document. [VAL-012, VAL-101]

### 8.2 Arrays

An array is `[`, one or more values separated by `,`, and `]`. An array of one element is valid. [VAL-007]

```anvl
a := [1];
```
[VAL-007]

An array may hold objects, arrays and tuples. [VAL-003, VAL-004, VAL-005]

```anvl
a := [{x := 1;}, {y := 2;}];
```
[VAL-003]

One trailing `,` before `]` is allowed. [VAL-008]

Blanks, line breaks and comments (`// ...` and `/* ... */`) are allowed after the opener, around every element and around every `,`, including before the closing `]` after a trailing `,`. [VAL-010, VAL-013, VAL-102]

```anvl
a := [
  1, // one
  /* two */ 2
  ,
  3,
];
```
[VAL-010]

An empty array is an error. `4009 ANVL_ERR_PARSER_ARRAY_CANNOT_BE_EMPTY` is reported at the `]`. Blanks and comments between the brackets do not change this. [VAL-015, VAL-016]

An empty element (`[1,,2]`, `[,1]`) is `2003 ANVL_ERR_PARSER_EXPECTED_VALUE`, reported at the second `,` or at the first `,`. [VAL-022, VAL-023]

When the byte after an element is neither `,` nor `]`, the array is not closed and the error is `3007 ANVL_ERR_PARSER_MISSING_COMMA_IN_ARRAY`, reported at that byte. Another value (`[1 2]`), a `;` (`[1;`) and the wrong closer (`[1,2)`) all give 3007, and so does the end of input right after an element, reported at the end of input. [VAL-024, VAL-025, VAL-026, VAL-027]

When the input ends right after `[` or right after a `,`, the error is `3008 ANVL_ERR_PARSER_EXPECTED_ARRAY_CLOSE`, reported at the end of input. [VAL-028, VAL-029]

### 8.3 Tuples

A tuple is `(`, at least two values separated by `,`, and `)`. The rules for elements, blanks, line breaks and comments are those of arrays. A tuple may hold values of any kind. One trailing `,` before `)` is allowed. [VAL-011, VAL-009, VAL-014, VAL-006, VAL-103]

```anvl
t := (1, 2,);
```
[VAL-009]

A tuple with fewer than two elements is an error:

- `()` is `3012 ANVL_ERR_PARSER_EMPTY_TUPLE_NOT_ALLOWED`, reported at the `)`. [VAL-017]
- One element, with or without a trailing `,`, is `3013 ANVL_ERR_PARSER_TUPLE_TOO_FEW_ELEMENTS`, reported at the `)`. [VAL-018, VAL-019]

An empty element (`(1,,2)`, `(,1)`) is `4007 ANVL_ERR_PARSER_EMPTY_TUPLE_ELEMENT`, reported at the `,` that ends the empty slot: at the second `,` in `(1,,2)` and at the first `,` in `(,1)`. [VAL-020, VAL-021]

When the byte after an element is neither `,` nor `)`, the error is `4006 ANVL_ERR_PARSER_EXPECTED_COMMA_IN_TUPLE`, reported at that byte. Another value (`(1 2)`) and the wrong closer (`(1, 2]`) give 4006, and so does the end of input right after an element. [VAL-030, VAL-031, VAL-032]

When the input ends right after `(` or right after a `,`, the error is `3009 ANVL_ERR_PARSER_EXPECTED_TUPLE_CLOSE`, reported at the end of input. [VAL-033, VAL-034]

### 8.4 Objects as values

An object value is `{`, one or more nested statements, and `}` (`object-body`). A nested statement has the assign form (`a := 1;`) or the block form (`c { d := 2; };`). Its value may be any value, including another object. Each nested statement ends with its own `;`. [VAL-035, VAL-036]

```anvl
o := {a := {b := 1;}; c {d := 2;};};
```
[VAL-036]

Blanks, line breaks and comments are allowed before each nested statement and before the closing `}`. [VAL-037]

The `;` that ends the statement holding a value must follow the closing `}`, `]` or `)` after blanks only. A line break, a comment, or the end of the line between the closer and the `;` is `4017 ANVL_ERR_PARSER_UNTERMINATED_STATEMENT`, reported at the first byte after the closer and its blanks. [VAL-038, VAL-061, VAL-062, VAL-063, VAL-064, VAL-065, VAL-114]

```anvl
o := { a := 1; } ;
```
[VAL-038]

An empty object is `3010 ANVL_ERR_PARSER_EMPTY_OBJECT_NOT_ALLOWED`, reported at the `}`, which may be on a later line. [VAL-039, VAL-040]

When the input ends before the closing `}`, the error is `3003 ANVL_ERR_PARSER_EXPECTED_OBJECT_CLOSE`, reported at the end of input. This holds after the opener and after a complete nested statement. [VAL-041, VAL-042]

Nested statements are not separated by `,`. A `,` after a nested statement's value is `3004 ANVL_ERR_PARSER_TRAILING_COMMA_IN_OBJECT`, reported at the `,`, only when only blanks and line breaks lie between it and the closing `}`. The same holds for a `,` where a nested statement should start, after a `;` or right after the `{`. [VAL-043, VAL-044, VAL-045, VAL-100]

```anvl
o := {a := 1,};
```
[VAL-043]

In every other case a `,` where `;` belongs is `4017 ANVL_ERR_PARSER_UNTERMINATED_STATEMENT`, reported at the `,`. This includes a `,` followed by another statement and a `,` followed by a comment and `}`. A nested statement with no `;` at all is 4017, reported at the byte after the value. [VAL-046, VAL-047, VAL-048]

```anvl
o := {a := 1, b := 2;};
```
[VAL-046]

Where a nested statement should start, these bytes decide the error:

- `;`, `,`, `:`, `=`, `)` and `]` give `3001 ANVL_ERR_PARSER_EXPECTED_OBJECT_FIELD`, reported at that byte. A `,` followed by another statement is 3001 here, as in `{a := 1;,b := 2;}`; a `,` followed only by blanks and `}` is 3004. [VAL-049, VAL-050, VAL-051, VAL-052, VAL-053, VAL-054, VAL-055, VAL-045]
- A digit, a string, `-`, `#`, `!`, `.`, `$` and `@[` give `4002 ANVL_ERR_PARSER_INVALID_KEY_IN_OBJECT`, reported at that byte. [VAL-056, VAL-057, VAL-058, VAL-059, VAL-060, VAL-110, VAL-111, VAL-112]
- An `@` that is not followed by `[` (`{@a := 1;}`) gives `4011 ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK`, reported at the `@`. [VAL-113]

```anvl
o := {;};
```
[VAL-050]

### 8.5 The nesting limit

Arrays, tuples and objects share one nesting counter. An object counts in both of its forms: the assign form (`a := {...};`) and the block form (`a {...};`), and so does an object that is an element of an array or tuple. A depth of 256 is accepted. The opening bracket of level 257 is `4023 ANVL_ERR_PARSER_NESTING_TOO_DEEP`, reported at that bracket (`[`, `(` or `{`). The limit holds for arrays alone, tuples alone, objects in assign form alone, objects in block form alone, and for a mixture of the three. [VAL-066, VAL-067, VAL-068, VAL-069, VAL-070, VAL-071, VAL-072, VAL-073, VAL-074, VAL-075, VAL-104, VAL-105]

A scalar does not count: the scalar inside 256 arrays is accepted. Siblings do not add up: the counter drops again when a collection closes. [VAL-066, VAL-076]

In a fragment the same limit applies, counted from the outermost bracket of the fragment: 256 levels are accepted and the opening bracket of level 257 is 4023 at that bracket. [VAL-077, VAL-078]

### 8.6 Fragments

A fragment is one value on its own, with no statement around it. The fragment is read with the rules of a document value: the same scalars, collections and object bodies. [VAL-079, VAL-080, VAL-081, VAL-082, VAL-083, VAL-087]

```anvl
{a := [1, 2]; b {c := 3;};}
```
[VAL-083]

Before and after the value, blanks, line breaks and comments are allowed. One `;` may follow the value, after blanks and line breaks; it is optional. A comment may stand between the value and the `;`. [VAL-084, VAL-085, VAL-086, VAL-108, VAL-109]

Anything after the value and its optional `;` is `3100 ANVL_ERR_PARSER_UNEXPECTED_TOKEN`, reported at the first byte left over. This covers a second value, a second `;`, and a whole statement. [VAL-092, VAL-093, VAL-094]

Empty or blank input is `2003 ANVL_ERR_PARSER_EXPECTED_VALUE`, reported at the end of input (line 1, column 1 for input of no bytes). [VAL-095, VAL-106]

The empty array, the empty object and the one-element tuple are errors as in a document, with the same codes. [VAL-096, VAL-097, VAL-098] A `,` before the closing `}` of an object is 3004 as in a document. [VAL-099]

A variable reference (`$name`) is not allowed in a fragment, at any depth: at the top, as an array element, or as a nested statement's value, also when it lies deeper (a tuple element in an array in an object). The error is `2010 ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_FRAGMENT`, reported at the end of input, not at the `$`. [VAL-088, VAL-089, VAL-090, VAL-107]

```anvl
[$a]
```
[VAL-089]

When the value itself does not parse, its own error is reported and 2010 is not. [VAL-091]

## 9. Inheritance

Syntax is defined by `top-statement`, `based-tail` and `base-clause` in spec/grammar/anvl.ebnf; the rules for the base are constraint C12 there. This section states what a base means and which errors it can cause.

### 9.1 The base clause and the resolved value

A top-level statement may name a base after its own name: `b : a := { ... };`. The base must be the name of another top-level statement whose value is an object. Both statements are ordinary statements; `b` is a new object that starts from the fields of `a`. [INH-001]

The resolved value of a based statement is the list of its own fields, in the order written, followed by every field of the base that it does not itself write. Inherited fields keep the base's order. [INH-001, INH-026]

```anvl
a := { x := 1; y := 2; };
b : a := { y := 3; z := 4; };
```

The dump shows `b` with `base="a"` and `count=3`: its own `y` (3) and `z`, then `x` from `a`. The `y` of `a` is not inherited, because `b` writes `y`. [INH-001]

A based statement also inherits the attributes of its base. Its attributes are those it writes, in the order written, followed by every attribute of the base whose key it does not write. Inherited attributes keep the base's order. A based statement with no attribute block has the attributes of its base. [INH-005, INH-058]

```anvl
a @[k=1, m] := { x := 1; };
b : a @[k=2, n] := { y := 2; };
```

The attributes of `b` are its own `k` (2) and `n`, then `m` from `a`. The `k` of `a` is not inherited, because `b` writes `k`. [INH-058]

A based statement may carry an attribute block after the base: `b : a @[k=v] := { ... };`. The attributes it writes are its own. [INH-006]

Keys are compared by name only: a flag and a valued attribute with the same key are the same key. A statement replaces an inherited flag by writing the key with a value, and an inherited value by writing the key as a flag. [INH-059, INH-060]

A statement that writes a key with the value `null` has that key as its own, with the value null, and the base's attribute of that key is not inherited. A consumer that reads a null attribute as absent sees the base's attribute removed. There is no other way to remove an inherited attribute, as there is none to remove an inherited field. [INH-061]

Inheriting never makes a key repeat in a statement: `4013` (5.3) concerns the keys written in one block. [INH-058]

A block-form statement with a base inherits the attributes in the same way. [INH-062]

A field inherited from the base keeps the attributes written on it; they are the field's own. A field that the based statement writes has only the attributes written on it: the override replaces the field together with its attributes (9.2). [INH-064, INH-065]

Module attributes (5.5) belong to a document. No statement inherits them. [INH-066]

A reference is not a base: `c := $a;` gives `c` a reference value (section 10) and none of the attributes of `a`. [INH-067]

For every top-level statement, a reader reports the name of its base as written, or that it has none. For every attribute of a statement, a reader reports whether the statement writes it or inherits it, and for an inherited attribute the name of the statement that writes it. In the dump, the line of an inherited attribute ends with `from=` and that name; the line of an attribute the statement writes has no `from`. [INH-001, INH-005, INH-058, INH-063]

A writer writes the attributes a statement writes and never the ones it inherits, so a document read and written again keeps each statement's own attributes (spec/grammar/canonical.md, section 2, rule 3).

A block-form statement may have a base: `b : a { y := 2; };`. It is read as a statement of kind `OBJECT_BLOCK` with the same resolved fields as the assign form. [INH-007]

A field that is a reference (section 10) stays a reference in the inheriting object, and it resolves the same way. [INH-008]

### 9.2 Override replaces the whole field

A field that the based statement writes replaces the inherited field of the same name. The replacement is whole, also when both are objects: the fields of the inherited object are not merged into the new one. [INH-002]

```anvl
a := { o := { p := 1; q := 2; }; };
b : a := { o := { p := 9; }; };
```

In `b`, the field `o` holds only `p` (value 9). `q` is not present. [INH-002]

### 9.3 Chains and order

A base may itself have a base. The resolved value of the last statement holds the fields of the whole chain, the nearest base overriding the farther ones: if `a` writes `x`, and `b` (based on `a`) writes `x` again, a statement `c` based on `b` gets the `x` of `b`. [INH-003, INH-027]

Attributes follow the same rule. The attributes of a base are those it writes and those it inherits, so the nearest statement that writes a key gives it, and the reader names that statement. [INH-063]

```anvl
a @[k=1, p] := { x := 1; };
b : a @[k=2, q] := { y := 2; };
c : b @[r] := { z := 3; };
```

`c` has `r`, then `k` (2) and `q` from `b`, then `p` from `a`. [INH-063]

The base may stand after the statement that names it: the order of top-level statements does not matter, for the fields and for the attributes. [INH-004, INH-069]

### 9.4 Bases across includes

A base is looked up among the top-level statements of the root document and of the included documents together, also those included through another included document. A statement may name a base from an included document, and an included document may name a base from the root document that includes it. [INH-021, INH-022, INH-032]

A base that no document supplies is reported as in 9.7, also when the based statement is in an included document. [INH-023]

The attributes of a base in an included document are inherited in the same way. [INH-068]

### 9.5 Only top-level statements have a base

A statement inside an object must not have a base. It is reported as `4022 ANVL_ERR_PARSER_NESTED_BASE`, at the first byte of the base name, for the assign form and for the block form, in an object at the top level and in an object nested inside another. [INH-012, INH-013, INH-030]

### 9.6 The base must be an object

`4020 ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT` has two triggers.

1. The based statement itself is not an object. After `b : a :=` the value must be an object written as `{ ... }`. Anything that is not an object there (a number, an array, a reference, a bare word) is reported at the first byte of that value, as a syntax error (category `ANVIL_ERR_SYNTAX`). [INH-009, INH-024, INH-025, INH-037]

   ```anvl
   y : b := 1;
   ```

2. The base names a statement whose value is anything that is not an object: a number, a string, an array, a tuple, `true`, `null` or a bare word. It is reported at the first byte of the base name, as a resolve error (category `ANVIL_ERR_RESOLVE`). [INH-010, INH-029, INH-031, INH-033, INH-034, INH-035, INH-036]

   ```anvl
   a := 1;
   b : a := { c := 1; };
   ```

A statement whose value is a reference is not an object, even when the reference points to an object. Naming it as a base is the second trigger. [INH-011]

### 9.7 Resolver errors with no position

The three errors below are reported with no position (line 0, column 0).

`4051 ANVL_ERR_RESOLVER_MISSING_BASE`: the base names no top-level statement. [INH-016, INH-020]

`4050 ANVL_ERR_RESOLVER_CYCLE_DETECTED`: the bases form a cycle. A statement that names itself is a cycle, and so is a cycle of two or of three statements. [INH-014, INH-015, INH-028]

`4052 ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS`: the base is a statement in block form. A block-form statement cannot be a base, also when it has a base of its own. [INH-017, INH-018, INH-019]

```anvl
a { x := 1; };
b : a := { y := 2; };
```

[INH-017]

### 9.8 Order of resolver errors

When a module has several of the errors 4020 (second trigger), 4050, 4051, 4052, 4053 and 4054, the reader reports one of them. The rule has four steps, taken in this order; the first step that finds a fault decides.

1. Duplicate top-level names (4053) are found first, over the whole module. A duplicate is reported before any base error, base cycle or reference cycle. [INH-038, INH-039, INH-040, INH-041, INH-042]
2. Then each based statement is checked, in text order (the root document and its included documents in load order, 6.3). A base that names no statement is 4051, a base that names a block-form statement is 4052, and a base that names a statement whose value is not an object is 4020. The first based statement that fails decides; the three errors have no order among themselves other than the text order of the based statements. [INH-043, INH-044, INH-045, INH-046, INH-047, INH-048]
3. Then, only when every base passed step 2, base cycles (4050) are found. A base cycle that comes earlier in the text than a statement with a bad base does not change this: the bad base is reported. [INH-049, INH-050, INH-051]
4. Last, reference cycles (4054, 10.4), only when steps 1 to 3 found nothing. A base cycle is reported before a reference cycle, wherever each stands in the text. [INH-052, INH-053, INH-054, INH-055, INH-056]

The first trigger of 4020 (9.6) is found while the document is read, so it comes before all of the above. [INH-057]

## 10. References

A reference, written `$name`, stands for the value of a top-level statement. The production is `varref` in spec/grammar/anvl.ebnf; the rule for its spelling is constraint C23.

### 10.1 What a reference names

A reference is `$` followed at once by an identifier. The identifier names a top-level statement. It is not checked against the keywords: `$include`, `$import`, `$vars`, `$true`, `$false` and `$null` are references. [REF-001, REF-007, REF-026]

```anvl
a := 1;
b := $a;
```

The dump shows the reference as a value of type `VARREF` with `target="a"`, `public=NUMERIC` and `resolved=1`. [REF-001]

A reference to a statement whose value is an object has the public type `OBJECT`. [REF-002]

A reference to a statement that is itself a reference takes the value that the second one stands for. [REF-005]

A reference may appear as a statement value, as an array or tuple element, and as a field value in an object. [REF-004]

A reference must not be used in an attribute (2009, section 5) or in a value fragment (2010, section 8). [ATT-028, VAL-088]

### 10.2 Invalid references

`5010 ANVL_ERR_VARS_INVALID_VARREF` is the one code for every malformed reference.

- `$` not followed by an identifier-start byte: at the byte after `$`. This holds for `$` at the end of the statement, for `$1`, and for `$` followed by a blank. [REF-011, REF-012, REF-013]
- A `.` after the identifier (`$a.b`): at the `.`. A reference cannot name a field inside an object. [REF-010]
- The forms `$"text{a}"` and `${a}` are not references. `$` followed by `"` or `{` is reported as above, at that byte. [REF-014, REF-015]

```anvl
a := 1;
b := $a.b;
```

[REF-010]

### 10.3 Resolution

A reference resolves against the top-level statements of the root document and of every included document together. The statement named may stand before or after the reference, in the same document or in another. [REF-003, REF-024, REF-025]

A reference to a name that no document defines is not an error. The document loads with status ok. The dump shows `public=NULL` and `resolved=0`, and the public type reports null. [REF-006]

```anvl
f := $nope;
```

[REF-006]

A top-level statement that refers to itself, and two top-level statements that refer to each other, are unresolved, without an error: the dump shows `resolved=0` and `public=NULL`. [REF-008, REF-009]

### 10.4 Reference cycles

`4054 ANVL_ERR_RESOLVER_REFERENCE_CYCLE`: a reference leads back to an object, array or tuple value that contains the reference. It is reported at the `$` of a reference on the cycle, at any depth in the value. [REF-016, REF-018, REF-037, REF-038] When a module also has other resolver errors, the order is given in 9.8.

When the cycle runs through several references, the error is at the first of them in the text. A reference that is the whole value of a top-level statement is not one of them: in `a := $b; b := [ $c ]; c := { y := $a; };` the error is at the `$c`. [REF-017, REF-036]

```anvl
s1 := { a := $s1; };
```

[REF-016]

### 10.5 The expansion limit

`4055 ANVL_ERR_RESOLVER_EXPANSION_LIMIT`: the loader may set a limit on the size of the expanded document. The language fixes no number. Without the limit, or with a limit of 0, there is no limit: a document whose expansion has billions of nodes is read without error. [REF-023, REF-027]

With a limit, the document is an error when its expanded size, counted as below, is more than the limit. The probes set the limit with `--max-expanded N`. With `--max-expanded 1`, a second statement of one node is over the limit; with 2 it is not. [REF-019, REF-020, REF-028]

The expanded size is counted as follows.

- Every value is one node: a scalar, a blob, an array, a tuple and an object each count one, and so do the elements of an array or tuple and the field values of an object, at any depth. Statement names, attributes and includes count nothing. [REF-019, REF-020, REF-029]
- A reference counts as the whole value it names, each time it appears. `a := [1,2,3]; b := $a;` counts 8: 4 for the array and 4 for the reference. [REF-021, REF-022, REF-033]
- A reference to a name that no statement has counts one node. [REF-031, REF-032]
- A statement with a base counts its own object and every field of its resolved value, the inherited fields too. In `a := { x := 1; }; b : a := { y := 2; };`, `a` counts 2 and `b` counts 3. [REF-029, REF-030]

The statements are added up in order: those of the root document first, then those of the included document. The error is reported at the first byte of the name of the first statement at which the running total is over the limit. [REF-019, REF-021, REF-034]

A reference cycle is reported as 4054, also when the limit is set. [REF-035]

## 11. Equivalence and canonical form

Two spellings of a document are compared at one of three levels. spec/grammar/canonical.md defines them (its section 1) and lists the rewrites that keep each level. spec/grammar/anvl.ebnf uses the name L1 for one case, the counted blob (constraint C40: the same tree as a plain blob with the same tag and bytes). This section summarises the levels and shows a few of them with probes. It does not repeat the tables of canonical.md.

The probes compare dumps: two inputs are L1-equal when the dump tool prints the same statements, kinds, names, bases, attributes, scalar texts and values, apart from source positions and byte counts, and from the text of collections and of includes (11.1).

### 11.1 L1: same tree

At L1 only the layout differs. The statements, their kinds and names, the bases, the attributes, and the text and typed value of every scalar are the same.

Spacing between tokens does not change the value. [EQV-001, EQV-002]

```anvl
x := 1;
y := "s";
```

is the same tree as `x:=1;y:="s";`. [EQV-001, EQV-002]

Comments between statements do not change the value. [EQV-001, EQV-003]

Blanks before the `;` do not change the value. [EQV-006, EQV-016]

The text of an array value and the declaration text of an `include` are verbatim source slices and so change with the layout (canonical.md section 1 (L1) names tuples and objects too, and counts the levels after removing these slices). [EQV-012, EQV-017, EQV-018]

### 11.2 L2: same typed value, different text

At L2 the typed value is the same but the text that the reader exposes is not. Two spellings of one number are L2: `1.50` and `1.5` both read as the float whose bits are `0x3ff8000000000000`, with texts `1.50` and `1.5`. [EQV-008, EQV-009]

`1e3` reads as the float whose bits are `0x408f400000000000`, and `1000` as the integer 1000. They are not L2: they differ in kind (L3). [EQV-010, EQV-011]

The L2 rewrites are listed in canonical.md section 1 (L2).

### 11.3 L3: different kind or meaning

At L3 the kind or the meaning differs. Only the author may choose such a rewrite.

A bare word and the same text in quotes have different kinds: `abc` is of type `BARE`, `"abc"` is of type `STRING`. They are L3-different. [EQV-004, EQV-005]

A quoted number is a string, not a number: `"1"` is `STRING` [EQV-007], and `1` is `NUMERIC` [EQV-006].

An array and a tuple with the same elements differ in type: `[1,2]` is `ARRAY`, `(1,2)` is `TUPLE`. [EQV-012, EQV-013]

The assign form `a := { ... };` and the block form `a { ... };` differ in statement kind (`ASSIGN` and `OBJECT_BLOCK`); the block form cannot be a base (4052, section 9). [EQV-014, EQV-015, INH-017]

The L3 rewrites are listed in canonical.md section 1 (L3). The canonical readable layout and the shortest spellings are in canonical.md sections 2 and following.

## 12. Error codes

This table lists every error code in the catalogue scope (2000 to 4499, 5000 to 5099, and 9002). Each
code is reported for the condition given; the section named states the rule, the position and the
order in which errors are found. A code marked reserved is declared and is not reported for any input.
The codes outside this scope belong to file access, AnvilScript, the writer,
the builder, AnvilSchema and the C interface, and are not part of the language.

The probes column shows up to four probes that expect the code; the count after it is the number
of further probes.

| Code | Name | Condition | Section | Probes | Status |
|---|---|---|---|---|---|
| 2000 | ANVL_ERR_PARSER_INITIALIZATION_FAILED | Internal failure. The language defines no input that causes it. |  |  | untestable (internal) |
| 2001 | ANVL_ERR_PARSER_EXPECTED_IDENTIFIER | Where a top-level statement or a base name should start, the byte cannot start a name. | 2, 4, 7 | [AMP-015, AMP-040, DOC-019, DOC-023] +16 | tested |
| 2002 | ANVL_ERR_PARSER_EXPECTED_ASSIGN | After a statement name (and its base and attribute block) the next byte cannot continue the statement: the tail (`:=` or `{`) must follow, and where still allowed a base or an attribute block. | 2, 4, 5 | [ATT-057, ATT-058, ATT-110, DOC-016] +12 | tested |
| 2003 | ANVL_ERR_PARSER_EXPECTED_VALUE | A value must start here and none can: after `:=` (and any comments) a `;`, a line break (also one that ends or is inside a comment there) or the end of input, a byte that cannot start a value, an empty array element, an empty fragment. | 2, 3, 4, 8 | [DOC-074, DOC-087, DOC-088, DOC-089] +34 | tested |
| 2004 | ANVL_ERR_PARSER_MULTIPLE_SHEBANG | A second `#!` where a statement or header item could start, in a document that opened with a shebang. | 2 | [SRC-051, SRC-052, SRC-053, SRC-082] | tested |
| 2005 | ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS | A `#!` where a statement or header item could start, in a document that did not open with a shebang (after a comment or after a statement). | 2 | [SRC-054, SRC-055] | tested |
| 2006 | ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE | An attribute value starts with `[`, `(`, `{`, a backtick or `@` (statement or module attribute). | 5 | [ATT-022, ATT-023, ATT-024, ATT-025] +4 | tested |
| 2007 | ANVL_ERR_PARSER_INVALID_IDENTIFIER | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 2008 | ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK | An attribute block `@[]` with no attributes. | 5 | [ATT-035, ATT-036, ATT-060, ATT-071] | tested |
| 2009 | ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_ATTRIBUTE | An attribute value starts with `$`. | 5 | [ATT-028, ATT-029, ATT-062, ATT-073] | tested |
| 2010 | ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_FRAGMENT | An AML value fragment that otherwise parses holds a variable reference, at any depth. | 8 | [VAL-088, VAL-089, VAL-090, VAL-107] | tested |
| 2011 | ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT | A `#!` that is not followed by the dialect token `aml`, `amp`, `asl` or `anvs`. | 2, 6 | [INC-032, INC-047, INC-072, SRC-042] +6 | tested |
| 2012 | ANVL_ERR_HEADER_ASL_NOT_SUPPORTED | The document is AnvilScript, a document or a library (by its shebang, or its `.asl` or `.anvs` extension), and the reader is built without AnvilScript. | 1, 2, 6 | [INC-037, SRC-047, SRC-048, SRC-049] +4 | tested |
| 3001 | ANVL_ERR_PARSER_EXPECTED_OBJECT_FIELD | A statement inside an object starts with `;`, `:`, `=`, `)` or `]`, or with a `,` that is not covered by 3004, instead of a name. | 4, 8 | [VAL-049, VAL-050, VAL-051, VAL-052] +3 | tested |
| 3002 | ANVL_ERR_PARSER_EXPECTED_OBJECT_VALUE | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 3003 | ANVL_ERR_PARSER_EXPECTED_OBJECT_CLOSE | The input ends before the closing `}` of an object. | 8 | [VAL-041, VAL-042] | tested |
| 3004 | ANVL_ERR_PARSER_TRAILING_COMMA_IN_OBJECT | A `,` after a nested statement's value, or where a nested statement should start, with only blanks and line breaks between it and the closing `}`. | 4, 8 | [DOC-111, VAL-043, VAL-044, VAL-045] +2 | tested |
| 3007 | ANVL_ERR_PARSER_MISSING_COMMA_IN_ARRAY | After an array element the next byte, or the end of input, is neither `,` nor `]`. | 3, 8 | [LEX-012, LEX-115, VAL-024, VAL-025] +3 | tested |
| 3008 | ANVL_ERR_PARSER_EXPECTED_ARRAY_CLOSE | The input ends right after `[` or right after a `,` in an array. | 8 | [VAL-028, VAL-029] | tested |
| 3009 | ANVL_ERR_PARSER_EXPECTED_TUPLE_CLOSE | The input ends right after `(` or right after a `,` in a tuple. | 8 | [VAL-033, VAL-034] | tested |
| 3010 | ANVL_ERR_PARSER_EMPTY_OBJECT_NOT_ALLOWED | An object `{}` with no statements. | 4, 8 | [VAL-039, VAL-040, VAL-097] | tested |
| 3011 | ANVL_ERR_PARSER_EMPTY_ARRAY_NOT_ALLOWED | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 3012 | ANVL_ERR_PARSER_EMPTY_TUPLE_NOT_ALLOWED | A tuple `()` with no elements. | 8 | [VAL-017] | tested |
| 3013 | ANVL_ERR_PARSER_TUPLE_TOO_FEW_ELEMENTS | A tuple with exactly one element, with or without a trailing comma. | 7, 8 | [AMP-041, VAL-018, VAL-019, VAL-098] | tested |
| 3014 | ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES | Two attribute keys in a block with no comma between them, when the first is a flag (after a value the next key is part of the value). | 5 | [ATT-033, ATT-034, ATT-076, ATT-107] | tested |
| 3015 | ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES | In AML, a module attribute block where a statement should start, after the first statement (AMP gives 2001). | 4, 5, 7 | [AMP-031, ATT-079, ATT-080, ATT-081] +1 | tested |
| 3016 | ANVL_ERR_PARSER_EXPECTED_COLON | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 3100 | ANVL_ERR_PARSER_UNEXPECTED_TOKEN | A token that no rule allows at this point: a malformed include declaration, an unclosed attribute block, a byte after an attribute key that no rule allows, input left over after a fragment, and the constructs AMP refuses. | 4, 5, 6, 7, 8 | [AMP-007, AMP-008, AMP-009, AMP-010] +28 | tested |
| 4001 | ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT | Two statements in one object body (any depth) have the same name. | 4 | [DOC-043, DOC-044, DOC-045, DOC-046] +2 | tested |
| 4002 | ANVL_ERR_PARSER_INVALID_KEY_IN_OBJECT | A statement inside an object starts with a digit, a string, `-`, `#`, `!`, `.`, `$` or `@[`. | 4, 5, 8 | [ATT-063, VAL-056, VAL-057, VAL-058] +5 | tested |
| 4003 | ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD | A statement name, a nested statement name or a base is one of the six keywords; at top level `include` gives 3100 or 4201 instead (AML). | 3, 4, 7 | [AMP-006, AMP-039, AMP-046, DOC-028] +22 | tested |
| 4004 | ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD | An attribute key is a keyword. | 5 | [ATT-041, ATT-042, ATT-043, ATT-044] +4 | tested |
| 4005 | ANVL_ERR_PARSER_TUPLE_TOO_SHORT | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4006 | ANVL_ERR_PARSER_EXPECTED_COMMA_IN_TUPLE | After a tuple element the next byte, or the end of input, is neither `,` nor `)`. | 8 | [VAL-030, VAL-031, VAL-032] | tested |
| 4007 | ANVL_ERR_PARSER_EMPTY_TUPLE_ELEMENT | A tuple has an empty slot, such as `(1,,2)` or `(,1)`. | 8 | [VAL-020, VAL-021] | tested |
| 4008 | ANVL_ERR_PARSER_ROCKET_OP_NOT_VALID | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4009 | ANVL_ERR_PARSER_ARRAY_CANNOT_BE_EMPTY | An array `[]` with no elements. | 7, 8 | [AMP-042, AMP-047, VAL-015, VAL-016] +1 | tested |
| 4010 | ANVL_ERR_PARSER_ASSIGNMENT_NOT_ALLOWED_HERE | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4011 | ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK | An `@` after a statement name (or its base), or where a statement should start, is not followed by `[`; or a statement has a second attribute block. | 4, 5, 8 | [ATT-048, ATT-049, ATT-050, ATT-051] +11 | tested |
| 4012 | ANVL_ERR_PARSER_INVALID_ATTRIBUTE | An attribute key does not start with an ASCII letter or `_`, or a comma comes before the first attribute, after the last, or twice in a row. | 5 | [ATT-030, ATT-031, ATT-032, ATT-037] +8 | tested |
| 4013 | ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY | An attribute key repeats (module: across all header blocks; statement: within its block). | 5 | [ATT-046, ATT-047, ATT-069, ATT-070] +3 | tested |
| 4014 | ANVL_ERR_PARSER_ATTRIBUTES_NOT_ALLOWED_ON_TYPE | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4015 | ANVL_ERR_ANON_BLOCK_REDECLARATION | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4016 | ANVL_ERR_PARSER_UNTERMINATED_COMMENT | A `/*` block comment is never closed. | 2, 5 | [ATT-020, ATT-091, ATT-092, ATT-111] +7 | tested |
| 4017 | ANVL_ERR_PARSER_UNTERMINATED_STATEMENT | After the value of a statement, at any depth (including the closing `}` of a block statement or an object value), the next byte after spaces and tabs is not `;`. | 2, 3, 4, 8 | [DOC-053, DOC-054, DOC-055, DOC-056] +36 | tested |
| 4018 | ANVL_ERR_PARSER_VALUE_IS_KEYWORD | A bare value is exactly the word `include`, `import` or `vars`. | 3 | [LEX-017, LEX-018, LEX-019, LEX-106] | tested |
| 4019 | ANVL_ERR_PARSER_INVALID_BLOB_TAG | An `@` where a value starts is followed by a byte that cannot start a tag and is not `#`. | 3 | [LEX-067, LEX-068, LEX-069, LEX-070] +1 | tested |
| 4020 | ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT | The value of a based statement is anything but an object written in braces, or its base names a statement whose value is not an object (a number, string, array, tuple, `true`, `null`, a bare word, a reference). | 1, 4, 9 | [DOC-108, INH-009, INH-010, INH-011] +14 | tested |
| 4021 | ANVL_ERR_PARSER_INVALID_BARE_LITERAL | A bare word is immediately followed by `@` or a backtick. | 3 | [LEX-015, LEX-016] | tested |
| 4022 | ANVL_ERR_PARSER_NESTED_BASE | A statement nested in an object has a base, in the assign or the block form. | 4, 9 | [DOC-097, DOC-116, INH-012, INH-013] +1 | tested |
| 4023 | ANVL_ERR_PARSER_NESTING_TOO_DEEP | Arrays, tuples and objects nest deeper than 256 levels. | 8 | [VAL-067, VAL-069, VAL-071, VAL-073] +3 | tested |
| 4050 | ANVL_ERR_RESOLVER_CYCLE_DETECTED | The bases form a cycle, including a statement that names itself as its base. | 1, 9 | [INH-014, INH-015, INH-028, INH-052] +1 | tested |
| 4051 | ANVL_ERR_RESOLVER_MISSING_BASE | A statement's base names no top-level statement. | 9 | [INH-016, INH-020, INH-023, INH-043] +3 | tested |
| 4052 | ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS | A base names a block-form (anonymous) statement. | 9 | [INH-017, INH-018, INH-019, INH-045] +3 | tested |
| 4053 | ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER | Two top-level statements, in one document or across includes, have the same name. | 1, 4, 6, 7, 9 | [AMP-037, DOC-050, DOC-051, DOC-121] +10 | tested |
| 4054 | ANVL_ERR_RESOLVER_REFERENCE_CYCLE | A `$` reference leads back to an object, array or tuple value that contains the reference. A cycle made only of top-level references (`a := $b; b := $a;`) is not an error. | 1, 9, 10 | [REF-016, REF-017, REF-018, REF-035] +3 | tested |
| 4055 | ANVL_ERR_RESOLVER_EXPANSION_LIMIT | When the loader sets an expansion limit: the document, with every reference expanded, has more value nodes than the limit allows. | 10 | [REF-019, REF-021, REF-028, REF-029] +3 | tested |
| 4101 | ANVL_ERR_VARS_BLOCK_ALREADY_DEFINED | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4102 | ANVL_ERR_VARS_NOT_FIRST | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4103 | ANVL_ERR_VARS_DUPLICATE_KEY | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4104 | ANVL_ERR_VARS_CIRCULAR_REF | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4105 | ANVL_ERR_VARS_KEY_NOT_FOUND | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4201 | ANVL_ERR_INCLUDE_NOT_FIRST | An include declaration after a module attribute block or after the first statement, or in AML `include` as a statement name after the first statement. | 4, 5, 6, 7 | [AMP-030, ATT-087, DOC-035, INC-027] +2 | tested |
| 4202 | ANVL_ERR_INCLUDE_AMP_FORBIDDEN | An `include` declaration in the header of an AMP document. | 6, 7 | [AMP-004, AMP-005, INC-046, INC-075] | tested |
| 4203 | ANVL_ERR_INCLUDE_DUPLICATE_ALIAS | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4204 | ANVL_ERR_INCLUDE_FILE_NOT_FOUND | An include names a file that does not exist, a directory, an empty path, or a file that cannot be read. | 4, 6 | [DOC-103, DOC-120, INC-004, INC-012] +8 | tested |
| 4206 | ANVL_ERR_INCLUDE_CYCLIC | Includes lead back to a file that is still being loaded. | 6 | [INC-009, INC-010, INC-011, INC-056] | tested |
| 4207 | ANVL_ERR_INCLUDE_REFUSED | When the reader is asked to refuse includes: the word `include` where an include declaration may stand, before anything after it is read. | 6 | [INC-063, INC-064, INC-065, INC-066] +5 | tested |
| 4305 | ANVL_ERR_IMPORT_MODULE_NOT_FOUND | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4306 | ANVL_ERR_IMPORT_IN_AMP | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4307 | ANVL_ERR_IMPORT_AFTER_STATEMENTS | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 4401 | ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR | In an AMP document, an array or tuple element is itself an array, tuple or object. | 7 | [AMP-003, AMP-016, AMP-017, AMP-018] +11 | tested |
| 5001 | ANVL_ERR_PARSER_UNEXPECTED_CHAR | A control byte stands where a name, `:=` or a value is expected. | 2, 4 | [DOC-119, SRC-008, SRC-010, SRC-011] +2 | tested |
| 5002 | ANVL_ERR_PARSER_UNTERMINATED_STRING | A string literal is never closed (also a backslash at EOF). | 3, 6 | [INC-026, LEX-041, LEX-042, LEX-043] | tested |
| 5003 | ANVL_ERR_PARSER_UNTERMINATED_BLOB | A backtick blob is never closed. | 3 | [LEX-074, LEX-075] | tested |
| 5004 | ANVL_ERR_PARSER_IO_ERROR | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 5005 | ANVL_ERR_PARSER_EXPECTED_BACKTICK | After `@tag` the byte is neither a backtick nor `#`, the tag is longer than 31 bytes, or the byte after the count of a counted blob is not a backtick. | 3 | [LEX-066, LEX-071, LEX-072, LEX-073] +2 | tested |
| 5006 | ANVL_ERR_PARSER_UNTERMINATED_FREEFORM | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 5007 | ANVL_ERR_PARSER_INVALID_HEX_LITERAL | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 5008 | ANVL_ERR_PARSER_INVALID_EXPONENT | A number's `e` or `E` is followed by a sign or a boundary, with no digit after it (`1e`, `1e+`, `1.5e`); `1ex` is a bare word. | 3 | [LEX-054, LEX-055, LEX-056, LEX-057] +2 | tested |
| 5009 | ANVL_ERR_PARSER_INVALID_NUMBER | A number has a `.` with no digit after it, followed by a boundary or an exponent (`5.`, `5.e3`, `-5.`). | 3 | [LEX-050, LEX-051, LEX-052, LEX-053] +3 | tested |
| 5010 | ANVL_ERR_VARS_INVALID_VARREF | A `$` is not followed directly by an identifier-start byte, or the name is followed by `.`. | 10 | [REF-010, REF-011, REF-012, REF-013] +2 | tested |
| 5011 | ANVL_ERR_VARS_UNTERMINATED_INTERP | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 5012 | ANVL_ERR_VARS_UNTERMINATED_BRACED_VARREF | Reserved: declared and never reported. |  |  | untestable (reserved) |
| 5013 | ANVL_ERR_PARSER_INVALID_BLOB_COUNT | A counted blob `@tag#` has no digit after `#` or a count with a leading zero. | 3 | [LEX-080, LEX-081, LEX-082] | tested |
| 5014 | ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE | The count of a counted blob is over 2147483647 or has more than 10 digits. | 3 | [LEX-083, LEX-084] | tested |
| 5015 | ANVL_ERR_PARSER_BLOB_COUNT_PAST_END | A counted blob has fewer than count+1 bytes after the opening backtick. | 3 | [LEX-087, LEX-108] | tested |
| 5016 | ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH | The byte after the payload of a counted blob is not a backtick. | 3 | [LEX-088, LEX-089] | tested |
| 9002 | ANVL_ERR_INVALID_ARGUMENT | An include's joined path is 1024 bytes or more. | 6 | [INC-017, INC-019, INC-049, INC-051] +1 | tested |

## Appendix A. Grammar

The syntax of Part I is defined by spec/grammar/anvl.ebnf, which is normative for syntax. This
document adds the error codes, their positions and the meaning of what is read. The table lists,
for each section, the productions and constraints of anvl.ebnf that the section cites.

| Section | Productions | Constraints |
|---|---|---|
| 1. Scope and conformance | `bare-word` | C14 |
| 2. Source text and dialects |  | C13, C14 |
| 3. Lexical elements | `bare-word`, `blob`, `number`, `reserved`, `scalar`, `string` | C18 |
| 4. Documents and statements | `body`, `header`, `nested-statement`, `tail`, `top-statement` | C05, C10, C11, C12, C13, C14, C33, C34 |
| 5. Attributes | `attr-block`, `attr-key`, `attr-raw`, `attribute` | C07, C08 |
| 6. Includes | `include-decl` | C05, C06 |
| 7. The AMP dialect |  | C26 |
| 8. Values and collections | `array`, `fragment`, `object-body`, `object-value`, `tuple`, `value` | C14, C15, C16, C17, C33, C39 |
| 9. Inheritance | `base-clause`, `based-tail`, `top-statement` | C12 |
| 10. References | `varref` | C23 |
| 11. Equivalence and canonical form |  | C40 |

## Appendix B. Probe index

The probes are under spec/language/probes/, one folder per area. The probe format is defined in
the docstring of spec/language/tools/spec_check.py. The table gives, for each area, the sections
whose sentences cite its probes, the number of probes and the first and last ID (numbers may skip).

| Area | Cited in sections | Probes | IDs |
|---|---|---|---|
| AMP | 2, 7 | 48 | AMP-001 to AMP-048 |
| ATT | 4, 5, 6, 10 | 116 | ATT-001 to ATT-116 |
| DOC | 1, 2, 4, 5, 6 | 124 | DOC-001 to DOC-126 |
| EQV | 11 | 18 | EQV-001 to EQV-018 |
| INC | 1, 4, 6, 7, 8 | 98 | INC-001 to INC-098 |
| INH | 5, 9, 11 | 69 | INH-001 to INH-069 |
| LEX | 1, 2, 3, 5 | 121 | LEX-001 to LEX-122 |
| REF | 10 | 38 | REF-001 to REF-038 |
| SRC | 1, 2, 3, 4 | 112 | SRC-001 to SRC-112 |
| VAL | 2, 4, 8, 10 | 115 | VAL-001 to VAL-115 |

