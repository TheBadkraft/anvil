# Resolution Phase (phase 4)

**Status: implemented and GREEN.** `mod_resolve_context` (`src/core/resolver.c`) builds `ctx->identifiers`, validates every `base`, and resolves every `$identifier` VarRef — see "Implementation" below for the summary, or the design sections that follow for the full reasoning. This note collects resolver design reasoning that had accumulated inside `document-body-parse.md` while body-parse was being designed — moved out because Resolution is its own iteration, not part of body-parse. `document-body-parse.md` keeps only short boundary statements ("this is the resolver's concern") with pointers back here.

## Context

Resolution is the fourth and final phase of the document pipeline:

```
1. Header scan     — doc_scan_header
2. Include loading  — mod_load_includes
3. Body parse      — doc_parse_body
4. Resolution      — this note
```

It runs once, post-parse - after every document in the include graph has been body-parsed — not per-document, and not in any particular order (see "Why document processing order doesn't matter" below).

## Design sketch: a global identifier map, not order-dependent traversal

`derived : base { ... };` resolves by looking `base` up in a map that's already complete by the time any resolution happens, because Resolution is a _post-parse process_, after every document in the include graph has been body-parsed. As long as that phase boundary holds — all bodies parsed before any resolving begins — order among documents doesn't matter; the resolver only fails when a lookup misses, never because of processing order.

