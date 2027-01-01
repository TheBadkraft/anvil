# Changelog

All notable changes to the Anvil project are documented in this file.

**Milestone note:** ANVL proper (core + types + schema) is feature-complete and ships as a real
distributable library (static and shared, debug and release — see `notes/distributable-library.md`)
as of `v0.8.0-rc` below. AnvilScript is next — mostly bridging work between the ANVL parser and a
separate script-engine AST parser, so AnvilScript's own grammar can evolve independently of
ANVL's.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

---

## [Unreleased]

### Added

- **A reader says which statement writes an inherited attribute (FR-2612-anvl-spec-007).** `anvil_statement_get_attribute_from(stmt, attr, buf, buflen)` (`Statement.get_attribute_from`) copies the name of the statement that writes the attribute, snprintf-style, and returns 0 with an empty string when the statement writes it itself. In a chain the nearest statement that writes the key is named. **ABI level 6, minimum 6** (see Changed).
- **A reader sees a statement's form and base (FR-2612-anvl-api-008).** `anvil_statement_get_form` (`ANVIL_STATEMENT_ASSIGN`, `ANVIL_STATEMENT_OBJECT_BLOCK`, and the AnvilScript kinds `VARS`, `IMPORT`, `FUNCTION` as their own values; `ANVIL_STATEMENT_NONE` for NULL), `anvil_statement_get_base` (the base name as written, empty when none; also on the statements of a failed load), and `anvil_statement_get_base_span` / `_position`. Four `Statement` vtable slots appended after `get_attribute_from`. Same ABI level 6.
- **Part I specifies attribute inheritance: a based statement inherits its base's attributes (FR-2612-anvl-spec-007; owner ruling 2026-12-28; spec first).**
  Part I 9.1: a based statement's attributes are those it writes, in the order written, then every attribute of its base whose key it does not write, in the base's order. Keys compare by name only (a flag and a valued attribute are the same key); `@[k=null]` keeps `k` as the statement's own, with the value null; the nearest statement in a chain gives a key (9.3), across includes too (9.4). Fields inherited from the base keep their own attributes, module attributes are not inherited, and a reference (`c := $a;`) takes none. A reader reports, for every attribute, whether the statement writes or inherits it, and the statement that writes it; the dump ends an inherited attribute's record with `from="name"` (conformance/FORMAT.md, version 2, second text). Section 4.2 states that a reader reports every statement's form, and 9.1 its base name. A writer writes only the attributes a statement writes (canonical.md, section 2, rule 3).
  Probes: INH-005 flipped (`attrs=1`), and INH-058 to INH-069 added; INH-005, 058, 062, 063, 068 and 069 showed what the reader did not yet do; it does now (the entry on provenance above and the breaking change under Changed). Corpus: `unit/writer_L206.anvl.dump` and `positions/inherit_include_root.anvl.dump` gain the inherited attributes.

- **check-tdd dotnet adapter: tests under `tests/` as well as `test/` (FR-2612-anvl-010; tooling only).** A .NET repo with its test projects under `tests/` is now recognised: they are run, their files count as tests and never as product, and a GREEN may not change them. A repo with both directories has both treated as tests. Other adapters are unchanged.
- **ANVL's parity grid in Rivet (FR-2612-anvl-007).** `parity-matrix.py --anvl summary|detail` writes the `variants` and `changes` datasets in ANVL, `scripts/parity/push-rivet.sh` pushes them (`--dry-run` prints them), and `scripts/parity/widgets/` defines the two widgets. See `scripts/parity/README.md`.

### Changed

- **Breaking: a based statement now inherits its base's attributes (FR-2612-anvl-spec-007; owner ruling 2026-12-28).** Before, a based statement had only the attributes it wrote. Now `anvil_statement_get_attribute_count`, `_get_attribute` and `_find_attribute` answer with its own attributes in written order, then each attribute of its base whose key it does not write, through the whole chain and across includes. Keys compare by name only. `@[k=null]` keeps `k` as the statement's own with the value null, so the base's `k` is not seen. Module attributes, fields and references are unaffected, and there is no new syntax. A program that copies statements with these getters and writes them back must skip inherited attributes (`anvil_statement_get_attribute_from` returns non-zero for them), or each child gains a copy of its base's. `anvil-dump` prints inherited attributes after the statement's own, ending `from="name"`. Nothing is copied when loading: a based statement refers to its base's attributes. **What breaks:** `ANVL_ABI_LEVEL_MIN` is now 6, so anything built for an earlier level must be rebuilt against these headers, and code that reads attributes now sees inherited ones too. Load time, this branch vs main 4b491c4d (time taken, lower is faster; interleaved on one core, same-binary control 0.97x to 1.02x): a based statement that inherits attributes does work main never did. 20,000 statements over an 8-attribute base 1.16x to 1.34x, an 8,000-deep chain 1.10x to 1.13x, 5,000 over a 5,000-attribute base 1.22x to 1.26x (instructions 1.11x, 1.10x and 1.16x); it stays linear; accepted by the owner (Q-321 a) and re-measured at release. A based statement that inherits no attributes does no attribute resolving: the throughput workloads (small, medium, large) are 1.01x, 1.00x and 1.00x (instructions 1.006x). Documents with attributes and no base 0.97x to 1.00x; other workloads 0.93x to 1.02x.
- **The AnvilScript library dialect is recognised and refused: `#!anvs` and `.anvs` (FR-2612-anvl-asl-013; Part I, grammar and probes; the parser change is the entry below).** A shebang's dialect token may now be `anvs`, four bytes, beside `aml`, `amp` and `asl`. A file named `.anvs` with no shebang is an AnvilScript library. A reader built without AnvilScript refuses either one with 2012, as it refuses `#!asl` and `.asl`: at 2:1 after `#!anvs` and a line feed, at 1:7 otherwise, and at 1:1 for a `.anvs` file, an included one too. Every document that read before reads the same, because `#!anv...` was always 2011. One change in behaviour: a `.anvs` file with no shebang was read as AML and is now refused (owner rulings, Rivet Q-229 and Q-230). Part I 1.3, 2.5 and 6.6, the 2011 and 2012 rows, and anvl.ebnf `shebang`, C01, C02, C04 and C27 say so. New probes SRC-100 to SRC-112 and INC-098.
- **The reader refuses the AnvilScript library dialect with 2012 (FR-2612-anvl-asl-013; parser).** `#!anvs` and a shebang-less `.anvs` file are now recognised: the dialect reads as ASL and the load is refused as `#!asl` and `.asl` are, with a message that names a library, in documents, included files and value fragments. Before, `#!anvs` was 2011 and a `.anvs` file was read as AML. Every other input reads as before; no public API or ABI change. New corpus cases `coverage/errors/anvs_*` and a parity-ledger line. Two comments in `anvil_error_codes.h` now say who allocates the 47xx and 52xx codes.
- **Inheritance loads in linear time and memory (BR-2612-anvl-resolve-001).** A derived object is now linked to its base instead of receiving a copy of its members. A long inheritance chain, or many objects derived from one large base, took time and memory quadratic in the input; loading them is now linear. Members, their order, positions, identity, errors and the failed-document state are unchanged, and so are the public API and the ABI; reading an inherited member by index now costs O(log n) instead of O(1) (where, along every base chain, the members the statements write add up to 16 at most, overridden ones included, it follows the chain instead). The reference-cycle check (run when the document has a resolved `$` reference) and the `max_expanded_nodes` budget run over what the objects share instead of over every inherited member, so inheritance is now linear end to end (time and memory, with a logarithmic factor), with or without either of them; their results, errors and positions are unchanged. A failed allocation that leaves a resolution error unrecorded now reports the memory error. Speed (load time against 36669658, the last version before this work, lower is faster; measured on core 3 of a busy machine, median of 23 interleaved rounds, with a same-binary control at 0.986x to 1.019x): plain parsing and validation 0.98x to 1.01x; inheritance chains and wide bases 0.01x to 0.25x (shapes_chain_200 0.251x, shapes_wide_2000x2000 0.014x); at 32,000 derived objects a chain with a $ reference loads in 44 ms instead of 4.2 s, and with a budget in 58 ms and 56 MB instead of 7.7 s and 2 GB. Documents of many small derived objects with a reference load slightly slower: refs_inherit_wide_object_5k 1.048x, refs_inherit_wide_array_5k 1.044x, refs_inherit_20k 1.034x, refs_inherit_refs_5k 1.032x, throughput small, medium and large 1.042x, 1.037x and 1.034x (accepted by the owner, re-measured at release). The cause is the link work in the resolver, about 200 to 270 instructions per derived object, with 13% to 16% more bytes allocated. The bench figure for shapes_plain_chain_20k (1.56x in BENCH_SHAPES mode) is a measurement effect, not a slower load: its instruction count is 0.990x, a lone load takes 0.96x, and with glibc's mmap threshold pinned it reads 0.955x; the earlier, larger workloads in the same bench process move glibc's dynamic threshold (FR-2612-anvl-bench-004).
- **Internal only: the `WITH_ASL` build switch is gone (FR-2612-anvl-asl-001).** The AnvilScript boundary reader (the function-declaration signature, not the body parser) is now always compiled, and nothing public can reach it: every load still refuses `#!asl` and a shebang-less `.asl` file with 2012, with the same message, an AML or AMP `(` after a name is still 2002, `anvil_is_script_enabled()` is still false, and no header, export or ABI level changes. The body parser (`src/asl/`) stays out of the library. A build recipe that still passes `WITH_ASL` to `make` (command line or environment) gets one warning that it no longer does anything; `-DWITH_ASL=…` in compiler flags is ignored. `make check-spec` builds with a plain `make anvil-dump`, `make check-tsan` always runs its `asl` mode, and `make check-member-seam` compiles each source once. On ELF targets the reader sits in its own code section after `.text`, which keeps the shared library's first load of a small document at 1.004x-1.006x vs main 36669658 in time (lower is better; 700 to 1001 interleaved runs each; the same page faults per load, 11). Measured again against main 7af51bed (tip vs main, lower is better, interleaved on one core): first load of a 5- or 100-service document 0.997x-1.014x shared and 0.996x-1.003x static; a 1000-service document 1.014x-1.022x shared (median 1.020x) and 0.997x-1.003x static; instruction counts 1.00000x and page faults equal in every case. The 1000-service shared figure comes from the section's placement: the same code left in `.text` reads 1.001x-1.006x there, and, measured against main 36669658, cost about two more page faults per process on a small document; against main 7af51bed the independent verification found no page-fault difference without the section (FR-2612-anvl-asl-001 comment 3772), so whether the section is still needed is re-checked at the 0.16.0-rc speed measurement. With `-flto` most of the reader is inlined back into `.text`.
- **Internal only: an object's members are read through one module (BR-2612-anvl-resolve-001, first step).** The library, the flat API and `anvil-dump` count, index, find and walk members through `include/internal/members.h`; nothing else touches the member lists, which `make check-member-seam` (also a unit test, `test_member_seam`) enforces. No change to behaviour, output, the public API or the ABI. It prepares for storing a derived object as a difference from its base.
- **Internal only: views of inherited members (BR-2612-anvl-resolve-001, second step).** `src/core/member_view.c` answers a derived object's count, index, find and walk from its own members and a structure shared along the inheritance chain, in the order today's merge gives. It is checked against the merge on random inheritance forests (`test_member_view`). The loader does not use it yet, so nothing changes in behaviour, output, the public API, the ABI or load speed.
- **The parity matrix lists the pure .NET port and marks frozen variants (TASK-2612-anvl-tooling-001).** anvil.net was missing from `scripts/parity/variants.conf`. anvl-java-binding and anvl-net-binding are marked frozen at v0.14.1-rc (`frozen=<ref>`): the matrix shows it, and `--strict` asks them only for entries up to that release.
- **anvldata.com prepared for Native v0.15.0-rc (TASK-2612-anvl-release-001, BR-2612-anvl-docs-002; site and docs only, published 2026-12-31).** The core download, checksums, `version.js`, download page and public changelog move the C library to 0.15.0-rc; anvil.js stays at 0.14.2-rc, .NET and Python at 0.14.1-rc. The site docs describe the release (includes refused for text in memory, error 4207, the include readers and folder reader, specific error codes, stricter schema rules) and say where anvil.js and the bindings lack it, including that anvil.js does not yet skip comments after `:=`. The comment-after-`:=` text held back at the 0.14.2-rc deploy is now released Native behaviour, so nothing is held back. Stale statements fixed in `docs/` and the site: value fragments are now as strict as documents, the writer writes an integral double with `.0`, an include cycle is found however the path is spelled, and the Bindings and ports parity table.

### Fixed

- **A failed allocation while loading is no longer reported as a missing base (BR-2612-anvl-resolve-001).** When the table of top-level names could not grow, the failure was ignored: the load reported a missing base (4051), or could miss a duplicate name, instead of the memory error.
- **`test_builder` no longer fails on a slow or loaded machine (BR-2612-anvl-tooling-022; tests only).** B31 (and B21, which failed the same way in a loaded valgrind run) asserted that an emit finishes within an absolute 10 s (B21 also 2 s for 3000 members). Both now compare the process CPU time of the same work at 12,500 and 100,000 members in one run; B31 times building too (member and field names), which the old bound covered. The limit is 24x with a 10 ms floor on the small side. Linear code measured about 7-23x (about 7-12x under valgrind, about 9-23x natively), so valgrind keeps a margin of about 2x. Natively most small sides are under the floor, so the limit there is effectively a fixed 240 ms of CPU time. Deliberately quadratic lookups measured about 150-250x natively.
- **Timing tests no longer depend on the speed of the machine (BR-2612-anvl-005; tests only, no library change).** `test_hash_flood` HF05 and HF07 looked up absent names and compared them with lookups of one present name, which do 65 times less work, so only a fixed 0.4 s allowance let them pass and valgrind used it up; they now compare the same lookups at the head of a run of 500 names and of 30000. `test_error_codes` `P8_detection_is_linear` asserted 20 s of wall-clock time; it now compares the process CPU time of loading 12500 and 100000 statements.
- **Tests build and run in a fresh clone or worktree (BR-2612-anvl-tooling-021; test build rules only, no library change).** `test_release` (and so `make check-test-release-fresh`) now creates `test/unit/bin` itself. The test Makefiles share `test/testbit.mk`: testbit is taken from `TESTBIT` (make variable or environment variable), else from the checkout beside this one, else from the one beside the main checkout, so a worktree finds it with nothing set. A missing testbit is reported by name instead of "No rule to make target", and the release gate shows why its build failed. A relative `TESTBIT` is taken from the test directory.

---

## [v0.15.0-rc] — (2026-12-30)

"Lockdown", the security release. Tooling for this cut: `scripts/release/check-v015.sh` (the new behaviour, run against the packaged core), and the core grammar probe now asks its include-not-found question through a path load, because text in memory refuses includes; `verify-staged.sh` takes `CORE_ONLY=1` for a native-only release (TASK-2612-anvl-release-001).

### Security

- **Many attributes on one statement, module header or built member no longer take quadratic time (BR-2612-anvl-parser-007).** Each new key was compared with every earlier one: 80,000 attributes took 16 s to load, and the builder had the same scan for member and module attributes. Past a small number of keys both now look keys up in a hashed set. 4013 and the builder's duplicate-attribute error are still reported at the first repeat; no API or ABI change.
- **Objects whose member names share their first 8 characters and their length no longer load in quadratic time (BR-2612-anvl-parser-006).** The duplicate-member check (4001) hashed only those 8 bytes and the length, so ordinary numbered names such as `property00000001` collided: 80,000 members took 14 s. Members are now hashed over the whole name, and a body whose names are built to collide moves to the keyed hash. 4001 is still reported at the first repeat; no API or ABI change.
- **Names chosen to collide no longer make loading, writing or building quadratic (BR-2612-anvl-core-001, hash flooding).** Identifiers were hashed with unseeded FNV-1a, so 80,000 names picked to collide took seconds to more than a minute where ordinary names take well under a second: top-level names, `$` references and inheritance, AnvilSchema and type definition loads, the writer and the builder. A table that meets a run of more than 64 slots now re-places its names under SipHash-1-3 with a random key drawn once per process. Results, error codes and positions are unchanged, and there is no API or ABI change. See `notes/hash-flooding.md`. Object members and attribute keys are covered by the two entries above.
  Speed (native ba3f7efc vs native d2a92fc1, time, lower is faster; CPU 3, 9 interleaved rounds, base-vs-base band 0.99-1.02x): every parse, validate, reference and throughput workload is within 1.02x except parse_mixed 1.024x and parse_mixed_refs 1.023x. Both are investigated and are not more work. Callgrind Ir for the whole bench is 0.9988x; for those two documents, load only, it is 1.0003x and 1.0005x (verifier). parse_mixed run alone in a fresh process is 0.995x, so the gap comes from its position in the bench process (FR-2612-anvl-bench-004). One attempt was made and kept: an earlier 1.22x on parse_mixed_refs came from struct sc_map_s growing by 8 bytes, which moved glibc's heap thresholds; the flag moved into the capacity word (ba3f7efc). Writer and builder were not timed: their Ir with 20k ordinary names is 1.015x and 1.014x.

### Added

- **An include reader per load, and a folder reader (FR-2612-anvl-load-001).** `anvil_load_options` gains `reader` and `reader_user`, appended after `includes`: the reader is then the only way the load reaches an included file, is given paths relative to the root document and answers with bytes or not-found (`anvil_include_reader`). It is never called while includes are refused.
  `anvil_folder_reader_new` / `_read` / `_dispose` (also in the `Anvil` vtable) read the files of one folder and refuse, as a missing file (4204), absolute paths, `..` above the folder, symbolic links that lead outside it and anything but a regular file. A hard link in the folder to a file outside it cannot be detected and is served. POSIX only; a Windows folder reader is not written.
  `anvil-dump` gains `--include-folder <dir>` and the corpus `cases/include-reader/`. Part of the same ABI level (5) as the include default below.

### Changed

- **Parity rules: bindings move only to full Native releases, and two bindings are frozen (team standards only; owner Q-121, 2026-12-30).** STANDARDS section 10 gains rules 7 and 8. A binding's pin is a Native release tag, and its mirror tickets are filed when a release is cut. A variant with no consumer may be frozen at a full release. anvl-java-binding and Anvil.Net.Interop are frozen at full parity with Native 0.14.1-rc, and their 14 open mirror tickets are closed.
- **BREAKING: text loaded from memory refuses includes by default (BR-2612-anvl-load-003; owner 2026-12-29).** `anvil_load_buffer` and `anvil_load_buffer_ex` with no choice now fail an `include` with `ANVL_ERR_INCLUDE_REFUSED` (4207) at the word, without opening or looking up a file; a schema or type registry loaded from text goes through them. Loads by path (`anvil_load`, `anvil_load_ex`) still follow. A caller that relies on includes in memory text passes `anvil_load_options.includes = ANVIL_INCLUDES_FOLLOW`.
  `anvil_load_options.refuse_includes` (never released) is replaced in the same slot by `includes`, an `anvil_include_mode`: `ANVIL_INCLUDES_DEFAULT` (0, by entry point), `REFUSE` (1, the old `true`) or `FOLLOW` (2); an unknown value refuses. `ANVL_ABI_LEVEL` is 5 and `ANVL_ABI_LEVEL_MIN` is 5, because the meaning of `anvil_load_buffer` changed.
  `anvil-dump` gains `--from-memory`, `--allow-includes` and `--absolute-root` (stdin now refuses includes too), and the corpus gains `cases/include-default/`.
- **Release tooling: the .NET release probe's build output is ignored (repo hygiene only).** `scripts/release/probes/*/obj/` joins `bin/` in `.gitignore`, so a release check no longer leaves an untracked folder in the checkout or in a binding's `vendor/anvil`.
- **Every release is announced to all projects that use ANVL (agent instructions only; owner, 2026-12-30).** The Release Engineer drafts the announcement: version, URLs, SHA256s, what changed, what breaks and which projects should wait. Once the release is live, the Principal Engineer files it as one ticket in Rivet project `ops`, and the Technician sends it to each project.
- **anvldata.com deploys go through the Technician (agent instructions only).** Since 2026-12-30 the Technical Writer no longer deploys and has no Cloudflare login. It prepares a commit whose `site/` is exactly what should be live, with unreleased text held back in the commit, runs the dry run `cf-deploy --check anvl <site folder>` (it only confirms the folder would upload), and lists the changed files with `git diff` against the last published commit. The Principal Engineer files a service request in Rivet project `ops`. The Technician publishes from that commit and compares every file.
- **anvldata.com publishes anvil.js 0.14.2-rc (site only, no product code; owner go Q-48).** The download page, checksums and public changelog move the anvil.js entry to 0.14.2-rc; the C library, .NET, Python and the site version stay at 0.14.1-rc. The public docs pages are unchanged: the comment-after-`:=` text in `site/assets/docs/{AML-Guide,language-reference}.md` on main was held back at deploy, because anvil.js 0.14.2-rc does not have that rule.

- **Release tooling for anvil.js 0.14.2-rc (tooling only, no product code).** `check-v0142.sh` checks `refuseIncludes`, `getIo`, the nesting limit and a 4000-statement inheritance chain in all four builds of the packaged anvil.js (it fails on the 0.14.1-rc package). `check-js-package.sh` extracts the conformance drivers' pending list and accepts `0 pending` in their summary lines. `check-browser-js.sh` gives the browser no session bus, so a desktop Chromium cannot leave the harness's memory-capped scope. anvil.js's `package-js.sh` (on its release branch) now takes the reported version from the pinned native, so an anvil.js-only release states `nativeVersion+build` while its package version is the release's.

### Fixed

- **ANVL Language Specification: text loaded from memory refuses includes by default, and include readers are specified (BR-2612-anvl-load-003, FR-2612-anvl-load-001).**
  Part I 6.8 now states the default for each way of loading: a load by file path follows includes; a load of text held in memory (a buffer or a string, including the text loads of a schema or a type registry) refuses them with `4207` at the word `include`, and no file is opened. The caller can choose either way for one load. The new 6.9 specifies include readers given per load: the reader is the only way to an included file, and it is given paths relative to the root document, never the root's own path; a path it refuses is `4204`, exactly like a missing file; it is never asked while includes are refused. The folder reader that comes with every implementation refuses absolute paths, `..` segments that lead above its folder, symbolic links that lead outside it, and anything that is not a regular file. Probes INC-077 to INC-097 run with `anvil-dump --from-memory`, `--allow-includes`, `--include-folder <folder>` and `--absolute-root`; the implementation is under Added and Changed.
- **README: the parsing principle states what the library does (documentation only).**
  "Zero-copy parsing — spans into the original buffer" was wrong: a load copies the input once into the library's own buffer (src/core/source.c), and every value is a span into that copy. The line now reads "One copy of the input at load; every value is a span into that copy, never copied again". The caller may free its buffer as soon as the load returns.
- **CLAUDE.md with the Rivet rules: decisions for the owner are asked with `rivet ask` (TASK-2612-anvl-001; documentation only).**

- **An INT or TERM now stops the gate scripts (BR-2612-anvl-tooling-019; tooling only, no product code).**
  Twelve `scripts/check-*.sh` gates set one trap for `EXIT INT TERM` that removed the temp dir and did not exit, so an interrupted run carried on and reported every later input as failed (`check-dump-valgrind.sh`: 3282 of 5019), and an interrupted `check-walk-corpus.sh` could end with OK and exit 0. Cleanup now runs on `EXIT` only, and INT and TERM exit with 130 and 143. A signal sent to the shell alone takes effect when the running command returns; no further input is started. `check-drift-tables.sh` also removes its `.old` and `.new` scratch files. The scripts are the builder (script, gen, round-trip), writer (script, gen, round-trip), schema (script, gen), conformance, walk-corpus, drift-tables and dump-valgrind checks. Tests SIG01 to SIG12 in `test/unit/test_script_traps.c`.

- **check-tdd: an ordinary GREEN's 150-line limit weighs lines as the `[enabling]` limit does (BR-2612-anvl-tooling-010; tooling only, owner ruling 2026-12-22).**
  The limit read `git --numstat`, which counts LF-terminated lines only: 400 statements separated by bare CRs counted 2 lines, and 400 statements on one long LF line counted 3, while the same statements on 400 LF lines failed. Each changed product line now counts max(1, ceil(characters / 120)) and a bare CR is a line break (CRLF is one), read by the same byte reader as `[enabling]` (whose behaviour is unchanged). The limit still counts only the adapter's product lines. A binary product file weighs 0, as before. `--max-green-lines` help and STANDARDS section 3 say so.

- **check-tdd: a test name in `[tests: ...]` or `[corrects: ...]` may hold commas and any whitespace, such as a dotnet theory row `Locator { NameHint = , Key = k }` (BR-2612-anvl-002; tooling only).**
  The tag was split at commas, stripped and re-joined with `", "`, so `NameHint = , Key` became `NameHint =, Key` and matched no real id. The pieces are now re-joined from the tag's own text, whitespace as written, longest first, and a name matches only a real id with equal text (so ids that differ only in whitespace stay two tests); a hand-spaced tag still joins with `", "` when no exact join exists. `agents/STANDARDS.md` section 3 item 8 and the `check-tdd.py` header say what a name may contain.

### Added

- **A load option that refuses includes: `anvil_load_options.refuse_includes`, error 4207 `ANVL_ERR_INCLUDE_REFUSED` (BR-2612-anvl-load-001, security).**
  Text a host does not trust could include any file the process can read, and probe whether a file exists. With the option set (`anvil_load_ex`, `anvil_load_buffer_ex`; `Anvil.load_ex`, `Anvil.load_buffer_ex`), the first include declaration fails at the word `include` with "Includes are refused by the load options" (category `ANVIL_ERR_HEADER`). Nothing after the word is read and no file is opened or looked up, so the result does not depend on whether the named file exists, and a malformed declaration is refused at the word too. An earlier header fault (2011) still comes first; 4201 and AMP 4202 are unchanged. The default is unchanged: includes are followed (owner ruling 2026-12-28: opt-out), also for a caller whose `size` ends before the new member, and `anvil_load` and `anvil_load_buffer` are as before. **ABI level 4** (minimum still 1: the options struct is versioned by `size`).
  - Specification: new section 6.8 of the ANVL Language Specification, the 4207 catalogue row, probes INC-063 to INC-076 and the anvl.ebnf comment at `include-decl`.
  - Tooling and corpus: `anvil-dump --refuse-includes`, and 18 cases in `conformance/cases/refuse-includes/` that every variant runs.
  - Documentation: security notes in the README, the getting-started guide, the language reference and `anvil_flat.h`.

- **The spec checker reads `#define` error codes and counts codes that dump lines pin (FR-2612-anvl-spec-005; tooling only, no product code).**
  A header's codes are also read from `#define ANVL_ERR_<NAME> <N>` and `#define ANVL_ERR_<NAME> ((anvl_err_code)<N>)` (decimal; any other value or prefix is not read), as the AnvilScript header writes them; one number with two names fails the run, in two headers or in one (also two lines of the same form). A catalogue code is also covered by a probe's `dump` or `dump-seq` line with `code=<N> name=<NAME>`, which is how a body error shows in a `status ok` probe; a pin under another name than the catalogue's fails the run. Part I's summary is unchanged. Tests SPC57 to SPC65 in `test/unit/test_spec_check.c`.

- **A spec dir's `check.conf` names its build target, dump tool and extra error headers (FR-2612-anvl-spec-005; tooling only, no product code).**
  `spec_check.py` reads an optional `<spec dir>/check.conf` of `key value` lines: `target` (the make arguments of the `--check-current` build, default `anvil-dump WITH_ASL=0`; each word a make target or a feature switch `WITH_<NAME>=0|1`), `tool` (the dump tool in the built tree, default `build/tools/anvil-dump`; `--dump` wins) and `header` (repeatable, read in addition to `include/anvil_error_codes.h`; one code number with two names fails the run; under `--check-current` the named headers join the dirty check and must be tracked by git). The AnvilScript companion on asl/dev can then build `make asl`, run `build/tools/anvil-asl-dump` and check `src/asl/include/anvil_asl.h` with no AnvilScript name in the checker, which stays the same file on main and asl/dev. An unknown key, a key with no value, a second `target` or `tool`, any other `target` word (so no `SHELL`, `CC`, `MAKEFLAGS` or source-directory variable reaches make), a `tool` or `header` path leaving `--src` (absolute, `..`, or a symlink, by realpath), a `header` path that goes through a symlink, a `header` that is missing, not a regular file or not UTF-8, and a `check.conf` that is a symlink, not a regular file or unreadable are usage errors (exit 2) naming the file (and the line, for a setting), refused before any build. Under `--check-current`, a `header`, and a `check.conf` in a spec dir inside `--src`, must be tracked: the dirty check never sees an ignored file. The dirty check takes these names literally, so a header named like a git pathspec (`:!src`) hides nothing. The dirty check also holds where it did not (BR-2612-anvl-spec-001): git runs without the `GIT_*_PATHSPECS` variables (under `GIT_LITERAL_PATHSPECS=1`, which git hooks inherit, a dirty companion probe passed), the spec dir is checked by the path given and by its real path (a symlinked `--src` skipped it, and so did a spec dir named `..x`), and a spec dir that is the `--src` root has the whole tree checked. A dump tool or `--dump` that is a directory is now refused like a non-executable one (it ended in a Python traceback). Without `check.conf` the build and the checks are as before: Part I is 783/783 with the same summary (the dirty-check fixes above apply with or without one). Known limits, in `spec/language/README.md`: a symlink made by the build is not checked, the pinned run does not compare a `header` outside `src/`, `include/`, `tools/` and `Makefile`, and a `--src/build` that is a symlink to somewhere outside `--src` makes `tool build/...` refused (a false refusal). Tests SPC19 to SPC56 in `test/unit/test_spec_check.c`.

- **The spec checker takes any spec dir with one `*-spec.md` (FR-2612-anvl-spec-005; tooling only, no product code).**
  `spec_check.py` reads the spec dir's one file named `*-spec.md` in place of a fixed `anvl-spec.md`, so the AnvilScript companion specification (`spec/anvilscript/asl-spec.md`, planned for asl/dev) can use the same checker and probe format as Part I. A dir with no such file, or with more than one, is a usage error (exit 2) that names what it found, in sorted order. A missing dir, or an anvil-dump that is not executable, gives "spec dir is not a directory, or anvil-dump is not executable". `--check-current` also refuses an uncommitted change inside the spec dir it is given, when that dir lies inside `--src` (it checked only `spec/language` before). Fixed on the way: every usage error printed a blank line where the `Usage:` line belongs. Part I is unchanged: 783/783. Tests SPC12 to SPC18 in `test/unit/test_spec_check.c`.

