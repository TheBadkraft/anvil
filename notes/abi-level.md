# The public-ABI level (FR-2612-anvl-api-006)

Status: implemented. Owner ruling 2026-12-25 (ASL open questions, item 2).

The core reports a number that says which public ABI it has, next to the version string, so a
consumer built for one core can check the core it runs on without parsing semver.

## What the core reports

- `uint32_t anvil_get_abi_level(void)` returns `ANVL_ABI_LEVEL`.
- `uint32_t anvil_get_abi_level_min(void)` returns `ANVL_ABI_LEVEL_MIN`.
- `ANVL_ABI_LEVEL` and `ANVL_ABI_LEVEL_MIN` are defined once, in `include/anvil_flat.h` next to the
  getters (not in `constants.h`, which is not shipped; no alias exists). A consumer reads them from
  the header it compiled against, so the built-for level needs no number of its own.
- Both getters are in `anvil_flat.h`, in `libanvil.exports` through the `anvil_*` pattern, and appended last
  to the `Anvil` vtable (`get_abi_level`, `get_abi_level_min`) after `load_buffer_ex`.
- Level 1 is the ABI that includes these two getters; nothing counted before. The minimum is 1.
- A consumer built for level `B` runs on a core when `min <= B <= level`:

```c
uint32_t built_for = ANVL_ABI_LEVEL; /* the level of the headers this program was compiled against */
if (built_for < anvil_get_abi_level_min() || built_for > anvil_get_abi_level()) {
   /* incompatible core */
}
```

(Executed on 2026-12-25 against the release library with only the copied `include/anvil_*.h` on the
include path: `compatible: built for 1, core runs 1..1`.)

## Rules for maintainers

- **Bump once per merged change set**, by exactly 1, when the change set alters the public ABI: an
  export, a public type, an enum value or struct member, or documented behaviour a consumer can
  rely on. A branch that adds three exports is one bump. The level never falls and tracks the ABI,
  not releases. Do the bump on the branch that makes the change, so main always carries the level
  of its own ABI; when two branches both bump, the second one to merge rebases its bump.
- **Raise the minimum only on a break**: a removal, or a signature or meaning change that breaks
  consumers built for older levels. It then equals the level the change lands at. An additive
  change never moves it.
- The vtable stays append-only; a new member goes last.

## The gate

`scripts/check-abi-level.sh [--refresh] <libanvil.so> <include dir> <stamp>`, run by
`make check-abi-level` (release shared object, `scripts/abi-level.stamp`) and refreshed by
`make abi-level-refresh`. The stamp holds the level it was taken at, a hash of the public headers
and the sorted export list.

- The header hash covers `include/anvil_*.h` (the headers a release ships), through the
  preprocessor's comment-stripping mode with every blank removed. A comment-only or
  whitespace-only edit does not change it; a signature, a new declaration or an enum value does.
  `constants.h` is not hashed: it carries the release version, which changes without the ABI. The
  level itself is read from `anvil_flat.h`, which is hashed, so a bump changes the hash; that is fine,
  because a bump always goes with a refresh.
- Exports are the dynamic symbols of the shared object, minus names starting with `_`.
- It fails when the stamp differs from the tree. The message says which case it is: the ABI changed
  with the level unchanged (bump `ANVL_ABI_LEVEL`, then refresh), the level was bumped over a stale
  stamp (refresh), the level jumped by more than 1, or the level fell (never allowed).
- **`--refresh` cannot skip a bump.** With a stamp present it writes only when the level is exactly
  the stamp's plus 1, or the level equals the stamp's and the exports and header hash are unchanged
  (a no-op). It is refused, with the reason and the bump instructions, when the ABI changed at the
  stamp's level, when the level jumps by more than 1 (one bump per merged change set), and when the
  level is lower. With no stamp (first creation) it writes.
- Workflow after an ABI change: bump `ANVL_ABI_LEVEL` in `include/anvil_flat.h` by 1, run
  `make abi-level-refresh`, commit both. The `+1` is relative to the stamp on the branch's base, so
  two branches that both bump conflict on the stamp: the second rebases its bump.
- Tests: `test/unit/test_abi_level.c` (scratch fixtures, not the real library).

## What the gate cannot see

"Documented behaviour a consumer can rely on" has no stamp. A change of such behaviour needs a
bump by hand, and is on the verifier's checklist for every core merge.

## Known limits

- The constants live in `anvil_flat.h` because `constants.h` is not shipped
  (`scripts/release/package-core.sh` copies `anvil_*.h` only); `test_abi_level` ABL13 compiles a
  consumer against the copied headers alone.
- `scripts/release` does not run the gate on the packaged library.
