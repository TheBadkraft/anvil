# AMP Guide

AMP (restricted messaging) is a deliberately narrow dialect for message
payloads. Use it with an explicit `#!amp` shebang as the document's first
line.

## Allowed

- All scalar forms (see [AML Guide: Scalars](AML-Guide.md#scalars) — the
  scalar grammar is identical in both dialects)
- Arrays of scalars
- Tuples of scalars (minimum two elements)
- Direct assignment: `identifier := value;`
- Tagged and untagged blobs

```anvl
#!amp
status := ok;
code   := 200;
tags   := [alpha, beta, gamma];
point  := (10, 20);
raw    := `payload bytes`;
```

**Reserved words apply here too.** `vars`, `include`, `import`, `true`, `false`,
and `null` can't be used as a statement name or a blob tag — the only two
identifier positions AMP has. See [AML Guide: Statements](AML-Guide.md#statements)
for the full list of reserved-word positions and the additional
value-position restriction on `vars`/`include`/`import`.

## Forbidden — hard parse errors, not silently ignored

AMP isn't AML-minus-features by convention; each of these is actively
rejected the instant the parser sees it. AMP has no grammar for them, so the parser
stops at the first token it can't place. Most are
`ANVL_ERR_PARSER_UNEXPECTED_TOKEN` (3100); `include` and non-scalar collection elements have codes of their own.
The formal list is constraint C26 of the
[grammar](https://github.com/TheBadkraft/anvil/blob/main/spec/grammar/anvl.ebnf).

| Construct | Rejected with |
|---|---|
| Objects (`{ ... }`) as a statement's value | 3100 `ANVL_ERR_PARSER_UNEXPECTED_TOKEN` |
| The block form (`name { ... };`) | 3100 |
| `$` VarRef, as a statement's value or as an element | 3100 |
| Attributes (`@[...]`), module-level or per-statement | 3100 |
| Inheritance (`Child : Base := ...`) | 3100 |
| A non-scalar element of an array or tuple (`[{...}]`, `[[1]]`, `[(1, 2)]`) | 4401 `ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR` |
| `include` in the header | 4202 `ANVL_ERR_INCLUDE_AMP_FORBIDDEN` |
| `include` after the first statement | 4003 `ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD` (a keyword, as in AML) |

Each of these documents is rejected with the code shown (the parser stops at the first error, so each is its
own document):

<!-- example: error 3100 -->
```anvl
#!amp
bad := { x := 1; };   // an object
```

<!-- example: error 3100 -->
```anvl
#!amp
bad { x := 1; };      // the block form
```

<!-- example: error 3100 -->
```anvl
#!amp
bad := $foo;          // a VarRef
```

<!-- example: error 3100 -->
```anvl
#!amp
@[doc_level]          // an attribute
ok := 1;
```

<!-- example: error 3100 -->
```anvl
#!amp
Child : Base := 1;    // inheritance
```

<!-- example: error 4202 -->
```anvl
#!amp
include "other.anvl"; // an include
ok := 1;
```

## Scalar-only collections — no nesting, ever

An AML array or tuple can contain anything, including other arrays and
objects. AMP's cannot — every element must itself be a scalar (or a blob). A
collection element that is not is `ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR` (4401),
including an object inside a tuple or an array:

<!-- example: error 4401 -->
```anvl
#!amp
bad := [[1, 2]];
```

<!-- example: error 4401 -->
```anvl
#!amp
bad := [(1, 2)];
```

<!-- example: error 4401 -->
```anvl
#!amp
bad := (1, { x := 2; });
```

## Why the distinction matters

The dialect is declared once, on the shebang line, and enforced immediately from that point on
— not inferred, not mixed, and not a runtime flag layered on top of one generic grammar. A
feature added to AML — say, a new collection type — can't accidentally become reachable from
AMP just because it shares a code path. This separation is enforced deliberately, not just by
convention.

See the [Bindings guide](Bindings-Guide.md) for how errors surface through each binding's own
API (`lastError()`'s `{ message, line, column }` shape).