- **Source positions: where a value, a statement or an attribute is written (FR-2612-anvl-api-005; additive ABI, level 2).**
  Eleven new functions in `anvil_flat.h`, appended to the `Value`, `Statement` and `Attribute` vtables: `anvil_value_get_span`, `anvil_value_get_position`, `anvil_value_get_source`, `anvil_value_get_target_position` and `anvil_value_get_target_source`, and `anvil_statement_get_span`, `_get_position`, `_get_source` and `anvil_attribute_get_span`, `_get_position`, `_get_source`. A span is the byte offset and length of the token as written (a string with its quotes, a blob from its `@` or backtick through the closing backtick, a collection from bracket to bracket, a reference `$` through its name, a statement from its name through its value or the `}` of a block form without the `;`, an attribute from its key through its value). A position is the offset, a 1-based line and a 1-based column in bytes since the previous LF, counted as `anvil_error_get_line` and `anvil_error_get_column` count (only LF starts a line; a bare CR is an ordinary byte and a tab is one column). A source is the document the node is written in, as `anvil_error_get_source` names one: empty for the root and for a fragment, otherwise the include path. An inherited field reports where its text is written (the base's, possibly in another document). A `$name` handle reports its own site; `anvil_value_get_target_position` and `_get_target_source` report where its target value is written (for any other value, the same as the position and source). Nothing is recorded while loading: the offset comes from slices the nodes already hold, and the first position request in a document builds a per-document index of its line breaks (freed with the document), so a program that never asks pays nothing and no node grows. A source's text is now allocated behind a 64-byte head that holds the index. `ANVL_ABI_LEVEL` is now 2 (the minimum stays 1).
  - New corpus mode `anvil-dump --positions [--fragment]` (format `anvil-positions 1`, public API only, `conformance/FORMAT.md` "The positions mode") and 29 cases in `conformance/cases/positions/`; the `anvil-dump 2` format and every existing dump are unchanged. A variant mirrors the eleven getters and the mode.
  - Reader speed on core 3, this branch vs main dc22ff8b, time ratio (lower is faster), both orders, with a self-vs-self control: `parse_validate` and `include_load` rows 0.931x to 1.009x. The first head (32 bytes) gave `validate_small` 1.040x in the full run with equal instruction counts (1.00000003x) and 1.000x alone, a heap and allocation layout effect of the head; one attempt, padding the head to 64 bytes, brought it to 0.988x (kept; 64 bytes per loaded source; Ir 1.0017x). Details: `notes/positions.md`.

- **`make check-spec`: the ANVL Language Specification checked against the current tree, with no pin (FR-2612-anvl-spec-002; tooling only, no product code).**
  `spec_check.py --check-current <spec dir> --src <tree>` runs every probe and the citation, uncited, catalogue and header checks against a tree, builds `anvil-dump` from `git archive HEAD` with `WITH_ASL=0` in a temporary directory (removed on every exit; `--dump` skips the build), refuses a dirty `--src`, and ends `CURRENT OK`, `CURRENT FAIL` or, for an `--area` run, `CURRENT PARTIAL`. It never prints `MATCH`. A failing probe is listed with the spec sections that cite it, in both modes (`FAIL LEX-001 (cited in 3.4)`). A failed build prints `build failed:` and exits 2.

- **The core reports its public-ABI level: `anvil_get_abi_level()` and `anvil_get_abi_level_min()`, `ANVL_ABI_LEVEL` and `ANVL_ABI_LEVEL_MIN` in `anvil_flat.h`, and a stamp gate (FR-2612-anvl-api-006; additive ABI, level 1).**
  A consumer built for one core can check the core it runs on without parsing the version string: it runs when `anvil_get_abi_level_min() <= built_for <= anvil_get_abi_level()`. Both getters return `uint32_t` (a fixed-width ABI value; `size_t` is 32-bit on wasm32), are declared in `anvil_flat.h`, and are appended last to the `Anvil` vtable as `get_abi_level` and `get_abi_level_min` (existing offsets unchanged). `ANVL_ABI_LEVEL` and `ANVL_ABI_LEVEL_MIN` are defined once, in `anvil_flat.h` (which ships in the release package; `constants.h` does not), so a consumer reads the level it was built for from its own headers. The level starts at 1 (the ABI including these two getters) and the minimum is 1. The level rises by exactly 1 per merged change set that changes the public ABI and never falls; the minimum rises only on a change that breaks consumers built for older levels. New `make check-abi-level` (`scripts/check-abi-level.sh`) compares the sorted exports of the release shared object and a comment- and whitespace-blind hash of `include/anvil_*.h` with the committed `scripts/abi-level.stamp`, and fails when either changed while `ANVL_ABI_LEVEL` did not; `make abi-level-refresh` rewrites the stamp, but cannot skip a bump: with a stamp present it is refused unless the level is exactly the stamp's plus 1 (or nothing changed), and always when the level jumps by more than 1 or falls. Rules for maintainers: `notes/abi-level.md`. No new error code, no other ABI change.

- **The ANVL Language Specification, Part I: the core language (FR-2612-anvl-spec-001; specification only, no code change).**
  `spec/language/anvl-spec.md` defines AML and AMP documents: source text and dialect choice, lexical elements, documents and statements, attributes, includes, the AMP dialect, values and collections, inheritance, references, equivalence levels, and a catalogue of the 88 error codes in scope (2000-4499, 5000-5099 and 9002), each with its condition and the section that states its rule and position, and two appendices: the grammar productions and constraints each section cites, and a probe index. It cites `spec/grammar/anvl.ebnf` for syntax and does not repeat it.
  - Every normative sentence cites the probes that show it: 783 under `spec/language/probes/`. `spec/language/tools/spec_check.py` runs them against `anvil-dump` and checks citations (an uncited probe fails), catalogue coverage, the error-code header, and the pin (the commit in the status line, against `git -C <src>`). At main b78a6256 the run ends `MATCH 100%`: 64 codes tested, 24 declared but never reported (marked untestable).
  - Owner decision 2026-12-25: the specification records the parser's behaviour until it matches in full, then becomes the authority over the parser, so changes are made in it first. This entry records the match at b78a6256; Part I is the authority for AML and AMP documents, and Part II (AnvilSchema and `@[types]`) is to follow.
  - The probes are byte-exact (`.gitattributes`: `spec/language/probes/** -text`; `.gitignore` re-includes `spec/language/probes/**` past its `*.txt` rule) and assume a POSIX system (one probe includes `/dev/null`).
  - Behaviour that looked inconsistent while writing it (for example, a top-level `a := $a;` loads silently while the same cycle through an object is 4054) is described as it is and sent to the owner as questions; nothing was changed.

- **AnvilScript owner decisions D1 to D13 recorded; the four AnvilScript notes marked in place; the AST contract published (SR-2610-anvl-asl-003; internal notes only, design only, nothing implemented).**
  `notes/plan-2610-anvilscript-parser.md` section 10 records the owner's answers of 2026-12-23: twelve took the recommended default, **D9 differs** (`extend T { f(a) => { }; };` takes a trailing `;` after its closing brace; `import "prefix:name";` and `vars { x := 1; };` as written). The Grammarian now owns the AnvilScript body grammar as EBNF and gates ASL grammar tickets. **Packaging (the `WITH_ASL` compile switch versus an add-on) is open and gates all other ASL work.** `notes/anvilscript-design.md`, `-digest.md`, `-scriptengine-design.md` and `-theoretical-sketches.md` carry a dated `SUPERSEDED` or `CONFIRMED` pointer at each passage that rows 1 to 29 of the plan or the decisions change; no text was deleted. New `notes/anvilscript-ast-contract.md` publishes the AST contract (plan section 4) updated for D2 (one `MEMBER` node, no `QUALIFIED_NAME`), D11 (tree height 1024) and D12 (blob literals, counted `@#n` included). AST changes it records: a literal is `{lit_kind, text span}`, `BINARY`/`UNARY` gain `op_kind`, `QUALIFIED_NAME` is retired for `MEMBER`, kinds get fixed numbers with `flags` and `height`. No code, tests, grammar or public behaviour changed.

- **The parity matrix names the renamed .NET binding anvl-net-binding (FR-2612-anvl-net-007, NET-R0; tooling and agent text only).**
  `scripts/parity/variants.conf` lists `anvl-net-binding` (binding, `~/Projects/repos/anvl-net-binding`) in place of `anvil.net`; the matrix and ledger read the variant name from the config, so nothing else changes. The pure C# port `anvil.net` (now a fresh, empty repo) is not listed until its first phase, NET-P1 (FR-2612-anvl-net-011), is merged. STANDARDS, the bindings-engineer table and the C# port plan say which repo is the binding and which is the port.

- **check-tdd: a declared "enabling" GREEN may flip more than 10 pending tests when it changes at most 30 lines, every changed non-test line counting (FR-2612-anvl-tooling-004; tooling only, owner-approved 2026-12-21).**
  A GREEN declares `[enabling]` and a `Reason:` line (read only from the subject and trailer paragraphs, like `[corrects: ...]`); it may then flip more than the batch limit if its changed lines are at most `--max-enabling-lines` (default 30), every flipped test was pending in an open RED, no test that passed at the parent changes outcome and no test file changes. `[tests: ...]` must cover every flipped test, and under `[enabling]` only a test file or class name may cover several. `[enabling]` on a RED, REFACTOR or PERF, a missing reason, a larger diff, a flip of a test no open RED made pending, or an edited test file is a FAIL. Ordinary GREENs keep the 10-test and 150-line limits. The notes and the pass record (`enabling`, `options.max_enabling_lines`) list each enabling GREEN with its reason and flip count; the merge guard (`.claude/hooks/require-tdd-pass.py`) refuses a record made with a limit above 30. Documented in `agents/STANDARDS.md` section 3 item 8 and the `scripts/tdd/check-tdd.py` header.
  Hardened after verification: the limit counts every changed line of every non-test file (not only the adapter's product paths, so config, build and docs files count), a line counts max(1, ceil(characters / 120)), and a binary change or a gitlink (submodule pin) change is refused in an enabling GREEN. The message says which rule fired (`enabling: changed lines 31 (limit 30; every non-test file counts, long lines count per 120 chars)`) and the notes repeat it; the pass record entry carries `changed_lines`. Ordinary GREENs are unchanged.
  Second hardening: the diff is read as bytes and split on newlines only, and a bare CR counts as a line break, so CR-separated statements cannot hide behind one line and a forged header after a CR cannot switch the count off (CRLF is still one line).

- **Release tooling takes the renamed anvil.net assembly (FR-2612-anvl-net-007; tooling only, companion of the anvil.net rename to `Anvil.Net.Interop`).**
  The `probe-net` project (`check-grammar.sh net`, `check-v0141.sh`) references `Anvil.Net.Interop.dll` when the package has it and `Anvil.Net.dll` otherwise, and `scripts/docs/check-examples.py --net` looks for `Anvil.Net.Interop.dll` first and then `Anvil.Net.dll`, so `package-net.sh` on the new anvil.net and audits of the already published 0.14.x packages both work; a package with neither fails naming both. Tests: `test_csharp_finds_the_renamed_assembly_Anvil_Net_Interop_dll`, `test_csharp_still_finds_the_old_assembly_Anvil_Net_dll_of_a_published_package`, `test_csharp_package_with_neither_assembly_fails_naming_both`. The published pages (`site/`) change when an Interop release is published.

- **Counted (length-prefixed) blobs: `@tag#N` + backtick + N raw bytes + backtick, and `@#N` for no tag (FR-2612-anvl-grammar-010).**
  The count comes first, so the content may hold any byte (backtick, NUL, LF), which a plain blob cannot: a PNG or other binary payload goes in at its own size, with no base64. `N` is decimal with no sign or leading zero (`#0` is the empty blob) and at most 2147483647; nothing may sit between `@`, the tag, `#`, the digits and the opening backtick, and the closing backtick must follow exactly N bytes. Valid wherever a blob is: statement values, object fields (both forms), array and tuple elements, value fragments and AMP; attribute values still refuse a blob (2006). The tree is a plain blob's (type BLOB, same tag, same bytes), and the payload is a zero-copy slice of the input. LFs inside the payload count toward line and column as in a plain blob. Before this, every counted form was a syntax error (5005, or 4019 for `@#`), so nothing that parsed changes.
  New error codes, all category SYNTAX: 5013 `ANVL_ERR_PARSER_INVALID_BLOB_COUNT` (no digit after `#`, or a leading zero; at the byte after `#`), 5014 `ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE` (at the first digit), 5015 `ANVL_ERR_PARSER_BLOB_COUNT_PAST_END` (the payload and its closing backtick do not fit; at the opening backtick), 5016 `ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH` (the byte after N bytes is not a backtick; at that byte). A non-backtick after the digits stays 5005. The codes are in the drift tables.
  Writer: new `anvil_writer_blob_counted(w, tag, data, length)` (public header, `Writer.blob_counted`, exports), always the counted form, NULL or empty tag for `@#N`; a bad tag is `ANVIL_WRITER_ERR_INVALID_BLOB`, a length over 2147483647 the new `ANVIL_WRITER_ERR_BLOB_TOO_LARGE` (25). `anvil_writer_blob` is unchanged and still refuses a backtick. A schema extra whose blob holds a backtick keeps its counted form. `anvil-dump` needs no format change (blobs print as hex); `--writer-script` gains the `blob_counted` verb.
  Corpus: `conformance/cases/counted-blob/` (29 valid, 60 error, 15 fragment inputs; the binary ones are marked in `.gitattributes`) and 30 `writer/counted/` scripts, 4984 cases match native; the grammar specification gains the counted-blob section, constraint C40, in `spec/grammar`. Documented in `include/anvil_writer.h`, `conformance/FORMAT.md` and `notes/counted-blobs.md`. Documentation affected: the language reference (blob syntax and the 50xx code list) and the writer reference.

- **check-tdd: a RED may declare a correction of a wrong pending test (FR-2612-anvl-tooling-001; tooling only).**
  `[corrects: a, b]` plus a `Reason:` line in a RED commit lets the named pending tests of open REDs pass, change, be renamed or be removed, and the RED needs no newly failing test. Pending tests not named still fail as "weakened"; a stray name, a missing reason, or `[corrects: ...]` on a GREEN, PERF or REFACTOR is a FAIL. Notes and the pass record (`corrections`) list each corrected test and the reason. The untagged-commit message now says "without a RED tag" (a REFACTOR never changed tests). Documented in `agents/STANDARDS.md` section 3 item 8 and the `scripts/tdd/check-tdd.py` header.
  Hardened after verification: a correcting RED may not remove or fail a passing test nor change test files other than those of the corrected tests (new test files are allowed); one name corrects exactly one test (a file or class name covering several is refused); the tag and `Reason:` are read only from the subject and the trailer paragraphs.
  Final round: a named test must pass or disappear (one that still fails is not corrected); only the test files that contain the corrected tests may change (not every file of the open RED); on the dotnet adapter a correction may name `Class.Method`.

- **check-tdd dotnet adapter: one test id in several projects takes the worst outcome whatever the project order (FR-2612-anvl-tooling-001; tooling only).**
  Error over assertion over build among failures, and fail over skip over pass, so a pass in one project no longer overwrites a skip in another. Docs: the stack rule needs a PDB, and Release builds emit portable PDBs too; the solution is a `.sln` or `.slnx`.

- **`spec/grammar`: shebang-first is recorded as the owner's ruling (O16, 2026-12-21; specification only).** C03 and the shebang production say a comment before the shebang is 2005 by design; README section 9 gains O16; canonical.md gains hazard H27 (put header comments after the shebang). Gate: zero disagreements with anvil-dump at 2b1fd2a over 2,287 corpus files, 756 probes and 20,000 fuzz inputs.

- **`spec/grammar`: empty collections and tuple arity are recorded as the owner's ruling (O17, 2026-12-22; specification only).** C16 says a tuple has at least two elements, so `()` (3012) and `(n)` (3013) are errors by design. C15/C16 and canonical.md H18/H21 say an empty collection is written `null` for now. Allowing `[]` and `{}` is approved for after the .NET port and parked as FR-2612-anvl-grammar-003, so they stay 4009 and 3010 until it lands. canonical.md section 5 notes that the owner reconfirmed the `name := null;` convention. Rule 8 now states the writer's exponent form: it always has a sign and at least two digits (`1e-07`, `1e+21`). L2 gains `1e-7` -> `1e-07`. README section 9 gains O17. Gate: zero disagreements with anvil-dump at b509768f over 2,295 corpus files, 756 probes and 20,000 fuzz inputs; README map 383 paths, 188 codes, 0 bad.

- **`spec/grammar`: five intent-audit answers are recorded as owner rulings (O18, 2026-12-22; specification only).**
  - C18: a missing digit is never filled in. `.5` stays BARE and `5.` stays 5009, so a typo is not propagated as a number. `1_000` stays BARE, because ANVL numbers have no digit separators.
  - C19: reserved literals are case-sensitive, so `True` and `Null` are BARE.
  - C07: a statement takes one attribute block; a module header may have several.
  - C12: a block-form statement is anonymous and read-only, so it cannot be a base (4052). `c := $a` is a read-only reference, not inheritance.
  - canonical.md: hazards H28-H31, and the L3 block-form row carries the ruling. README section 9 gains O18.
  - Gate: zero disagreements with anvil-dump at aae687e3 over 2,295 corpus files, 756 probes and 20,000 fuzz inputs. README map: 383 paths, 188 codes, 0 bad.

- **`spec/grammar`: the last intent-audit answers are recorded as owner rulings (O19, 2026-12-22; specification only).**
  - Keyword production and C10: `import` and `vars` stay reserved ahead of AnvilScript (FR-2610-anvl-asl-017).
  - C07: a malformed number in an attribute value (`@[k=1.]`) stays accepted as BARE.
  - canonical.md gains hazards H32-H33. README section 9 gains O19, which also records the approved BOM skip (FR-2612-anvl-parser-002) and the no-newline rule for FR-2612-anvl-grammar-004.
  - Gate: zero disagreements with anvil-dump at 76d48027 over 2,295 corpus files, 756 probes and 20,000 fuzz inputs. README map: 383 paths, 188 codes, 0 bad.

- **`spec/grammar/canonical.md`: constant objects use the block form (owner convention 2026-12-22; specification only).**
  - New section 5 convention. An object that is never modified or inherited is written as a block-form statement, `name { ... };`. A block is anonymous and read-only (O18).
  - A review asks this of every assign-form object, `name := { ... };`. It is a question for the author, never an automatic rewrite: the statement kind changes (OBJECT_BLOCK vs ASSIGN), which is L3.
  - The entry warns that a document which includes the file and inherits from the statement then fails with 4052. It also notes that the convention is AML only: AMP has no block form (3100).
  - Item 3 of the decision order points to it. All six examples were run against anvil-dump at f5cf01d1. No grammar or code change.

- **`make test_<suite> val` now fails when valgrind finds a problem (BR-2612-anvl-tooling-006; test tooling only).** The recipe joined valgrind and its log message with `;`, so the exit status was always 0. It now exits with valgrind's status, and a definite, indirect or possible leak counts as an error. The recipe is shared by `test/unit/Makefile` and `test/sigma/Makefile` (`test/infra/valgrind-gate/run_test_bin.mk`), and `make check-valgrind-gate` proves it with a clean, a leaking and an erroring binary. All 26 unit suites and the 10 sigma suites pass under it.

- **The Bash safety hook refuses heredocs (FR-2612-anvl-tooling-002, owner decision 2026-12-21).** `.claude/hooks/require-memcap.py` now denies any command that contains a heredoc (`<<WORD`, `<<-WORD`, `<<'WORD'`, `<<"WORD"`, `<< WORD`), wherever it is: after `cat`, `python3 -`, `bash`, `git commit -F -`, in a pipeline, after `&&`, `;` or `||`, in `$( )`, backticks or a subshell, with a non-word delimiter (`<<!`, `<<~`, a bare `<<-`), after a `#` comment that holds an apostrophe, after a stray `[[`, and inside the string of `bash -c`, `sh -c`, `zsh -c`, `eval` or `ssh` (nested too). A `#` comment is skipped, so `echo x # <<EOF` is allowed. Known gaps: a shell string built at run time (`eval "$x"`, an alias), a `$( )` in double quotes after a comment's apostrophe, and the quadratic scan of thousands of unclosed `((` (1.5 s for 5000, as `split_segments` already does). The message tells the agent to write the file with the Write tool and use it (`git commit -F FILE`, a script run under the cap). Herestrings (`<<<`), `<<` inside quotes, `$(( ))`, `(( ))` and `[[ ]]` are not refused, and commands without a heredoc behave as before. The `agents/STANDARDS.md` section 8 line says so. Tooling only; no library change.

- **`spec/grammar/anvl.ebnf` follows BR-2612-anvl-parser-002 and -003 (specification only).** C04 and C27 say that a shebang-less `.asl` file is 2012 at 1:1 in a build without AnvilScript. C35 records that a fragment's shebang errors are category HEADER, as a document's are. C02 and C03 give the `#!asl` position and the categories. Gate: zero disagreements with anvil-dump at 6df2af5 over 2,286 corpus files, 756 probes and 46,000 fuzz inputs.

- **AnvilSchema: an unknown rule key is a load warning (FR-2612-anvl-schema-001, owner decision 2026-12-21).**
  A rule key the schema does not consume (a typo such as `requried`, an unsupported `pattern`, `default` or `anyOf`, or a consumer's own annotation) is now reported once as a warning, code `ANVIL_SCHEMA_DIAG_UNKNOWN_RULE_KEY` = 8 (appended after `TYPE_REGISTRY`; nothing is renumbered), naming the field (by path for nested rules: `o.a`, `l[]`) and the key. Warnings are a separate list, so `anvil_schema_get_diagnostic_count` is unchanged and a gate on `diagnostic_count == 0` keeps working. New public calls `anvil_schema_get_warning_count` and `anvil_schema_get_warning` (the same handle type as a diagnostic, read with `anvil_schema_diagnostic_get_*`), with vtable slots `Schema.get_warning_count` and `Schema.get_warning` appended at the end of the schema vtable. The key stays readable through `anvil_schema_field_get_extra_*`, the schema still loads, and validation is unchanged. No key prefix is exempt. In the conformance dump, a schema with warnings prints `warnings=W` after `diagnostics=N` and `warn` lines after the `diag` lines (a run without warnings is unchanged). A schema with no unknown keys is unaffected. Corpus: six `unknown_key_*` cases, and 46 existing schema dumps with extras (FlyWire, `rules/extra_*`, others) gain `warn` lines. Documentation affected: `docs/schema/README.md`, `docs/types-reference.md`, `conformance/FORMAT.md`.

- **`spec/grammar/anvl.ebnf` follows BR-2612-anvl-parser-001 (specification only).** A value fragment is now the document productions minus varref, plus the document's shebang checks (12 fragment-only productions removed, 73 to 61). C30 and C35-C39 are rewritten, gaps G20 and G22 are closed, and README section 9 records the owner's decisions on O1-O15. Gate: zero disagreements with anvil-dump at d17ec89 over 2,181 corpus files (185 fragments), 721 probes and 87,000 fuzz inputs.

- **`spec/grammar/canonical.md` rule 8 follows writer fix W6 (25d3915, BR-2612-anvl-writer-001; specification only).**
  An integral double is now documented as written with `.0` (`1.0`, `-0.0`, `9007199254740992.0`), with C's exponent form for large or small values, so a double the writer writes reads back as a double. The old round-trip caution is gone. Since BR-2612-anvl-schema-004 merged (82ae941), rule 8 also states that a Numeric `values` list compares by number (`90.0` and `9e1` match `90`).

- **`spec/grammar/canonical.md`: prefer bare literals, and quote only when required (owner convention 2026-12-20; specification only).**
  BARE and STRING are distinct kinds in the value type and the dump. AnvilSchema treats them alike for text (a String rule accepts STRING, BARE and BLOB; enum accepts STRING and BARE), so unquoting a valid bare literal never changes a schema outcome.
  Existing quoted values are not unquoted on revision.

- **Language reference follows the formal grammar (owner decisions 2026-12-20: "Primitives over Policy"; docs and site copy only, no library
  change, nothing deployed).** `docs/language-reference.md` and its site copy link `spec/grammar/` (the site copy to the repository) as the
  precise reference, and state the rules that audit found missing or wrong: `` @` `` (an empty tag) is 4019 in a document, not a legal
  untagged blob; 4020 has two sources (syntax at the value, resolve at the base name); an unterminated `/*` is reported where it opens in
  the body and at end of file, category HEADER, in the header; the value starts on the line of `:=` (a break there is 2003; formatters must
  not wrap there); the last `;` of an object is required; a `//` or `/*` against a bare word or number becomes part of it (leave a space);
  an attribute value is raw text up to `,` or `]` (`@[k=1 b=2]` is one attribute) and 3014 only follows a flag; `include := 1;` at the top
  is 3100; every AMP refusal with its code (3100, 4401, 4202, 4003); how the dialect is chosen (shebang, then the case-sensitive text after
  the last `.` of the path, then AML); the convention that an optional property is written `name := null;`. Rows added to the error table
  (2003, 3100, 4016, 4017, 4019, 4202, 4401). Pending fixes are described as changing: the `.asl` file without a shebang, the value
  fragment leniency (`` @` ``, unterminated `/*` after a value) and the writer writing `1.0` as `1`. `docs/dialect-ownership-matrix.md`
  said `#!anvs` and `.anvs` and that ASL has no base clause; it now says `#!asl` and `.asl`, that only AMP is gated, and what the parser
  enforces today. Site: the AMP guide lists every AMP refusal (it said there was no dedicated code per construct); the AML guide warns
  about comments glued to words. Every new sample is executed (see the report).

- **STANDARDS section 10 rule 6: a fix in any variant is checked in every other (owner direction 2026-12-20; agent docs only, no library change).**
  A behaviour fix adds a conformance case, or proposes one, so that every variant runs it.
  A fix to a part each variant builds for itself gets a check ticket in every variant that has that part, closed by a fix or by evidence that the variant is not affected.
  The fix stays unresolved until every variant is accounted for.

- **Site review 2026-12-20: bindings and ports (docs and site only; no library change, nothing deployed).** New site page
  `site/assets/docs/Bindings-and-Ports.md` (nav "Bindings and Ports"): the two kinds of variant, how to choose (strengths of each
  first), and how every variant produces the same objects and the same errors (corpus with byte-exact dumps, drift tables, differential
  fuzzing with replayable seeds and minimised repros, surface tests, pins with the parity ledger and matrix, mirror work items), with a
  dated status table read from `make parity-matrix` (anvil.js 6 of 34 behind, anvil.net 9, the others 0). The Bindings guide, home,
  download, sandbox and the section 13 table of the language reference (docs and site copies) name the ports (anvil.js, and the coming
  anvil.py and anvil.java) and the bindings (.NET, Python, and the coming anvl-java-binding). Accuracy fixes: the download page's anvil.js
  corpus counts are those of v0.14.1-rc (2039, 854 of 870, 955 of 1009, 561; were the v0.14.0-rc figures); the Bindings guide and
  getting-started follow v0.14.1-rc (`+585`, download names; were v0.13.1-rc, 1,867 cases, a 0.11.0-rc version string); the Python
  download page and guide say the binding imports as `anvl_py_binding` from its next release; the throughput figures are labelled as
  measured at v0.8.0-rc; the sandbox page no longer promises a WebAssembly sandbox. Round 2: the new page says why there is no JavaScript or WebAssembly binding (the JSON copy across the boundary cost more than parsing in pure JavaScript) and what is planned (ports first, more bindings later, no dates); the C-library install line now says how the program finds `libanvil.so`. Nothing is claimed as downloadable that is not:
  anvil.py, anvil.java and anvl-java-binding are marked "coming" with no install line. Executed samples: site 91 passed, 0 failed, 27
  skipped (16 fragments) against the v0.14.1-rc packages; docs 43 passed, 0 failed, 2 skipped (1 fragment) against Native main.

- **`spec/grammar/canonical.md`: optional properties are written `name := null;` (owner convention 2026-12-20; specification only).**
  Shortening changes spelling only and never removes a statement.

- **The formal grammar of core ANVL, `spec/grammar/` (FR-2612-anvl-grammar-001; specification only, no library change).**
  `anvl.ebnf` is a PEG written in W3C-EBNF syntax: 73 productions for the document and fragment forms and the AMP profile, and constraints C01-C39 naming each error code, category and position.
  It is derived from the Native reader at f1eadcf and cites parser functions.
  `README.md` maps every rule to must-parse and must-fail corpus cases, and lists the corpus gaps G1-G22.
  `canonical.md` gives the canonical and shortest forms.
  Written by the Grammarian. Verified independently by the PE's verifier, whose own reader of the notation was checked against native:
  - 12,000 fresh derivations (seeds 41-43, fragments and minified forms included), all accepted;
  - 12,000 mutations and the earlier 21,000 documents, agreeing on accept or reject;
  - 397 code and position probes.
  From now on, verifying any ticket that touches the grammar includes checking it against this file.
  Reader behaviour found along the way went to the owner (O1-O15), and writer defects were filed as BR-2612-anvl-writer-001 and -002.

- **The pure-Java port anvil.java joins the parity matrix (FR-2612-anvl-java-008, JAVA-P4; tooling and agent docs, no library change).**
  `scripts/parity/variants.conf` lists `anvil.java  port  ~/Projects/repos/anvil.java master` and drops the "not listed yet" comment,
  now that all four feature phases (reader, writer, builder, types and schema) are merged. Its pin is Native cd048d5 with 0 of 34
  ledger entries missing, as for anvil.py, anvl-py-binding and anvl-java-binding; no ledger entry or mirror ticket is needed, since no
  Native change merged. The config test expects six variants, and STANDARDS section 10 no longer calls the port "under way".

- **JAVA-R0 names (FR-2612-anvl-java-004; tooling and agent docs, no library change).** The Java FFM binding is now `anvl-java-binding`
  (repo, coordinates `dev.badkraft.anvil:anvl-java-binding`, package unchanged); the name `anvil.java` belongs to the new pure-Java port.
  `scripts/parity/variants.conf` lists `anvl-java-binding` (and its test expects it) in place of the old `anvil.java` binding line. The port is
  left out for now: it has only its reader phase (JAVA-P1), so its Native cd048d5 pin would claim parity for the ledger's writer, builder and
  schema entries too (a comment in the file says when to add it: with JAVA-P4, FR-2612-anvl-java-008, or earlier if the owner asks for a partial row). STANDARDS, the bindings-engineer and triage agent files, the check-tdd
  docstrings and the two port plans use the new names; the Rivet project `anvil.java` stays and holds the tickets of both Java products.
- **check-examples runs Java samples (FR-2611-anvl-java-008, JAVA-H6; tooling, no library change).** `scripts/docs/check-examples.py --java JAR`
  compiles each ```java sample with `javac` and runs it with `java --enable-native-access=ALL-UNNAMED` against the jar, which is a
  parameter: anvl-java-binding now, the pure-Java anvil.java port later (same package `dev.badkraft.anvil`, same docs). `--java` is a jar,
  or a directory or tarball holding one; the JDK is `--jdk`, else `JAVA_HOME`, else `PATH`. A sample that declares `void main(` is a
  full program; anything else is a fragment (imports hoisted, column-0 types and methods become static members of a generated
  class, the rest runs in its `main`), with `setup` / `uses` and `output` blocks as for the other languages. A compile error or a
  failed run is a FAIL naming the file and line; no `--java` or no `javac` is a SKIP that `--strict` fails (this machine has a JRE
  only, so the release run needs a JDK). Today no page of `docs/` or `site/` has a Java sample.
  Each sample gets its own `user.home` and `java.io.tmpdir` (the JVM ignores the HOME override); a javac error shows the first
  error in full and its doc line (`first error at docs/x.md:42`); an annotation above a column-0 declaration stays with it; text
  blocks and `void main(` in comments or strings are handled; a fragment may not declare `Sample`. **The Java tests need a JDK
  (javac) in `JAVA_HOME`; without one they skip, and check-tdd then sees no newly failing RED.** `ANVL_JAVA_JAR` adds two tests
  against the real jar.

- **The parity ledger and the parity matrix (STANDARDS section 10; tooling and data, no library change).** `conformance/parity-ledger.txt`
  lists, one line per change, every Native change a variant (anvil.js, anvil.py, anvl-py-binding, anvil.net, anvil.java,
  anvil.node, anvil.wasm) must mirror: behaviour, ABI, error codes, new corpus or dump modes, each with its merge commit and
  ticket. It is back-filled from v0.11.0-rc (32 entries). `scripts/parity/parity-matrix.py` (`make parity-matrix`) reads it and
  each variant's `vendor/anvil` pin (the gitlink at the tip of the variant's default branch, read without touching the repo)
  and prints, per variant, the pin, the entries it lacks and a summary; `--json` for machines, `--strict REF` exits 1 when a
  variant lacks an entry at or before a tag (for release gating). The variants are in `scripts/parity/variants.conf`, paths
  overridable with `--variant NAME=PATH`. 52 tests (`scripts/parity/test_parity_matrix.py`).
- **FR-2612-anvl-001 (check-tdd `dotnet` adapter, for anvil.net).** `scripts/tdd/check-tdd.py` checks .NET solution repos, so STANDARDS section 3 item 8 applies
  to them and the merge guard can pass an anvil.net branch. Auto-detected from a `*.sln` or `*.slnx` (the .NET 10 default) at the root plus a project under `test/`. Product is `src/`, `harness/`
  and the `vendor/anvil` pin; tests are `test/` only. It runs `dotnet test --logger trx` on every project under `test/` in the checker's scratch clone, offline
  (the restore source is an empty directory, so the NuGet global packages folder is the only source; a package it lacks is a setup error, exit 2) and reads the
  TRX. The TRX has no exception-type field, so the message decides (xunit and NUnit write `Type : message` and leave out the type of their own assertion
  exceptions; MSTest names it after `threw exception:`): only an elided assertion exception or exactly `Xunit.Sdk.*Exception`, NUnit's `AssertionException` or
  MSTest's `AssertFailedException` is an assertion (a valid RED), and only for an outcome `Failed` (a `Timeout`, `Aborted` or unknown outcome is an error whatever its
  message). xunit elides the type of every `Xunit.Sdk` exception whoever throws it, so a product stub that throws `XunitException` or `TrueException` (or a class
  derived from one) would look like an assertion: the stack decides, and the failure counts only when the first stack frame with a file path (it needs a PDB; Release builds emit portable PDBs too) is
  under the checkout and not under `src/`, `harness/` or `vendor/anvil`; no frame with a path, or one outside the checkout, is an error (fail safe;
  FR-2611-anvl-tooling-002 item 22). An xunit cleanup failure (a fixture's `Dispose` threw) is an error. A custom exception, `ArgumentOutOfRangeException` or `NotImplementedException` from a
  stub, a test timeout, a fixture that threw, a build failure (`<build:project>`) and an outcome the parser does not know are errors; a failure with no message
  at all is an assertion (every other exception is written `Type : message`; anvil.net's harness tests fail on `Assert.True(cond, output)` with an empty output).
  A repo with no `vendor/anvil` skips the pin build; every test project of a multi-assembly solution runs and a failing test id is never hidden by a pass of the same id in another project; xunit v3 on the VSTest logger is read the same way but unverified (no v3 package offline), v3 on Microsoft.Testing.Platform is unsupported.
  The pin, when there is one, is built first as its harness documents (`make so-release anvil-dump` in `vendor/anvil`; the harness tests fail without Native's `anvil-dump`).
  `NotExecuted` and `Inconclusive` are skips and never a pass (a passing test that is skipped after a GREEN, PERF or REFACTOR is a regression, as in the other
  adapters). A GREEN changes no test file. `[tests: ...]` takes `Class.Method`, `Class::Method`, the bare method, the simple or full class name, a theory
  row's display name, and a theory's method for all its rows (the `Class.Method` forms only for the dotnet adapter's ids; a JUnit or native id of the same shape gets none). A killed `dotnet`, a crashed test host and a network failure are not cached; the SDK version,
  the `dotnet` binary, `--dotnet-arg` and every `DOTNET_*` and `NUGET_*` variable are in the cache key. Options `--dotnet BIN` (`CHECK_TDD_DOTNET`) and
  `--dotnet-arg`. Fixture tests in `scripts/tdd/test_check_tdd.py` generate a tiny xunit project per case (offline; xunit 2.9.2 and its runner in `~/.nuget/packages`).
- **FR-2611-anvl-tooling-002 item 19 (check-tdd `gradle`).** A Gradle daemon killed mid-test (rc 1, "Gradle build daemon disappeared unexpectedly") is no longer
  cached as a sticky `<build>` FAIL: it is `ran False`, like a killed gradle or a network failure.
- **FR-2611-anvl-java-006 (check-tdd `gradle` adapter, JAVA-H4).** `scripts/tdd/check-tdd.py` checks Gradle/JUnit repos (anvil.java and the pure-Java port),
  so STANDARDS section 3 item 8 applies to them. Auto-detected from `build.gradle(.kts)` plus `src/test/`. Product is every source set under `src/`
  except `src/test/` (`src/main/`, `src/harness/`, `src/testFixtures/`) and the `vendor/anvil` pin; tests are `src/test/` only. It runs the repo's own
  `./gradlew --no-daemon test` in the checker's scratch clone and reads the JUnit XML of every Test task (`build/test-results/*/`). Gradle writes every
  failed test as a failure, so the exception type decides: only a known assertion type name (`AssertionError`, `AssertionFailedError`,
  `MultipleFailuresError`, `ComparisonFailure`, any `*AssertionError` / `*AssertionFailedError`) is a RED; any other throwable (custom, checked, JUnit
  infrastructure) and any build failure (compile error, missing class, crashed test JVM) is an error, never a RED. A GREEN on this adapter changes no
  test file. Skipped and `@Disabled` tests are reported (`data.skipped`) and are never passes. `[tests:]` accepts `Class::method()`, `method`, and the
  simple or full class name (all its tests, display-named and parameterised ones included). A killed gradle or a network failure is not cached; the
  cache key holds `JAVA_HOME`, `GRADLE_OPTS`, `GRADLE_USER_HOME`. Options `--gradle BIN`, `--gradle-task`, `--gradle-arg`. Fixture tests in
  `scripts/tdd/test_check_tdd.py` generate a tiny Gradle project per case and need a JDK 25 toolchain and junit 5.9.2 in the Gradle caches (offline).
- **check-tdd, every adapter: a skipped test is a regression.** A test that passed at the parent and is skipped after a GREEN, PERF or REFACTOR fails
  that commit ("fail, are skipped or are gone"), and every record reports the number of skipped tests (`data.skipped`) and a note.

- **FR-2611-anvl-conformance-001 (the builder corpus pins the order of base failures).** 49 new cases in `conformance/cases/builder/bases/order_*`
  (generated by `conformance/seed/gen_builder.py`, expected runs from native) pin which failure `emit` and `write` report when a document
  has several base problems: the top-level members are walked in the order they were added, and the first base that names a non-object
  or a block form wins; otherwise a missing base (unless the builder holds an include); otherwise a cycle. The cases cover every pair of
  kinds in both orders, three failures at once, `set_base` order and node creation order differing from member order, a base declared
  after its user, a replaced base, a nested `set_base` (refused at once, writer code 23, never reaching `emit`), the stop and continue
  paths, and a repair-and-emit-again sequence. No product behaviour changes. `conformance/FORMAT.md` documents the order.

- **FR-2612-anvl-conformance-003 (the corpus pins what a failed document exposes).** A load that fails keeps what it captured before
  the error (the header of `anvil_document_get_statements` says so), and a port that exposed an empty document instead went unnoticed because
  `anvil-dump` printed only the error record of a failed load. New opt-in flag `anvil-dump --failed-document` prints, for a failed load, the
  document records of what the public API exposes (statements, values, attributes, module attributes, resolved includes, each document the root
  reaches, and `body none` where the body was never parsed) in the record forms of a successful dump, then the error records; it combines with
  `--max-expanded` and `--identity`, announces itself with one record (`failed-document exposed`, after `input-bytes`) and changes no dump
  made without it. New corpus `conformance/cases/failed-document/` (57 inputs, written by `conformance/seed/gen_failed_document.py`): a syntax error
  mid-body, in an object and at the end of input, an unexpected `}`, NUL bytes, a missing base, a duplicate name, a reference cycle, a nested base
  (4022), the expansion budget (4055), every include failure (missing 4204, self and cycle 4206, a path over the limit 9002, an include after a
  statement 4201), a failing child and grandchild, header errors after module attributes, and nesting 4023. A new unit suite, `test_failed_document`,
  states the same facts through the public API only (and checks the corpus dumps against that walk). The rules (a statement is captured whole
  or not at all; resolver errors leave the whole body; a header error leaves the module attributes and no body; includes parse root first and stop
  at the first failure) are in `conformance/FORMAT.md`, "A failed document". `check-dump-valgrind` now runs every directory with the options
  `check-conformance` uses (both read `scripts/conformance-opts.sh`), which fixes it missing `--identity`. No product code changed.

- **FR-2611-anvl-js-v014-002 part c (an opt-in expansion budget).** Shared acyclic `$` references are legal and cheap to parse, but a
  walk of the resolved tree expands them: a 746-byte document of 21 statements, each holding its predecessor twice, has 2^22 values to
  visit, and error 4054 does not apply to it. A new load option, `anvil_load_options.max_expanded_nodes`, passed with the new
  `anvil_load_ex(path, opts)` and `anvil_load_buffer_ex(source, length, opts)` (and `Anvil.load_ex`, `Anvil.load_buffer_ex`, appended to
  the vtable), refuses a document whose fully expanded size is over it with the new code `ANVL_ERR_RESOLVER_EXPANSION_LIMIT` = 4055
  (category `ANVIL_ERR_RESOLVE`). `0`, no options pointer or a struct that ends before the member mean no limit, and a load without the option
  does no extra work and behaves exactly as before (the conformance corpus is unchanged). The expanded size is the number of value
  nodes a walker visits with every `$` reference replaced by its target (the reference counts as its target, an unresolved one as 1) and
  every derived statement holding its inherited fields; it is computed by memoised counting over the statements, in time linear in
  the document plus its merged member lists and never by walking, with 64-bit saturating sums (a saturated size is over every limit).
  The error is at the first top-level statement, documents in load order, that takes the running total over the limit, and a document
  that is both cyclic and over the limit is refused with 4054. Public ABI is additive only: two functions, one struct, two appended
  vtable slots, one appended code (the exports are the `anvil_*` pattern, so the version script is unchanged). Corpus: `conformance/cases/expansion-budget/`
  (58 cases) carries the option in the file name (`<name>.limit-<N>.<ext>`); `anvil-dump --max-expanded N` runs it and prints a `limit`
  record after `mode`, and no existing dump changes. New suite `test_expansion_budget` (14 tests). Documented in the language reference
  (section 4 and the 4055 row of section 12) and `conformance/FORMAT.md`. anvil.js and the ports mirror the option and the code.

### Changed

- **Comments are skipped between `:=` and the value (FR-2612-anvl-spec-006, owner ruling on Q33, 2026-12-27). Breaking: `x := //host/share;` is now an error.**
  The specification (Part I 2.3, 2.4, 3.1, 4.5, 4.6 and the 2003 catalogue row), the grammar (`SV` in `anvl.ebnf`, C09, C12, C13, C20, C31) and `canonical.md` state the rule.
  Spaces, tabs and comments are skipped after `:=`, on the line of the `:=`, in AML and AMP, at any depth and in value fragments: `x := /*c*/ 1;` loads.
  The value must still start on that line:
  - a line comment there is `2003 ANVL_ERR_PARSER_EXPECTED_VALUE` at the LF that ends it, or at the end of input;
  - a block comment there that holds a LF is 2003 at its first LF, also when it is never closed;
  - an unclosed block comment there that holds no LF is 4016 where it opens;
  - after a base, such a LF is 4020, as a LF right after `:=` already is.
  A bare word can no longer start with `//` or `/*`; a bare value that starts with either is now an error, so quote it (`x := "//host/share";`; the Native writer already refuses the bare form). `x := a//b;` is unchanged, and a comment between the value and `;` stays 4017.
  The Native parser now does this (`skip_after_assign` in `src/core/parser.c`, the one place a value is read after `:=`; AML17 to AML30, AMP30 and VFP07). `ANVL_ABI_LEVEL` is now 3 (documented behaviour changed; the minimum stays 1).
  - Reader speed on core 3, this branch vs main 6f7f2e2f, time ratio (lower is faster), both orders, with a base-vs-base control: `include_load` rows 0.995x to 1.000x, `parse_validate` rows 0.991x to 1.025x (controls 0.981x to 1.030x). The two rows over 1.02x in one order (`validate_small` 1.024x, `refs_ladder_100k` 1.025x; 1.016x and 1.001x in the other) are noise or layout, not more work: the whole bench runs 0.995x the instructions of main (callgrind Ir, fewer is better), and `validate_small` times only the schema validator, which did not change.
  Probes: SRC-031, DOC-072, DOC-073 and LEX-010 flip. SRC-092 to SRC-099, DOC-123 to DOC-126, AMP-048, VAL-115 and LEX-122 are new.
  Corpus: 35 new cases, so every variant runs the rule: `cases/grammar/assign_comment_*` (34 inputs: AML, AMP, CRLF, based, nested and value fragments) and `cases/positions/comment_after_assign.anvl`; `cases/grammar/doc_comment_in_value` flips from 4017 to ok. The cases are generated by `conformance/seed/gen_grammar.py`.

- **FR-2612-anvl-parser-001: the shebang comes first (owner ruling 2026-12-21); clean-up, no change to what loads.** A comment before the shebang stays
  `ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS` (2005); header comments go after the shebang, and a file with no shebang may start with comments. The public
  message of 2005 changes from "Shebang must be first non-whitespace line" to **"Shebang must come first; put comments after it"** (the code, name, category
  and position are unchanged). Corpus: that message in 4 dumps; `fixtures/f00b_shebang.anvl`, `f00c_hint.aml` and `f00d_hint.amp` now put their comment after
  the shebang and load OK (the dialect is the shebang's); `coverage/errors/shebang_after_comment.anvl` is a real `//` comment case (2005), and the old `#` input
  stays as `hash_line_is_not_a_comment.anvl` (2001, `#` is no comment). Unit tests SRC05b and SRC05c now load their fixtures in full. The language reference states the rule
  with an example. Ports and bindings copy the message through their own corpus runs.

### Fixed

- **BR-2612-anvl-schema-003: a `@[types]` definition no longer silently drops `items`, `min_items`, `max_items` and `required` (fail-open).** `Vec3d := { type := Tuple; items := { type := Numeric; }; min_items := 3; max_items := 3; };` gave a field `type := types.Vec3d;` only the Tuple kind, so `(1, 2)` and `("x", 2, 3)` passed. An Array or Tuple type now holds `items` (a rule object, which may itself reference types: nested expansion works, and a type that reaches itself through its `items` is the `SELF_REFERENCE` diagnostic), `min_items` and `max_items`. A field inherits them like `size`, `min` and `max`: what it leaves unset comes from the type, and its own declaration wins (`min_items` and `max_items` independently; `items` replaces, never merges). A malformed one (`min_items := -1`, `max_items := 1.5`, `items := 5`) is a registry `MALFORMED_CONSTRAINT` diagnostic and is treated as not declared. `min_items` greater than `max_items` in a type is a new registry diagnostic, `ANVIL_TYPE_DIAG_CONFLICTING_CONSTRAINTS` (6), "no value can satisfy it", which a schema passes through as `TYPE_REGISTRY`. `required` in a type is not enforced (it is a field-level property) and is a warning, not a diagnostic: its message says it belongs on the field rule, and a field of that type stays optional. Any other key a type does not consume (`pattern`, `default`, `description`, a typo) is a warning too. Registry warnings: new public calls `anvil_type_registry_get_warning_count` and `anvil_type_registry_get_warning` (the handle is an `anvil_type_diagnostic`), code `ANVIL_TYPE_DIAG_UNKNOWN_KEY` (5), vtable slots `TypeRegistry.get_warning_count` and `get_warning` appended at the end. A schema repeats them in its own warnings as `UNKNOWN_RULE_KEY` (8), named by the type, whether or not a field uses it. Nothing is renumbered, and a schema with no such keys is unchanged. Corpus: 28 new schema scripts and 8 seeded fixtures; the registry dump prints `warnings=W` and `warn` lines only when there are any, so one existing dump changes (`registry/def_extra_keys`: `pooled` and `mask` in a type now warn). Documentation affected: `docs/schema/README.md`, `docs/types-reference.md`, `conformance/FORMAT.md`, and the site copies of the two docs.

- **BR-2612-anvl-schema-002: a Tuple rule's `items`, `min_items` and `max_items` are enforced (fail-open).** They were parsed and read back but only an Array rule
  checked them, so `{ type := Tuple; items := { type := Numeric; }; min_items := 2; }` accepted `("x", 2)`, and a three-element rule accepted two or four. A rule of kind
  Tuple now applies `items` to every element (violation at `name[i]`, same codes as an array) and the counts to the tuple's length (`ITEM_COUNT`). The count messages
  say "tuple has fewer items than min_items" and "tuple has more items than max_items" (an array keeps "array ..."). No new code or call. Untyped rules and per-position
  tuple types are unchanged and not supported. Corpus: `schema/collections/tuple_rule` changed (it recorded the accepted `("x", 2)`); new cases `tuple_items_mismatch_at_index`,
  `tuple_counts`, `tuple_exact_arity`, `tuple_of_tuples` and `tuple_items_from_type`. Documents that load a tuple field under such a rule may now fail validation. The conflicting-counts diagnostic now reads "no value can satisfy it" (it said "no array"; corpus dumps `array_conflicting_counts` and `diagnostics/rule_items_conflict*`, `rule_many_conflicts` changed), and the ITEM_COUNT description names tuples as well as arrays.

- **BR-2612-anvl-parser-003: a value fragment reports its shebang errors under the public category `ANVIL_ERR_HEADER`, as a document does.** `anvil_get_error()` of a fragment failing with 2011, 2012, 2004 or 2005 was `ANVIL_ERR_SYNTAX`; the shebang check is the header phase in a fragment as in a document, so it is now `ANVIL_ERR_HEADER`. The codes, messages and positions are unchanged, and every other fragment error stays `ANVIL_ERR_SYNTAX`. Five fragment corpus dumps change (`coverage/errors/frag_shebang_*`: `category=2 category-name=ANVIL_ERR_HEADER`); two unit tests (VF22, VF23). anvil.js and the ports must report the same category for these four codes. A caller that matched a fragment's shebang error on `ANVIL_ERR_SYNTAX` must match `ANVIL_ERR_HEADER`.

- **BR-2612-anvl-parser-002: a file named `*.asl` with no shebang is refused with 2012 in a build without AnvilScript, like `#!asl` (owner decision O8).**
  It used to load silently as dialect ASL and parse like AML, failing only on a later error such as the resolver's 4020. The refusal is made when the header is
  scanned, at 1:1 whatever leads the file, and covers an included `.asl` file. Its message says "Document is AnvilScript by its '.asl' extension, but this build of Anvil Native was compiled without AnvilScript support (WITH_ASL=0)"; the `#!asl` message is unchanged. Unchanged: a shebang beats the extension (`#!aml` in a `.asl` file is AML), only the file's own
  extension counts (`dir.asl/x.anvl` is AML), and the extension stays case-sensitive (`x.ASL` is AML). A build with AnvilScript is unchanged. Ten new
  corpus cases (`coverage/errors/asl_ext_*`), seven unit tests (ANV104-110 in `test_anvil_native`). `docs/dialect-ownership-matrix.md`, the language
  reference and `conformance/FORMAT.md` describe it. anvil.js and the ports must refuse a shebang-less `.asl` with 2012 too.

- **BR-2612-anvl-schema-004: a Numeric rule's `values` compares by numeric value, not by source text.** `{ type := Numeric; values := [0, 90, 180, 270]; }`
  rejected `90.0` (and `-0` or `0.0` for `0`, `1e2` for `100`), so the schema rejected the canonical writer's own output since BR-2612-anvl-writer-001.
  The members are now read with the exact parse `min` and `max` use and compared with the data number exactly (no rounding). A non-numeric member of a Numeric
  rule or type (`values := [1, two]`, a quoted `"2"`) is a `MALFORMED_CONSTRAINT` diagnostic (no new code) and the list is treated as not declared; a Numeric type
  with such a list used to load with the labels (conformance case `registry/enum_in_numeric` changed). A rule inherits a Numeric type's numeric `values`.
  Every other kind, and `enum`, keep the text comparison; the label getters still return the source text. No ABI change.
  Load speed: a `values` array's labels now share one allocation and the numbers are read only for a Numeric rule or type, so loading schemas and registries with `values` lists is not slower than before (measured against 85c9f14; see the ticket). A float spelling beyond 2^53 rounds on read like `min` and `max`. Docs: `docs/schema/README.md`, `docs/types-reference.md`.

- **A value fragment is exactly as strict as a document (BR-2612-anvl-parser-001; owner decision 2026-12-20; the reader gets stricter, nothing is relaxed; no ABI change).**
  `anvil_parse_value_fragment` now fails on any error the parser records and carries on past, as a document does: an unterminated `/*`
  after the value (`1 /*`, `1; /*`) is 4016; an `@` without a valid tag (`` @`a` ``, `@709.7154`, `@1`, `@2`, `@[1]`, `[@1]`, `{a:=@1;}`)
  is 4019 at the byte after the `@`; a keyword glued to a bracket (`include[1]`, `vars(1,2)`, `import{a:=1;}`) is 4018. A fragment
  rejected for a later reason still reports the first recorded error, which is what a document reports. A fragment also runs the
  shebang header checks of a document with the same codes and positions: `#!asl` is 2012 (in a build without AnvilScript), an unknown or
  short `#!` word is 2011 (it was 2003), a second shebang is 2004 and a `#!` after a comment is 2005. `#!aml` and `#!amp` behave as before.
  Callers that relied on the old leniency (a fragment holding `@`, `include[` or a trailing unterminated comment) now get an error.
  The conformance corpus gains 36 fragment cases; `coverage/errors/frag_at_digit_bare.frag` (`@2`) changes from ok to 4019. Document
  parsing is untouched.

- **Writer and builder output reads back as written: integral doubles keep their kind, attribute values follow the reader (BR-2612-anvl-writer-001; changes written output).**
  The reader's grammar is the contract, so the producer changed. `anvil_writer_double` and `anvil_builder_double` now write an integral
  double with a `.0` when its shortest round-trip text has no `.`, `e` or `E`: `1.0` is `1.0` (was `1`), `-0.0` is `-0.0` (was `-0`, read
  back as the integer 0), `1e6` is `1000000.0`; `1e300` stays `1e+300` and `0.1` stays `0.1`. They now read back as doubles
  (`is_integral` false) with the sign of -0.0. An attribute value starting with `//` or `/*` is refused with
  `ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE` (the reader skips a comment right after `=`, so such a value was lost or a 3100/4016). Attribute
  strings track backslash escapes as the reader does: `"a\"` (never closes) is now refused, and `"a\",b"` (one string) is now accepted.
  A backslash outside a string escapes nothing, so `a\,b` and `a\]b` stay refused. `anvil_writer_attribute_string` and the builder refuse text
  ending in an odd run of backslashes (`a\` was written as the unclosed `@[k="a\"]`, a 3100); an even run (`a\\`) is accepted. The attribute
  string is never escaped, so refusing matches how it already treats a quote.
  Corpus: 25 writer and builder dumps and 2 writer-script runs change only in the integral spelling; 19 new writer cases pin the attribute
  rules; the generator's model follows. Anything reading or diffing writer output byte for byte sees the `.0`.

- **The merge guard asks for the adapter check-tdd itself picks (BR-2612-anvl-tooling-004; tooling, no library change).**
  `.claude/hooks/require-tdd-pass.py` had its own copy of the adapter rule, with no pyproject rule: for a pyproject package such as
  anvil.py and a range that touched only `scripts/` and `tests/` it wanted `python`, while `check-tdd --adapter auto` can only write a
  `pypackage` record (a pyproject repo is pypackage "whatever the range touches"), so no command line satisfied both (anvil.py
  af65c49..a0bbee7 was merged with an owner override). The guard now loads `scripts/tdd/check-tdd.py` next to the repo it lives in and
  calls its `detect_adapter`: one rule, so the two cannot drift; if the checker cannot be loaded the guard refuses the merge. Every other
  refusal is unchanged. `AdapterAgreement` in `.claude/hooks/test_require_tdd_pass.py` runs both detections over 7 repo layouts
  (anvil C, anvil.py, anvl-py-binding, java, js, .NET, bare) by 7 ranges (scripts-only, hooks-only, ...) and checks the anvil.py
  scripts-only case end to end.

- **The memcap hook no longer splits a capped command on the parentheses of `$(( ... ))` (BR-2612-anvl-tooling-001; tooling, no library change).**
  `.claude/hooks/require-memcap.py` cut `... timeout -s INT 0.$((RANDOM%5+3)) python3 scripts/fuzz.py` after the `))` and refused the rest as an
  uncapped `python3`. An arithmetic expansion runs no command, so it is now part of its word. A `$( )` or backtick inside it, `$( (cmd) )`,
  `$((cmd); (cmd2))` and a heavy command after a real separator are still examined and refused. `.claude/hooks/test_require_memcap.py` gains an
  `ARITHMETIC` table of 35 commands.
- **Two scripts tests that failed on main (tooling only).** `scripts/parity/test_parity_matrix.py` expected the seven variants after anvil.node and anvil.wasm were retired (217d85f): it now expects the five of `variants.conf`. `scripts/docs/test_check_examples.py` checked that an un-aliased `require('anvil-node')` fails by looking for the module name in the last 300 characters of node's report, which a long scratch path pushes out: it now checks `MODULE_NOT_FOUND`. The `alias` marker itself is still a feature (site/download.html uses it).
- **BR-2612-anvl-api-001 (behaviour change for failed documents: `anvil_document_find_statement` finds nothing after a failed load).** The
  header always said it returns NULL when the document failed to load, but it answered from the resolver's name map: NULL after a failure of
  the parse (syntax, nested base, nesting, an include after a statement, the header, an include), yet every name after a resolver failure
  (missing base 4051, reference cycle 4054, expansion budget 4055, inheritance from a non-object 4020) and the names up to the duplicate
  after 4053. It now returns NULL for every name whenever the load failed, whatever the phase, also from the handle of an included document.
  The statements captured before the error stay available through `anvil_document_get_statements`. Successful loads are unchanged,
  including the lookup across the documents of a load from an included document's handle. Public ABI unchanged.

- **BR-2611-anvl-parser-002 (the reader refuses nesting deeper than 256 levels).** A document nested about 50000 levels deep (a few
  hundred kilobytes of `[`) overflowed the C stack and crashed the loader (v0.14.0-rc and v0.14.1-rc); depth 5000 was fine. The reader
  now counts the levels of array, tuple and object (both object forms, in any mix) and refuses a document or value fragment nested
  past 256 levels, with the new error code `ANVL_ERR_PARSER_NESTING_TOO_DEEP` (4023, public category `ANVIL_ERR_SYNTAX`), at the
  opening bracket of level 257. Depth 256 loads. The limit is `ANVIL_BUILDER_MAX_DEPTH`, the builder's own, so anything the reader
  accepts the builder can write. Schema documents go through the same reader. The code is appended to the stable error-code ABI
  (`include/anvil_error_codes.h`); nothing else in the ABI changes. A document nested 257 to 400 levels that loaded before is now an
  error. Corpus: `conformance/cases/nesting_limit/`.

- **BR-2611-anvl-resolver-003 (the inheritance merge is linear).** A `b_i : b_(i-1)` chain of 200 statements loaded in 0.8 s and one of 400 in
  13 s; a base with 2000 reference fields inherited by 2000 statements took 22.7 s; 300 levels over a 300-reference field about
  4 s; 1500 inherited fields x 1500 statements about 9.7 s (all v0.14.0-rc and v0.14.1-rc, release builds). Every derived statement
  walked its whole chain and searched its growing field list once per candidate field. The statements are now merged base first and
  each reads only its base's finished list, with the names already present found by a stamped hash table (a linear scan while the
  lists are short), so the merge costs O(the document + the merged members). Nothing observable changes: the same fields in the
  same order (own first, then each ancestor nearest first), the same aliased field statements, the same error codes and positions
  (4050 inheritance cycle, 4022 nested base, 4051, 4052, 4020, and 4054 at the first on-cycle `$` in source order); over 70000 generated
  documents (forward and cyclic bases, overrides, references into inherited fields) dump byte for byte the same as v0.14.1-rc.
- **FR-2611-anvl-resolver-001, part 2 (a plain reference chain is linear).** `a0 := $a1; a1 := $a2; ...` of N statements chased the whole
  chain for every reference (20000 statements: 5.3 s in the debug build). The end of each chain is now remembered, so each statement
  is walked once. A plain chain cycle (`a := $b; b := $a;`), a chain into a cycle and a chain to a missing name still resolve to null.
  Part 1 of that ticket (the cost of the reference-cycle check) is not done in this change.
- **Speed** (native at this branch vs native v0.14.1-rc 064831d, time per load, release builds, pinned to one CPU; lower is faster, a
  ratio below 1 is a speedup): inheritance chain 200 deep 824 ms to 0.33 ms (0.0004x); chain 400 deep 12.8 s to 1.3 ms (0.0001x);
  300-deep chain over a 300-reference field 4.0 s to 1.0 ms (0.0003x); base with 2000 reference fields x 2000 derived statements
  24.3 s to 148 ms (0.0061x; 4 million merged members); 1500 inherited fields x 1500 derived statements 10.1 s to 87 ms (0.0086x); plain
  reference chain of 20000 statements 3.6 s to 5.1 ms (0.0014x), of 3000 statements 55.3 ms to 0.63 ms (0.011x). The existing workloads,
  same labels: parse floats 1.006x, ints 1.008x, mixed 0.995x, validate floats 0.991x, validate small 0.989x, reference chain of 100k
  1.001x, ladder 0.996x, hub 0.986x, base inherited by 20k statements 0.971x, wide array 0.998x, wide object 1.000x, inherited
  references 1.001x, mixed rows with a reference 1.001x, ring of 100k 1.004x.
- **BR-2611-anvl-include-002 (an included document is shared only when it is the same file).** The source registry identified
  documents by a hash of their bytes, so a second include of a *different* file with identical bytes was taken for a diamond and
  reused the first file's resolved document. Two files `d1/a.anvl` and `d2/a.anvl` that both say `include "x.anvl";` resolved
  `x.anvl` from `d1/` only: `d2/x.anvl` was never read and what it declares was missing. A copy that included its own `s/` copy
  could resolve to the root itself, so the load had status ok and a tree that contained itself (a walker never ended). The
  registry now keys a document by the file it was read from, (st_dev, st_ino), recorded by `doc_load_source` from the `fstat` the
  loader already makes, or, for a buffer, by the document itself; `include_load_child` shares a document only when it is the same
  file, however the path is spelled (symbolic link, hard link, `./`, `../`, absolute, `a/../`), exactly as before. Content equality
  alone never shares: another file with the same bytes is its own document and resolves its relative includes from its own
  directory. The content hash (`Source.hash`) is unchanged and still computed; it keyed nothing but this registry (the source to
  document lookup is the `owner` pointer since BR-2610-anvl-registry-001), so nothing else relied on it. Observable change: two
  files that both declare the same top-level name are now a duplicate identifier (4053) whatever their bytes, where the hash
  merged them silently (`coverage/includes/identical_copies.anvl` now reports 4053; its dump changed, the rest of the corpus is
  byte for byte the same). No public API change (176 exports). `ANVL_ERR_SOURCE_ALREADY_LOADED` (9005) now means the same file or
  the same document registered twice. New reader corpus cases `conformance/cases/identity_*.anvl` and `identity/`
  (`conformance/seed/gen_identity.py`); `conformance/FORMAT.md` states the rule (same file, not same bytes) for ports; symbolic and
  hard-link spellings are unit tests (ANV100). Tests ANV98-ANV103 (native), REG03 REG18-REG20, DOC10, HDR20; the dead
  `test/unit/test_fixtures.c` and its commented-out Makefile rules are removed (the fixture stays: the conformance corpus is seeded
  from it).
  Speed, subject (this branch) vs baseline bee9bb8 and vs v0.14.1-rc 064831d, ms per load / per run, release builds pinned to one CPU
  (other builds ran on other CPUs, so the noise is real; an A/A arm, a second copy of the bee9bb8 binary, bounds it); lower is
  faster: file loads with includes (`bench/include_load.c`, median of 15, A/A = a second copy of the bee9bb8 binary): this branch vs bee9bb8 no include 0.994x
  (A/A 0.994x), 10 includes 1.007x (A/A 1.000x), 100 includes 0.996x (A/A 1.002x), 20-deep chain 1.005x (A/A 1.004x); this branch vs v0.14.1-rc
  064831d: 1.005x, 1.004x, 0.996x, 1.010x. The 15 `bench/parse_validate.c` workloads (median of 7, A/A in brackets) vs bee9bb8: parse floats 1.048x
  (A/A 1.046x), ints 1.036x (1.030x), mixed 1.006x (1.026x), validate floats 1.005x, validate small 0.996x, the reference workloads 0.987x to 1.034x
  (A/A 1.001x to 1.040x), `parse_mixed_refs` 0.987x (1.012x); every row is inside the A/A band, so none counts as a slowdown, and this machine was
  noisy (other builds ran on other CPUs). The document structure grew from 40 bytes (bee9bb8, v0.14.1-rc) to 56 (the file identity); a first version with 64 bytes made `parse_mixed_refs` 1.24x to 1.30x slower vs bee9bb8 in the full benchmark (no change in an isolated loop; a heap-layout effect of the structure's size). The final 56-byte version measured neutral on a noisy machine; a `_Static_assert` pins the size, and the 1.02x gate is settled by a run on a performance core.

- **BR-2611-anvl-include-001 (an include cycle is found whatever the spelling of the path).** A root document that included
  itself by its absolute path loaded with status ok, and the include tree then contained itself, so a walker over it never
  ended; the relative spelling gave `ANVL_ERR_INCLUDE_CYCLIC` (4206). Cycle detection compared lexically normalised paths,
  so a root named `root.anvl` and the same file reached as `/abs/dir/root.anvl`, as `../dir/root.anvl` or through a symbolic
  link were different documents. A loaded file's identity is now also its (device, inode), read with the `fstat` the
  loader already makes on the descriptor it reads through (no path walk, no `realpath`: that slowed every load 1.7x), and an
  include whose file is the file of a document still being loaded (the root included) is a cycle, whatever path or symbolic
  link led to it. The lexical path test stays as the cheap first check. Two distinct files with equal bytes remain two
  documents. A document loaded from a buffer has no file and no identity; it is never matched. Every spelling now reports
  what the plain one does: error 4206, public category `ANVIL_ERR_INCLUDE`, positioned at the `include` keyword. No public
  API change. New reader corpus cases under `conformance/cases/canon*` (`conformance/seed/gen_canon.py`; absolute and
  symbolic-link spellings cannot be held by a relative, regular-file corpus and are unit tests ANV86-ANV91 and ANV94).
  Windows is not a native target (no `_WIN32` code in the library); a port would use `GetFileInformationByHandle`.
  Also pinned by tests ANV95-ANV97 (a buffer load after a file load, a hard-link self-include, a failed read leaves no stale
  identity) and a `cycle` mode of `make check-tsan` (concurrent cycle and diamond loads). New `bench/include_load.c`
  measures file loads with includes (the other benches load buffers and never reach include processing). Subject (this
  branch) vs baseline v0.14.1-rc (064831d), ms per load, lower is faster, median of 9 runs pinned to one CPU: file load with
  no include 0.00180 vs 0.00179 (1.006x), 10 includes 0.01983 vs 0.01978 (1.003x), 100 includes 0.18128 vs 0.18038
  (1.005x), a 20-deep chain 0.03815 vs 0.03796 (1.005x). The 15 `bench/parse_validate.c` workloads, ms per run, are
  between 0.994x and 1.022x of v0.14.1-rc (validate_small 0.994x, validate_floats 0.996x), apart from the plain-chain row,
  which is 0.011x because of the linear `$` chain (FR-2611-anvl-resolver-001), not this change.

### Added

- **`scripts/tdd/check-tdd.py`: the `pypackage` adapter (FR-2611-anvl-py-004, PY-H4).** For a Python package repo shaped like
  anvil.py: product is `src/` and the `vendor/anvil` pin, tests are `tests/`, run with pytest as the repo's own test target does.
  Auto-detect picks it for a `pyproject.toml` repo with `tests/`, no `test/unit` and no `package.json`, whatever
  the range touches (the scripts-only tooling rule is not tried first); anvil, anvil.js and anvil.node keep their adapters.
  - **Per-test outcomes** come from `scripts/tdd/ctdd_pytest_plugin.py` (loaded with `-p`; one JSON line per event, flushed, so a
    test that kills the process is a `crash`). `assertion` is an `AssertionError` raised by the test body, or pytest's `Failed`
    (`pytest.fail`, a `pytest.raises` that does not raise: what `assertRaises` and `self.fail` are to the tooling adapter); anything
    else is `error` (another exception, a fixture or teardown error); a file that cannot be collected is
    one `crash` record named by the file (`--continue-on-collection-errors`).
  - **Names:** ids are `tests/test_x.py::Class.test[params]`, the shape the tooling adapter uses. `[tests: ...]` takes the full id, the
    file, `Class.test[params]`, `test[params]`, or `Class.test` / `test` for all the parameters of a function. A parameter id is not
    split on its dots; one with a comma cannot be named alone (names contain no commas): name its function.
  - **Native library:** `vendor/anvil` is built from each commit's pin, at the parent and at the commit, with `make -C vendor/anvil
    so-release` (what `anvil/_native/_lib.py` asks for) and then `anvil-dump` (the fuzz tests skip without it). It takes seconds,
    so nothing is cached; a pin that will not build is exit 2, not a verdict.
  - **Interpreter:** `--python`, else `CHECK_TDD_PYTHON`, else `<repo>/.venv/bin/python`, else the running interpreter; it must import
    pytest (exit 2 otherwise). The cache key follows the interpreter and the plugin source.
  - The checker's own tests for it need such an interpreter: set `CHECK_TDD_PYTHON`; without it they **fail** naming the variable
    (they used to skip, which hid a broken adapter; `OK (skipped=N)` is not a pass).
  - **Fix for every adapter:** the suite's output is decoded as UTF-8 with replacement in any locale (a suite that printed bytes
    that are not UTF-8 crashed the checker with exit 1, the FAIL code). An OS, decoding or git failure while running a suite is now
    exit 2 with a message, never exit 1. Plugin fixture tests cover a strict XPASS, a teardown error and a segfault (crash).

- **FR-2611-anvl-api-001 (element identity in the public ABI).** Two new calls on the value handle, flat and appended to the end of the
  `Value` vtable (`Value.same_as`, `Value.get_id`; no existing slot moves; exports 178 -> 180): `bool anvil_value_same_as(a, b)` is true
  exactly when both handles denote the same resolved value of the same loaded document, and `bool anvil_value_get_id(val, uint64_t *out)`
  writes an opaque 64-bit id, equal for two handles exactly when `same_as` is true, so a walker can memoise shared `$` targets in a hash
  table (the doubling shape `w1 := { and := [ $w0, $w0 ]; }; ...` to depth 20 is walked with 42 visits, not 2^20). References to one
  target (in fields, arrays, tuples, through a reference to a reference, scalar targets), the target's own handle, and a field inherited
  from a base are all the same value; equal but distinct values, two documents and two loads of the same text are not. A `NULL` argument
  gives `false`. A handle with no value (an unresolved reference) has no id (`false`, nothing written) and is the same only as itself.
  The semantics are anvil.js's `node.sameAs` and `node.id`; the numbers differ. The id is a keyed bijective mix of the value node's
  address (random keys per process, set once and thread-safely from `getrandom`, then `/dev/urandom`, then a seeded fallback): unique
  among live documents, stable for the document's life, never an address (a host may hand it to an untrusted client), free (no parse,
  resolve or writer path changed), and not dense, not ordered, different on every run. Never persist, compare across processes or
  compute with one. No new error code. New suite `test/unit/test_element_identity.c` (18 tests: SA01-SA09, ID01-ID07, WK01-WK02), a
  `check-tsan` mode `ids` (the process's first `get_id` calls made concurrently), and `docs/getting-started.md` section 5 documents both calls.
- **Identity in the conformance corpus.** `anvil-dump --identity` (opt-in; dump version stays 2; no existing dump changes) adds
  `identity first-visit` and `id=N` to every value record: the canonical number of the distinct value the record denotes, in the
  order the dump first meets it (a reference is numbered as its target; an unresolved one is `id=none`). The corpus
  `conformance/cases/value-identity/` (shared targets in fields, arrays and tuples, reference chains, inheritance, the doubling
  shape, a diamond include, two byte-identical files in two directories that each include their own different file, so their values are distinct, a fragment) runs in this mode, so a port's identity behaviour is
  byte-checkable against Native; `conformance/FORMAT.md` has the rules ("Identity mode").

- `bench/parse_validate.c`: the `shapes_*` workloads (`BENCH_SHAPES=1`) for the shapes above, and `RSV16`-`RSV24` in `test/unit/test_resolver.c`
  (merge order, 4022, 4054 positions, plain chains, 4050, and four time bounds).

- **FR-2611-anvl-errors-002 (the specific error code is public, stable ABI).** A failed load's `anvil_error` now reports the
  specific reason, not only its category: `anvil_error_get_code(error)` returns the `anvl_err_code` value (for example 4054) and
  `anvil_error_get_name(error, buf, buflen)` the symbolic name, exactly the enum identifier (for example
  `ANVL_ERR_RESOLVER_REFERENCE_CYCLE`); both are also `Error.get_code` and `Error.get_name`, appended after `get_source` in the
  `anvil_error_i` vtable (existing offsets unchanged). `get_name` follows the buffer convention of `anvil_error_get_message`: the full
  length is returned whatever the buffer size, the text is truncated to `buflen - 1` bytes and NUL-terminated, `NULL` or a zero
  `buflen` writes nothing, and a `NULL` error returns `ANVL_ERR_NONE` / an empty string. When no specific reason was recorded the code
  is `ANVL_ERR_NONE` (0) and the name `"ANVL_ERR_NONE"`. Exports: 174 to 176.
- **The codes are now stable public ABI.** `anvl_err_code` moved to the public header `include/anvil_error_codes.h` (included by
  `anvil_types.h`), so a consumer can compare against `ANVL_ERR_*`. The rule: a shipped code is never renumbered, never reused
  for another reason and never removed; new codes are only appended inside their category's range (1xxx file I/O, 2xxx-3xxx
  parsing, 4xxx semantic and resolver, 41xx vars, 42xx include, 43xx import, 44xx AMP, 45xx serializer, 46xx schema, 47xx
  AnvilScript functions, 50xx lexer, 51xx AnvilScript, 70xx memory, 90xx generic). The public category enum (`anvil_err_code`)
  is unchanged and stays the coarse answer. This reverses the 2026-09-05 decision that the codes were internal, which anvil.js,
  the language reference's code tables and `conformance/drift-tables.txt` had already overtaken. The numbers are locked by a committed, hand-maintained pin table, `test/unit/error_code_pins.h`: the unit suite fails when a header constant differs from its pin (E7), when the name table differs (E6), or when the header has a code that is not pinned (E9), so a new code must be added to the pins on purpose. The pins are never generated, so regenerating `conformance/drift-tables.txt` cannot move one, and `check-drift-tables` (also `make update-conformance`) now refuses to proceed when a pinned code was changed or removed. Names match anvil.js (`lastError().name`) and the language reference for all 109 codes. No parse path changed.

---

## [v0.14.1-rc] — (2026-11-05)

A patch release with one behaviour change: a `$` reference that leads back to a value that contains it (`s1 := { a := $s1; };`) is now resolver error 4054, and the builder refuses the same documents with writer code 24. Before, such a document loaded and then any walk through the accessors never ended. The plain chain cycle `a := $b; b := $a;` is unchanged (null). 174 exports, unchanged. Every artifact is built from this tag and reports `0.14.1-rc+<BUILD>`. Known: documents full of references load about 1.1x slower than in v0.14.0-rc (FR-2611-anvl-resolver-001); documents without references are unchanged.

### Changed

- **BR-2611-anvl-resolver-002 (BEHAVIOUR CHANGE: a `$` reference that leads back to a container holding it is an error).**
  `s1 := { a := $s1; };` used to load without an error and then any walk through the public accessors (which are transparent
  through a resolved reference) never ended. A document with such a reference now fails to load with the new resolver error
  `ANVL_ERR_RESOLVER_REFERENCE_CYCLE` = 4054 ("A reference leads back to a value that contains it", public category
  `ANVIL_ERR_RESOLVE`). The rule: a walk of the resolved document follows (1) a container's own members, (2) the fields a statement
  inherits from a base (not those it overrides by name) and (3) a resolved `$` reference to its target statement's value; if any value
  can reach a value it is already inside, the document is refused. That includes `s1 := { a := { b := $s1; }; };`, `a := [ $a ];`,
  `a := { x := $b; }; b := { y := $a; };`, a cycle closed through inheritance (`a := { x := $b; }; b : a := { z := 1; };`) and a cycle
  across included documents. Not refused, unchanged: a reference to a scalar, a reference with no way back, and the plain chain
  cycle `a := $b; b := $a;` (still unresolved, `null`). **Position:** the `$` of the first reference that lies on a cycle, in source
  order, the documents in load order (the root first, then the includes in the order of the dump's `doc` numbers), then by byte
  offset inside a document; a reference whose target cannot get back to the statement holding it is skipped however early it is
  written. Found with one pass (iterative strongly-connected components over the top-level statements and the fields they inherit: an inherited field is a vertex of its own that holds its references once, so many statements deriving one base cost one edge each, never a copy of the base's references; time and memory are O(the document + the merged member count)), so a ring of 100000
  statements, a hub of 100000 references or a ladder of two references per statement load in tens of milliseconds. Documents
  without a reference are not touched (load time 1.00x, see the figures below). The builder refuses the same documents at
  `anvil_builder_write` and `anvil_builder_emit` with the new `ANVIL_WRITER_ERR_REFERENCE_CYCLE` = 24 (appended, "reference cycle:
  a '$' reference leads back to a value that contains it"), after the base checks; it follows the members it holds (a name it does
  not hold may come from an include). The streaming writer (`anvil_writer_varref`) holds no document and cannot see it, as it cannot
  see a base cycle; the headers say so. Corpus: `refcycle/` (reader: 46 refusals with positions, 15 across included documents, 7 at scale, 37 that
  stay valid), `builder/references/`, `writer/varref/leads_back_*`; the drift tables
  list both codes. `make check-walk-corpus` (new tool `anvil-walk`, run by `make check-conformance`) walks every corpus document that
  loads clean through the public accessors and fails on a loop, which `anvil-dump` could not see; run against v0.14.0-rc it reports a loop in exactly the 68 documents of `refcycle/` that this
  change refuses. Speed, native with this change vs native v0.14.0-rc (e2d8700), median time per load of the
  bench/parse_validate workloads, 15 interleaved rounds pinned to one core, lower is faster (ratio < 1.00x is faster than v0.14.0-rc):
  no reference in the document, so the pass is skipped: parse_floats 0.997x, parse_ints 0.993x, parse_mixed 1.000x, validate_floats
  1.001x, validate_small 0.999x. Documents full of references pay for the extra walk over each statement: a chain of 100000
  statements 1.130x, a ladder of two references per statement 1.139x, one object with 100000 references 1.107x, a base inherited by
  20000 statements 1.094x, a base whose one big field (an array, or an object, of 5000) is inherited by 5000 statements 1.093x and
  1.074x, a base whose one field holds 5000 references inherited by 5000 statements 1.122x (3000 x 3000 loads in 2.4 ms and 5 MB; 10000 x
  10000 in 7.7 ms and 12 MB, against 6.4 ms and 11 MB in v0.14.0-rc), the mixed message document with a reference in every row
  1.074x, a ring of 100000 statements (loaded clean before, refused now) 1.167x; a plain `$a0 := $a1;` chain of 3000, which has no
  container to walk, 0.997x. Refused as a cycle, the 100000-statement ring takes 42 ms.

- **BR-2611-anvl-docs-004 (docs).** The language reference (§4, the error tables and the writer and builder section), the
  AML guide, the Bindings guide and the getting-started page state the 4054 reference-cycle rule and writer code 24, with
  runnable samples; the site copies are updated to match.

---

## [v0.14.0-rc] — (2026-11-05)

A minor release with one breaking change: only a top-level statement may have a base, so a base on a nested statement is now an error (reader 4022, writer and builder 23); this ends the endless walk on `s1 := { f3 : s1 { a := 1; }; };`. It also adds the block-form writer and builder (`anvil_writer_statement_block`, `anvil_builder_set_block`), `anvil_error_get_source` with reader dump format 2, and reports include errors at the `include` keyword (174 exports). Every artifact is built from this tag and reports `0.14.0-rc+<BUILD>`.

### Breaking

- **BR-2611-anvl-resolver-001 (BREAKING: only a top-level statement may have a base).** `s1 := { f3 : s1 { a := 1; }; };`
  loaded without an error and then any walk over the resolved tree (a dump, a serialiser, a binding) never ended: a nested
  statement based on its own enclosing top-level statement makes the inheritance graph loop through containment. The language
  never meant a nested statement to have a base (the implementation allowed it by accident), so the rule is now the grammar's:
  **a base (`a : b := { ... };` or `a : b { ... };`) is allowed on a top-level statement only.** A base on a statement inside an
  object, in either form and at any depth, is an error, found while parsing and reported at the base name: `ANVL_ERR_PARSER_NESTED_BASE`
  = 4022 ("Only a top-level statement can have a base", public category `ANVIL_ERR_SYNTAX`). It wins over every later error
  (a base that names nothing is 4022, not 4051; a nested base on a scalar is 4022, not 4020), and a `:` with no name after it
  (`{ a: 1; }`) is still "Expected identifier". Documents that relied on a nested base no longer load; no `.anvl` file in our own
  projects used one. The writer refuses the same thing: `ANVIL_WRITER_ERR_NESTED_BASE` = 23 (appended, "only a top-level statement
  can have a base") from `anvil_writer_statement` and `anvil_writer_statement_block` when an object is open (a repeated field is
  still reported first, as the reader reads the name first), and the builder refuses it at once in `anvil_builder_set_base` for a
  member added to an object, at any depth, attached or not (a member never moves, so the answer cannot change); the emit-time
  checks of nested members' bases are gone because such a base can no longer exist. Nothing else changes: top-level bases,
  chains, cycles (4050), missing bases (4051) and anonymous bases (4052) behave as before. Corpus: the cases that used a nested
  base are re-expected, not removed (`grammar/coll_object_inherit`, `coverage/errors/inherit_from_{scalar,anonymous}_nested`,
  `inherit_from_nested_sibling`, `writer/statements/base_in_object`, `writer/blockform/nested_*`, `builder/bases/*` and
  `builder/blockform/*` nested cases), with 18 new reader cases (the reproduction, both forms, depth 3 and 50, a base naming
  an existing and a missing name, in a block-form statement, in an array's object, in an included document), 9 writer cases and
  8 builder cases; the drift tables and the fuzz generator are updated. anvil.js follows in a separate round.

### Added

- **FR-2611-anvl-docs-001 (docs tooling).** `scripts/docs/check-examples.py` runs every fenced code sample in `docs/` and
  `site/assets/docs/` against the packages being published and fails on any error: ANVL/AML/AMP documents through
  `anvil-dump` (built from the native tag) and anvil.js, which must both accept a document or both reject it with the marked code;
  js samples in Node against the anvil.js tarball; C samples compiled and linked against the core package; Python and C#
  samples against anvil.py and anvil.net when the toolchain is there (otherwise reported as SKIP with the reason, never as
  PASS). Packages are given as `--core`, `--js`, `--py`, `--net` (a directory, a tarball or a URL, so a docs-only deploy can
  check the live downloads); `--dump` takes the `anvil-dump` binary; `--strict` fails the run on a skip caused by a missing
  package or toolchain. Samples are marked with HTML comments before the fence: `fragment [reason]`, `error <code>`,
  `setup <name>` / `uses <name>`, `output`, `alias <name>`, `lang <name>`; a sample with no marker that fails is a FAIL. It also scans the
  `<pre><code>` blocks of `site/*.html`, with the same markers as HTML comments. A `fragment` marker needs a reason (without
  one it is a FAIL), the summary counts fragments and `--list-fragments` lists them with file, line and reason; an `error`
  marker on anything but a document is a bad marker; `python3` and `py3` are Python, and a label naming an executable language
  the tool does not run (`ts`, `cpp`, `jsx`, ...) is a skip that `--strict` fails. 67 tests
  (`python3 scripts/docs/test_check_examples.py`). The Technical Writer runs it before every publication.

- **FR-2611-anvl-errors-001.** An error now says which document it occurred in. `anvil_error_get_source(error, buf, buflen)`
  (and `Error.get_source` in the vtable) gives the path the document was opened by (the including document's directory, a `/`, and
  the include string as written, not normalised), and is empty for an error in the root document. The line and column of an error
  were already positions inside the included document; now the document is named. It covers syntax and header errors, include
  errors (the document that holds the `include`), an included document's own load error (an invalid shebang), and resolve
  errors that have a position (a duplicate name, a base that is not an object). Same buffer-sizing convention as
  `anvil_error_get_message`. Additive: no existing function, struct or code changed. `anvil-dump` prints it as `source="..."`
  on every error record (path relative to the root's directory, `""` for the root), and the dump format is now version 2: the
  first line of every reader dump says `anvil-dump 2`, and `conformance/FORMAT.md` has the new field and the rule for which
  document an error belongs to. New reader cases: an error two include levels down, a missing include inside an include, a
  cycle, and resolve errors in an included document.
- **BR-2611-anvl-writer-001.** The writer and the builder can emit the anonymous, read-only block form
  `name [: base] [@[attributes]] { ... };`. `anvil_writer_statement_block(writer, name, base)` starts such a statement (its value
  must be an object, so `anvil_writer_begin_object` follows; any other value is the new `ANVIL_WRITER_ERR_BLOCK_REQUIRES_OBJECT`;
  AML only), and `anvil_builder_set_block(builder, member, block)` marks a builder statement as block form (an object value is
  required, `false` restores `name := { ... };`). Both are in the vtables (`Writer.statement_block`, `Builder.set_block`),
  appended after the existing fields, so the existing layout is unchanged. A block-form statement is read-only and cannot be a
  base: the reader rejects it with 4052, so the builder now refuses to emit or write a document where a statement's base names a
  block-form member (new `ANVIL_WRITER_ERR_BASE_IS_BLOCK_FORM`, also when the builder holds an include, since the member is
  known), and the streaming writer refuses a base that names a block-form statement it has already written. Attributes and a
  base on a block-form statement are allowed, as the reader allows them. Writer and builder corpus: a `blockform` area for each,
  every successful output loads through the reader. The script grammars gain one verb each (`statement_block`, `set_block`).

### Fixed

- **FR-2611-anvl-docs-001 (docs).** The first run of the example check over the current docs found and fixed:
  the AMP guide named four error codes that do not exist (`AMP_OBJECT_FORBIDDEN`, `AMP_VARREF_FORBIDDEN`,
  `AMP_ATTRIBUTE_FORBIDDEN`, `AMP_INHERITANCE_FORBIDDEN`) and said an object inside a tuple is `AMP_OBJECT_FORBIDDEN`: native and
  anvil.js reject an object, a VarRef, an attribute and inheritance with 3100 (`ANVL_ERR_PARSER_UNEXPECTED_TOKEN`) and any
  non-scalar array or tuple element, an object included, with 4401 (`ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR`); the getting-started
  `print_value` output block never matched the code (the sample had no driver, and array elements print one level deeper,
  4 spaces); the Bindings guide's samples that read `config.anvl` never showed it, and several samples lacked a `using`, an
  import, a `require` or a defined variable. The check now runs these samples as written. The AMP page (`amp.html`) had the
  same wrong codes as the AMP guide (and a fifth, `AMP_ARRAY_ELEMENT_NOT_SCALAR`; the real name is `ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR`, 4401)
  and is corrected; the download page's C# and Python samples read a `config.anvl` they never showed. The getting-started and
  schema C fragments and the Bindings guide's schema samples now run, with the files they read shown.

- **BR-2611-anvl-errors-001.** An include error is reported at the `include` statement that caused it, not at line 1, column 1
  of the root: a missing file (4204), a cycle (4206) and a path of 1024 bytes or more (9002) are at the line and column of the
  `include` keyword, in the document that contains it (so a missing include inside an included document is positioned in that
  document, and a cycle in the document that closes it). Two includes on one line have different columns; columns count bytes.
  The `include after statements` (4201) and AMP (4202) errors were already positioned at their keyword. An included document that
  fails to load for its own content (an invalid shebang) keeps its line 1, column 1, now inside that document.
- **BR-2611-anvl-docs-001, BR-2611-anvl-docs-002 (docs).** The language reference's String row now lists the five resolved
  escapes (`\n \t \r \" \\`), says any other backslash sequence is kept as written (both characters), that there is no `\u` or `\x`,
  that `"a\"` does not parse, and that strings are byte-length-delimited and carry any bytes. The AML guide's Inheritance
  section no longer calls the block form `name { ... }` "equivalent" to `name := { ... }` or `:=` "optional": both parse and read
  the same, but the block form is read-only and can never be a base (4052), shown with the `Grand : Child` example. The same
  guide no longer says field merging is not implemented: it now describes the merge as observed in Anvil Native and
  anvil.js v0.13.1-rc (own and inherited fields visible on the derived object, the nearer definition wins). Sweep of the
  guides for calls and features that do not exist: removed the AML guide's `hasBase()`/`baseIdentifier()` snippet
  (no binding has either) and its hex color literal row (there is no hex literal form); corrected its attribute reading
  example to the real anvil.js calls (`statement(name).findAttribute(key)`; `hasAttribute` is root only; the example key
  `doc-level` was not a valid attribute key and is now `doc_level`), and its exponent rule (the sign is optional). Every
  `anvil_*` call in the C examples and every method name in the Bindings guide was checked against the headers and the
  anvil.js, anvil.py and anvil.net sources. Docs only; not deployed.

### Changed

- **BR-2611-anvl-docs-003.** The language reference (§3, §6, the parser error table, the writer error table) and the AML guide
  state that only a top-level statement may have a base, show `ANVL_ERR_PARSER_NESTED_BASE` (4022) with a checked sample, and
  list `ANVIL_WRITER_ERR_NESTED_BASE` (23) with the previously unlisted codes 21 and 22. The Bindings guide names builder code 23.
  Docs only; not deployed.

- **Site and docs for v0.13.1-rc.** The downloads page, the Bindings guide (the `*_load_ex` loaders, anvil.js
  `SchemaErrorCode`, `TypeErrorCode` and `lastError()` codes 11 and 1, the IO error names, refreshed backlogged
  small-document speed gaps), the public changelog, the language reference (IO names `ANVL_ERR_IO_*`), the types and schema
  references (the `integer` rule read from the literal's text, `ANVIL_*_ERR_ATTRIBUTE_MISSING`) describe v0.13.1-rc. Node.js and
  WebAssembly stay Unsupported and the licence stays in progress. No download or feature described there is missing.

---

## [v0.13.1-rc] — (2026-10-31)

A patch release with two behaviour changes: the error name strings of the three IO codes now equal their `errors.h` identifiers, and `integer := true` decides whole-ness from the literal's text (`1e-999` and `1.0000000000000001` now fail). It also adds the additive `anvil_schema_load_ex` and `anvil_type_registry_load_ex`, which report why a load failed (171 exports). Every artifact is built from this tag and reports `0.13.1-rc+<BUILD>`.

### Added

- **Specific load errors for a missing `@[schema]` / `@[types]` (FR-2610-anvl-schema-009).** A document without
  `@[schema]` made `anvil_schema_load` return NULL, and one without `@[types]` made `anvil_type_registry_load` return NULL,
  with no reason in either case. New, additive functions return the reason: `anvil_schema_load_ex(doc, &err)` reports
  `ANVIL_SCHEMA_ERR_ATTRIBUTE_MISSING` (11, after the last violation code), and `anvil_type_registry_load_ex(doc, &err)`
  reports `ANVIL_TYPE_ERR_ATTRIBUTE_MISSING` (1, in the new `anvil_type_err_code`). `anvil_schema_err_code_name` and
  `_message`, and `anvil_type_err_code_name` and `_message`, give each code its name and a message. All six are in the
  `Schema` and `TypeRegistry` vtables and exported. The reason is returned, never stored, so concurrent loads are
  unaffected. `anvil_schema_load` and `anvil_type_registry_load` behave as before. The schema corpus dumps print a
  `load_error` line after every `result=null` load.

### Fixed

- **`integer := true` decides whole-ness from the literal's text (BR-2610-anvl-schema-006).** A decimal literal that
  underflowed to 0 (`1e-999`, `0.5e-400`) passed the integer rule, because it was judged by the parsed double. A literal
  is now whole only if its exact decimal value has no nonzero digit after the point, read from the text in one bounded
  pass (no allocation; an absurd exponent costs no more than the literal's length). `1e-999`, `0.5e-400`,
  `1.000001` and `1.0000000000000001` (which rounds to 1.0) now fail with the usual "value must be an integer"
  violation; zero in any spelling (`0.0e-999`, `0e5`), `1e3`, `1.0`, a digits-only literal past int64 and the
  overflow rejection of `1e400` are unchanged. Behaviour change: a value that is not exactly whole but rounded to a whole
  double (`1.0000000000000001`, `123456789012345678901.5`) used to pass and now fails.
- **Error names match the enum identifiers (BR-2610-anvl-errors-002).** `anvl_error_code_name` spelled the three IO codes
  `ANVL_ERR_FILE_READ`, `ANVL_ERR_FILE_NOT_FOUND` and `ANVL_ERR_FILE_INVALID_PATH`. They are now `ANVL_ERR_IO_FILE_READ`,
  `ANVL_ERR_IO_FILE_NOT_FOUND` and `ANVL_ERR_IO_INVALID_PATH`, the identifiers in `errors.h`. These were the only three
  mismatches among 107 codes. The enum is unchanged; `make check-drift-tables` now fails if any name differs from its
  identifier. Anything that matched the old strings (a log filter, a test) must change.

### Changed

- **Site and docs for v0.13.0-rc.** The downloads page, the Bindings guide (anvil.js now covers the builder, types, schema and
  `setIo`, with its documented differences and the backlogged small-document speed gaps), the public changelog, the language
  reference (IO codes 1001-1003, include of a directory 4204, include cycles by normalised path 4206, builder codes 19 and 20)
  and the types reference (`integer` rejects `1e400`, `fromIncludes` merges the root's `@[types]`) describe v0.13.0-rc. No
  download or feature described there is missing.

---

## [v0.13.0-rc] — (2026-10-31)

A minor release because behaviour changes: a root file that cannot be read now reports its specific IO code (1001, 1002, 1003), include cycles are found by normalised path, `integer` rejects an overflowed float literal, and `TypeRegistry` `fromIncludes` merges the root's own `@[types]`. The builder gains messages for codes 19 and 20 and refuses a missing base. The builder (915 cases) and schema (559 cases) conformance corpora ship for second implementations. No ABI change. Every artifact is built from this tag and reports `0.13.0-rc+<BUILD>`.

### Added

- **`scripts/tdd/check-tdd.py`, a mechanical checker of the strict-TDD protocol (STANDARDS section 3;
  FR-2611-anvl-tooling-001).** `check-tdd.py <repo> <base>..<head>` replays the non-merge commits of the range
  (`--first-parent` for first-parent only) in a scratch clone, runs the repo's suite at each commit and at its parent,
  and classifies each commit by its `<ticket>: RED.` / `GREEN.` / `PERF.` / `REFACTOR.` subject.
  - **RED:** a test that passed or did not exist now fails, every newly failing test fails on an assertion (a
    TypeError, missing export, build error or crash is not RED), and the commit changes tests. Replaced tests are a note.
  - **GREEN:** nothing that passed fails, a failing test passes, the test files of open REDs are unchanged, the
    targets are named `[tests: a, b]`, nothing flips beyond the named, and the product diff stays under
    `--max-green-lines` (150). A GREEN may not reduce the test set.
  - **Names in `[tests: ...]`** are exact: a full test id, a test's own name, or a test file's path (all its tests).
    The tag is bracket-balanced, so names may contain `@[schema]`.
  - **PERF:** suite green before and after, tests unchanged, and a `[gate: path]` record that says fail -> pass.
    **REFACTOR:** suite green before and after, tests unchanged, same test set.
  - **Untagged** commits may not touch product code or test files. A RED may not remove or rename a test that is
    still failing from an open RED. Naming a whole test file in `[tests: ...]` still counts every flipped test against
    `--batch-limit` (10).
  - **Adapters:** `node` (`npm test` and `npm run compat`, through a test reporter; `--no-compat` is refused when
    `package.json` has a compat script), `native` (each `test/unit/test_*.c` through its `make` target; testbit is
    found beside the repo or in `~/Projects/repos/testbit`, and `--make-var NAME=VALUE` passes variables such as
    `BUILD_NUM`) and `python` (it runs every `test_*.py` under `scripts/` and `.claude/hooks/` and separates an
    assertion failure from any other error or an import crash). The adapter is detected from the repo and the range
    (`package.json` means node; a range that only touches `scripts/` or `.claude/hooks/` means python; `test/unit`
    means native). An explicit `--adapter` that contradicts the detection is refused with exit 2, because running the
    wrong suite measures nothing.
  - **Output and exit codes:** one line per commit, `--json` for machines; 0 all PASS, 1 any FAIL, 2 usage or setup
    error with no verdict (a missing vendor pin, a compat run with no events, a missing testbit, a contradicting
    adapter), 3 incomplete (`--budget` reached; rerun resumes).
  - **Cache:** only `--cache`, keyed by repo identity, sha, adapter version, a hash of the runner, reporter and
    adapter sources, and the setup (testbit, make variables, `--no-compat`). A result of a suite that did not run is
    never written. The summary reports `cache_hits` (files from an earlier invocation) and `reused` (a parent computed
    earlier in the same run) apart. SIGTERM, SIGHUP and Ctrl-C remove the scratch clone and kill the suite's whole
    process group.
  - **Pass records:** a complete run with every commit PASS writes
    `<git-common-dir>/check-tdd/pass/<head-sha>.json` (`head, base, range, adapter, checker_version, checker_commit,
    date, commits, result, options`; the adapter is the one actually used, and the options include `first_parent`); a
    FAIL run removes that head's record. `check-tdd.py --has-pass <repo> <sha>` exits 0 if one exists and 1 if not, and
    runs nothing.
  - **Merge guard:** `.claude/hooks/require-tdd-pass.py` (PreToolUse, Bash) refuses `git merge` and `git pull` of a
    `feat/ fix/ tools/ perf/ chore/` branch unless a pass record exists for that exact sha, was made with the default
    options (not `--lenient-tests`, `--no-compat` or `--first-parent`, not a loosened `--batch-limit` or
    `--max-green-lines`), names the adapter the repo needs for the range, and has a base that covers the commits the
    merge brings in. Any name, sha or tag that is the tip of a guarded branch, local or remote, is guarded, so
    `git branch tmp feat/x; git merge tmp` is a merge of `feat/x`. A ref that is computed (`$( )`, backticks, or xargs
    input from something other than echo) is refused with "pass the ref explicitly". It follows wrapper words and their
    options, `bash -c`/`eval` strings, a command line piped, herestring-ed or heredoc-ed into a shell, `xargs git
    merge`, `git -C`, `--git-dir` and `cd dir &&`. `release/`, `integration/`, `docs/` and aborts are exempt. A file
    `<git-common-dir>/check-tdd/override/<sha>` lets one merge through and is reported; it is made only on the owner's
    explicit words. It fails open on an internal error. Out of scope, on purpose: git and shell aliases, `$'...'`
    strings and variable expansion of the subcommand or ref, cherry-pick, rebase, `reset --hard` and
    `fetch . x:main`, and hand-forged records or override files (the records are advisory and trust-based; forging
    one is a protocol breach to report). Register the hook in `.claude/settings.json` to enable it.
  - **Memory-cap hook:** `require-memcap.py` splits commands on `| ; &` only outside quotes, runs `$( )` and
    backtick substitutions (also inside double quotes) as commands, parses `bash -c`, `sh -c` and `eval` strings,
    `xargs` and `find -exec`, and skips wrapper options with values (`sudo -u X`, `timeout -s SIG N`, `env -u X`,
    `taskset`, `nice -n N`, `ionice -c N`, `chrt N`). A shell script run uncapped (`bash x.sh`, `./x.sh`) is refused,
    since heavy work hides in scripts; `bash -n` and other safe flags stay allowed, and there is no allowlist. A runtime
    is exempt only when a `systemd-run` wrapper in the same command carries `-p MemoryMax=...` or
    `--property=MemoryMax=...`; a description or any other text that mentions it does not count. A table of 166
    commands records the expected verdict for each.
  - **Verifier follow-ups (FR-2611-anvl-tooling-001).**
    - *RED weakening:* every open RED's pending tests must still exist **and still fail**. A later RED that turns one
      into a test that passes (`assertTrue(True)`) is refused. A later RED that changes a pending test's expectation but
      leaves it failing is allowed on purpose: the checker sees outcomes, not intent, a RED may correct a wrong
      expectation, and the test diff is what the reviewer reads. A RED that weakens a test that already passes is out of
      scope (it belongs to no open RED).
    - *Memory-cap hook:* `gradle`, `gradlew` and `./gradlew` are heavy (only `--version`, `-v`, `--help`, `--stop` and
      `--status` stay light: gradle's `-q`, `-p`, `-c` are not inline checks). A bare `make` is heavy, because it runs the
      default target, which builds; `make -n`, `make -q` and `make --version` stay allowed. `MemoryMax=0`, `infinity`, `max`
      and an empty value are not a cap (the last assignment wins, as in systemd). `env -S "node x.js"` and a command named by
      `$(which node)` / `` `command -v python3` `` are followed. STANDARDS section 8 lists the runtimes.
    - *Merge guard:* `printf` and `echo -e` escapes (`\n`, `\xHH`, octal) and `%s` / `%b` fill are decoded before the piped
      command line is read, so `printf 'git merge feat/x\n' | bash` is judged. `xargs -a FILE git merge` and `xargs git
      merge < FILE` are refused as computed refs. Running a script file (`bash m.sh`) is out of scope, on purpose: its
      content can be written by the same command line or changed after the check, so reading it proves nothing, and refusing
      every script run would refuse most work.
    - *Setup:* a missing `vendor/anvil` pin source now says how to fix it: copy `.git/modules` into the repo, or keep a
      checkout of anvil beside it as `../anvil`.
  - **Tests:** `scripts/tdd/test_check_tdd.py` (109 cases) builds tiny fixture repos with scripted commits;
    `.claude/hooks/test_require_tdd_pass.py` (50 cases) and `.claude/hooks/test_require_memcap.py` (21 cases) cover
    the hooks. Tooling only; no product code changed.

- **Schema and type-registry conformance corpus (FR-2610-anvl-001).** The type registry and AnvilSchema now have a
  native-owned corpus that a second implementation (the schema phase of anvil.js) must reproduce byte for byte. A
  versioned schema script (`anvil-schema-script 1`, specified in `conformance/FORMAT.md`) carries its own files (types,
  schema and data documents, with includes) and steps that load a registry from a document or its includes, find and
  resolve types, load a schema, validate documents and values (`skip_required`, `allow_unknown`) and read violations and
  rules back. `anvil-dump --schema-script <file>` prints the run (`anvil-schema-run 1`): every registry and schema
  diagnostic with its category, name and source, every type accessor, the whole effective rule tree of a schema, and for
  each validation the verdict and every violation with its code, field path, message and order. 559 generated scripts
  under `conformance/cases/schema/` (`conformance/seed/gen_schema.py`, scripts only; the runs are native's) cover the
  registry, includes, diagnostics, numeric bounds and kinds, strings, formats, blobs and tags, collections, nullable,
  options, whole data documents, and FlyWire-shaped and Rivet-shaped schemas. Hooked into `make check-conformance`,
  `update-conformance` and `check-dump-valgrind`; `make check-schema-script` runs the tool tests and `make
  check-schema-gen` proves the generator writes scripts only. No library or ABI change.

- **Builder conformance corpus (FR-2610-anvl-conformance-004).** The document builder now has a native-owned corpus that
  a second implementation (the `AnvilBuilder` of anvil.js) must reproduce byte for byte, like the writer corpus. A
  versioned builder script (`anvil-builder-script 1`, specified in `conformance/FORMAT.md`) reuses the writer script's
  quoting, `NULL`, number and input rules and adds handles (`let m = add ...`) for nodes and members, a second builder
  (`builder2`, `other`) for the foreign-handle error, and `emit` and `write` steps. `anvil-dump --builder-script <file>`
  prints the run (`anvil-builder-run 1`): every failed call with its error code, every `find` result, the exact bytes of
  every `emit` and `write`, and the final status; `--emit-dir <dir>` also writes each emitted document for the
  round-trip check. 915 generated scripts under `conformance/cases/builder/` (`conformance/seed/gen_builder.py`, scripts
  only; the runs are native's) cover every call, every value kind, nesting to and past the depth limit
  (`ANVIL_WRITER_ERR_DEPTH_EXCEEDED`), module and member attributes, include ordering, bases (valid, non-object,
  unattached, missing), every error path, and King & Crucible and FlyWire shaped documents. Wired into
  `make check-conformance`, `update-conformance` and `check-dump-valgrind`, with `check-builder-script` (tool tests),
  `check-builder-gen` and `check-builder-roundtrip` (every successful emit loads through the native reader; 1 known
  entry, `conformance/builder-roundtrip-known.txt`, tracked through a `.gitignore` exception). No library, ABI or builder behaviour change. The script lexer
  of `anvil-dump` moved into a shared file (`tools/script-common.c`) with no change to the writer mode.

- **AnvilScript parser completion plan (design only; nothing implemented).** `notes/plan-2610-anvilscript-parser.md`
  gives the complete grammar with an AST node kind per production, a versioned and additive-only AST contract for the
  compiler (kinds, fields, spans, ownership, bounds), the places where the four AnvilScript design notes are outdated
  or contradict each other with a resolution for each, a native-owned AST corpus with a canonical dump and a fuzzing
  design, the specific 51xx error codes, and 26 small tickets in order (the six open parser tickets plus
  FR-2610-anvl-asl-003 to 020 and SR-2610-anvl-asl-002 and 003) in three milestones. It lists 13 decisions the owner
  has to make. No code and no design note changed.

### Changed

- **Site: Node.js and WebAssembly marked Unsupported (owner request, 2026-10-31).** Every Node.js and WebAssembly entry
  on the site (Bindings guide table, the two section intros and the feature table, download page "Previous builds" and
  previous-releases links, home page, sandbox, footers) now carries `*` and the word Unsupported, with one footnote:
  frozen at v0.11.0-rc, no longer updated, replaced by anvil.js; the v0.11.0-rc downloads stay available. No download
  link or file changed. Deployed.

- Conformance: the builder corpus gains 23 scripts (cycles, missing bases with and without includes, foreign members)
  and `check-builder-roundtrip` now satisfies an include with a file that defines the bases the document does not
  declare, so its known list is down to the one absolute-path harness limit. Dumps changed: the builder cases
  `bases/missing_target`, `replaced`, `replaced_back_to_valid`, `target_is_self`,
  `target_nested_non_object_not_checked` (renamed `target_only_nested_missing`: it is now refused with MISSING_BASE), `unattached_member_missing_target`, `find/then_set_base`,
  `lifecycle/error_message_19` and `_20`, and the writer case `lifecycle/error_message_all` (codes 19 and 20 were
  `unknown error`); no reader dump changed. `conformance/drift-tables.txt` has the two codes. `bases/replaced_back_to_valid` now declares its target, so its second `emit` succeeds. Scripts edited:
  `scripts/check-builder-roundtrip.sh` (the include harness) and `scripts/release/check-js-package.sh`, which excludes
  `cases/builder` from the reader corpus count and takes the expected count from the core tag's own corpus instead of a
  hard-coded 1867.

- **Site updated for v0.12.1-rc (technical writer).** The download page now highlights v0.12.1-rc and links v0.12.0-rc and
  the older releases. anvil.js is described as reader and writer (named ES-module imports, `lastError()` with `code` and
  `name`, the two documented writer differences), with the builder, types and schema still to come. The four new tarballs,
  the cumulative `SHA256SUMS` (18 lines) and `SHA256SUMS-v0.12.1-rc` were added and every earlier file kept. The Bindings
  guide's anvil.js section covers the writer, and the public changelog gained the v0.12.1-rc entry. The licence stays
  described as in progress.

### Fixed

- **A root file that cannot be read now reports its specific error (BR-2610-anvl-io-001).** `anvil_load` of a missing or
  unreadable file returned category `ANVIL_ERR_IO` with an empty message and no recorded error (code 0). It now records
  the specific code and `anvil_error_get_message` returns its message: `ANVL_ERR_IO_FILE_NOT_FOUND` ("IO file not found")
  for a name that does not exist, `ANVL_ERR_IO_FILE_READ` for a directory, a file that cannot be opened for reading
  (permissions) or a failed read, and `ANVL_ERR_IO_INVALID_PATH` for a NULL or empty path. The category stays
  `ANVIL_ERR_IO`; no code and no ABI is added. Side effect: an `include` that names a directory used to load as an empty
  document and is now an include error, like any unreadable include.
- **An include cycle through a bare root file name is found (BR-2610-anvl-004).** `anvil_load("a.anvl")` where `a.anvl`
  and `b.anvl` include each other, or a file that includes itself, returned status ok, because the root kept its name as
  given while its includer composed `./a.anvl`, and the cycle check compared the exact strings (the repeat was then
  merged as a "diamond" by its content). A document is now identified by its normalised path (`.` components and
  repeated slashes removed, `name/..` cancelled; textual, symbolic links are not followed), so `a.anvl`, `./a.anvl`,
  `.//a.anvl` and `d/../a.anvl` are one document and the load fails with `ANVL_ERR_INCLUDE_CYCLIC` (4206), as it
  already did for `./a.anvl` and `dir/a.anvl`. Behaviour change: an include spelled with `./` or `..` that loops back
  was accepted before and is a cycle error now (`coverage/includes/self_dot`, `mutual_dot_a` and `mutual_dot_b` dumps
  changed). The printed document paths do not change. Include-graph speed is unchanged (the normal form is a pointer
  into the composed path in the usual case; no allocation). No ABI change.
- **`integer := true` rejects an overflowed decimal or exponent literal (BR-2610-anvl-schema-004).** A value such as
  `1e400` (a float literal beyond double range, which has no finite value and so is not a whole number) passed the
  integer rule; it now fails with `ANVIL_SCHEMA_ERR_VALIDATION_TYPE_MISMATCH` ("value must be an integer"), like
  `2.5`. A digits-only literal past int64 (`99999999999999999999`) is whole and still passes. Combined with `min` and
  `max`, an overflowed float reports both the integer and the range violation. No ABI change.
- **`anvil_type_registry_load_from_includes` includes the root document's own `@[types]` (BR-2610-anvl-schema-005).** The
  header said a definition closer to `doc` overrides a deeper one, but the walk visited only the includes, so a root
  that itself carried `@[types]` (for example a types file that includes a base types file) contributed nothing. The
  root's own definitions are now merged last, so they win over every included one; a name declared in both is the usual
  `NAME_COLLISION` diagnostic, with the root's definition used. A root without `@[types]` is unchanged, and no consumer
  document of FlyWire or Rivet carries `@[types]` on the document it loads from. The header comment now says so. No ABI
  change.

- **The builder refuses the bases the reader would refuse (BR-2610-anvl-writer-004).** A base that loops back (a
  statement based on itself, `a` on `b` on `a`, `a` -> `b` -> `c` -> `a`) now fails `anvil_builder_write` and
  `anvil_builder_emit` with the new `ANVIL_WRITER_ERR_INHERITANCE_CYCLE` (19), whether or not an include exists. A base
  that names no top-level statement fails with the new `ANVIL_WRITER_ERR_MISSING_BASE` (20) when the builder holds no
  `include`; with any include (added before or after) it is accepted as before, because the included file may declare
  it. Both were emitted before and rejected on load (the reader's 4050 and 4051). The check runs after the non-object base
  check (`INHERITANCE_REQUIRES_OBJECT`) of BR-2610-anvl-writer-002, across every member the builder created. The two
  codes are appended to `anvil_writer_err_code` (existing values unchanged); the 165 exported symbols are unchanged.
  Bindings that mirror the writer codes (anvil.js `WriterErrorCode`, py, net) need the two new values.
- **A member handle from another builder is refused (BR-2610-anvl-writer-005).** `anvil_builder_set_base`,
  `anvil_builder_member_attribute` and `anvil_builder_member_attribute_string` now fail with
  `ANVIL_WRITER_ERR_INVALID_ARGUMENT` for a member of another builder (before the dialect check), as node handles
  already were. They used to edit the other builder's member.
- **The builder's base checks are linear (BR-2610-anvl-writer-004).** `emit` and `write` resolve each base once through one
  name table and find cycles with an iterative three-colour walk, so a chain of 100000 members neither recurses nor is
  quadratic. Time to `anvil_builder_emit`, native subject (this branch) vs native v0.12.1-rc (d10c9df), ms, lower is
  faster: 4000 members with bases 1.9 vs 17.1; 20000 with bases 12.6 vs 533.8; 2000 with bases declared later 0.8 vs 12.7;
  5000 later 2.2 vs 78.4; chains of 1000: 0.22 vs 1.18, 3000: 0.70 vs 9.17, 10000: 2.6 vs 97.7, 100000: 38 vs 40441.
  The `parse_validate` bench is unchanged (ratios 0.992x to 1.001x, time, lower is faster).

---

## [v0.12.1-rc] — (2026-10-30)

A patch release: every public header is now safe to include from C++ (`extern "C"` guards, with a `check-cxx` gate), the writer refuses an `include` after a module attribute and the builder emits includes first, the AnvilScript body parser has a depth limit, and the native writer corpus ships for second implementations. Every artifact is built from this tag and reports `0.12.1-rc+<BUILD>`.

### Changed

- **Site updated for v0.12.0-rc (technical writer).** The anvldata.com download page now highlights v0.12.0-rc and adds
  anvil.js (reader only) as the JavaScript package, with anvil-node and anvil-wasm labelled frozen at v0.11.0-rc and
  still downloadable. The four new tarballs, `SHA256SUMS` (cumulative, 14 lines) and `SHA256SUMS-v0.12.0-rc` were added
  and every earlier file kept. The site copy of the language reference was brought up to date with `docs/`
  (block form and `$ident`, attribute values as scalars, the specific error-code table), the Bindings guide gained an
  anvil.js section, and the public changelog gained the v0.12.0-rc entry. The licence is described as in progress.

### Added

- **Writer conformance corpus (FR-2610-anvl-conformance-003).** The native writer now has a native-owned corpus of
  output bytes that a second implementation (anvil.js) must reproduce exactly. A small versioned line format, the
  writer script (`anvil-writer-script 1`, specified in `conformance/FORMAT.md`), names one writer call per line with
  literal arguments (any byte sequence through `\xHH` escapes, null pointers, IEEE bits for doubles). `anvil-dump
  --writer-script <file>` runs a script through the native writer and prints the run (`anvil-writer-run 1`): every
  failed call with its error code and the call text, and the exact output bytes with their length; `--writer-output`
  prints the raw output. `conformance/cases/writer/` holds 759 generated scripts (`seed/gen_writer.py` writes the scripts; the
  expected runs are native's) covering every call, every value kind, escapes, integer and float edges, deep
  nesting, attributes, includes, AMP and every error code the flat writer can return, plus King and Crucible
  envelopes and responses. `make check-conformance` checks them, and the new `make check-writer-roundtrip` checks
  that every successful output loads through the reader. No library, header or ABI change; no writer behaviour change.

- **Writer corpus: native owns the expected runs (SR-2610-anvl-conformance-001).** `seed/gen_writer.py` now writes the
  writer scripts only; every expected run (`.wscript.dump`) is native's, written by `make update-conformance` like the
  reader dumps (no dump changed). The generator's layout model remains as a cross-check (`--check-model`, run by the new
  `make check-writer-gen`, part of `check-conformance`). `conformance/FORMAT.md` now specifies the writer-script
  tool's input rules that a port would otherwise guess: the decimal and bit forms of `double` (and that an overflowing
  decimal fails at the writer), the `int` sign and leading-zero rules, CRLF, a last line without a newline, and the
  exact header line. Twenty new tool-test scripts pin them.

### Fixed

- **Writer output now always satisfies the reader's header order (BR-2610-anvl-writer-003).** The reader requires
  every `include` before the module attributes (else 4201 `ANVL_ERR_INCLUDE_NOT_FIRST`), but the writer accepted a
  module attribute followed by an `include` and wrote text the reader then rejected. `anvil_writer_include` now fails
  with `ANVIL_WRITER_ERR_STATE` after a module attribute, like every other call made out of order; call it first. The
  builder keeps its order-free model: `anvil_builder_emit` writes all includes before the module attributes, in
  whatever order they were added, so a builder document that mixed them now loads. No signature, symbol or error code
  changes. Writer-script corpus: `attributes/include_and_attrs` now writes the include first, and new cases cover the
  refusal.

- **AnvilScript body parser: nesting-depth limit (BR-2610-anvl-asl-001).** Deeply nested parentheses or prefix unary
  operators (`((((…x…))))`, `-----x`) recursed without bound and could overflow the C stack. The parser now counts
  nesting (each `(` group and each prefix operator is one level, sharing one budget) and, past
  `ASL_MAX_NESTING_DEPTH` (256), fails the parse cleanly with the new, specific `ANVL_ERR_ASL_NESTING_TOO_DEEP`
  (5106, "ASL expression nesting too deep"). 500000-deep input now returns the error. Only builds with `WITH_ASL=1`
  are affected; the default build parses no AnvilScript body, and its only visible difference is the new code in
  `errors.h`, the error name tables and the drift tables.
### Fixed (C++ consumers can link the public headers, BR-2610-anvl-003) -- no ABI change

- **The public headers now have `extern "C"` guards.** Only `anvil_vtable.h` had one, so a C++ program that
  included `anvil_flat.h`, `anvil_writer.h`, `anvil_builder.h`, `anvil_schema.h` or `anvil_type_registry.h`
  compiled but failed to link (`undefined reference to anvil_load_buffer(char const*, unsigned long)`). Every
  shipped `anvil_*.h` header now carries the guard. The C ABI, the exported symbols (`make check-exports`) and
  the library binaries' behaviour are unchanged.
- **New gate `make check-cxx`** (`scripts/check-cxx.sh`, probes in `test/infra/cxx/`). For each shipped header
  it builds a program that includes only that header and calls what it declares, with `g++` (and `clang++` when
  installed) at C++11 and C++17 under `-Wall -Wextra -pedantic -Werror`, links it against `libanvil.so` and
  `libanvil.a`, and runs it; one more program includes all the headers together. New headers are found by glob
  and fail the gate until they get a probe. The core packaging and the staged-release verification run it too.

---

## [v0.12.0-rc] — (2026-10-30)

A minor bump: the grammar is now consistent (duplicate keys are errors everywhere, a base must be an object,
keywords are refused as names, specific error codes), attribute values are scalars, the builder refuses a
non-object base, and `$ident` resolves to a block-form statement. Every artifact is built from this tag and
reports `0.12.0-rc+<BUILD>`. This is also the first release of anvil.js.

### Changed (attribute values are scalars; builder checks bases, BR-2610-anvl-parser-007, BR-2610-anvl-writer-002) -- BEHAVIOUR CHANGE

- **Behaviour change: an attribute value must be a scalar.** Any attribute value starting with `[`, `(` or `{`
  is `ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE` (2006), reported at the value, wherever a `,` or `]` falls. Before,
  the reader cut the value at the first `,` or `]`, so `@[k={a}]` and `@[k=(1)]` loaded as bare text while `@[k=[x]]`,
  `@[k=[1,2]]` and `@[k={a:=1,b:=2}]` were 2006. Scalars are never required to be quoted: `@[status=done]`, `@[n=5]`
  and `@[on=true]` are valid, as are quoted strings holding brackets. A `$` reference stays 2009. **A blob is
  not an attribute value either**: a value starting with a backtick or `@` (`@[a=@t`z`]`, `@[a=`z`]`) is now 2006
  (it used to load). Attributes are small metadata; a blob belongs in the statement's value. The 2006 message now reads "Attribute values must be scalars (bare or quoted), not an
  array, tuple, object or blob". Applies to statement and module attributes.
- **The writer and builder refuse the same values.** `anvil_writer_attribute`, `anvil_builder_attribute` and
  `anvil_builder_member_attribute` return `ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE` for a value starting with `[`,
  `(` or `{`; also for a blob value (backtick or `@`); `..._attribute_string` is unaffected (its text is quoted). No new writer code.
- **Behaviour change: the builder refuses a same-document non-object base at write/emit.** `anvil_builder_write` and
  `anvil_builder_emit` look each member's base up among the top-level members and fail with
  `ANVIL_WRITER_ERR_INHERITANCE_REQUIRES_OBJECT` when it names a scalar, string, array, tuple or other non-object
  (the reader's 4020). `anvil_builder_set_base` is unchanged (a base can be added after the member that derives from
  it). A base the builder does not hold, such as one from an include, is accepted and left to the reader. The builder
  never writes the block form `ident { ... }`, an anonymous read-only block that cannot be a base (reader 4052), so it
  cannot name one. The check covers every member the builder created, including members never attached to the tree.
- Conformance corpus: 9 dumps changed message text only, 6 changed from `ok` to 2006 (3 in place: an object value and two
  blob values; 3 renamed to drop `_ok`: a tagged blob, a balanced object, a balanced tuple), 1 resolver dump changed
  `resolved=0` to `resolved=1`, 44 cases added (1,823 to 1,867 in all).
  Property RT14 now covers attribute values and scalar bases.
- **Behaviour change: a `$ident` reference to a block-form statement resolves** (BR-2610-anvl-resolver-001). `a { x := 1; }; b := $a;`
  used to leave `b` unresolved, silently; it now resolves to `a`'s object value, as `a := { x := 1; };` always did, also
  through a chain (`c := $b`) and from inside an object. A block is read-only, so using one as a base is still 4052;
  a reference is a read. Nothing else depended on the old behaviour.

### Fixed (docs)

- **Language reference: block statements and attribute values.** The reference no longer says `ident { ... };` and `ident := { ... };` are the same statement. The block form is an anonymous, read-only block that cannot be inherited (using one as a base is 4052); the assignment form is an ordinary statement and the only one that can be a base. Attribute values are stated as `null`, bool, number, quoted string or bare word, with quoting never required.

### Changed (grammar consistency, BR-2610-anvl-parser-005) -- BEHAVIOUR CHANGE

- **Behaviour change: duplicate keys are errors everywhere.** A repeated object field is now
  `ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT` (4001) and a repeated attribute key (statement-level, or across the
  module attribute blocks) is `ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY` (4013). Both were silently kept; both are
  reported at the repeated name, in source order, as the document is parsed (category `ANVIL_ERR_SYNTAX`, or
  `ANVIL_ERR_HEADER` for module attributes). A repeated top-level name stays 4053. An override of an *inherited*
  field is still fine. This reverses the keep-repeated-names behaviour the bindings mirrored.
- **Behaviour change: a non-object base is an error.** `derived : base` where `base` is a scalar, string, array,
  tuple, blob, bare word, `$` reference or function used to load and merge nothing; it is now
  `ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT` (4020), found when the document is resolved (category
  `ANVIL_ERR_RESOLVE`), at the base name in the deriving statement. (`derived : base := 5;` was already 4020, at parse time.)
- **Behaviour change: some errors report a more specific code** (same inputs rejected, same place, new code):
  second `#!` after a leading one is 2004 (it was 2005; a `#!` that is not on the first line with none before it stays
  2005); `@[...]` after a statement is 3015 (was 2001); `include` after the header is 4201 (was 4003 in the body,
  3100 after module attributes), reported where the keyword starts; `@[]` is 2008 (was 2007); an invalid attribute
  key is 4012 (was 2007, which no input produces now); two attribute keys with no comma is 3014 (was 3100); an
  array, tuple or object cut short as an attribute value is 2006 (was 2007/2002); `@` that does not open `@[` is 4011
  (was 2001/2002); `(1,,2)` and `(,1)` are 4007 (was 2003); in an object body, a comma before `}` is 3004 (was 4017 or
  2001), a missing key is 3001 and a token that cannot be a key is 4002 (both were 2001); an unexpected control
  character where a token belongs is 5001 (was 2001, 2002 or 2003). 58 conformance dumps changed for these reasons, 3 more for the keyword attribute keys.
- **Behaviour change: a keyword or reserved word is refused as an attribute key** (`ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD`,
  4004; owner decision), for statement and module attributes. Statement names and object fields, at every depth, were
  already refused (4003). The writer and builder refuse the same names (`ANVIL_WRITER_ERR_RESERVED_WORD`) in all three places.
- Not enforced, and reserved: 4015 (a block and a name repeated at top level is 4053, as the two forms are the same
  statement), 4203 (includes have no aliases). 3011, 4005 and 3016 fit no input that gets a generic code
  (empty array is 4009, a one-element tuple 3013, a missing `:=` 2002).
- **The writer and the builder reject what the reader now rejects** (behaviour change): a field name repeated in one object
  at any depth is `ANVIL_WRITER_ERR_DUPLICATE_FIELD`, and an attribute key repeated on one statement or in the module
  header is `ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY` (both new, appended to `anvil_writer_err_code`, so existing values
  keep their numbers). A repeated top-level name stays `ANVIL_WRITER_ERR_DUPLICATE_NAME`. A generated sweep of 4,000 writer
  and 4,000 builder documents checks that everything they accept loads.
- 122 new conformance cases (the new errors, their legal neighbours, and fragment `@2`, which reads as the bare
  word `2`).

### Changed (documentation: grammar consistency)

- **The language reference states the grammar-consistency rules** (§3, §5, §6, §7), with the specific error codes
  now reported, the codes that stay reserved and unreported, and the writer and builder codes
  `ANVIL_WRITER_ERR_DUPLICATE_FIELD` (17) and `ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY` (18) (§12, §13). Each rule was
  checked against `anvil-dump`. The public site copies follow when v0.12.0-rc ships.

### Fixed (downloads)

- **`SHA256SUMS` is cumulative.** It lists every published tarball, v0.11.0-rc first, then v0.10.0-rc, so pins on earlier releases still verify against it. `SHA256SUMS-v0.10.0-rc` stays and `SHA256SUMS-v0.11.0-rc` is added, so each version also has its own file. No tarball changed. `/download` words this.
- **Previous release candidates stay downloadable at their URLs.** The v0.10.0-rc tarballs removed by the
  v0.11.0-rc deploy are restored, byte-identical, with `SHA256SUMS-v0.10.0-rc`, because consumers pin them
  (FlyWire installs `anvil-node` and `anvil-wasm` straight from these URLs). `/download` links them under
  "Previous release". Older release files are never removed.

### Added (conformance format and corpus gaps, FR-2610-anvl-conformance-002)

- **`conformance/FORMAT.md` now specifies every rule a port needs, with no change to any dump** (the format
  stays version 1; the 1,165 earlier dumps are byte-identical): whether the `dialect` line appears on an error
  dump and what `dialect ERROR` means; the exact rules for integer and float overflow, with boundary examples
  (`-9223372036854775809`, `1.7976931348623159e308`, the rounding midpoint just above the largest double);
  the token grammar that decides what is a number; string escape resolution; how lines and columns are counted
  (bytes, only `\n` breaks a line); how include paths are formed and printed, that a document's identity is its
  bytes, and the exact pre-order walk; the limits native has; and the `--batch` / `@@ <path>` protocol, moved in
  from the fuzz README.
- **536 new conformance cases** (`conformance/cases/coverage/`, 1,701 in all): the include graph (missing and
  nested-missing includes, failing included documents, self and mutual includes, byte-identical copies, the
  walk order, paths at the 1024-byte limit), nesting up to 400 levels, error columns after multibyte
  characters, tabs, invalid UTF-8, a BOM and CR line ends, 80 string-escape cases (`\t` in every position),
  about 140 number cases at every overflow boundary, shebang forms, and the remaining reachable error
  codes. The corpus now reaches 41 of the 106 error codes; `notes/conformance-error-coverage.md` lists each
  other code and why no input can produce it.
- `check-conformance` sorts file names in the C locale, so its orphan-dump check no longer depends on the
  locale.

### Added (parity tooling for the pure-JS reader, FR-2610-anvl-conformance-001)

- **`anvil-dump`** (`make anvil-dump`, `tools/anvil-dump.c`) prints a canonical, deterministic description of
  what native parsed: the dialect, every statement and value with its source span, text, decoded value,
  `numericKind`, number bits, blob tag and bytes, attributes (raw and decoded), includes and how they
  resolved, module attributes, and every error with its code, name, category, message, line and column. It
  reads a file, stdin, a value fragment (`--fragment`) or a list of files (`--batch`). The format is
  versioned and documented in `conformance/FORMAT.md`.
- **A native-owned conformance corpus**, `conformance/cases/`: 1,165 inputs (every `test/fixtures` file, the
  inline inputs of the unit tests, and generated number, string, blob, attribute, empty/one-element, statement,
  include and error cases) with native's expected dump beside each. `make check-conformance` regenerates every
  dump and fails on any difference, a missing dump or a stale copy of a fixture; `make update-conformance`
  rewrites them alongside a deliberate native change.
- **A differential fuzz harness**, `conformance/fuzz/fuzz.py`: a grammar-aware generator and a byte-level
  mutator over the corpus, a driver that runs two dump executables and reports the first difference minimised.
  Its memory is bounded (a sliding window of batches, capped child memory and output, capped case size and depth; `make fuzz-memory-test` runs 200,000 cases under a 1 GiB limit). `make fuzz-prove` shows it can fail: native against itself finds nothing, an altered scratch build is found
  and `check-conformance` goes red on it.
- **Drift tables**, `conformance/drift-tables.txt`, generated from `include/*.h` (every enum, the keywords and
  grammar tokens, the format names); `make check-conformance` fails when they are stale.
- Library: two hidden accessors in `include/internal/flat_internal.h` give the dump tool the structures behind
  an `anvil_document`. Not public, not exported.

### Changed (site)

- Deployed v0.11.0-rc to anvldata.com on 2026-10-30 from main `234fbe4` (Worker version `5cfca12f-436b-47fa-8888-e2fea6143fa8`). Live checks: pages, docs copies, `version.js` (`0.11.0-rc`), the five tarballs against the live `SHA256SUMS`; the v0.10.0-rc tarballs now return 404.

### Changed (site)

- Site publishes v0.11.0-rc: new downloads and `SHA256SUMS`, `version.js`, the download page (browser bundle usage), the site copies of the language reference, types reference and schema docs (number grammar, fail-closed `UNRESOLVED_TYPE`), the Bindings Guide (`numericKind`, `asNumber()`, `asBigInt()`, exact BigInt reads, `5.` errors, `anvil.browser.js`, `ready({ wasmUrl | locateFile })`, service-worker precache, `UNRESOLVED_TYPE`) and the public changelog entry.

---

## [v0.11.0-rc] — (2026-10-29)

A minor bump: the number grammar and fail-closed schema validation change behaviour. Parse and validate
speed are back to v0.10.0-rc parity or better. Every artifact is built from this tag and reports
`0.11.0-rc+<BUILD>`.

### Fixed (validating float values, BR-2610-anvl-parser-004 follow-up)

- Validating a document with float values was still 1.02-1.03x slower than v0.10.0-rc through
  anvil.wasm. A number written with an unsigned exponent (`2000.5e0`) is now a number rather than a
  bare word (FR-2610-anvl-parser-002), so a `min`, `max` or `integer` rule reads its double with
  `strtod` on every validate. `anvil_value_get_numeric` now converts a decimal literal of up to 15
  significant digits and a power of ten within 22 with one exact multiply or divide (Clinger's fast
  path) and keeps `strtod` for everything else, so the result is bit-identical. The fast path is
  compiled out where `FLT_EVAL_METHOD` is not 0 (x87, whose double rounding differs from `strtod` in
  the last bit for some literals) and declines when the rounding mode is not round-to-nearest.
  `make check-numeric-fastpath` reruns the edge cases, a 20M-literal fuzz and the x87 and
  rounding-mode gates against `strtod`. No behaviour or public ABI change. `bench/parse_validate.c` gains a `validate_small` workload (a 4-field schema, a
  document with an exponent float, validated in a tight loop).

### Fixed (parse and validate slowdown since v0.10.0-rc, BR-2610-anvl-parser-004)

- Parsing was 1.05-1.14x and validation about 1.03-1.06x slower than v0.10.0-rc. The cause was the
  AnvilScript function value: its 40-byte member grew the internal `anvl_value_t` union from 64 to
  72 bytes, so every value in every document, AnvilScript or not, was no longer one cache line.
  The member is now 32 bytes (the body span is two pointers, read through `anvl_function_body`),
  `anvl_value_t` is 64 bytes again, and a `_Static_assert` keeps it there. No behaviour or public
  ABI change. Added `bench/parse_validate.c` and `bench/compare.sh`, a per-commit interleaved,
  CPU-pinned benchmark of parse (floats, integers, a mixed message) and schema validate.

### Changed (schema validation fails closed, BR-2610-anvl-schema-002)
- **Behaviour change: a field whose `type` can't be resolved no longer accepts anything.** Loading
  such a schema still succeeds and still reports `ANVIL_SCHEMA_DIAG_UNKNOWN_TYPE`, but
  `anvil_schema_validate` and `anvil_schema_validate_value` now report a violation for every
  *present* value of that field, however it is nested (top-level, a `fields` member, an array
  `items` rule), with the new category `ANVIL_SCHEMA_ERR_VALIDATION_UNRESOLVED_TYPE` (appended to
  `anvil_schema_err_code`; existing values unchanged). An explicit `null` fails too, even with
  `nullable := true`, and `skip_required` / `allow_unknown` do not excuse it. An *absent* unresolved
  field is not a violation (nothing was accepted through it), unless it is `required` and
  `skip_required` is off, which reports REQUIRED as before. A schema that used to validate a
  document through a misspelled type name can now reject that document. There is no strict-load
  option. Bindings mirror the new category at their next vendor bump.

### Released (v0.10.0-rc live check)
- **The live check of `v0.10.0-rc` passed (2026-10-29).** All five tarballs downloaded fresh from
  `https://anvldata.com/assets/downloads/` match the live `SHA256SUMS` (which equals the staged copy).
  The grammar and version checks pass on core, node, wasm, py and net (`0.10.0-rc+284`). `npm install`
  of the live node and wasm URLs in an empty directory works, and `Schema` is a function.
  SR-2610-anvl-distribution-001, BR-2610-anvl-distribution-001 and SR-2609-anvl-distribution-001
  are resolved; SR-2609 closes with the owner's OK, the Linux-x64-only native scope being a
  recorded, deliberate deferral.

### Deployed (site, v0.10.0-rc)
- **anvldata.com now serves `v0.10.0-rc`.** Deployed 2026-10-29 from `main` at `0f9d333` (Worker version `a2a9de8a-1b29-4897-8f0d-71bfb2afde83`). The five `v0.10.0-rc` tarballs match the live `SHA256SUMS`; the old `v0.8.0-rc` tarball URLs now return 404.

### Changed (documentation, number grammar and fail-closed validation)
- `docs/language-reference.md` §4 now states the number grammar (optional exponent sign, `5.` and `1e` rejected, boundary rule, quote `"1e5"` to keep it text; was "sign required"). `docs/schema/README.md` and `docs/types-reference.md` now describe `ANVIL_SCHEMA_ERR_VALIDATION_UNRESOLVED_TYPE` and the fail-closed handling of an unresolved `type`. Internal docs only; the site copies follow the next release.

### Changed (number grammar, FR-2610-anvl-parser-002)

- **A bare word such as `1e3` now reads as a number.** The exponent sign is optional: `1e3`, `1E3`,
  `1e+3`, `1e-3`, `-1e3` and `1.5e10` are all `NUMERIC` with their exact text. Before, `1e3` was a
  bare word (and `1e308` failed a `Numeric` type check as a type mismatch). A value that was written
  as the bare word `1e5` now reads as a number; quote it (`"1e5"`) to keep it text.
- **`5.` is now a parse error.** A decimal point must be followed by at least one digit. `5.`, `-5.`
  and `5.e3` are rejected with `ANVL_ERR_PARSER_INVALID_NUMBER`; `1e`, `1e+` and `1e-` with
  `ANVL_ERR_PARSER_INVALID_EXPONENT`. Digit-led bare words such as `007x`, `1ex`, `1.5.5` and
  `09-02-2026` are unaffected. The error is reported at the start of the number, and it applies at every depth: top-level values, array, tuple and object members, value fragments and AnvilScript parameter defaults. (A malformed number is never read as a bare literal.)
- The writer follows: `numeric()` (and the builder) accepts an unsigned exponent (`1e5`), still
  emits the canonical signed form for doubles (`1e+20`), and `bare()` now rejects `1e5` (it would
  read back as a number) and `1e`/`5.e3` (the reader errors on them). A bare `1ex` or `1e3x` is
  still accepted. Attribute values decode through the same scanner, so `@[a=1e3]` is `NUMERIC`
  and `@[a=5.]` stays `BARE` raw text.

### Changed (documentation and site, v0.10.0-rc)
- **Docs and site refreshed for `v0.10.0-rc`.** `docs/schema/README.md` now covers what AnvilSchema
  does today (FR-2610-anvl-schema-001..005, FR-2610-anvl-types-001..005, BR-2610-anvl-nul-001,
  BR-2610-anvl-registry-001): nested shapes, `nullable`/`integer`/`format`/`Blob` with `tag`,
  `anvil_schema_validate_value`, diagnostics, introspection, extension keys, exact bounds, NUL and
  thread-safety guarantees. `docs/language-reference.md` §5 states the attribute whitespace rule
  (BR-2610-anvl-attr-001), and the schema and types docs state the strict RFC 3339
  `iso8601_datetime` profile. Site copies updated in step with their `docs/` originals.
- **Site downloads are the `v0.10.0-rc` artifacts**, byte for byte, with `SHA256SUMS`. The
  `0.8.0-rc` files are removed. `download.html`, `version.js` and the page footers say
  `0.10.0-rc`. The Bindings guide is rewritten for the release (types and schema, attributes, writer
  and builder, WebAssembly's in-memory filesystem, layouts, the version string) and the site gains
  a public Changelog page (`site/assets/docs/changelog.md`). The site's language reference no longer links `dialect-ownership-matrix.md`, which is internal. Not yet deployed.

### Changed (process)
- **Tickets moved to Rivet.** As of the 2026-10-26 freeze, every anvil and anvil.java ticket lives in
  Rivet; `BR/`, `FR/` and `SR/` are frozen history (a README notice in each folder says so). The
  agent instruction files say the same.
- **The ANVL team is one session with sub-agents** (2026-10-29). The ANVL Principal Engineer
  (formerly the ANVL Engineer) leads and decides on every ANVL ticket, core and bindings. Eight
  roles are now sub-agent definitions in `.claude/agents/anvl-*.md`:
  - Core Engineer, Bindings Engineer;
  - AnvilScript Language Engineer, AnvilScript Runtime Engineer;
  - Verification Engineer (new: an independent check of every branch before it merges);
  - Release Engineer, Technical Writer, Triage Analyst.

  The shared rules they all follow (TDD, Rivet, finish rules, design principles, public-text
  scrub) are in `agents/STANDARDS.md`, and the team's operating model is in `agents/README.md`.
  Owner approvals reach a sub-agent as an `AUTHORIZED: <action>` line in its task. The open
  release and docs work moved from `agents/ANVL-RELEASE.agent.md` and
  `agents/ANVL-DOCUMENTOR.agent.md` to `agents/assignments/`. The docs assignment gained one item:
  stating the RFC 3339 profile of `iso8601_datetime`.

### Added (AnvilScript, behind `WITH_ASL=1`; off by default)
- **AnvilScript parser branch brought up to date with `main`** (`SR-2610-anvl-asl-001`). The
  `#!asl` signature parser (function declarations, parameters, defaults, parameter arrays) and the
  body/AST parser (`var`, `return`, assignment, binary and unary operators, grouping) now build
  on the current thread-safe loader, the hidden-visibility exports and the NUL-safe text model.
  Default builds are unchanged: with `WITH_ASL=0` a `#!asl` document is still rejected with
  `ANVL_ERR_HEADER_ASL_NOT_SUPPORTED`, and `anvil_is_script_enabled()` (flat API and
  `Anvil.is_script_enabled`, appended last in the vtable) reports which way the library was built.
  The load stress behind `make check-tsan` gained an `asl` mode that runs only with `WITH_ASL=1`.
  Tests: `ASL01`-`ASL19`, `ASLAST01`-`ASLAST11`, `ANV66`/`ANV67`.

### Added (planning)
- **AnvilScript runtime: bytecode VM committed** (`FR-2610-anvl-asl-runtime-001`). The
  tree-walk-vs-bytecode question in `notes/anvilscript-design.md` was tentative and is now decided:
  bytecode, with the AST staying the canonical IR. The FR scopes the compiler, the VM, host
  callback registration (Design Thread #3) and `import` with the `c:` resolver (Design Thread #1),
  in six TDD slices. It pulls Threads #1 and #3 forward because embedding AnvilScript in a host
  application such as Outpost needs both. The compiler+VM ships as an add-on behind the existing
  `WITH_ASL` flag, in the same library, with its own vtable. Plan only; nothing implemented yet.

---

## [v0.10.0-rc] — (2026-10-26)

First release cut by the release tooling: every artifact is built from this tag, reports
`0.10.0-rc+<BUILD>` (`BUILD` = the tag's commit count, computed once), and is gated on the packaged
file, not the build tree (`scripts/release/`: grammar and version, exports, install, README and the
FlyWire guard). Supersedes the `0.8.0-rc` downloads, which predate the `import` -> `include` rename
(`BR-2610-anvl-distribution-001`).

### Added
- **All five bindings re-pinned to native `main` (`e089837`) and given a decoded attribute accessor**
  (`SR-2610-anvl-vendor-bump-002`): `decodedValue` in `anvil.node`/`anvil.wasm`, `decoded_value` in `anvil.py`,
  `DecodedValue` in `anvil.net`, `getDecodedValue()` in `anvil.java`, next to the unchanged raw `value`
  (`status="done"` is `done`; a flag is null/None). The `Attribute` vtable's appended member is mirrored where it is read.
  The identical-content workarounds are gone (the `anvil.net` xUnit switch and the special exception text in `anvil.net` and
  `anvil.py`), the NUL tests are real tests, and the newer native's real `;` message, unterminated-comment error and
  `nullable`/`truely` bare words are pinned in every binding. `anvil.java` gained a vtable drift test, which found its
  `Document` group one member short.
- **`anvil_attribute_get_value_handle`** (`FR-2610-anvl-public-api-004`; flat API and `Attribute.get_value_handle`,
  both appended last): an attribute's value read AS A VALUE, so `anvil_value_get_type` (STRING / BARE /
  NUMERIC / BOOL / NULL), `get_text` (escapes resolved, delimiters stripped), `get_numeric` and `get_bytes`
  apply unchanged. `@[status="done"]` reads as the string `done`, `@[note="a\"b"]` as `a"b`, `@[n=42]` as the
  number 42; a flag attribute (`@[active]`) returns NULL. Works for module and statement attributes, the
  handle lives as long as its document, and a NUL inside a quoted value survives
  (`BR-2610-anvl-nul-001`). `anvil_attribute_get_value` is unchanged: it is still the raw-source-text
  reader and still returns `"done"` with its quotes. A value the scalar grammar doesn't accept as a whole
  (`@[range=1..5]`) is exposed as a BARE value of its raw text; reading never fails and no document that
  loaded before fails now. Bindings can drop any per-binding unquoting and add one decoded accessor.
- **`anvil.node` and `anvil.wasm` expose statement attributes and attribute values** (`FR-2610-anvl-bindings-003`):
  `node.attributes`/`findAttribute(key)` (module attributes with their values, on the root), `node.statements()`/`statement(name)`
  (an object's statements in order, repeated names included), and `AnvlStatement { name, value, attributes, findAttribute }`,
  with the same names and meaning as `anvil.py` and `anvil.net`. An attribute's value is native's text (a quoted string keeps
  its quotes) and `null` for a flag. `hasAttribute` is unchanged, and an attribute-free document's envelope is byte-identical;
  its `parse()` is about 4% slower in Node and 5% to 11% in WASM.
- **`anvil.py` gains the type registry and schema** (`FR-2610-anvl-bindings-001`, slice 2): `AnvilTypeRegistry`/`TypeDef` and
  `AnvilSchema` in Python idiom, over the `Schema` and `TypeRegistry` vtables. Validation with keyword-only
  `skip_required`/`allow_unknown`, `validate_field` over text, bytes or a loaded document, load diagnostics, and field
  introspection (nested rules, array items, blob tag, format, nullable/integer, extension keys), with exact numeric bounds.
  Everything that owns a handle is a context manager, and the enums are pinned against the C headers. With this, every slice
  of `FR-2610-anvl-bindings-001` is done: `anvil.node`, `anvil.net`, `anvil.wasm` and `anvil.py` share one surface.
- **`anvil.wasm` gains the type registry, schema, writer and builder** (`FR-2610-anvl-bindings-001` slice 4 and
  `FR-2610-anvl-bindings-002`'s wasm slice): the same surface and result shapes as `anvil.node`, including
  `validateField` with `each` and `schema.fields`, so a JS caller has one API on the server and in the browser. The
  module's in-memory filesystem is exposed (`writeFile`/`removeFile`) so schemas can include `@[types]` documents.
  The `.wasm` grows to about 150 KB because the types, schema and writer code is now reachable. Built on the pin
  `f9ee783`. Found while porting: `anvil.wasm`'s `parse()` cuts a document at an embedded NUL (`BR-2610-anvl-bindings-002`).
- **`anvil.node` gains `schema.validateField` and schema introspection** (`FR-2610-anvl-bindings-001`,
  slice 1b): `validateField(docText, name, opts)` validates a statement of a document you already
  hold as ANVL text in one call, with an `each` form for batch bodies (violations at `[i].field`),
  and `schema.fields`/`findField(name)` expose every rule's constraints, nested rules, array items,
  blob tag and extension keys. An absent statement is one `Required` violation with an empty field,
  the same as `anvil.net`.
- **`anvil.net` gains the type registry and schema** (`FR-2610-anvl-bindings-001`, slice 3):
  `AnvilTypeRegistry`/`AnvilTypeDef` and `AnvilSchema` in .NET idiom, over the `Schema` and
  `TypeRegistry` vtables. Validation with `SkipRequired`/`AllowUnknown`, `ValidateField(text, name)`
  for a request body held as ANVL text, load diagnostics, and field introspection (nested rules,
  array items, blob tag, format, nullable/integer, extension keys), with exact numeric bounds. Every
  handle is `IDisposable`, and the enums are pinned against the C headers. Built on the pin
  `f9ee783`. The local package is versioned `0.10.0-dev.1`, provisional until the release decision.
- **`Schema` and `TypeRegistry` vtables** (`FR-2610-anvl-public-api-003`, roadmap decision D4):
  `include/anvil_schema_vtable.h` (`anvil_schema_i`, `extern const anvil_schema_i Schema;`, 40
  members) and `include/anvil_type_registry_vtable.h` (`anvil_type_registry_i`,
  `extern const anvil_type_registry_i TypeRegistry;`, 20 members), implemented in
  `src/schema/schema_vtable.c` and `src/anvil_types_vtable.c`. Same convention as `Writer`/`Builder`:
  every member is pointer-identical to its flat function, in header declaration order, named without
  the module prefix; new flat functions are appended, never inserted. Exported from `libanvil.so`
  (`libanvil.exports`). Tests pin identity and completeness (a flat function without a member fails
  the suite) and run a load/validate/read-violations round trip through the vtable alone. This is
  what `anvil.py` and `anvil.net` bind.
- **Streaming writer** (`FR-2609-anvl-writer-001`): `include/anvil_writer.h` (flat),
  `anvil_writer_vtable.h` (`Writer`) and `anvil_writer_types.h`, implemented in `src/writer/`.
  Emits canonical AML/AMP, validated against the real grammar, and is a separate add-on from the
  reader (separate headers, no shared code). `make WITH_WRITER=0` builds a reader-only library and
  `make check-reader-only` proves it carries no writer symbols. Tests: `test_writer` (standalone,
  no reader linked) and `test_writer_roundtrip` (through the real parser, including a fixed-point
  copy of every loadable fixture).
- **Document builder** (same FR): `anvil_builder.h` (flat), `anvil_builder_vtable.h` (`Builder`),
  `anvil_builder_types.h`. Create values detached, attach them to arrays/objects/the document in any
  order, then `anvil_builder_emit` (or `anvil_builder_write` into a writer). Emits through the
  streaming writer; same grammar rules (`src/writer/grammar.c`); depth-limited and non-recursive on
  disposal. Tests: `test_builder`, `test_builder_roundtrip` (random trees must match the writer
  byte for byte).
- `anvil.java`, `anvil.py` and `anvil.net` wrap both (`AnvilWriter`, `AnvilBuilder`) and read numbers/blobs exactly; `anvil.node`/`anvil.wasm` to follow (behind the `sigma.system.alloc` vendor bump).
- **`anvil_value_get_numeric`** (flat + `Value.get_numeric`, appended last in the vtable): a NUMERIC value as an exact `int64_t` (integral text, including values past a double's 53-bit mantissa) or a `double`, with `overflowed` as the fall-back-to-`get_text` signal. Amends decision #6 of `FR-2609-anvl-public-api-001`; `anvil_numeric_t` is in `anvil_types.h`.
- **`anvil_value_get_bytes`** (flat + `Value.get_bytes`, appended last): the exact, uninterpreted source span of any scalar kind (a `STRING`'s escapes unresolved, a `BLOB` byte for byte, no NUL terminator); 0 for collections. The primitive that `get_text` is a view of, and the fallback for a number `get_numeric` can't hold. `get_text` is unchanged (still total) and re-documented as the string view. See decision #6 of `FR-2609-anvl-public-api-001`.
- **`anvil_value_get_blob_tag`** (flat + `Value.get_blob_tag`, the 9th and last `Value` field): a blob's `@tag`, which no accessor exposed before (the content readers return only what is between the backticks). Text buffer convention; 0 for an untagged blob or any other kind. The writer/builder round-trip suites now carry tags through a reader→writer copy.

- **Type-registry diagnostics** (`FR-2610-anvl-types-001`): `anvil_type_registry_get_diagnostic_count` /
  `_get_diagnostic` and `anvil_type_diagnostic_get_category/_name/_source/_message` (new header
  section in `anvil_type_registry.h`). The registry now reports what it used to resolve silently:
  `NAME_COLLISION` (last-write-wins is unchanged; the message names both documents),
  `UNKNOWN_BASE_TYPE`, `MALFORMED_CONSTRAINT` and `MALFORMED_ENUM_VALUES`. Diagnostics are copied at
  load time and outlive the source documents. Also adds `anvil_document_get_path` (flat API) so a
  diagnostic can name the document it came from. No existing signature changed.

- **Transitive `@[types]` resolution** (`FR-2610-anvl-types-002`): `anvil_type_registry_load_from_includes`
  now follows the whole include graph (depth-first, each document once) instead of only direct
  includes, so a schema that includes `ticket.types.anvl` sees the types `ticket.types.anvl` itself
  includes. A non-`@[types]` document in the chain is walked through. Deeper definitions merge
  first, so one closer to the consumer overrides it, reported as a `NAME_COLLISION`. The old
  direct-only behavior is not kept as a mode. `docs/types-reference.md` (and its site mirror,
  which also picks up the diagnostics section from `FR-2610-anvl-types-001`) describes it.

- **Schema load diagnostics** (`FR-2610-anvl-schema-004`): `anvil_schema_get_diagnostic_count` /
  `_get_diagnostic` and `anvil_schema_diagnostic_get_category/_type_category/_field/_message`.
  `anvil_schema_load` still returns a handle for a malformed schema, but now reports what it used to
  weaken silently: `UNKNOWN_TYPE` (a typo such as `types.Prority`), `MALFORMED_CONSTRAINT`
  (`size`/`min`/`max`/`values`/`required`), `RULE_NOT_OBJECT` and `CONFLICTING_CONSTRAINTS`
  (`min` > `max`), plus the type registry's own diagnostics passed through as `TYPE_REGISTRY`
  (collisions, bad definitions). `UNKNOWN_FORMAT` and `SELF_REFERENCE` are reserved for
  `FR-2610-anvl-types-004` and `-schema-001`. Unknown rule keys (FlyWire's `pooled`, `mask`) are
  deliberately not diagnostics. Gives CI a "schema is well-formed" gate: the count is 0.

- **`anvil_schema_validate_value` + `anvil_schema_options`** (`FR-2610-anvl-schema-002`): validates an
  OBJECT *value* (a request body such as `set := { ... };`, or one element of
  `set := [ {...}, {...} ]`) against a schema exactly as if it were a document's top level. Options:
  `skip_required` (patch semantics; every other check still runs on present fields) and
  `allow_unknown`. The struct carries its own `size`, so it can grow without breaking compiled
  callers. A non-object value yields one `TYPE_MISMATCH` with an empty field path. Each call replaces
  the previous call's violations. `anvil_schema_validate` keeps its signature and results: it now
  shares one validation pass with the value form. This is what lets FlyWire validate through
  AnvilSchema instead of its own JavaScript validator.

- **Nested schema validation** (`FR-2610-anvl-schema-001`): a schema rule is an ordinary nested object,
  so `type := Object` may carry `fields := { name := { <rule> }; ... }` (recursive, unknown-field
  checking included) and `type := Array` may carry `items := { <rule> }` for every element plus
  `min_items` / `max_items`. A `@[types]` Object type may carry `fields` and is reusable by every field
  referencing it (an inline `fields` replaces it, never merges); a self-referential type is reported
  as `SELF_REFERENCE` and not expanded. Violations now name the full path (`links[2].target`,
  `assignee.id`); top-level fields read exactly as before. New category
  `ANVIL_SCHEMA_ERR_VALIDATION_ITEM_COUNT` (appended). Violation order is schema order, depth first.
  Nested rules also produce load diagnostics with paths, and honour `anvil_schema_validate_value`'s
  `skip_required` / `allow_unknown` at every depth.

- **`nullable`** (`FR-2610-anvl-schema-003`): `nullable := true` makes an explicit `null` a legal value
  for a declared field, so a patch that clears `assignee_id` validates. Without it, `null` for a typed
  field is still `TYPE_MISMATCH`, now with the clearer message "field is not nullable". A nullable
  `null` skips every other constraint; `required := true; nullable := true;` means present-and-may-be-null.
  Inherited from a `@[types]` definition (a field's own `nullable := false` overrides it) and applied
  at every depth, array items included. A malformed `nullable` is a `MALFORMED_CONSTRAINT` diagnostic.

- **`integer` constraint and fractional bound getters** (`FR-2610-anvl-types-005`): `integer := true`
  requires a numeric value to be whole, judged by value (roadmap decision D2): `2`, `2.0` and `1e+3`
  pass, `2.5` fails with a `TYPE_MISMATCH` saying "value must be an integer" (no new category).
  Inherited from a type; a field's own `integer := false` overrides it; applied at every depth.
  `anvil_type_def_get_min_numeric` / `anvil_type_def_get_max_numeric` expose fractional and exponent
  bounds exactly; the `long long` getters keep their signatures and return false for such a bound
  instead of truncating. Appended API only.

- **`Blob` primitive** (`FR-2610-anvl-types-003`, roadmap decision D1: both): `type := Blob` is a new
  native primitive (`ANVIL_TYPE_BLOB`, appended to `anvil_type_kind`) that accepts only backtick
  blobs and may require a tag with `tag := png;` (new category
  `ANVIL_SCHEMA_ERR_VALIDATION_TAG`, appended). `type := String` now also accepts a blob, so long
  multi-line text validates as a string; an `enum` still does not. `size` on a blob counts payload
  bytes (the tag is not payload). `tag` is inherited from a type and applied at every depth. Quoted
  strings and bare words validate exactly as before. The open question in
  `docs/types-reference.md` is replaced by the decision.

- **`format` constraint for String** (`FR-2610-anvl-types-004`): `format := iso8601_date | iso8601_datetime |
  uuid`, checked by hand-written validators (no regex engine). `iso8601_date` has a real calendar check
  (month lengths, leap years); `iso8601_datetime` is the RFC 3339 profile with a mandatory offset;
  `uuid` is 8-4-4-4-12 hex, any case and version. A mismatch is the new
  `ANVIL_SCHEMA_ERR_VALIDATION_FORMAT` violation naming the field (appended). Inherited from a type,
  applied at every depth, checked on string, bare and blob values. An unknown format is a load
  diagnostic (`UNKNOWN_FORMAT` on a schema field, `MALFORMED_CONSTRAINT` on a type) and the
  constraint is treated as not declared. New `anvil_type_def_get_format`.

- **Schema introspection** (`FR-2610-anvl-schema-005`): a loaded schema can be read back, read-only.
  `anvil_schema_get_field_count` / `get_field` / `find_field` (declaration order) and
  `anvil_schema_field_get_*`: name, kind, the `type :=` as written (`types.Id32`), `required`,
  `nullable`, `integer`, and every constraint (`size`, `min`/`max` in numeric form, `min_items` /
  `max_items`, `values`, `format`, `tag`) with the "declared, not a default" convention. Settings are
  the effective ones - what validation enforces, inherited constraints included. Nested rules are
  reachable through `get_nested` / `find_nested` / `get_items`. Rule keys the schema doesn't consume
  (FlyWire's `pooled`, `mask`) are exposed as extras (`get_extra_count/_name/_value`) on any rule at
  any depth; each value is a schema-owned copy readable with the ordinary `anvil_value` accessors and
  valid after the source document is disposed. This lets FlyWire stop parsing the schema document
  in parallel with AnvilSchema.

### Changed
- **Bindings take `ANVL_BUILD` from the environment instead of hard-coding `0`** (`BR-2610-anvl-version-001`, build half):
  `anvil.node`'s `binding.gyp` and `anvil.wasm`'s `build.sh` use `ANVL_BUILD` if set, else the commit count of a full
  `vendor/anvil` checkout, else 0 (no `+BUILD`). All five bindings re-pinned to `78bb318` with a regression test for
  attribute values that no longer carry trailing whitespace (`BR-2610-anvl-attr-001`). The binding READMEs now lead with
  installing the prebuilt package, and `Anvil.Net` is repackaged as `0.10.0-dev.2`.
- The writer now rejects a repeated top-level name (`ANVIL_WRITER_ERR_DUPLICATE_NAME`), as the
  reader's resolver does. Added `ANVIL_WRITER_ERR_DEPTH_EXCEEDED` (builder).

### Added (planning)
- **Rivet-readiness ticket set.** These are the AnvilTypes/AnvilSchema/bindings gaps found while
  building Rivet, the in-house ticketing system: `BR-2610-anvl-types-001`,
  `BR-2610-anvl-schema-001`, `FR-2610-anvl-types-001`–`005`, `FR-2610-anvl-schema-001`–`005`,
  `FR-2610-anvl-bindings-001`/`002`, `SR-2610-anvl-docs-001`, `SR-2610-anvl-distribution-001`,
  and `SR-2610-anvl-vendor-bump-001`. That last one is new: `anvil.node`/`anvil.wasm` still pin
  `vendor/anvil` 45 commits behind `main`. A planning review corrected four tickets, including
  `is_integral`, which follows the number's spelling rather than its value, and three truncation
  sites the schema-buffer BR had missed. Sequenced in `notes/roadmap-2610-rivet-readiness.md`:
  Phases 1–3 are native work for the ANVL coder agent, and Phases 4–5 are bindings and release
  work for the ANVL Bindings agent. Tickets and plan only; nothing implemented yet.
- **`FR-2610-anvl-public-api-003`**: `Schema`/`TypeRegistry` vtables for the `anvil.py`/`anvil.net`
  bindings (roadmap decision D4). Owned by the Bindings agent, and starts after roadmap Phase 3.
- **`BR-2610-anvl-visibility-001`** (filed): `libanvil.so` exports none of the `anvil_schema_*` /
  `anvil_type_registry_*` functions, because their headers lack the `visibility push(default)`
  wrapper. Shared-library consumers (`anvil.py`, `anvil.net`, `anvil.java`) can't reach schema or
  types until it's fixed. Added as roadmap addendum A1 for the coder agent.
- **`BR-2610-anvl-vtable-001`** (filed): `anvil_document_get_path` exists only in the flat API, not
  the `Document` vtable, and no test checks vtable completeness. Roadmap addendum A2. Both A1 and A2
  must merge before the Bindings agent starts Phase 4.
- **Phase 4 scope decisions** (owner-approved, on the Bindings agent's slice-1 findings):
  `anvil.node` gains `schema.validateField(docText, name, opts)` (slice 1b), so a request body's
  `set` object validates without re-serializing it. `anvil.wasm` gets the same types/schema
  surface (FR-2610-anvl-bindings-001 slice 4) and the writer/builder (FR-2610-anvl-bindings-002
  second slice); today it compiles them in but exports nothing from them. The release
  (SR-2610-anvl-distribution-001, now owned by the Release agent) waits for all of Phase 4.
- **`BR-2610-anvl-registry-001`** (filed): loading text identical to a live document fails with an
  empty `Io` error. Underneath, the process-global source registry makes independent loads collide,
  which three bindings have now hit separately. Part 1 fixes the message; Part 2 proposes scoping
  dedup to one load's include graph.
- **`BR-2610-anvl-nul-001`** (filed): the type registry and schema store copied text as C strings,
  so an enum label containing a NUL is truncated and a string extension value containing one comes
  back NULL. Found by the Bindings agent's cross-binding NUL audit. The core reader itself is correct.
- **`FR-2610-anvl-bindings-003`** (filed): `anvil.node` and `anvil.wasm` expose only module
  attribute *keys*, root-only. Statement attributes, and all attribute values, are unreachable from
  JS, unlike `anvil.py`/`anvil.net`. Requested by Rivet for its q-or importer.
- **`FR-2610-anvl-public-api-004`** (filed): an attribute's value can only be read as raw source
  text (`status="done"` reads `"done"`, quotes and escapes included). Adds a decoded/typed read,
  preferably as an `anvil_value`, so no binding reimplements unquoting.
- **`BR-2610-anvl-bindings-003`** (filed): `anvil.node`/`anvil.wasm` collapse a repeated object
  field name to its last occurrence (`count`, `get`, `entries`), while native/py/net keep all of
  them and find the first.
- Release agent instructions: FlyWire's guard test (`tests/test-anvl-binding-grammar.js`) runs
  against the packaged node/wasm tarballs before upload, and FlyWire and Rivet are notified once
  the release is live.
- **Grammar decision: newlines are allowed inside an attribute list** (owner, 2026-10-26). A
  multi-line `@[ … ]` is valid and purely a style choice. The parser already accepted it, and
  BR-2610-anvl-attr-001 keeps the whitespace out of values; the language reference will state it.
- **`BR-2610-anvl-version-001`** (filed): the reported version is `MAJOR.MINOR.PATCH+BUILD-TAG`
  (not semver, so `0.8.0+0-rc` reads as a release), `ANVL_VERSION_STR` is a second, drifting
  source of truth, and Node/WASM builds hard-code `BUILD=0`. From the Release agent's audit.
- **`BR-2610-anvl-attr-001`** (filed): an attribute's raw value includes any whitespace before the
  next `,` or `]`, and a newline there makes the decoded value fall back to BARE with its quotes
  kept. From Rivet's q-or re-import.
- **Release decisions and agent instructions:** the release is `v0.10.0-rc` (R1). The website,
  including downloads, `version.js` and deploys, belongs to the ANVL Documentor, and the
  `0.8.0-rc` downloads are removed with no archive (R2). `agents/ANVL-RELEASE.agent.md` now builds
  and verifies artifacts and hands them to the Documentor. New `agents/ANVL-DOCUMENTOR.agent.md`
  covers the stale schema README, the site's internal-name scrub, the docs sync check, a deploy of
  already-merged docs, and preparing the downloads, Bindings-Guide and public changelog for the
  release.
- **`SR-2610-anvl-vendor-bump-002`** (filed): re-bump every binding to native `main` after the
  2026-10-26 merges, drop the identical-content workarounds, flip the NUL tests, and add one decoded
  attribute accessor across the bindings. It gates the v0.10.0-rc release.
- **`BR-2610-anvl-parser-001`** (filed): a bare value that begins with `null`/`true`/`false`
  (`nullable`, `truely`, `falsey`) fails to load. The literal is matched as a prefix. From Rivet's
  q-or importer.
- **`BR-2610-anvl-errors-001`** (filed): several parse errors report "Unknown error" (a missing
  `;`, for example), and a repeated top-level name reports no position.
- **`SR-2610-anvl-build-001`** (filed): `test/unit`'s `test_release` can link a stale
  `libanvil.a`, because its archive rule has no prerequisites.
- **`BR-2610-anvl-writer-001`** (filed): the writer's name-set hash (`hash_name`, `grammar.c`)
  truncates its 64-bit FNV-1a constants on 32-bit `size_t`, so wasm32 builds warn and hash
  differently from native. Lookups stay correct. Found building `anvil.wasm`; to land before the
  writer is exposed to JS.
- **`agents/ANVL-RELEASE.agent.md`**: instructions for a new ANVL Release agent. It builds from
  tags only, packages with scripts rather than by hand, and runs release checks against the packaged
  artifact: a grammar check for `include`, plus version, install, export, checksum and post-deploy
  checks. Deploys and tag pushes happen only on the owner's go. First assignment:
  SR-2610-anvl-distribution-001 and BR-2610-anvl-distribution-001, starting with an audit of all
  five published `0.8.0-rc` tarballs.

### Fixed
- **The reported version is now valid semver** (`BR-2610-anvl-version-001`, native half): the library built
  `MAJOR.MINOR.PATCH+BUILD-TAG` (`0.9.0+0-rc`), which any semver parser reads as the release `0.9.0` with
  build metadata `0-rc`. It is now `MAJOR.MINOR.PATCH[-TAG][+BUILD]`, with the pre-release tag before the
  build metadata (`0.10.0-rc+176`), and `+BUILD` is left out when the build number is 0 or not provided
  ("unknown", never a fake `+0`). `ANVL_VERSION_STR` is now derived from the version parts and can no longer
  drift from what the library reports; it is the reported version without `+BUILD`. Every Makefile takes an
  explicit build number (`make ANVL_BUILD=176`, `BUILD_NUM=176`, or the environment), so a release build can
  pass the tag's commit count and not depend on the checkout; the default is the commit count, and 0 (no
  `+BUILD`) when there is no git (an extracted tarball). A build-number stamp makes `anvil.o` rebuild when the
  number changes (a `-D` flag isn't tracked by dependency files). `-DANVL_BUILD=0` (what the node and wasm
  builds hard-code today) now reports no `+BUILD`. New `make check-version`. The binding build halves are
  tracked in the same ticket.
- **An attribute value's span now ends at the value, not at the next delimiter** (`BR-2610-anvl-attr-001`):
  the attribute scanners (statement and module attributes) ran each value on to the next `,` or `]`, so
  whitespace before the delimiter became part of the raw value: `@[a="1" , b="2"]` gave `a` the raw value
  `"1" `, and when the whitespace held a newline (`@[b="2"` newline `]`, the usual multi-line layout) the
  decoded value from `anvil_attribute_get_value_handle` fell back to BARE with its quotes kept. Spaces,
  tabs, CR and LF before the delimiter are no longer part of the value, so the raw value is exactly the
  token (`"2"`, `bug`, `1..5`) and the decoded value is STRING `2` / BARE `bug` whatever whitespace follows,
  including CRLF files. Whitespace after `=` was never affected. Every binding picks this up at its next
  pin.
- **An unterminated block comment is now an error wherever it opens** (`BR-2610-anvl-parser-002`): only the
  header scanner checked for it, so `x := 1; /* never closed` loaded with no error, a statement after it was
  silently lost, and inside an object, array, tuple or attribute list the error blamed the end of the file.
  It is now reported as "Unterminated block comment" at the line and column where the comment OPENS, in AML
  and AMP, from the body parser too. The header check also wrongly rejected a comment that closed as the very
  last thing in a file. A newline between a value and its `;` stays an error: that rule is deliberate
  (`notes/document-body-parse.md`) and is now stated in `docs/language-reference.md` and pinned for every
  value kind.
- **`make test_release` can no longer link a stale `libanvil.a`** (`SR-2610-anvl-build-001`):
  `test/unit/Makefile` only built the release archive when it was missing, so after a branch switch or
  rebase `test_release` linked an archive built from older sources and could fail (or pass) for no reason
  that had to do with the code. It now asks the top-level make every time, which tracks sources and
  headers and does nothing when the archive is current. New `make check-test-release-fresh` proves both
  halves (rebuilds after a core source changes, recompiles nothing when nothing changed).
- **Parse errors now say what is wrong, and a repeated top-level name has a position**
  (`BR-2610-anvl-errors-001`): eight error codes were declared in `errors.h` with no entry in the message
  table (and twelve with no name), so documented failures read "Unknown error". The worst offender was a
  missing `;`, which now reads "Expected ';' to end the statement" (position unchanged); the others are
  `ANVL_ERR_PARSER_EXPECTED_COLON`, the AMP object error, an invalid `$` reference, and the arena, source,
  context and not-implemented codes. A repeated top-level name was reported at line 0 / column 0; it now
  points at the SECOND occurrence and the message names the identifier and the first one's line
  (`Duplicate top-level identifier 'x' (first declared at line 2)`). A completeness test reads `errors.h`
  and fails when any code lacks a message or a name, so the tables can't fall behind again. "Unknown
  error" is now reachable only for a genuinely unknown code.
- **A bare value that merely begins with `null`, `true` or `false` now loads** (`BR-2610-anvl-parser-001`):
  the scalar parser matched the reserved literal as a PREFIX, so `x := nullable;`, `nulls`, `truely` and
  `falsey` were read as NULL/BOOL followed by stray characters and failed with an unhelpful error (Rivet's
  q-or importer had to quote such values). `null`, `true` and `false` are literals only as whole tokens
  now; everything else is an ordinary BARE word with its full text. Exact `null`/`true`/`false` are
  unchanged, in statements, arrays, tuples, objects and attribute values. The writer already reserved
  only the exact words, so `anvil_writer_bare("nullable")` was always accepted; it now reads back as BARE.
- **Loading documents is now thread-safe across independent documents, and identical text no longer
  collides** (`BR-2610-anvl-registry-001`, part 2). Any number of threads may call `anvil_load`,
  `anvil_load_buffer` and `anvil_parse_value_fragment` at the same time, on the same text or different
  text: each load owns its state and shares nothing with other loads. (Sharing ONE document handle
  across threads is still the caller's job; `anvl_get_error()` is per-thread.) Before this, source
  deduplication was a process-global, unsynchronized map, so: loading text identical to any live
  document anywhere in the process failed (the `anvil.node` `parse()` race, the `anvil.net` xUnit
  flake, `AnvilSchema.ValidateField(text)`); loading *different* text on several threads corrupted that
  map and failed loads too; and a second shared structure in the parser raced as well. Now
  deduplication is per module context (one load's include graph; a diamond include still loads each
  shared document once), each source points directly at its document, and the parser's last-error code
  is per-thread. Under ThreadSanitizer, 8 threads loading, reading and disposing now report 0 races and
  0 failed loads; before: 88-169 race reports and up to 1590 failed loads. Internal only, no public ABI
  change. New `make check-tsan`. Consumers that serialize loads to work around this can stop.
- **Schema extension keys with identical text are no longer lost** (`BR-2610-anvl-registry-001`, found
  while fixing the above; `FR-2610-anvl-schema-005`): extension-key values are copied into value
  fragments, which went through the same registry, so when two extras had identical text (for example
  `pooled := true` on two fields, or the same rule in two schemas) the second one silently read back as
  NULL from `anvil_schema_field_get_extra_value`. All of them are now readable (SCH85).
- **Loading text identical to a live document reports a real error** (`BR-2610-anvl-registry-001`,
  part 1): `ANVL_ERR_SOURCE_ALREADY_LOADED` ("A document with identical content is already loaded")
  replaced a reused parser code and is recorded on the load's error detail. Within one include graph it
  is what the diamond-include handling keys on.
- **Strings containing a NUL byte are no longer truncated or dropped by the type registry and schema**
  (`BR-2610-anvl-nul-001`): the core reader always loaded them intact, but the registry and schema
  copied text into C strings. An enum label `"a\0b"` read back as `"a"` from `anvil_type_def_get_value`
  and `anvil_schema_field_get_value`; a string extension key containing a NUL came back as a
  NULL-typed value from `anvil_schema_field_get_extra_value` (a NUL in an array/object/blob extra was lost
  the same way); a type's nested `fields` were cut off at a NUL; and `values` membership compared with
  `strcmp`, so `"a\0b"` matched a label `"a"`. Labels are now length-carried, the getters return the
  exact byte length and copy every byte (NULs included), membership is by length then bytes, and extras
  and a type's `fields` are re-parsed with their exact length. In the places that NAME something (a
  `type`, `format`, `tag`, or a `required`/`nullable`/`integer` flag) a quoted value containing a NUL is
  reported as malformed ("the value contains a NUL byte") instead of being truncated into a match
  (`"uuid\0x"` is not `uuid`). A NUL in a statement name, rule key or bare word is rejected by the core
  at load time, so those can't occur. No public signature changed.
- **A quoted attribute value containing an escaped quote no longer swallows the rest of the document**
  (`FR-2610-anvl-public-api-004`): the attribute scanner (statement and module attributes) toggled "inside
  a string" on every `"`, escaped or not, so `@[note="a\"b"]` left the string open, ate the closing `]`
  and failed the load (or mis-split later attributes). It is escape-aware now.
- **`anvil.node` and `anvil.wasm` no longer collapse a repeated name inside an object** (`BR-2610-anvl-bindings-003`). For
  `{ a := 1; a := 2; b := 3; }`, `count` is now 3, `get('a')` is the first (`1`) and `entries()` yields all three in order, as native,
  `anvil.py` and `anvil.net` do; they used to report 2, the last, and `a` once. Objects without repeated names are unchanged. A
  request body that repeats a column is no longer silently taken as its last value.
- **A NUL character inside a string value no longer cuts a document short in `anvil.wasm` and `anvil.java`**
  (`BR-2610-anvl-bindings-002`). In `anvil.wasm` every text entry point read its text with `strlen`, so
  `s := "x";\0t := 1;` parsed as `s` alone with no error; they now pass the byte length. In `anvil.java` every
  string value was decoded with a read that stops at the first NUL; it now decodes exactly the bytes native wrote.
  `anvil.node`, `anvil.net` and `anvil.py` were audited and were correct. Native itself is correct for documents.
  The type registry and schema's own loss (enum labels cut at a NUL, a string extension value lost) is fixed
  natively by `BR-2610-anvl-nul-001`.
- **`anvil.node` and `anvil.wasm`: `parse()` and `parseRawValue()` reject a non-string** (`BR-2610-anvl-bindings-001`).
  They used to parse an empty buffer for a number, object or array (and, in `anvil.wasm`, fail with an
  incidental internal error for a `Buffer`, `undefined` or `null`), returning a valid, empty document with no
  error. They now throw a `TypeError` naming the function and the type. An empty string is unchanged.
- **The writer's name-set hash is true 64-bit FNV-1a on every target** (`BR-2610-anvl-writer-001`):
  `hash_name` accumulated in a `size_t`, so on a 32-bit target (wasm32, 32-bit ARM, `-m32`) both FNV
  constants were silently truncated, giving a non-standard 32-bit hash and a `-Wconstant-conversion`
  warning in every `anvil.wasm` build. It now accumulates in `uint64_t` with `UINT64_C` constants (as
  `src/sigma/map.c` does) and folds to `size_t` only to pick a slot. Bit-identical on 64-bit targets;
  duplicate-name detection is unchanged. New `make check-32bit` compiles the writer grammar with `-m32
  -Werror` (skips with a message when the 32-bit headers aren't installed).
- **`anvil_document_get_path` is now in the `Document` vtable** (`BR-2610-anvl-vtable-001`): it was
  added to the flat API only, so bindings that bind the vtable struct (`anvil.py`, `anvil.net`,
  `anvil.java`) could not reach it. `get_path` is appended last in `anvil_document_i`, so existing
  member offsets don't move. A new completeness test (VT11) fails when any function declared in
  `anvil_flat.h` has no vtable member and isn't listed flat-only with a reason.
- **`libanvil.so` now exports the schema and type-registry API** (`BR-2610-anvl-visibility-001`):
  `anvil_schema.h` and `anvil_type_registry.h` lacked the `visibility push(default)` wrapper the other
  public headers carry, so with `-fvisibility=hidden` every `anvil_schema_*` / `anvil_type_*` function
  was missing from the shared object, and `anvil.py`/`anvil.net`/`anvil.java` could parse but not use
  types or schema. Both headers now carry it. New `make check-exports` (`scripts/check-exports.sh`)
  fails when any function or vtable object declared in a public header is not exported, or when an
  internal symbol is. A linker version script (`libanvil.exports`) now defines the exported set exactly,
  which also hides `Allocator`, a global from the precompiled `sigma.system.alloc.o` that
  `-fvisibility=hidden` cannot reach.
- **Numeric constraints and values are no longer truncated** (`BR-2610-anvl-types-001`): schema and
  type `min`/`max` were read with `strtoll`, so `min := 0.5` became `0`, data `3.7` passed
  `max := 3`, `5e+10` read as `5`, and text past 31 characters was cut. Both now read through
  `anvil_value_get_numeric` and compare exactly (no double rounding near 2^53/2^63; an overflowed
  data value compares by sign). A non-numeric, overflowing or fractional-`size` declaration is
  treated as not declared rather than as `0`. `anvil_type_def_get_min`/`_max` now return false for a
  fractional bound instead of a truncated integer.
- **No fixed-buffer truncation in types and schema** (`BR-2610-anvl-schema-001`): type names, field
  names, rule keys, `type :=` references, `required`, enum `values` comparisons and violation
  `field`/`message` text were read through fixed stack buffers (16/64/65/128 bytes) and compared by
  their clipped prefix, so two long type names sharing 63 characters collided, a 200-character enum
  label never matched, and an undeclared field could hide behind a declared one with the same
  64-character prefix. Everything is now read and stored at its full length. Also fixes a leak of an
  enum type's `values` when its `type :=` was unrecognised.
- Documentation drift fixed (`SR-2610-anvl-docs-001`): `docs/types-reference.md` no longer says schema
  is "design-only" (it describes the implemented type vocabulary and schema behavior, with a
  "Closed schemas" section and a byte-length `size` example), and the README status lines for types and
  schema agree with it. The stale "no numeric accessor" comments went away with
  `BR-2610-anvl-types-001`.

---

## [v0.9.0-rc] — (2026-10-09)

**Status:** minor bump — one public-API rename (`ANVIL_VALUE_IDENTIFIER` → `ANVIL_VALUE_BARE`, source-breaking for C callers, ABI-compatible).

### Changed
- **Public API rename: `ANVIL_VALUE_IDENTIFIER` → `ANVIL_VALUE_BARE`** (same numeric value, `5`),
  and the internal `ANVL_VALUE_IDENTIFIER` → `ANVL_VALUE_BARE`. Matches the `ANVIL_VALUE_<KIND>`
  family and the grammar's own term (`parse_bare_literal`, "Bare literal grammar"). A bare literal
  is an ordinary unquoted string, so `anvil.java`/`anvil.net`/`anvil.py`'s `asString()`/`AsString()`/
  `as_string()` now accept it alongside `STRING` (`anvil.node`/`anvil.wasm` already did, via their
  JSON conversion; their vendor bump is deferred — see `notes/deferred-work.md`).

---

## [v0.8.0-rc] — (2026-08-17 – 2026-09-19)

**Status:** ANVL proper (core parser + resolver, opt-in types, AnvilSchema) is feature-complete
and builds as a real distributable library. Minor bump, not a patch: opt-in types, AnvilSchema,
and the whole distribution/build story are new, additive surface area since `v0.7.0-alpha` — an
`-rc` tag rather than a plain minor release since AnvilScript bridging work is still to come
before a `v0.8.0` proper.

Three and a half weeks with no changelog entry at the start of this window, spanning a lot of
real, substantial work. The early part (body-parse through the first public-API pass) is
summarized at milestone grain rather than reconstructed commit-by-commit — treat it as
restructuring and refactoring on top of the v0.7.0-alpha foundation below, not an itemized
account. Everything from native schema/opt-in types onward is current work, documented in full.

### Added — Body parse, resolution, and the public API (mid-to-late August)

- **AML/AMP body grammar complete** — statements (assignment and bare-block form), all value
  kinds (scalars, blobs, arrays, tuples, objects, `$identifier` VarRef), inheritance
  (`base`/field-merging), and statement/module attributes (`@[...]`), with AMP's own restricted
  subset enforced throughout. Arena-backed node allocation; `doc->body` accumulate-then-freeze.
- **Resolution phase complete** (`src/core/resolver.c`) — global identifier map, `$identifier`
  VarRef resolution, `base`/anonymous-object legality checks, full field-merging inheritance
  (transitive chains, cycle detection).
- **Public API (Anvil Native ABI) — first full pass**: `anvil_load`/`anvil_load_buffer`/
  `anvil_dispose`/`anvil_has_errors`/`anvil_get_error`; statement/value accessors; the
  `anvil_vtable.h` convenience layer (pointer-identical to its flat counterparts); module- and
  statement-level attribute accessors; document-level statement enumeration; Value Fragment
  parsing (`anvil_parse_value_fragment`); detailed error diagnostics (message/line/column beyond
  the stable category alone).
- **AnvilScript (ASL) design work begun** — see `notes/anvilscript-design.md`,
  `notes/anvilscript-scriptengine-design.md`. Design only; nothing implemented.
- **Sigma FR-2603-sigma-collections-006** — heapless, predicated-scan `Query`/`sc_queryable`
  (HPS) iterator, replacing hand-rolled scans across the vendored Sigma subset.

### Fixed

- **`parser_set_error` silently clobbering a more specific error code** with a later, more
  generic one from an outer caller — `parser.err_code` had no first-error-wins protection of its
  own, unlike `ctx->errors`. Fixed to mirror `anvl_error_set`'s existing guarantee.

### Changed

- **anvldata.com's site** relocated from `anvil.js` to `anvil/site/` — Anvil.C is now the de
  facto reference implementation. File move only; hosting/deploy/content rewrite still open (see
  `notes/deferred-work.md`).

### Added — Native schema foundation & opt-in types (current)

- **Document include iterator** (`anvil_document_get_includes`/`anvil_document_iterator_*`) —
  closes the gap where the public API could load and resolve an include graph but never expose an
  included document's own statements/attributes from outside core.
- **`anvil_statement_get_value` now supports anonymous `OBJECT_BLOCK` statements** (`ident { ... };`,
  not just `ident := { ... };`) — both forms are now indistinguishable through the accessor,
  matching how they're already treated identically everywhere else.
- **Opt-in type registry — full first phase** (`src/anvil_types.c`, part of ANVL proper, not an
  add-on): `@[types]`-gated loading, the six native primitives + `enum`, constraint fields
  (`size`/`min`/`max`/`values`), cross-file `types.X` resolution via a document's own includes
  (`anvil_type_registry_load_from_includes`), and `anvil_type_resolve` — one function resolving
  any type reference (native, `enum`, or custom) to a uniform, queryable handle.
- **Sigma FR-2603-sigma-collections-007 + 011** — opt-in per-instance allocator override for
  `List`/`Collection`, and an arena-backed `Stack` built on top of it for the eventual AnvilScript
  runtime. Implemented by the Sigma team in the `sigma.anvil` worktree, merged in.
- **`docs/` knowledge base** — `getting-started.md`, `language-reference.md`, `types-reference.md`,
  and `schema/README.md` (AnvilSchema's introduction — why it isn't a bolt-on the way XSD/XSLT or
  JSON Schema are). `README.md` rewritten to match current reality; three stale
  `docs/maintainers/` planning documents removed (predated the rebuild, actively contradicted
  current design decisions).
- **AnvilSchema** (`src/schema/schema.c`, the actual add-on layered on top of `anvil_types.c`):
  `anvil_schema_load` (gated on `@[schema]`, every top-level statement a field rule),
  `anvil_schema_validate` checking required-field presence, type-kind mismatches, undeclared
  data fields, and full constraint checking (`size`/`min`/`max`/`values`) — including
  inheriting a constraint from a resolved `types.X` custom type when a field doesn't declare its
  own, field-level always overriding rather than merging. Collects every violation in one pass,
  never fail-fast.

### Fixed

- **`schema.c` never stripped the `types.` namespace prefix before resolving a field's declared
  type** — `type := types.VIN;`'s literal text was passed straight to `anvil_type_resolve`,
  which looks up entries by bare name (`"VIN"`), so any field referencing a custom type silently
  never resolved. Undetected until the constraint-inheritance tests exercised a `types.X`
  reference for the first time; the first slice's own tests only ever used bare native names.

### Changed

- **`anvil_schema_err_code` gets specific categories for each constraint kind** — `size`/`min`/
  `max`/`values` violations were being reported as `ANVIL_SCHEMA_ERR_VALIDATION_TYPE_MISMATCH`
  (the closest existing category at the time, not an accurate one — a value can be exactly the
  right *kind* and still violate a constraint). Added `ANVIL_SCHEMA_ERR_VALIDATION_SIZE`,
  `_RANGE`, and `_VALUES`; `TYPE_MISMATCH` now means only "wrong kind of value" again. Also drops
  the enum's original numbering, which had nodded at the internal `errors.h` 46xx block's
  reserved values — that block turned out to have no real call sites using it beyond its own
  message-string tables, so the "nod" was cosmetic only and is now gone in favor of schema's own
  independent, sequential numbering.

### Notes

- Schema's implementation covers loading, presence, type-kind, and constraint validation with
  inheritance. See `notes/native-schema.md` for the full record, including a second real fixture
  bug (header ordering) caught along the way.

### Added — Distributable library (current)

- **A real root-level `Makefile`** builds `lib/debug/libanvil.a` and `lib/release/libanvil.a` —
  ANVL proper (core + types + schema) bundled as one archive for this milestone (the bundle-vs-
  minimal-split packaging question stays deferred; see `notes/deferred-work.md`). Release
  objects compile with no `-g` at all, then get an explicit `strip --strip-debug
  --strip-unneeded` pass on the archive itself — verified directly via `readelf -S` to carry zero
  `.debug_*` sections, at roughly 40% the size of the debug archive.
- **`test/functional/`** — a new test tier, deliberately structured to compile only its own test
  file and link against the *built* library (never a `src/*.c` file, never an `internal/`
  header), proving the shipped artifact itself works for a real consumer. 6 tests (core parse,
  AMP's restrictions, opt-in type resolution, AnvilSchema validating both a clean and a violating
  document, and minified-shebang parsing), 26/26 assertions, run against all four combinations
  (static/shared × debug/release), Valgrind-clean on all four.
- **`test/unit`'s `test_release` target actually works now** — it referenced
  `$(LIB_DEBUG)`/`$(LIB_RELEASE)` from the start but nothing ever built them, so it had never
  once succeeded; also fixed a real missing link dependency (`test/utilities/debug.c`) surfaced
  by finally running it. 33/33 tests, 159/159 assertions, linked entirely against the real
  release archive.
- **Shared object (`.so`) build, evaluated and added** — `make so` builds
  `lib/{debug,release}/libanvil.so` from the same `-fPIC` object tree the static archives use.
  Verified as a genuine dynamic-link consumer (not just "it compiled"): a copy of the functional
  suite linked against `libanvil.so` via `-L/-lanvil` + `rpath`, confirmed via `ldd` that it
  actually loads the `.so` at runtime, GREEN, Valgrind-clean. `test/functional/Makefile` gained
  permanent `so-debug`/`so-release` targets. Full technical record:
  `notes/distributable-library.md`.

### Fixed — Shebang dialect resolution hardened

- **Fixed-length shebang matching, replacing scan-to-newline** — every legal shebang is exactly
  5 bytes (`"#!"` + a 3-letter dialect token), a permanent grammar invariant, so
  `source_parse_shebang` now compares those 5 bytes directly instead of scanning to the next
  `\n` and requiring an exact 3-byte match in between. This closes a real minification gap
  (`"#!aml name := 1;"` and fully minified `"#!amlname := 1;"` both failed dialect resolution
  before this fix) found while validating whether full minification was actually supported
  anywhere — it wasn't, and never had been tested.
- **A real, more serious bug found along the way**: an *unrecognized* shebang dialect (a typo,
  or outright garbage after `#!`) was never checked anywhere — `doc_scan_header` only
  special-cased `== ANVL_DIALECT_AMP`, so an invalid shebang silently fell through and was
  treated as permissive AML with zero errors reported. Verified directly before fixing:
  `#!xyz\nconfig := { a := 1; };` parsed clean despite naming no real dialect. Fixed with a new
  error code (`ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT`) and an explicit check at the top of
  `doc_scan_header`. `test_source.c` (SRC39–41), `test_header.c` (HDR21), and
  `test/functional/test_e2e.c` (FN06) all cover this; full record in
  `notes/document-header-scan.md`'s "Shebang parsing" section.

### Fixed — FlyWire performance investigation (BR-2609-anvl-001 through -004)

A real production consumer's benchmark (`notes/flywire-parse-scaling-benchmark.md`) found
`anvil-node` measuring ~1.8x *slower* per byte than the vendored, pure-JS `anvil.js` at
production scale on FlyWire's real wire shapes — the opposite of what small-payload testing had
shown. Chasing that down surfaced four real, independent inefficiencies, three in core Anvil
Native and one spanning both native bindings' own conversion layers:

- **BR-2609-anvl-001**: `anvil_value_get_text`/`resolve_string_escapes` did a redundant third
  scan per string conversion and had no fast path for escape-free strings (base64, UUIDs, most
  identifiers) — real and correct, but turned out not to be on FlyWire's actual hot path (see
  BR-002).
- **BR-2609-anvl-002**: the real cause — `parse_blob_literal` scanned blob content one byte at a
  time (~2.4 million vtable-indirect calls for an 810KB blob) instead of a bulk scan. Fixed with
  a new `Source.consume_until` primitive. Also fixed a real, unrelated Makefile bug this change's
  own header edit exposed: no header dependency tracking, so a header-only change could silently
  ship a corrupted library with a mismatched vtable layout.
- **BR-2609-anvl-003**: even after -002, a real-harness crossover remained at scale — traced to
  `source_from_buffer`'s FNV-1a content hash, computed unconditionally on every load (root
  documents and AMP documents included, neither of which can ever need it for include dedup).
  Made the hash itself ~8x faster (word-wise instead of byte-wise) rather than touching the
  registration logic that depends on it.
- **BR-2609-anvl-004**: a different FlyWire wire shape (`@table`, many small values rather than
  one large blob) surfaced a cost in each binding's *own* value-conversion layer, not core Anvil
  Native — `anvil-node` built one N-API call per leaf scalar value (measured ~7–10ms of pure
  call overhead alone on a 100,000-leaf document); `anvil-wasm` already used a smarter one-JSON-
  string-boundary-crossing strategy, but had two smaller bugs of its own (a per-character
  escaping loop, an unnecessary numeric string round-trip). `anvil-node` adopted `anvil-wasm`'s
  JSON-string strategy with both bugs fixed from the start; `anvil-wasm` got the same two fixes
  applied directly.

Combined real-world result, verified against FlyWire's own harness: `anvil-node` now beats
`anvil-js` at every tested scale (12.5x–19.3x faster at small payloads, still ~1.6–4.2x faster
at FlyWire's original 10,000-record scale where it had previously fallen behind), and the
`@table` shape improved a further ~18%. Full detail and real numbers in `BR/BR-2609-anvl-001.md`
through `-004.md` and `notes/flywire-parse-scaling-benchmark.md`.

### Added — Real parser throughput numbers

- **`bench/throughput.c`** — a permanent benchmark tool (not a one-off script), linked against
  the built release library artifact like `test/functional/` does, measuring `anvil_load_buffer`
  end to end on a realistic, hand-authored-style AML config (inheritance, attributes, nested
  objects, arrays, mixed scalar kinds) at three scales. Real numbers — ~103–125 MB/s, holding
  steady across two orders of magnitude of document size — published to `README.md`'s new
  "Performance" section and the site's new "Real throughput" section.

### Notes

- `FR-2603-sigma-collections-006` and `-007`'s status lines were still naming feature branches
  as "awaiting merge/review" — both were confirmed already merged into `main` (`8acacfb`,
  `2a4ad98`); corrected to plain `resolved`.

### Changed — `import` renamed to `include`; `import` reserved for AnvilScript (FR-2609-anvl-public-api-002)

- **AML's `import "path.anvl";` is now `include "path.anvl";`** — same mechanism (DAG resolution,
  cycle detection, diamond dedup, forbidden in AMP), only the keyword changed. `import` is freed
  for AnvilScript's own foreign-code-bridge construct (`import "c:anvil.std.math";` and similar),
  renamed from `using` for the same reason — the word `import` reads as the cross-industry
  standard for "pull in a module, foreign ones included," where `using` read too much like C#'s
  own same-language namespace directive.
- **Public API renamed to match**: `anvil_document_get_imports`→`anvil_document_get_includes`,
  `anvil_type_registry_load_from_imports`→`anvil_type_registry_load_from_includes`, vtable field
  and error codes (`ANVIL_ERR_IMPORT`→`ANVIL_ERR_INCLUDE`, `ANVL_ERR_IMPORT_*`→
  `ANVL_ERR_INCLUDE_*`, same numeric values) renamed alongside.
- **Keyword reservation swapped consistently**: `import` is now reserved ahead of AnvlScript's own
  grammar (not yet implemented), matching this codebase's existing "reserve ahead of the feature"
  policy that `using`/`vars` already used — `using` is now fully freed, no longer reserved for
  anything.
- Full test suite renamed and re-verified: 14/14 suites green, Valgrind-clean. A real,
  pre-existing latent buffer-overflow bug in `test_header.c` (a fixed-size buffer with no room for
  `Source.substring`'s null terminator, silently off-by-one with the old 6-character `import`)
  surfaced and was fixed once the equivalent content grew by one character to `include`.
- AnvilScript's design docs (`notes/anvilscript-design.md` and friends) reconciled to the new
  scheme — this also resolved a genuine pre-existing ambiguity where ASL's `import` was described
  as literally reusing AML's mechanism verbatim; the two are now unambiguously distinct.
- Full detail: `FR/FR-2609-anvl-public-api-002.md`.

---

## [v0.7.0-alpha] — pre-release (2026-08-15)

**Status:** Source-hash identity refactor complete; all active unit tests passing and Valgrind-clean
**Milestone:** Source identity, header scanning, and full Source interface coverage

### Added

- **Process-wide source-hash registry** (`include/internal/source_registry.h`, `src/core/source_registry.c`) — maps FNV-1a 64-bit source content hashes to `module_document` identities. Exposes `Registry` vtable: `init`, `add`, `remove`, `find`, `count`, `release`, `clear`.
- **Source interface expansion** (`src/core/source.c`) — full vtable implementation covering create/dispose, `from_buffer`, `from_file`, FNV-1a hash, position/line/column tracking, EOF/peek/match helpers, character classification, consume bounds, whitespace/comment skipping, shebang detection, and registry-backed `has_errors`/`set_error`.
- **Document header scanner** (`src/core/document.c`) — `doc_scan_header` extracts `import` declarations and module attributes (`@[...]`) before the first body statement. Stores imports/attributes as no-copy `anvl_slice` metadata into the source buffer.
- **Import loader** (`src/core/module.c`) — `mod_load_imports` expands the import graph recursively with path resolution relative to the parent document, cycle detection via a path stack, and diamond deduplication via the source-hash registry.
- **Header metadata types** (`include/internal/module.h`) — added `anvl_src_slice_t` (typedef `anvl_slice`, pointer alias `slice`), `anvl_doc_import_t` (with `resolved` back-pointer), `anvl_doc_attribute_t`, `struct anvl_doc_header_t`, and the `header` field on `module_document`.
- **Dedicated test suites**
  - `test/unit/test_header.c` — HDR00, HDR02–HDR05, HDR07–HDR10 covering empty headers, imports, comments, malformed imports, unterminated comments, attributes, ordering violations, and body termination; HDR11–HDR15 covering import-loader single import, nested import, diamond reuse, cycle rejection, and missing file.
  - `test/unit/test_source.c` — SRC00–SRC22 covering every public `Source` helper and registry error routing.
  - `test/unit/test_registry.c` — REG00–REG08 covering registry add/remove/find/count and reference-counted lifecycle.
- **Import-loader fixtures** (`test/fixtures/hdr_import_*.anvl`) — fixture graph for single, nested (`hdr_import_nested.anvl` → `hdr_import_types.anvl` → `hdr_import_base.anvl`), diamond, cyclic, and missing import tests.
- **Test utilities** (`test/utilities/helpers.c`, `test/utilities/helpers.h`) — added `slice_equals`, `slice_is_empty`, `setup_registered_doc`, and `setup_registered_file` shared helpers for source-slice assertions and registered-document setup and fixture-based document setup.
- **Test/infra Makefile update** (`test/infra/Makefile`) — added `errors.c` and `source_registry.c` to `ANVIL_SRCS` so infra suites link against the current core.

### Fixed

- **`Source.from_file` buffer leak** (`src/core/source.c`) — frees the intermediate buffer returned by `Files.load` after copying it into the source object.
- **`doc_load_source` source leak** (`src/core/document.c`) — no longer creates a new source object when `doc->source` already exists.
- **`anvl_error_set` NULL output guard** (`src/core/errors.c`) — accepts a NULL `out_err_code` so `Source.set_error(..., NULL)` still appends the error.
- **Document double-dispose in tests** (`test/unit/test_document.c`) — tests no longer call `doc_dispose` on documents already owned by a context after successful `mod_ctx_register_doc`; prevents use-after-free during `mod_ctx_dispose`.
- **Registry module reference lifecycle** (`src/core/module.c`) — `mod_dispose` calls `Registry.release()`, and `mod_initialize` error paths call `mod_dispose` to release the registry reference.
- **Registry cleanup in unit tests** (`test/unit/*.c`) — each suite teardown now calls `Registry.clear()` to obtain clean Valgrind reports when bypassing `mod_new`/`mod_dispose`.

### Changed

- **Slice representation switched to a self-referential pointer triple** (`include/internal/module.h`, `include/internal/source.h`, `src/core/source.c`, `src/core/document.c`, `src/core/module.c`) — `anvl_src_slice_t` (value typedef `anvl_slice`, pointer alias `slice`) now stores `{data, start, end}` char pointers into the owning source buffer instead of `{start, length}` byte offsets. Length, emptiness, and substring extraction are derived from the three pointers rather than cached: `Source.slice_length`/`Source.slice_is_empty` replace direct field access, and `Source.substring` is reworked to take a slice directly (`Source.substring(anvl_slice, char *out_buffer)`) instead of `Source.substring(source, start, length, buffer)`. All header-scan (`document.c`) and import-loader (`module.c`) call sites updated to build and read slices through this API.
- **Shebang parsing moved to source load** (`src/core/source.c`, `src/core/document.c`) — `Source.from_buffer`/`Source.from_file` now detect and consume `#!dialect` and advance the source position past the shebang line. `Source.is_shebang` reports the `has_shebang` flag, and `Source.dialect` reports `ANVL_DIALECT_ERROR` for invalid shebangs. `doc_scan_header` no longer validates the shebang; invalid shebangs are surfaced by the source loader instead. File-extension hints are applied only when no shebang is present, so a shebang overrides the extension.
- **Source struct** (`include/internal/source.h`) — added `bool has_shebang` field.
- **`test/unit/Makefile`** — added `test_source`, `test_registry`, and `test_header` build/run targets; disabled `test_fixtures` (depends on deprecated root/doc APIs).

### Test Results

- Unit suites: 28/28 module, 31/31 document, 9/9 registry, 15/15 header, 23/23 source — all passing
- Valgrind: 0 errors and 0 bytes in use at exit across all active unit suites
- Infra suites: `test_files`, `test_strings`, `test_version` passing

### Notes

- Prefixed legacy files (`_source.c`, `_parser.c`, etc.) remain in the tree as reference material; extract all relevant functionality before archiving them.
- Sigma library wishlist (`/memories/repo/sigma-wishlist.md`) captures candidates like `String.substring`, `starts_with`/`ends_with`, `trim`, and `index_of`/`contains` for a future Sigma refactoring iteration.

---

## [v0.5.6-alpha] — pre-release (2026-07-03)

### Fixed

- **Anonymous-block inheritance parse path** (`src/core/parser.c`) — parser now accepts anonymous object block inheritance syntax with optional attributes (`Ident : Base { ... }` and `Ident : Base @[...] { ... }`) and preserves base metadata on `ANVL_ANON_OBJECT` statements.
- **WASM32 shift-width warnings in blob length helpers** (`include/types.h`) — blob tag/content length packing now uses explicit `uint64_t` encode/decode so wasm32 targets avoid invalid `usize` 56-bit shifts.

### Changed

- **Parser structures coverage expanded** (`test/unit/test_parser_structures.c`) — added inheritance-focused anonymous-block structural tests (PS14, PS15) in the primary structures suite.
- **Test fixture layout cleanup** (`test/fixtures/`, `test/unit/*`, `test/benchmarks/*`, `test/utilities/helpers.*`) — migrated sample assets from `test/samples/` to `test/fixtures/` and updated test helpers/consumers to use the consolidated fixtures path.
- **Core build matrix expanded** (`lib/Makefile`, `BUILDING.md`) — added `wasm` output target (`lib/wasm/libanvil.a`), updated `clean` to remove wasm artifacts, and changed `make -C lib all` to build debug + release + wasm + bindings.
- **WebAssembly integration docs** (`docs/wasm.md`, `README.md`, `BUILDING.md`) — clarified that `lib/wasm/libanvil.a` is an Emscripten static archive and final browser package ownership lives in binding/app repos (for example `anvil.js`).
- **Users guide rename + schema examples refresh** (`docs/Anvil Users Guide.md`, `test/fixtures/schema.asch`) — renamed the guide from `Anvil C Users Guide` to `Anvil Users Guide` and pulled schema language examples directly from supported fixture-backed syntax.
- **No public C API surface changes** — this release is parser behavior, build orchestration, and documentation focused.

---

## [v0.5.5-alpha] — pre-release (2026-07-03)

### Added

- **Collection element child-value access API** (`include/context.h`, `src/core/context.c`) — added two context accessors so bindings can traverse non-scalar array/tuple elements without reparsing source spans:
  - `Context.get_element_value(ctx, stmt, index)`
  - `Context.get_value_element_value(ctx, val, index)`
- **Element metadata child handle** (`include/types.h`, `src/core/parser.c`) — `anvl_element_meta` now carries a `child` value handle for element-level traversal of nested object/array/tuple elements.
- **Tests: CTX13–CTX14** (`test/unit/test_context.c`) — coverage for object elements and nested collection elements retrieved via the new element child-value accessors.

### Fixed

- **Binding traversal gap for non-scalar collection elements** (`src/core/parser.c`, `src/core/context.c`) — bindings can now obtain nested element value handles directly from context APIs instead of being limited to type + source span metadata.
- **Blob value canonicalization across dialects** (`src/core/parser.c`) — blob literals now parse as `ANVL_VALUE_BLOB` consistently (including AML/ASL) instead of legacy array-based blob metadata. This keeps blob semantics stable for bindings and removes scalar-empty placeholder behavior when traversing nested values.

### Changed

- **Version bump** (`include/constants.h`) — updated to `0.5.5-alpha`.

---

## [v0.5.4-alpha] — pre-release (2026-07-01)

### Added

- **Test coverage: vars parser edge-cases** (`test/unit/test_vars.c`) — added V21–V23 TestBit checks for braced dotted VarRef parsing, unbraced dotted VarRef parsing, and dedicated unterminated braced VarRef parser error.
- **Test coverage: interpolation error-code assertions** (`test/unit/test_interp_string.c`) — IS07 and IS08 now assert exact parser error codes (`ANVL_ERR_VARS_UNTERMINATED_INTERP`, `ANVL_ERR_VARS_INVALID_VARREF`) instead of only checking generic error presence.
- **Make ergonomics (active suite targets)** (`test/unit/Makefile`) — added explicit convenience targets for `test_interp_string`, `test_using`, `test_anon_block_attrs`, and `test_schema` and wired `test_vars` into active aggregate/release/valgrind flows.
- **Official bindings workspace scaffold** (`bindings/`) — added `bindings/Makefile` orchestration, official workspace layout (`node`, `python`, `dotnet`), and shared handoff script (`bindings/scripts/handoff_manifest.py`) that emits `bindings/.handoff/binding-handoff.json`.
- **Pinned maintainership docs** (`docs/maintainers/`) — added `bindings-maintenance.md` and `bindings-signoff-checklist.md` for maintainers, contributors, and binding teams.

### Fixed

- **Valgrind blocker: `all` target recipe bug** (`test/unit/Makefile`) — `all` now correctly lists binaries as prerequisites instead of attempting to execute path strings as shell commands.
- **Vars state leak under valgrind** (`src/vars/vars.c`) — `Vars.build()` now disposes temporary allocations (`done`, `path`) and frees owned state on build failure; `Vars.dispose()` now releases `state->entries` and `state`. `test_vars` valgrind run is now clean.
- **Error table completeness** (`src/core/errors.c`) — wired `ANVL_ERR_VARS_UNTERMINATED_INTERP` into both error message and error name lookup tables.

### Changed

- **Docs consistency refresh** (`README.md`, `docs/parser-architecture.md`, `docs/reference.md`, `docs/test-gaps.md`, `docs/Anvil.Net Users Guide.md`) — aligned ASL status/roadmap wording with current implementation, replaced stale Sigma.Test references with TestBit framing for active suites, refreshed vars suite count in test-gaps, and clarified binding-specific var-ref syntax context.
- **Build orchestration split by concern** (`lib/Makefile`, `bindings/Makefile`) — core library build now triggers official bindings generation via a dedicated bindings Makefile instead of growing a monolithic root build script.

---

## [v0.5.3-alpha] — pre-release (2026-06-28)

### Added

- **Value-level collection traversal API** (`include/context.h`, `src/core/context.c`) — five new functions enabling traversal of nested collections inside field values (FR-2604-anvl-001):
  - `Context.value_element_count(ctx, val)` — count elements in array/tuple values
  - `Context.get_value_element(ctx, val, index)` — access array/tuple elements by index
  - `Context.value_field_count(ctx, val)` — count fields in object values
  - `Context.get_value_field(ctx, val, index)` — access object fields by index
  - `Context.get_value_field_by_name(ctx, val, name, len)` — access object fields by name (linear scan)
- **Tests: VT01–VT15** (`test/unit/test_context.c`) — 15 new test cases covering value-level element/field access, NULL guards, out-of-range handling, and nested object traversal
- **Custom merge policy API** (`include/resolver.h`, `src/resolver/resolver.c`) — four new functions enabling consumer-controlled inheritance merge strategies (FR-2604-anvl-002):
  - `anvl_node_state_get_base_index(state, stmt_idx)` — resolve base statement index
  - `anvl_node_state_get_own_fields(state, stmt_idx)` — access unmerged fields from derived statement
  - `anvl_merge_policy_fn` — callback type for custom field merge logic
  - `anvl_node_state_get_merged_fields_custom(state, stmt_idx, policy, userdata)` — merge with policy callback
- **Tests: CM01–CM10** (`test/unit/test_resolver.c`) — 10 new test cases covering base index lookup, own fields access, array concatenation, object deep merge, field exclusion, NULL policy preservation, nested inheritance, error handling, and caching
- **`Anvil.get_version()`** (`include/anvil.h`, `src/core/anvil.c`) — runtime version query on the `Anvil` vtable; returns `major.minor.patch+build-tag` string with build number injected at compile time via `ANVL_BUILD`
- **Version macros** (`include/constants.h`) — consolidated to `ANVL_VERSION_MAJOR`, `ANVL_VERSION_MINOR`, `ANVL_VERSION_PATCH`, `ANVL_VERSION_TAG`, `ANVL_VERSION_STR`; removed duplicate definitions from `include/anvil.h` and `include/types.h`
- **`lib/Makefile`** — new; builds `lib/debug/` and `lib/release/` static and shared libraries; `ANVL_BUILD` injected via `git rev-list --count HEAD`
- **Tests: AM08–AM12** (`test/unit/test_amp_collections.c`) — empty array, empty tuple, empty object, single-element tuple rejection; two-element tuple acceptance
- **`test_version`** (`test/unit/test_version.c`) — standalone version output binary; appended to each test target run

### Fixed

- **Allocator API** (`src/resolver/resolver.c`) — updated all `Allocator.free()` calls to `Allocator.dispose()` to match current sigma API (resolver module hadn't been updated since allocator API migration)
- **BR-2604-anvil-001:** Parser now rejects inheritance from anonymous objects. Anonymous object syntax (`Base { x := 10 }`) is incompatible with inheritance — statements that use inheritance (`:Base`) must use explicit assignment syntax (`Base := { x := 10 }` or `Derived:Base := { y := 20 }`). Added `ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS` error code (4052) and validation in `anvl_node_state_get_base_index()`. This enforces semantic consistency: anonymous objects are truly immutable and cannot be inherited from.
- **Parser: bare `#` rejection** — `parse_scalar_value` now rejects `#` not followed by an alphanumeric character with `ANVL_ERR_PARSER_UNEXPECTED_TOKEN`; valid forms `#RRGGBB` and `#identifier` unaffected
- **Parser: empty tuple `()` rejected** — `parse_tuple` now emits `ANVL_ERR_PARSER_EMPTY_TUPLE_NOT_ALLOWED` on empty tuple, consistent with existing empty array and empty object behavior
- **Parser: single-element tuple rejected** — `parse_tuple` now emits `ANVL_ERR_PARSER_TUPLE_TOO_FEW_ELEMENTS` when `element_count < 2`

### Changed

- **`src/core/anvil_impl.c` renamed to `src/core/anvil.c`**
- **`lib/` build scope** — `asl` and `serializer` removed from library build sources
- **`test/unit/Makefile`** — `ANVL_BUILD` injected; `test_release` target added; `test_version` wired as prerequisite and appended to all test targets

### Added (docs)

- **reference.md § 9.5** — Value-Level Collection Traversal chapter with API documentation and usage examples for traversing nested arrays/objects inside field values (FR-2604-anvl-001)
- **reference.md § 10** — Custom Merge Policies chapter with API documentation, rationale, usage examples (array concatenation, field exclusion, sigma.collections integration), and migration path (FR-2604-anvl-002)

---

## [v0.5.2-alpha] — pre-release (2026-03-21)

**Status:** E3 query path primitives implemented; all unit tests passing (19/19 suites, 0 failures)
**Milestone:** v1.0.0-rel gate clearance — E3 field/element navigation API complete

### Added

- **E3 query path primitives** (`include/context.h`, `src/core/context.c`) — five new
  slots on `anvl_context_i` enabling field and element navigation without raw struct access:
  - `Context.field_count(ctx, stmt)` — count of fields in an object-valued statement
  - `Context.get_field(ctx, stmt, i)` — i-th field by index
  - `Context.get_field_by_name(ctx, stmt, name, len)` — field by key name (NULL if absent);
    O(n) linear scan now, O(1) after `Map` backing lands (FR-2603-sigma-collections-002)
  - `Context.element_count(ctx, stmt)` — count of elements in an array or tuple statement
  - `Context.get_element(ctx, stmt, i)` — i-th element span (index-only — no names)
- **Tests: QP01–QP15** (`test/unit/test_interrogators.c`) — 15 new test cases covering all
  five primitives including NULL guards, out-of-range returns, and nested object traversal

### Fixed

- **Parser: `parse_object` nested field pool ordering** — outer object fields were added to
  `ctx->field_list` before inner (nested) object fields had been added, causing the outer
  object's `field_start` to index the wrong entries.  Fields are now collected in a
  temporary arena-allocated linked list during the parse loop and bulk-flushed to the pool
  after all descendant fields are committed, so `field_start` always points past all
  descendant entries.  This was a latent bug — not observable in practice until the E3
  `get_field_by_name` traversal exposed it.

### Added (docs)

- **Port-checklist E3 gate** — four of seven items now ✅:
  `field_count`, `get_field`, `get_field_by_name`, `element_count`, `get_element`, tests
  (remaining: `docs/reference.md` traversal docs, `anvil.api` package)

---

## [v0.5.1-alpha] — pre-release (2026-03-21)

**Status:** Phase 4 gates complete; all unit tests passing (19/19 suites, 73/73 parser tests, 0 failures)
**Milestone:** v1.0.0-rel gate clearance — Sigma.Collections audit, test samples updated

### Added

- **Test sample: `test/samples/vars.anvl`** — reference sample demonstrating the `vars {}` block,
  `$varref` fields in objects, and `$"interpolated {string}"` top-level statements
- **Test sample: `test/samples/schema.asch`** — reference sample demonstrating `@[schema]` enum,
  flags, and object type definitions (EntitySide, FilePerms, BlockConfig, ItemConfig)
- **Parser tests** (`test/unit/test_parser.c`) — two new sample-parse tests registered:
  `test_parse_vars_sample` and `test_parse_schema_asch`; parser test count raised to 73

### Added (docs)

- **Port-checklist Phase 4** — all gates now ✅:
  - Sigma.Collections audit complete: no allocator hook exists in any collection type;
    bump-arena lifecycle is incompatible; manual grow-arrays retained by design
  - Test samples: `vars.anvl` and `schema.asch` added; tests verified green

---

## [v0.5.0-alpha] — pre-release (2026-03-21)

**Status:** sigma migration complete; all unit tests passing (19/19 suites, 0 failures)
**Milestone:** Infrastructure upgrade — module system, new allocator API, sigma.text, test framework

### Added

- **Module system** (`src/core/module.c`)
  - Anvil registers as `SIGMA_ROLE_USER` via `sigma_module_init_all()` / `sigma_module_shutdown_all()` called from `src/cli/main.c`
  - Module bootstrap creates a 1 MiB bump slab for `StringBuilder` allocations; wires `StringBuilder.alloc_use()` on init and restores NULL on shutdown
  - Anvil dependency chain: `sigma` → `sigma.module` → `sigma.text`

- **sigma.text** (`<sigma/strings.h>`)
  - All `<sigma.text/strings.h>` includes updated to `<sigma/strings.h>` — header is now the canonical location for `String`, `StringBuilder`, and helper functions

### Changed

- **Allocator API migration** (from sigma 0.2.x R7 API to sigma/sigma current)
  - `Allocator.dispose(x)` → `Allocator.free(x)` — ~60 call sites across `src/` and `test/`
  - `rscope` type → `bump_allocator` (`include/context.h`)
  - `Allocator.Resource.acquire(size)` → `Allocator.create_bump(size)`
  - `Allocator.Resource.release(arena)` → `Allocator.release((sc_ctrl_base_s *)arena)`
  - `Allocator.Resource.alloc(arena, size)` → `arena->alloc(arena, size)` (all call sites in `context_internal.h` and `parser.c`)
  - Removed `--wrap=malloc/free` linker flags from `TST_LDFLAGS`; new sigma uses mmap/slab allocators and no longer exports `__wrap_*` symbols
  - `REQUIRES` / `TST_REQUIRES` in `config.sh` updated to reflect new package names

- **Test framework** (`test/unit/*.c`, 19 files)
  - Migration from direct `testset()` constructor registration to `Tests.enqueue(_register)` pattern
  - `_run_pending()` fires after `sigma_module_init_all()` in `main()`
  - `test/validation/test_prototype.c` moved from `test/unit/` to `test/validation/`

- **Context arena sizing** (`src/core/context.c`)
  - Slab multiplier increased from 4× to 16×, floor raised from 4 KiB to 64 KiB
  - Fixes OOM failures on larger sample files (modpack.anvl, arrays.anvl, tuples.anvl) caused by the doubling-without-free strategy in `ci_ensure_*_capacity` consuming arena space

### Fixed

- `writelnf` implicit declaration: removed all calls to the now-absent `writelnf()` helper across
  `test/unit/test_parser.c`, `test/unit/test_statements.c`, and `test/utilities/diagnostic.c`;
  replaced with `fprintf(stderr, "...\n", ...)` — `writelnf` was removed in the sigma rewrite
- Shutdown segfault: `_anvil_shutdown` no longer calls `Allocator.release(bump)` — sigma drains its own controllers on module shutdown; releasing before sigma.test's cleanup caused a use-after-free in `stringbuilder_dispose`
- `Time` symbol missing in bench packages: added `sigma.utils.o` to `TST_REQUIRES` and bench package lists in `config.sh`

---

## [v0.4.5-alpha] — pre-release (2026-03-12)

**Status:** Schema resolver + validator complete; v0.4.5-alpha gate satisfied  
**Milestone:** Schema definition resolution and data validation against typed field rules

### Added

- **Schema** (`include/schema.h`, `src/schema/schema.c`)
  - `Schema.resolve(ctx)` — walks a `@[schema]`-attributed document; classifies each statement as `ANVL_SCHEMA_OBJECT`, `ANVL_SCHEMA_ENUM`, or `ANVL_SCHEMA_FLAGS`; returns `anvl_schema_ruleset_t *` or NULL with error
  - `Schema.validate(rules, data_ctx, file_path)` — walks a data document; for each typed statement whose base resolves to a known schema type, checks all declared fields are present with the correct `anvl_value_type`; collects all violations before returning (no fail-fast)
  - `Schema.get_type(rules, name)` — O(n) lookup by name in a ruleset
  - `Schema.ruleset_free(rules)` / `Schema.result_free(result)` — full deep-free helpers
  - `anvl_schema_type_t` — name, kind, fields array (Object) or values array (Enum/Flags)
  - `anvl_field_rule_t` — field name + `expected_type` (`anvl_value_type`)
  - `anvl_schema_ruleset_t` — dynamic array of `anvl_schema_type_t *` with capacity doubling
  - `anvl_schema_result_t` — `is_valid` flag + dynamic `anvl_schema_error_t` array
  - `anvl_schema_error_t` — validation error with code, message (owned copy), and optional file path
  - Error codes: `ANVL_ERR_SCHEMA_ATTR_MISSING` (4601), `ANVL_ERR_SCHEMA_TYPE_UNRESOLVED` (4602), `ANVL_ERR_SCHEMA_BASE_UNKNOWN` (4603), `ANVL_ERR_SCHEMA_VALIDATION_REQUIRED` (4604), `ANVL_ERR_SCHEMA_VALIDATION_TYPE_MISMATCH` (4605), `ANVL_ERR_SCHEMA_VALIDATION_UNKNOWN_FIELD` (4606)
  - `anvil.schema` package in `config.sh`; `with_schema_objects` wired in `rtest`

- **20 Schema unit tests** (`test/unit/test_schema.c`)
  - **SC01–SC05** Resolver — enum/flags: non-null ruleset, no-attr error, enum kind, flags kind, enum values
  - **SC06–SC08** Resolver — object types: kind is OBJECT, field names correct, field expected types correct
  - **SC09–SC15** Validator: valid data passes, missing required field error, type mismatch error, extra fields permitted, untyped statements pass through, unknown base returns null, multiple violations all collected
  - **SC16–SC20** File I/O and multi-type: load .asch file, nonexistent file handled, file-based validation, two typed stmts both missing fields, two schema types both validated

### Fixed

- `find_own_field` in `schema.c`: parser allocates nested object fields depth-first (inner fields precede their parent in the flat `field_list`); fixed scan to cover the full statement field range rather than relying on `field_start + field_count` which excluded sibling fields after a nested object
- AML C parser requires commas between object fields (unlike the C# reference); all schema test source strings updated accordingly

---

## [v0.4.3-alpha] — retroactive gate (2026-03-11)

**Status:** Released (retroactive tag — work landed in v0.1.1-alpha)  
**Milestone:** AMP scalar arrays/tuples gate satisfied

This gate was satisfied early. The AMP scalar enforcement work was implemented as low-hanging fruit during the initial port and shipped in v0.1.1-alpha, predating the formal versioning scheme. No new code; this entry closes the gate retroactively.

### Gate Condition Satisfied

- AMP scalar array `[v, …]` parsing ✅ — `parse_array()` rejects non-scalar elements in AMP dialect
- AMP scalar tuple `(v, …)` parsing ✅ — `parse_tuple()` rejects non-scalar elements in AMP dialect
- `ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR = 4401` ✅ — defined in `include/errors.h`
- 5 parser tests ✅ — 2 happy-path (valid scalar array/tuple), 3 rejection (nested object/array/tuple in AMP)

*See v0.1.1-alpha entry for full implementation details.*

---

## [v0.4.0-alpha] — pre-release (2026-03-12)

**Status:** ASL parser + evaluator complete; v0.4.0-alpha gate satisfied  
**Milestone:** Full ASL (Anvil Script Language) parse + tree-walk evaluation with flat scope, control flow, and external dispatch

### Added

- **ASL** (`include/asl.h`, `src/asl/asl.c`)
  - `Asl.parse(meta, src)` — Pratt-style recursive-descent parser; returns heap-allocated AST (`asl_node_t *`)
  - `Asl.exec(meta, src, args, argc, out, modules, ...)` — parse → bind parameters → tree-walk eval → return value
  - `Asl.node_free(node)` / `Asl.value_free(val)` — recursive free helpers
  - `asl_value_t` — tagged union: `ASL_NULL`, `ASL_INT`, `ASL_FLOAT`, `ASL_STRING`, `ASL_BOOL`, `ASL_TUPLE`, `ASL_LIST`, `ASL_MAP`
  - `asl_node_t` — AST node with child array; node kinds cover literals, binary/unary ops, identifiers, assign, block, if, for, break, continue, call, return
  - `asl_function_meta_t` — function name/body/parameter spans (source-level offsets)
  - `asl_module_t` — external module dispatch callback (`name` + `call` function pointer + `userdata`)
  - `asl_ext_lookup_cb` / `asl_fn_dispatch_cb` — callbacks for `$varref` resolution and function dispatch
  - Flat scope (`asl_scope_impl_t`): max 256 vars, deep-copy on store/return
  - Truthiness: `null`→false, zero/`""`/empty containers→false, else→true
  - `i++` / `i--` desugared to `assign(i, binary(i, 1))`
  - `for` loop children: `[init, cond, step, body]`; `break` / `continue` as scope-exit flags
  - Error codes: `ANVL_ERR_ASL_PARSE_ERROR` (5101), `ANVL_ERR_ASL_RUNTIME_ERROR` (5102), `ANVL_ERR_ASL_CALL_DEPTH_EXCEEDED` (5103), `ANVL_ERR_ASL_BREAK_OUTSIDE_LOOP` (5104), `ANVL_ERR_ASL_CONTINUE_OUTSIDE_LOOP` (5105)
  - `anvil.asl` package in `config.sh`; `with_asl_objects` wired in `rtest`

- **25 ASL unit tests** (`test/unit/test_asl.c`)
  - **A01–A05** Parser structural: non-null node, root is BLOCK, literal child, float child, string child
  - **B01–B05** Literals: exec int 42, float 3.14, string `"hello"`, bool `true`, `null`
  - **C01–C05** Arithmetic: add, multiply, subtract, modulo, string concatenation
  - **D01–D05** Control flow: if-taken, else-taken, for-loop accumulator, break, continue
  - **E01–E05** Scope / dispatch: local assignment, `$varref` external lookup, comparison, logical `&&`, parameter binding

---

## [v0.3.0-alpha] — pre-release (2026-03-12)

**Status:** Import Graph complete; v0.3.0-alpha gate satisfied  
**Milestone:** Full import DAG resolution with DFS cycle detection, diamond dedup, and loader callback interface

### Added

- **Import Graph** (`include/import.h`, `src/import/import.c`)
  - `import "path" [as alias]` declaration parsing in `parser.c`; stored as source spans in `ctx->import_list`
  - `struct anvl_import_decl` — `{path_pos, path_len, alias_pos, alias_len}` (types.h)
  - `import_list` field in `anvl_context_t` — flat array of declarations (context.h)
  - `ImportGraph.build(ctx, owner_path, loader, userdata)` — DFS graph walk
  - `ImportGraph.dispose(graph)` — frees all owned memory
  - `anvl_import_loader_cb` — binding-provided callback; core never opens file descriptors
  - Canonical-first dedup (diamond dedup): same path loaded twice → single entry, extra alias registered
  - DFS load-stack cycle detection → `ANVL_ERR_IMPORT_CYCLIC`
  - Duplicate alias detection → `ANVL_ERR_IMPORT_DUPLICATE_ALIAS`
  - File-not-found propagation → `ANVL_ERR_IMPORT_FILE_NOT_FOUND`
  - Placement guards: import after statements → `ANVL_ERR_IMPORT_NOT_FIRST`; import in AMP dialect → `ANVL_ERR_IMPORT_AMP_FORBIDDEN`
  - Stem alias derivation: `my-blocks.aml` → `my_blocks` (StringBuilder-based, Allocator-backed)
  - `anvil.import` package in `config.sh`; `with_import_objects` wired in `rtest`

- **10 import unit tests** (`test/unit/test_import.c`)
  - Parser: no imports, single import, explicit alias, import-after-statement error
  - Graph builder: empty graph, stem alias, explicit alias, duplicate alias error, cyclic error, diamond dedup

---

## [v0.2.2-alpha] — pre-release (2026-03-12)

**Status:** Vars / VarRef complete; Import Graph remaining for v0.3.0-alpha gate  
**Milestone:** Full VarRef + interpolated string resolution; build system modernized

### Added

- **Vars / VarRef** (`include/vars.h`, `src/vars/vars.c`)
  - `Vars.build(ctx, src)` — resolves VarRef chains, detects circular references at build time
  - `Vars.resolve(state, key, key_len, ...)` — look up a key in the resolved vars state
  - `Vars.materialise_interp(state, ctx, vm)` — expands `$"…{ref}…"` to a heap-allocated string
  - `Vars.dispose(state)` — frees all vars-state owned memory
  - Vtable interface pattern consistent with `Anvil` / `Context` / `Source` / `Serializer`
  - `ANVL_VALUE_VAR_REF` and `ANVL_VALUE_INTERP_STRING` value types parsed in `parser.c`
  - Vars block (`vars { }`) fully parsed; key/value entries stored as source spans
  - Interpolated string segment list (literal + ref spans); resolved at materialise time
  - Circular ref detection eager at `Vars.build()` time
  - Missing key returns `ANVL_ERR_VARS_KEY_NOT_FOUND` on `Vars.materialise_interp()`
  - String building in `materialise_interp` uses **sigma.text** `StringBuilder` (Allocator-backed)

- **20 vars unit tests** (`test/unit/test_vars.c`)
  - Vars build: no vars block, empty block, single/multi key
  - VarRef: direct ref, ref-to-ref chain, unknown key
  - Circular ref detection: direct cycle (A→A), indirect cycle (A→B→A), non-cycle chain
  - InterpolatedString: literal-only, single ref, multi-ref, prefix/suffix, multi-segment
  - Error paths: `materialise_interp` on non-interp-string value, null state

### Changed

- **Build system**: Makefile removed; project now uses `cbuild` / `rtest` exclusively
- **Include path**: all test files migrated from `<sigtest/sigtest.h>` → `<sigma.test/sigtest.h>`
  (`/usr/local/include/sigma.test/` is the canonical location)
- **`.vscode/c_cpp_properties.json`**: updated to sigma.* include paths; removed stale makefile-tools
  provider; `cStandard` updated to `c23`
- **`vars_materialise_interp`**: replaced hand-rolled `sb_t` buffer with `StringBuilder` from
  **sigma.text** — all string-building heap allocations now flow through `Allocator`

### Test Results

- 192 tests across 13 test files; 192/192 passing
- Zero memory leaks

---

## [v0.2.1-alpha] — pre-release (2026-03-11)

**Status:** Serializer complete; v0.2.0-alpha gate fully satisfied  
**Milestone:** AML/AMP/ASL serializer (writer) with vtable interface

### Added

- **Serializer / Writer** (`include/serializer.h`, `src/serializer/serializer.c`)
  - `Serializer.serialize(ctx, src, opts)` — emits AML/AMP/ASL text to a heap string
  - `Serializer.to_stream(ctx, src, opts, stream)` — writes directly to a `FILE *`
  - `opts.minify` — single-line, comma-separated, no padding
  - AML dialect: full support for scalar, object, array, tuple, blob value types
  - AMP dialect: scalar-only guard enforced at write time
  - Blob verbatim fidelity: raw source span emitted; round-trip idempotency verified
  - Vtable interface (`Serializer` global const) matching `Anvil` / `Context` / `Source` pattern
  - Uses **sigma.text** `StringBuilder` for all output buffering

- **Serializer tests** (`test/unit/test_serializer.c`)
  - Round-trip tests for AML and AMP dialects
  - Blob fidelity tests (ST06c–ST06f)
  - Minify mode output tests

### Test Results

- 172 tests across 12 test files; 172/172 passing
- Zero memory leaks

---

## [v0.2.0-alpha] — pre-release (2026-03-11)

**Status:** Complete — Resolver + Writer (serializer) gate satisfied; see v0.2.1-alpha  
**Milestone:** Single-inheritance resolution, cycle detection, lazy merge cache

### Added

- **Inheritance Resolver** (`include/resolver.h`, `src/core/resolver.c`)
  - `anvl_resolver_build_state(ctx, src)` — validates the inheritance DAG using Kahn's
    topological sort; returns NULL (no error) when no statements have a base (fast-path)
  - `anvl_node_state_get_merged_fields(state, idx)` — lazily computes merged field list;
    derived fields override base fields (last-write-wins); result cached per slot
  - `anvl_node_state_warm_all(state)` — pre-warms all merge slots eagerly
  - `anvl_node_state_dispose(state)` — frees all resolver-owned heap
  - FNV-1a open-addressing hash (`anvl_id_map_t`) for identifier→index mapping
  - Forward-reference support (derived declared before base — Kahn handles ordering)
  - `ANVL_ERR_RESOLVER_CYCLE_DETECTED` (4050) — set on cycle in build_state
  - `ANVL_ERR_RESOLVER_MISSING_BASE` (4051) — deferred; set on first access in get_merged_fields

- **Type name utilities** (`src/core/types.c`)
  - `anvl_value_type_name(type)` — returns display string for `anvl_value_type` enum values
  - `anvl_stmt_type_name(type)` — returns display string for `anvl_stmt_type` enum values

- **10 resolver unit tests** (`test/unit/test_resolver.c`)
  - No-inheritance fast-path
  - Single-level: inherits unoverridden fields; derived override; base unchanged
  - Three-level chain: full resolution and midpoint correctness
  - Forward reference (child declared before parent)
  - Cycle detection (A:B + B:A)
  - `warm_all` idempotency
  - Missing base deferred error

### Fixed

- **`parser.c`**: `value_meta->data.object.field_start` was never set — only `field_count`
  was transferred from the temporary `value` object to `value_meta` during statement
  finalization. This meant all object statements appeared to own fields starting at index 0,
  breaking resolver merge logic, field interrogation, and any future writer output.

### Architecture

- Resolver is a pure post-parse pass: takes a fully-built `context` + `source`,
  returns a disposable `anvl_node_state_t`; never modifies the context
- Merge cache holds `field*` pointer arrays pointing back into `ctx->field_list`; no deep copies
- Topological sort validates the DAG at build-state time; missing bases are deferred until
  first field access (consistent with Anvil.Net reference behavior)

### Test Results

- 153 tests across 11 test files; 153/153 passing
- Zero memory leaks

---

## [v0.1.1-alpha] — 2026-03-11

**Status:** Released  
**Milestone:** AMP scalar arrays/tuples enforcement + all Phase 1–3 error codes

### Added

- **AMP scalar enforcement in arrays and tuples** (`src/core/parser.c`)
  - `parse_array()` and `parse_tuple()` now reject non-scalar elements in AMP dialect
  - `ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR = 4401` added to `include/errors.h`
  - AMP arrays/tuples were previously blocked entirely; now allowed with scalar-only enforcement

- **All remaining Phase 1–3 error codes** (`include/errors.h`, `src/core/errors.c`)
  - Resolver: `ANVL_ERR_RESOLVER_CYCLE_DETECTED = 4050`, `ANVL_ERR_RESOLVER_MISSING_BASE = 4051`
  - Vars: `ANVL_ERR_VARS_BLOCK_ALREADY_DEFINED = 4101` … `ANVL_ERR_VARS_KEY_NOT_FOUND = 4105`
  - Import: `ANVL_ERR_IMPORT_NOT_FIRST = 4201` … `ANVL_ERR_IMPORT_CYCLIC = 4206`
  - Using: `ANVL_ERR_USING_MODULE_NOT_FOUND = 4305` … `ANVL_ERR_USING_AFTER_STATEMENTS = 4307`
  - Full message and name table entries added for all new codes

- **5 new AMP parser tests** (`test/unit/test_parser.c`)
  - Valid AMP scalar array accepted
  - Valid AMP scalar tuple accepted
  - AMP array with nested object rejected (4401)
  - AMP array with nested array rejected (4401)
  - AMP tuple with nested object rejected (4401)

### Test Results

- 143 tests across 10 test files; 143/143 passing (up from 138 in v0.1.0-alpha)

---

## [v0.1.0-alpha] - 2025-12-20

**Status:** Production-Ready Parser Release  
**Milestone:** First public release with zero memory leaks and comprehensive AMP support

### Added

- Zero-copy, direct-construction parser for AML/ASL source code
- AMP (Anvil Messaging Protocol) dialect support with full validation
- Comprehensive memory management with 18 tracked allocations
- 17 AMP messaging protocol tests with 100% passing rate
- Parser documentation suite with 4 core documents:
  - PARSER_ARCHITECTURE.md: Complete architecture and design patterns
  - PARSER_QUICK_REF.md: Developer quick reference guide
  - TEST_COVERAGE_MAP.md: Test-to-code-path mapping
  - PARSER_DOCUMENTATION_INDEX.md: Navigation and index
- Version identifier: ANVIL_VERSION "v0.1.0-alpha" in include/anvil.h
- Memory leak fixes with comprehensive error path cleanup
- Error handling system with 24+ error codes
- Source interrogation interface for position tracking and metadata
- Context-owned statement and value metadata system

### Fixed

- **Leak #1:** Missing disposal at assignment operator check (parse_statement line 178-180)
  - Fixed base_meta and attr_meta not being disposed when := operator not found
  
- **Leak #2:** Missing disposal in attribute validation (parse_statement line 196)
  - Fixed value object not being disposed when attributes applied to scalar type
  
- **Leak #3:** Missing disposal in value_meta allocation (parse_statement line 211)
  - Fixed allocated value not being disposed on value_meta OOM condition
  
- **Leak #4:** Missing disposal in parse_source statement allocation (parse_source line 88-95)
  - Fixed dispose_statement() being a no-op stub
  - Now properly frees statements that fail to parse before being added to context
  - Resolved 6 orphaned statement allocations (1 from successful parses + 5 from AMP rejections)

### Verified

- All 17 AMP test cases passing
- Zero memory leaks: 138/138 allocations freed in full test suite
- Memory tracking via sigtest fat.o integration
- AMP dialect validation for rejection of:
  - Complex types (objects, arrays, tuples) in scalar-only context
  - Inheritance syntax (: operator) in AMP mode
  - Attributes (@[...] syntax) in AMP mode
- Full AML support with objects, inheritance, and attributes
- AML/AMP dialect auto-detection
- Envelope file parsing (response and event formats)
- Meta-buffer VALUE span tracking

### Architecture

- Parser is stateless after anvl_parse() returns
- All allocations owned by context until Context.dispose()
- Temporary allocations in error paths properly cleaned up
- Direct value construction without builder pattern overhead
- Metadata-first approach with self-contained buffers

### Documentation

- 40+ code examples across documentation
- 12 functions fully documented with signatures and examples
- 10 design patterns explained with implementation details
- Complete memory allocation lifecycle tracking
- Test coverage mapping for 51+ test scenarios
- Future improvements roadmap

### Known Limitations

- No semantic validation (type checking, inheritance resolution)
- No error recovery (stops on first error)
- No string materialization (values are position/length spans)
- No streaming parser (full source must be buffered)
- No bytecode compilation or execution

### Test Results

- test_messaging.c: 17/17 passing
  - 5 valid AMP scalar tests passing
  - 5 AMP rejection tests passing (object, array, tuple, attribute, inheritance)
  - 2 AML dialect tests passing (allows objects and inheritance)
  - 5 envelope and metadata tests passing
- Memory: 138 mallocs, 138 frees (zero leaks)
- Build: All warnings treated as errors (strict compilation)

### Breaking Changes

None - this is the initial release.

### Dependencies

- C23 (ISO/IEC 9899:2023)
- **SigmaTest** framework 
- **SigmaCore** library

### Files Changed

Core Implementation:
- src/core/parser.c: Fixed dispose_statement() to actually free memory
- include/anvil.h: Added version identifier

Documentation:
- docs/PARSER_ARCHITECTURE.md: Updated with 4 leak fixes and production status
- docs/PARSER_QUICK_REF.md: Updated version and test counts
- docs/TEST_COVERAGE_MAP.md: Updated version identifier
- docs/PARSER_DOCUMENTATION_INDEX.md: Updated production-ready status

### Contributors

- BadKraft (Author, Parser Implementation, Memory Audit, Documentation)

### Acknowledgments

- sigtest framework for memory tracking and testing infrastructure
- sigcore library for system utilities

---

## Future Releases

*(The "Planned for v0.2.0" list that used to live here was from long before the current
module-context rebuild and no longer reflects reality — removed rather than left misleading.
Current direction:)*

- **Schema** (`@[schema]`) — active design/implementation effort; see `notes/native-schema.md`
  and `docs/schema/README.md`.
- **AnvilScript (ASL)** — design stage; see `notes/anvilscript-design.md`.
- A real, packaged library build (static and shared), enabling schema/AnvilScript as genuinely
  separate, linkable add-ons.

---

**For more, see:**
- [`README.md`](../README.md) — project overview and current status
- [`docs/language-reference.md`](language-reference.md) — the full language reference
- [`docs/getting-started.md`](getting-started.md) — practical C API walkthrough
- [`docs/types-reference.md`](types-reference.md) — the opt-in type system
- [`notes/`](../notes/) — design-thread records for active work
