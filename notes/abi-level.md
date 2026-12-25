# The public-ABI level (FR-2612-anvl-api-006)

Status: implemented. Owner ruling 2026-12-25 (ASL open questions, item 2).

The core reports a number that says which public ABI it has, next to the version string, so a
consumer built for one core can check the core it runs on without parsing semver.

## What the core reports

- `uint32_t anvil_get_abi_level(void)` returns `ANVL_ABI_LEVEL` (`include/constants.h`).
- `uint32_t anvil_get_abi_level_min(void)` returns `ANVL_ABI_LEVEL_MIN`.
- Both are in `anvil_flat.h`, in `libanvil.exports` through the `anvil_*` pattern, and appended last
  to the `Anvil` vtable (`get_abi_level`, `get_abi_level_min`) after `load_buffer_ex`.
- Level 1 is the ABI that includes these two getters; nothing counted before. The minimum is 1.
- A consumer built for level `B` runs on a core when `min <= B <= level`:

```c
uint32_t built_for = 1; /* the level this program was compiled against */
if (built_for < anvil_get_abi_level_min() || built_for > anvil_get_abi_level()) {
   /* incompatible core */
}
```

(Executed against the release library on 2026-12-25: `compatible: built for 1, core runs 1..1`.)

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
  `constants.h` is not hashed: it carries the release version, which changes without the ABI.
- Exports are the dynamic symbols of the shared object, minus names starting with `_`.
- It fails when the stamp differs from the tree. The message says which case it is: the ABI changed
  with the level unchanged (bump `ANVL_ABI_LEVEL`, then refresh), the level was bumped over a stale
  stamp (refresh), or the level fell (never allowed).
- Workflow after an ABI change: bump `ANVL_ABI_LEVEL` in `include/constants.h`, run
  `make abi-level-refresh`, commit both.
- Tests: `test/unit/test_abi_level.c` (scratch fixtures, not the real library).

## What the gate cannot see

"Documented behaviour a consumer can rely on" has no stamp. A change of such behaviour needs a
bump by hand, and is on the verifier's checklist for every core merge.

## Known limits

- `constants.h` is not among the shipped headers (`scripts/release/package-core.sh` copies
  `anvil_*.h` only), so a consumer built against a release package cannot read `ANVL_ABI_LEVEL`
  from it and keeps its own built-for number. Shipping the constant in an `anvil_*.h` header would
  be an additive follow-up.
- `scripts/release` does not run the gate on the packaged library.
