# AnvilScript AST contract

**Status:** published 2026-12-23 by SR-2610-anvl-asl-003; design only, nothing implemented. Carried over from section 4
of `notes/plan-2610-anvilscript-parser.md` and updated for the owner's decisions of 2026-12-23 (D2, D11, D12). The
Runtime Engineer builds the compiler against this note and a known-good parser commit.
**Owner:** the ANVL AnvilScript Language Engineer. The Grammarian owns the body grammar as EBNF and gates grammar
tickets; this note is the tree the grammar produces, not the grammar.
**Gate:** whether AnvilScript stays the `WITH_ASL` compile switch or becomes an add-on is OPEN (owner, 2026-12-23) and
gates all other ASL work. Nothing below depends on the answer: the contract is the tree, not the build.

## What changed against the design note

`notes/anvilscript-design.md`, "Runtime AST Nodes", is superseded where this note differs. Each difference is an
**AST change** (named in the ticket report and the changelog):

| # | Change | Why | Source |
|---|---|---|---|
| 1 | `LITERAL` is `{ lit_kind, text span }`, not `anvl_value_t *value`. The reader's value type leaves the contract. (**Row 16 literal change.**) | The parser must link without the reader, and the tree holds spans only. | plan row 16, 21 |
| 2 | `BINARY` and `UNARY` carry `op_kind` beside the `op` span. | The set outgrew a slice compare. | plan row 16 |
| 3 | `QUALIFIED_NAME` is retired; `MEMBER` replaces it. `math.abs(x)` is `CALL(MEMBER(IDENTIFIER math, abs), x)`. (**D2.**) | One syntax for namespace and receiver; the compiler resolves by scope. | plan row 8, D2 |
| 4 | `EXTEND` is reserved and never produced by `asl_parse_body`; `extend` is module-level (D8, D9). | Unreachable from a body. | plan row 12 |
| 5 | `kind` values are explicit, fixed numbers; every node carries `flags` and `height`. | Stable, versionable, flat-encodable. | plan 4.1 |
| 6 | New kinds `EXPR`, `MEMBER`, `ARRAY`, `TUPLE`, `OBJECT`, `INTERPOLATED`, `LAMBDA`, `IF`, `FOR`, `WHILE`, `BREAK`, `CONTINUE` are added to the eight that exist. | The grammar of section 3 of the plan. | plan 3.3 |
| 7 | A tree-height bound of 1024. (**D11.**) | A loop can build a tree as deep as the input is long. | plan 4.4, D11 |
| 8 | `LITERAL` BLOB covers the plain and the counted (`@#n`) forms. (**D12.**) | Blobs are first-class expressions. | D12 |

C enum names keep or drop the `ASL_STMT_` / `ASL_EXPR_` prefix as FR-2610-anvl-asl-004 decides; this note names kinds
without the prefix. The numbers, not the C names, are the contract.

## Versioning

`ASL_AST_VERSION` is 1. The contract is **additive-only after milestone M1**: a new kind or a new optional field is a
minor change; a change to the meaning, name or number of anything that exists bumps `ASL_AST_VERSION`, the dump version
and the corpus together, and is announced in the changelog. A parser ticket may add productions without moving what is
already there, and the compiler builds against a named commit.

## 1. Node header

Every node:

| Field | Meaning |
|---|---|
| `kind` | `asl_ast_kind`, **explicit numbers, never reused** (the current implicit 0 to 7 are renumbered once, before M1) |
| `flags` | bit 0 `SYNTHETIC`: the node was created by desugaring (`x++`, `x += e`); its span is the span of the token that caused it |
| `height` | 1 plus the largest child height; a leaf is 1 |
| `span` | `anvl_slice` (pointers into the source buffer) |

## 2. Kinds and fields

Numbers in brackets are the fixed values (gaps leave room; parsers add, never renumber).

