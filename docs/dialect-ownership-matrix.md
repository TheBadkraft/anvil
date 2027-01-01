# Dialect Ownership Matrix and Parsing Policy

Status: active policy reference for parser and language-surface refactors. Predates the current
rebuilt architecture in places — the ownership rows below (`vars`, `import`, var-ref, interpolation)
are under active reconsideration as part of AnvilScript (ASL) design; see `notes/anvilscript-design.md`
for the current state of that work. The default-dialect policy below (AML, not ASL) is confirmed
current and does not depend on that design settling. AML's own `include` (formerly `import`) and
ASL's own `import` (formerly `using`) reflect a settled rename — see `FR-2609-anvl-public-api-002`.

## Core Policy

- Explicit dialect capability checks are required for dialect-owned features.
- If no shebang or other dialect clue is present, dialect defaults to **AML** (pivoted from the pre-rebuild stance of defaulting to ASL — ASL must now be declared explicitly via shebang `#!asl` or a `.asl` file extension). This matches the current implementation (`src/core/files.c`, `src/core/source.c`).
- AML keeps module-definition composition features: inheritance and anonymous blocks.
- **ANVL/AnvilScript boundary**: top-level ANVL owns the document structure and the function declaration *signature* (`foo (a, b, c) => { ... }`). AnvilScript owns only the imperative body inside `{ ... }`. The ASL runtime receives the body as a source slice plus a validated parameter list; it does not re-parse the signature. If a `#!asl` / `.asl` document contains no function declarations, the AnvilScript Engine is never activated and the source is parsed as ANVL with ASL dialect features (`$` var-refs, interpolation, `vars`, `import`).
- Mentions of AMP+ should be minimal in core docs and code comments.
- AMP+ is treated as a constrained extension profile of AMP for government-use contexts.

## Ownership Matrix

| Feature | AML | ASL | AMP | Notes |
|---|---|---|---|---|
| include declarations | Yes (primary owner) | Yes (reuses AML's `include`) | No | Keep deterministic ordering and cycle checks. |
| import declarations | No | Yes (owner) | No | Brings foreign code into scope; rejected outside ASL. |
| vars block | No | Yes (owner) | No | Immutable module-global constants; header construct in ASL. |
| var-ref (`$name`, `${name}`) | Resolve-once static alias | Yes (dynamic owner) | No | AML `$x` resolves once during parsing; ASL `$x` re-evaluates at runtime. |
| interpolation (`$"...{...}"`) | No | Yes (owner) | No | Dynamic string interpolation; gate by dialect. |
| function declarations | No | Yes (owner) | No | ANVL parses the signature; ASL owns the body inside `{ ... }`. |
| function-body statements | No | Yes (owner) | No | `var`, assignment, `if`/`for`/`while`, `return`, expressions, etc. |
| inheritance/base clause | Yes (owner) | Yes (shared: parsed as in AML) | No | Remains integral to AML module composition. Only AMP is gated: an ASL document may have a base clause (`x : b := { ... };`), and AMP refuses it with 3100. |
| anonymous blocks | Yes (owner) | Yes (shared) | No | Previously AML-only; now allowed in ASL as an expression/declaration form. |
| module attributes (`@[...]`) | Yes | Yes (shared) | No | Supported in ASL; keep explicit check and error text per dialect. |

## What the Code Does Today

The ownership rows above are the policy. This is what the parser enforces now (the formal statement is constraints C26 and C27 of
[`spec/grammar/anvl.ebnf`](../spec/grammar/anvl.ebnf)):

- **Only AMP is gated.** AML and ASL parse the same core grammar: no core rule is ASL-gated apart from the function declaration.
  AMP refuses attribute blocks, base clauses, the block form, object values, `$` references and `include` (3100, 4401 and 4202;
  the full list is in the language reference, section 11).
- **`import` and `vars` are reserved words in every dialect.** The core parser refuses them as names and as bare values (4003,
  4018) whatever the dialect. The ASL ownership of `import`, `vars`, interpolation and dynamic `$` is design, not enforcement.
- **ASL needs AnvilScript.** `#!asl`, `#!anvs` (an AnvilScript library), or a file named `*.asl` or `*.anvs` with no shebang,
  is 2012 (`ANVL_ERR_HEADER_ASL_NOT_SUPPORTED`) in Native, which does not read AnvilScript, found when the header is scanned,
  before any statement is read, at the start of the file (1:1) for the extension; a refused library reports dialect ASL. A
  shebang beats the extension, so `#!aml` in a `.asl` or `.anvs` file is AML and loads. Only the file's own extension counts,
  and it is case-sensitive: `dir.asl/x.anvl`, `x.ASL` and `x.ANVS` are AML. An included `.asl` or `.anvs` file is refused the
  same way. Where AnvilScript is read, the one extra
  statement form is the function declaration `name (params) => { body };`; with any other dialect it is 3100.
- **Shebang, then extension, then AML.** The hint is the text after the last `.` of the whole path, compared exactly and
  case-sensitively: `.amp`, `.asl`, `.anvs`, `.aml`, `.anvl`; anything else (`.AMP`, `.ANVS`, `.txt`, no `.`) is AML, and so is a buffer.

## Implementation Guardrails

- Add capability predicates that parser stages can call consistently.
- Keep gate checks close to parse entry points for each feature.
- Emit precise dialect errors instead of allowing silent fallback behavior.
- Prefer one normalization path for dialect inference before parsing starts.
- **Boundary enforcement**: when the ANVL parser meets a function declaration, it parses the signature, validates parameter uniqueness, and hands the ScriptEngine the body slice plus parameter names. The ScriptEngine must not re-parse or reinterpret the signature. Errors inside the body are reported with source spans relative to the original document.

## Dialect Resolution Order

1. Shebang if present.
2. Other explicit source-level clue(s), if policy defines them (e.g. file extension — `.aml`/`.anvl`, `.amp`, `.asl`).
3. Default to AML when unresolved.

## Notes For Current Refactor

- This policy is independent of module lifecycle unit tests and should not require modifying the current module test set.
- Apply these rules as document/source/parser work proceeds.