**Confirmed shape for the map itself** (settled while designing VarRef resolution, below — this piece is no longer a sketch): one `map identifiers` (Sigma's `sigma/map.h` — byte-string-keyed, FNV-1a, no hand-rolled hashing needed) lives on `module_context`, alongside `ctx->values`/`ctx->statements`, built once by `mod_resolve_context` before any lookups happen. Built by walking every `module_document` in `ctx->docs` and, for each, only its **top-level** statements (`doc->body` — not the flat `ctx->statements` index, which also includes nested statements and would wrongly make them resolvable targets): `Map.set(identifiers, stmt->name.start, slice_len(stmt->name), (addr)stmt)`. Living on the context, not built privately inside whichever resolution mechanism needs it first, is deliberate — `base`/inheritance resolution needs the exact same top-level-name lookup and should reuse this same map rather than building its own.

**Duplicate names are a hard error, full stop** — any duplicate top-level name fails resolution immediately, whether the collision is between two statements in the same document or across an include boundary (matches `aml-include-namespace-rules.md` §2's "collisions across included documents fail fast," extended uniformly since the map itself has no way to distinguish origin once flattened, and a duplicate name is equally ambiguous for lookup purposes either way). Implemented as `ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER` (4053, `include/errors.h`) — a new code, added alongside the three already sitting pre-reserved in the same "Resolver Errors (405x)" block (see "Implementation" below).

The legacy (`anvil.bak`) `anvl_resolver_build_state` was reviewed for precedent: its hand-rolled FNV-1a `anvl_id_map_t` (raw byte-offset/length keys) is exactly this "global identifier map" idea, already proven — but Sigma's `Map` supersedes the hand-rolled table entirely (same hashing scheme, already implemented, already tested). Its Kahn's-topological-sort cycle detection, however, does **not** carry over as a *mechanism* — that validates an entire inheritance graph upfront via adjacency lists and a queue, which is more machinery than this project's `base` relation needs (see "Inheritance" below: a walk up one chain that marks its statements finds it). Its *policy* does carry over, though: a `base` cycle is confirmed as a hard error (`ANVL_ERR_RESOLVER_CYCLE_DETECTED`), unlike VarRef chains, which resolve missing/cyclic references to `null` rather than erroring (see "VarRef resolution" below) — a cyclic inheritance chain can't produce a sensible merged object at all, where a null VarRef is a perfectly normal outcome.

## VarRef resolution

Consumes `ANVL_VALUE_VARREF` values produced by body-parse (see `document-body-parse.md`'s "`$` VarRef reinstated" note) and the `identifiers` map above. Two steps, both in `mod_resolve_context`, map-build first:

1. **Find every VarRef in one flat pass.** `ctx->values` already indexes every `anvl_value` allocated anywhere in the context, at any nesting depth (array/tuple element, object field, however deep) — the same flat index `mod_ctx_dispose` uses to release `.collection.items`/`.object.statements` without recursing the tree. Filtering that one pass for `type == ANVL_VALUE_VARREF` finds every reference in the whole context; no separate tree walk needed.
2. **Resolve each one, chasing chains to the end.** Look `v->varref.target` up in `identifiers`. If the target statement's own value is itself a `VARREF`, keep following it — `a := $b; b := $c;` resolves `a` all the way to `c`'s concrete value, not just one hop to `b`. Whether the chase ends in a miss or a cycle, the result is the same: no error, just an unresolved reference (see `document-body-parse.md`'s established policy — "an unmatched reference and a genuine cycle are treated the same way, deliberately"). **Superseded 2026-10-30 (BR-2610-anvl-resolver-001):** a target that names a block-form (`OBJECT_BLOCK`) statement used to resolve to unresolved, on the premise that it has no `anvl_value` of its own. The parser does synthesize an OBJECT `->value` for it, and the owner ruled that a reference is a read, so a `$ident` to a block resolves like any other target. Using a block as a *base* is still 4052.

   **Cycle detection needed no visited-set, in the end** — a hop counter is enough. With `N` distinct names in `identifiers`, any non-cyclic chase consumes at most `N` distinct names before terminating (a hit or a miss); still going after `N + 1` hops means some name was necessarily revisited. `resolve_varref_chain` (`src/core/resolver.c`) just caps its loop at `Map.count(ctx->identifiers) + 1` and declares a cycle if it falls through — no allocation, no set to maintain.

**Storage: `v->varref.resolved` is a plain pointer to the target's own `anvl_value` node** — a new field on the `varref` union member, aliasing it directly rather than copying it. This was the natural instinct going in ("just reference the referenced identifier's value") but needed checking against the usual worry with raw pointers — dangling references if the pointee could be freed early. That worry doesn't apply here: every `anvl_value`/`anvl_statement` in a `module_context` lives in one shared arena, disposed as a single block by `mod_ctx_dispose` — no node is ever freed independently of every other node in the same context. A pointer between two nodes in that arena is exactly as safe as a duplicated slice or a duplicated struct, without their downsides (a text-only slice loses type/union information entirely and can't represent an ARRAY/TUPLE/OBJECT target at all; a full struct copy duplicates a `list` handle that must then never be independently disposed, for no actual benefit). `resolved` defaults to `NULL` (unresolved: never chased, missing target, or cycle) — a resolved VarRef's `type` stays `VARREF` and `.text`/`.varref.target` stay intact for diagnostics; `.varref.resolved` is purely additive. Declared as `struct anvl_value_t *resolved;` rather than the `anvl_value` alias — the alias typedef isn't visible yet at the point this field is declared, inside `anvl_value_t`'s own definition (a self-reference has to spell out the struct tag).

## Reference cycles (BR-2611-anvl-resolver-002, 2026-11-05)

A `$` reference that leads back to a container holding it is an error, `ANVL_ERR_RESOLVER_REFERENCE_CYCLE` (4054). The chain cycle above is untouched: it is unresolved, there is nothing to walk into. What `.resolved` made possible is a graph with a real cycle in it, `s1 := { a := $s1; };`, and the public accessors are transparent through `.resolved`, so a walker never ended; the dump does not follow `.resolved`, which is why nothing saw it.

**The graph.** From a value a walker reaches its container members, the fields inherited from a base (the base's own statements, members of the derived object) and, through a resolved reference, the target statement's value. Because a reference always resolves to the value of one *top-level* statement (the end of its chain), the graph collapses to the top-level statements: S has an edge to T for every resolved reference in S's walkable subtree, not entered through another reference, whose final target is T's value. A cycle exists exactly when some edge S to T has T able to reach S again (T may be S): both ends lie in one strongly connected component.

**Detection** runs at the end of `mod_resolve_context`, only if some reference resolved: the statement vertices are the named top-level statements (all documents, load order); one pass over a statement's subtree with an explicit stack collects its edges, the target of a reference found from `.resolved`, which already is the concrete value at the end of its chain, through a pointer-keyed table; an iterative Tarjan finds the components; the first edge in source order whose two ends share a component names the reference to report.

**Derived statements run over what their views share** (BR-2612-anvl-resolve-001 phase 4), not over their members one by one, which would make the cost that of the resolved document (quadratic for a chain). A member is a vertex of its own, holding the references of its subtree once (found by its value pointer). An inner node of a view's tree (`anvl_view_root`, `anvl_view_children`, `anvl_view_leaf` in `member_view.h`) is a vertex with an edge to each half that holds a reference (a node with one such half stands for it), made once however many views share it. A derived statement has one edge to its view's tree, or, for a small view, which has no tree, to its members (at most 16). Reachability, and so which references lie on a cycle, is that of the walker's graph: a reference is on a cycle when the vertex that holds it (its statement or member) is in the component of its target. Vertices and edges are O(the document + the views' tree nodes, O(own log n) per object); the counts are 32 bits and checked; nothing recurses deeper than a tree (32), so a ring of 100000 statements is as safe as one of three.

**The expansion budget (4055)** counts the same way: a member counts as its value (a reference as its target), an inner tree node as the sum over its two halves, and a derived statement as 1 plus its view's tree (or its members). Each total is computed once, bottom-up, with saturating 64-bit sums, so the count is exact and nothing is materialised.

**Position.** The `$` of the first reference *on a cycle* in source order, documents in load order, then byte offset (a reference is on a cycle when some statement that holds it, its own or through an inherited field, has the edge to a statement in its own component). It does not depend on the order the search visits statements, which makes it a one-sentence rule for a port; the dump order of documents is the `doc` numbering of `conformance/FORMAT.md`.

**Builder.** `anvil_builder_write`/`emit` apply the same rule to the top-level members the builder holds (a name it does not hold may come from an include and is not followed) and refuse with `ANVIL_WRITER_ERR_REFERENCE_CYCLE` (24) after the base checks and the depth check. The streaming writer holds no document and cannot see it, as it cannot see a base cycle.

**Not changed:** 4050 (inheritance cycle), the chain cycle, missing targets. A scalar target is never a cycle.

## Inheritance: a derived object is linked to its base (BR-2612-anvl-resolve-001)

A derived object stores what its text declares and a link to its base; it never holds copies of the base's members. What a statement HAS is unchanged: its own members, then each ancestor's, nearest ancestor first, a name already seen skipped. Before phase 3 the resolver appended the inherited members to the derived statement's own list, which made load time and memory quadratic.

**At load.** `validate_bases` checks every base first (4051, 4052, 4020), then `link_all_inheritance` walks `ctx->statements`. For each derived statement `mg_link_chain` walks up its chain to the first ancestor already linked (a chain that leads back to a statement on the walk is 4050), then, coming back down, adds one view per statement, base first (`anvl_views_add`; a chain's root gets one too). Every object is added after its own list is complete. The set is sealed once and each derived object value gets its view (`anvl_members_attach`); an object with no base keeps reading its own list. The views belong to the context (`anvl_mod_ctx_t.views`), released with it. An object whose own list is empty (NULL) is added like any other. A failed add or seal is `ANVL_ERR_MEMORY_ALLOC_FAILED`.

**Failed documents.** The views added before an error are sealed and attached even when the load fails: after 4050 the statements linked before the cycle show their inherited members, and 4054, 4055 and later errors run after every view is attached.

**Reading.** Every reader goes through `include/internal/members.h`: count, at, find and cursor answer for the whole object, from the view on a derived one and from the own list on the others. `anvl_members_own` is the own list alone. `make check-member-seam` makes any other access to the object's fields, `anvl_statement_t.own_body` or an array's `collection.items` (the same place in the value's union) a compile error.

**Representation of a view.** See `include/internal/member_view.h` and `src/core/member_view.c`.

**Order.** A derived object's members are its own, in parse order, then the base's resolved members that it does not override, in the base's order. So: nearest level first, each level in parse order, an override at the overrider's own position.

**Slots.** Every own member of every added object gets a slot above its base's slots, the first member highest, so index order is descending slot. A view's members are the keys of a crit-bit tree (a path-compressed binary tree) over slots, with a member count in each node. A derived object's tree is its base's tree with the overridden slots erased and its own inserted; only the nodes on the changed paths are copied, so siblings and the base share the rest. Every internal node has two children, so n live members have n - 1 internal nodes.

**Small sets.** When no view in a context can have more than 16 members (its own and its base's, added up along the chain, overridden ones included), there are no slots, trees or name index: a view is its own members, its base's view and a mask of the base's members it overrides, and count, at, find and cursor follow the chain, at most 16 views long (a view with nothing of its own is its base's). Nothing inherited is stored. The paragraphs on slots, names and costs above and below describe a set with a larger view.

**Names.** One table per context, keyed hash. The views are built in preorder of the inheritance forest; each name records, at each position where its nearest definition changes, the statement it now means. `find` scans the own members, then binary-searches that list for the view's position.

**Costs** (U: slots along the chain, at most the number of members in the context; the critical bit falls at every step down, so a tree is at most log2 U + 1 deep, never more than 32): count O(1); at O(1) for an own member, else O(log U); find O(own) + O(log N); a whole cursor walk O(count); building a view O(own * log U) time and new nodes (20 bytes each), never O(inherited). A whole walk of a chain document is still proportional to its resolved size, which is quadratic; `max_expanded_nodes` bounds that.

**Linear end to end.** Neither check visits an inherited member once per object that inherits it (see "Reference cycles" above), so a chain or a wide base with references or a budget loads in time and memory proportional to what it writes (times log n for the shared trees). Walking the resolved document (a dump, whole-tree JSON, a schema) is still proportional to the resolved size, which `max_expanded_nodes` bounds. An inherited member is the base's own `anvl_statement`, so identity, positions and source spans are the base's.

## Why document processing order doesn't matter

Body-parse only reads its own document's source (see `document-body-parse.md` § *Responsibilities of the body parse*). Under the global-identifier-map design above, this makes `aml-include-namespace-rules.md` § 7's "parse bodies in reverse dependency order" requirement unnecessary under this design, not just unproven — the map is complete before any resolving starts, so no document needs another document's body to already be parsed.

`notes/document-header-scan.md` § *Deferred to Resolution phase* separately corrects `aml-include-namespace-rules.md` § *Include graph order*'s claim that reversing DFS discovery (pre-order) gives a valid bottom-up order — that reasoning is still wrong under diamond includes (this project explicitly supports them, `HDR13`) regardless of whether anything ends up needing the order fixed.

## Open questions

1. ~~"Cannot be inherited but can be derived": whether something is a legal target to inherit/derive from is entirely the resolver's concern — `doc_parse_body` just captures `base` syntactically and never judges it. The distinction itself is still not understood.~~ **Resolved.** "Anonymous object" names the `OBJECT_BLOCK` statement form specifically — `foo { statements };` (`ANVL_STMT_OBJECT_BLOCK`, no `:=`) — already called "anonymous blocks" once in passing in `document-body-parse.md`'s Resolved Questions #2, which this note failed to connect at the time. It's "anonymous" not because it lacks a name (it doesn't — `foo` is right there) but because the object body has no life of its own independent of that one statement: immutable, not overridable. `foo := { statements };` (`ANVL_STMT_ASSIGN` with an `ANVL_VALUE_OBJECT` value) is the "classical" counterpart, and the only one of the two that's a legal `base` target.
   - **The rule**: resolving a `base` reference means looking the target statement up in `identifiers` and rejecting it if `target->kind == ANVL_STMT_OBJECT_BLOCK` — an anonymous object can never be inherited from. **Hard error, full stop** (confirmed — same severity as a duplicate name, not a silent no-fields-to-merge fallback). Implemented using `ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS` (4052) — found already sitting pre-reserved in `include/errors.h`'s "Resolver Errors (405x)" block (alongside `ANVL_ERR_RESOLVER_CYCLE_DETECTED`/`ANVL_ERR_RESOLVER_MISSING_BASE`) once implementation actually started, with a message ("Cannot inherit from anonymous object (use ':=' for inheritable declarations)") that independently confirms this exact reading of "anonymous" — no invented code needed after all.
   - **"But a derived child can be anonymous"**: an anonymous (`OBJECT_BLOCK`) statement can still itself carry `: base`, deriving from something else — it just can never *be* someone else's base in turn. No grammar gap here: both statement forms already accept `[: base]` in the same position (`document-body-parse.md`'s Resolved Questions #2 — `derived : base { ... };` and `derived : base := { ... };` are equally valid today), so this is purely the resolver-side check above, nothing for `doc_parse_body`/`parse_statement` to change.
2. ~~Static value reference mechanism: `derived_var := base_var;` (`ANVL_VALUE_BARE`) resolves once at Resolution time via the global identifier map above. The resolver mechanism itself — construction, lookup, error reporting on a miss — is not yet designed.~~ **Resolved — see "VarRef resolution" above.** Superseded on two fronts: the reference syntax itself moved from a bare identifier (`ANVL_VALUE_BARE`) to the reinstated `$identifier` sigil (`ANVL_VALUE_VARREF`, implemented in `src/core/parser.c`), and the resolution mechanism — map shape, chain-following, storage on the value node — now has a confirmed design, not just a lead.
3. **Resolver-vs-body-parse boundary, for reference**: `doc_parse_body` captures `base` as a slice and nothing more; it doesn't care what it points to or whether inheriting from it is allowed. That boundary is settled (see `document-body-parse.md` § *Resolved questions*) — what's open here is everything on the resolver's side of it.

## Implementation

`mod_resolve_context(module_context, anvl_err_code *)` (`include/internal/module.h` prototype, `src/core/resolver.c` implementation) runs four pieces in sequence — `identifiers` build (with duplicate detection), `base` validation, linking to bases, then VarRef resolution — stopping at the first hard error.

- `include/internal/module.h`: `ctx->identifiers` (a `map`) added to `struct anvl_mod_ctx_t`; `.varref.resolved` added to `anvl_value_t`'s `varref` union member; `mod_resolve_context` prototyped.
- `include/errors.h` / `src/core/errors.c`: `ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER = 4053` added (message + name table entries) alongside the three already-reserved Resolver Errors codes; all four now in active use (`ANVL_ERR_RESOLVER_CYCLE_DETECTED` by linking to bases, `ANVL_ERR_RESOLVER_MISSING_BASE`/`ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS` by `base` validation, `ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER` by the `identifiers` build).
- `src/core/module.c`: `mod_ctx_dispose` releases `ctx->identifiers` (`Map.dispose` — keys and values are both arena-owned, borrowed, nothing to free but the map's own bucket storage, same non-owning relationship `ctx->statements`/`ctx->values` already have to the arena).
- `src/core/resolver.c` (new file): `build_identifiers`, `validate_bases`, `mg_link_chain`/`link_all_inheritance`, `resolve_varref_chain`/`resolve_varrefs`, and `mod_resolve_context` itself.
- `test/unit/test_resolver.c` (14 cases `RSV01`–`RSV14`, 73 assertions): duplicate name (same document, and across a merged include via a new `resolver_dup_include.anvl` fixture), VarRef single-hop/chain/cycle/missing-target/anonymous-target, `base` missing/anonymous/valid, and field-merging (append+override, transitive three-level chain, `OBJECT_BLOCK`-form derived, inheritance cycle rejected). All passing, Valgrind-clean.
- Wired into both `test/unit/Makefile` and `test/infra/Makefile`'s `ANVIL_SRCS`/`all`/per-binary targets, matching every other `src/core/*.c` file's build integration.
- Full regression (source, module, header, document, registry, body_amp, body_aml, resolver) green; resolver re-confirmed Valgrind-clean after field-merging landed.

## Inherited attributes (FR-2612-anvl-spec-007)

A based statement's attributes are its own, then each of its base's resolved attributes whose key it does not write. That
is the member rule, so the same views answer it: the member views keep a companion set (`anvl_views_attributes`) whose items
are the parsed `anvl_attribute`s, named by their keys, with the writing statement of each. Linking adds the attribute view of
a statement over its base's only when it inherits some attribute, and attaches it to the derived object value
(`object.attrs`). A statement that inherits none reads its own list and costs nothing; one with attributes of its own gets a
view (not attached to it) the first time a statement derives from it, during linking, before the views are sealed. Nothing is copied. `anvil_statement_get_attribute_from` is empty for an attribute written between the
statement's name and its value, and otherwise the writer of the item the view shows under that key.

Cost: time and memory linear in the attributes written (times log for a large set), for a chain of any length and a base of
any width. A read by index is O(1) for an own attribute and O(log n) for an inherited one; in a set where no view can have
more than 16 it follows the chain.

## Related notes

- `document-body-parse.md` — the phase this one follows; defines the statement/value tree Resolution will consume.
- `document-header-scan.md` § *Deferred to Resolution phase* and § *Include-graph processing order — resolved as unnecessary* — the include-graph-order side of this same "order doesn't matter" conclusion.
- `deferred-work.md` § *Deferred to Resolution phase* — index entry pointing here.