| Kind | Fields | Notes |
|---|---|---|
| `BLOCK` [1] | `stmts[]`, `count` | Root of every body; also every `{ }` body. Children never NULL. `count` may be 0. |
| `VAR_DECL` [2] | `name` span, `value` | `value` never NULL. |
| `ASSIGN` [3] | `name` span, `value` | Target is always a name. Compound forms and `++`/`--` are already desugared: `x += e` is `ASSIGN(x, BINARY(+, IDENTIFIER x, e))` with `SYNTHETIC` on the `BINARY` and the identifier copy. |
| `IF` [4] | `cond`, `then_block`, `else_stmt` | `else_stmt` is NULL, a `BLOCK`, or an `IF` (`else if`, D6). |
| `FOR` [5] | `init`, `cond`, `step`, `body` | `init` NULL or `VAR_DECL`/`ASSIGN`/`EXPR`; `cond` NULL or expression; `step` NULL or `ASSIGN`/`EXPR`; `body` a `BLOCK`. |
| `WHILE` [6] | `cond`, `body` | `body` a `BLOCK`. |
| `BREAK` [7], `CONTINUE` [8] | none | Appear only inside a loop body, never across a lambda body. |
| `RETURN` [9] | `value` | NULL for `return;`. |
| `EXPR` [10] | `expr` | An expression statement (a call statement, for example). |
| `EXTEND` [11] | reserved | Not produced by `asl_parse_body` (D8). The number is held so the enum matches the design. |
| `LITERAL` [20] | `lit_kind`, `text` span | `lit_kind` is NUMERIC, STRING, BOOL, NULL or BLOB. `text` for a string excludes the quotes and keeps escapes raw; for a blob excludes the tag, the `#n` count and the backticks (a counted blob's text is exactly its N bytes); the tag is a second span; BOOL/NULL text is the keyword. A `SYNTHETIC` literal may have text in static storage; its `span` is still in range. |
| `IDENTIFIER` [21] | `name` span | |
| `BINARY` [22] | `op_kind`, `op` span, `left`, `right` | `op_kind` is `asl_op`: ADD SUB MUL DIV MOD EQ NE LT GT LE GE AND OR; explicit numbers. |
| `UNARY` [23] | `op_kind`, `op` span, `operand` | NEG, POS, NOT. |
| `CALL` [24] | `callee`, `args[]`, `arg_count` | `callee` is any expression. `array(1, 2)` and `tuple(a, b)` are ordinary calls (D3): no node of their own. |
| `MEMBER` [25] | `object`, `name` span | `a.b.c` is `MEMBER(MEMBER(a, b), c)`. A dotted name is never a single node: namespace versus receiver is the compiler's decision by scope (D2). |
| `ARRAY` [26], `TUPLE` [27] | `elements[]`, `count` | Elements are expressions (D5): a bare word is a variable, never a string. `ARRAY` count may be 0 (`[]`, D4). `TUPLE` count is at least 2. |
| `OBJECT` [28] | `keys[]` spans, `values[]`, `count` | Values are expressions (D5). Keys unique. `{}` is valid, count 0 (D4). |
| `INTERPOLATED` [29] | `segments[]`, `count` | Each segment: STRING with a `text` span, or EXPR with a node. Never two adjacent STRING segments. A literal brace is written `\{` or `\}` and stays raw in the text span; an empty `{}` is a parse error (D10). |
| `LAMBDA` [30] | `params[]` spans, `count`, `body` | Produced from FR-2610-anvl-asl-018 (D7). `body` is a `BLOCK` or an expression. Closures that capture outer locals are post-MVP; the parser does not decide capture. |

`QUALIFIED_NAME` from the design sketch is retired (D2); its slot is not reused.

## 3. Spans

- A span is half-open, from the first byte of the first token the construct consumed to one past the last byte of
  the last token. Offsets are bytes (UTF-8).
- A statement's span includes its terminating `;`; a block's span includes both braces; a `for`/`if`/`while`
  span runs to the closing brace of its last block.
- Grouping parentheses are not a node. The inner node keeps its own span, which excludes the parentheses; the parent's
  span begins at the first token it consumed, so `(a + b) * c` has a `BINARY(*)` span starting at the `(`.
- Children lie within the parent's span and do not overlap; siblings are in source order.
- The root `BLOCK`'s span is the body slice itself.
- Every span, including a synthetic node's, lies within `[body.start, body.end]`. The offset of a node in the document
  is `span.start - span.data`; relative to the body, `span.start - body.start`. `span.data` is the document buffer
  start. There is no `base_offset` parameter.

## 4. Ownership, lifetime, limits

- All nodes and child arrays are allocated from the caller's `bump_allocator`. Nothing in the tree is individually
  freed. The parser's heap scratch is released on every return path, success or error.
- Nodes are immutable after the parse returns. Concurrent reads are safe.
- Names, literals, operator tokens and segment texts are spans into the source buffer. **The buffer must outlive the
  tree**, and anything that outlives the buffer (a compiled function, `.anvlo`) must copy what it needs. The tree
  never copies text.
- On error the function returns NULL and an error; no partial tree is visible. Nodes already allocated stay in the
  arena until the arena is reclaimed.
- Two bounds hold for every tree returned:
  - parse nesting at most `ASL_MAX_NESTING_DEPTH` (256);
  - **tree height at most `ASL_MAX_TREE_HEIGHT` = 1024 (D11).** A body with more than 1,023 chained terms is refused
    with `ANVL_ERR_ASL_TREE_TOO_TALL`. The bound exists for a compiler's recursion over a tree that a *loop* built
    (`a + a + a + ...`, `a.b.c.d...`).

## 5. What the compiler can assume

Checked by an AST validator in every test and in fuzzing:

1. Every span is in range, children nest inside parents, siblings are ordered and disjoint.
2. Every non-optional child is non-NULL. Optional ones are listed in section 2.
3. `break`/`continue` occur only inside a loop body and not across a lambda.
4. No name (variable, parameter, member, object key) is a keyword. The keyword set is D1: `include import vars true
   false null var if else for while break continue return extend`; `this`, `array`, `tuple`, `string`, `list` and
   `dict` are not keywords.
5. A `LITERAL` NUMERIC text matches the numeric grammar; a STRING has balanced quotes; a BLOB has a closing backtick
   (plain form) or exactly N payload bytes (counted form, D12).
6. `TUPLE.count >= 2`; `OBJECT` keys are unique; `INTERPOLATED` segments alternate.
7. `height` is correct and at most 1024 (D11). Nesting is at most 256.
8. Compound assignment and `++`/`--` never appear as such; only `ASSIGN`.

## 6. What the parser does not guarantee

Declared-before-use; duplicate `var` in a scope; that a callee exists or its arity; types; that `a.b` is a namespace
or a receiver; string escape validity or decoding (the reader does not decode them either; who decodes is an open
question for the Runtime Engineer); numeric range or precision (text is exact); unreachable code; whether `return`
appears on every path.

## 7. Entry points

```c
asl_ast_node asl_parse_body(anvl_slice body, bump_allocator arena, asl_parse_error *err);
asl_ast_node asl_parse_expression(anvl_slice text, bump_allocator arena, asl_parse_error *err);
asl_ast_node asl_parse_statement(anvl_slice text, bump_allocator arena, asl_parse_error *err);
typedef struct { anvl_err_code code; usize offset; } asl_parse_error;   /* offset: bytes from text start */
```

Fragments refuse trailing input. This replaces the ScriptEngine note's `(doc, body, base_offset)` signatures. The
current `asl_parse_body(body, arena, &code)` changes in FR-2610-anvl-asl-003; it is internal, and nothing is built on it
yet.

## 8. What is not in this contract

- **Module-level declarations.** `extend T { f(a) => { }; };`, `import "prefix:name";` and `vars { x := 1; };` are
  reader-layer statements (D8, D9; the `extend` closing brace takes a `;`). They are never nodes of `asl_parse_body`.
- **Packaging.** Whether the parser is a compile switch or an add-on is OPEN and not part of this contract.
- **The grammar itself.** The Grammarian's EBNF is the grammar; section 3 of the plan is its input.
