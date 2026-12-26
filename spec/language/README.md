# ANVL Language Specification

- `anvl-spec.md`: Part I, the core language (AML and AMP documents). The grammar is
  `spec/grammar/anvl.ebnf`, which the specification cites and does not repeat.
- `probes/`: the conformance probes, one folder per area. Each normative sentence of the
  specification cites the probes that show it, as `[LEX-012]`.
- `tools/spec_check.py`: runs every probe against `anvil-dump` and cross-checks the text: every
  citation names a probe, every probe is cited, every error code in the catalogue (section 12)
  has a probe or is marked untestable, and the catalogue agrees with
  `include/anvil_error_codes.h`. Its docstring defines the probe format. A spec dir holds exactly
  one file named `*-spec.md` (here `anvl-spec.md`) and its `probes/`; the checker refuses a dir with
  none or with more than one, so another specification can use the same tool from its own dir.

## Status

The specification is descriptive until it is verified in full against the reference parser at a
named commit; from then on it is the authority, and changes are made here first. The commit it
was matched against is recorded in `anvl-spec.md`.

## Running the check

Build `anvil-dump` without AnvilScript (the 2012 probes expect a reader built without it), then,
from the repository root:

    make anvil-dump
    python3 spec/language/tools/spec_check.py spec/language build/tools/anvil-dump --src . --pin <commit>

The run ends in `MATCH 100%` (exit 0) only when every probe passes, no citation is missing, no
probe is uncited, every catalogue code is covered or marked untestable, the catalogue agrees with
`include/anvil_error_codes.h` for every code in the catalogue scope, and the pin holds: `--pin`
is the commit named in the specification's status line, and `--src` is a git checkout at that
commit, or at a commit whose reader sources (`src/`, `include/`, `tools/`, `Makefile`) are
identical to it. `--src` and `--pin` are required for that claim. `--area LEX` runs one area
and never claims a match; `-v` lists every pass. The run prints the dump-format version and the
SHA-256 of the `anvil-dump` binary it used.

## Checking the current tree

`make check-spec` is the phase-2 gate: it checks the specification against the tree you are in, with no pin. It refuses
a dirty tree (an uncommitted or untracked change under `src/`, `include/`, `tools/`, `Makefile`, `spec/language/`, the
spec dir being checked or a header its `check.conf` names: commit first). The spec dir is checked by the path you give
and by its real path, so a symlinked `--src` or spec dir alone does not hide a change (a repointed symlink in a parent of the spec dir can still, BR-2612-anvl-spec-002); a spec dir that is the
`--src` root has the whole tree checked. git runs without `GIT_LITERAL_PATHSPECS`, `GIT_GLOB_PATHSPECS`,
`GIT_NOGLOB_PATHSPECS` and `GIT_ICASE_PATHSPECS` (a git hook passes such variables on), which would change what the
checked paths match. It builds the dump tool from `git archive HEAD` in a temporary directory it removes (by default
`make anvil-dump WITH_ASL=0`; a spec dir's `check.conf` can change that, below), and runs every probe and the citation,
uncited, catalogue and header checks. A failing probe is listed with the sections that cite it. The last line is
`CURRENT OK` (exit 0: everything passes), `CURRENT FAIL` (exit 1) or, for a run limited by `--area`, `CURRENT PARTIAL`
(exit 1: only part of the probes ran). It never prints `MATCH` and never touches the status line: a match against a
named commit is still the pinned run above. `--dump <anvil-dump>` uses a binary you built and skips the build. The
caller applies the memory cap.

## A spec dir's settings: check.conf

A spec dir may hold `check.conf`, so a companion specification can name its own reader without the checker knowing it.
Part I has none, and a spec dir without one is checked exactly as described above. The file is UTF-8, one `key value`
per line; blank lines and lines starting with `#` are ignored:

    # the AnvilScript companion (spec/anvilscript, on asl/dev)
    target asl
    tool   build/tools/anvil-asl-dump
    header src/asl/include/anvil_asl.h

- `target`: the make arguments of the `--check-current` build, default `anvil-dump WITH_ASL=0`. Each word is a make
  target or a feature switch `WITH_<NAME>=0` or `=1`; at least one word is a target. No other make variable is taken:
  building a dump tool needs none, and `SHELL`, `CC` or a source directory would run or compile something else.
- `tool`: the dump tool's path in the built tree, default `build/tools/anvil-dump`. A `--dump` given on the command
  line wins.
- `header`: repeatable; a header read in addition to `include/anvil_error_codes.h` (always read) for the catalogue and
  header comparison. One code number with two names across the headers fails the run. Under `--check-current` the
  named headers are part of the dirty check. With `--src` each named header must exist, be a regular file and be UTF-8;
  under `--check-current` git must also track it, because the dirty check never sees an ignored file. With `--src` a
  header path may not go through a symlink, at any component: git would check the link, not the file that is read.

A header gives a code as `ANVL_ERR_<NAME> = <N>`, `#define ANVL_ERR_<NAME> <N>` or
`#define ANVL_ERR_<NAME> ((anvl_err_code)<N>)`, with `<N>` decimal and nothing but a comment after a `#define`. A
`#define` with any other value (an expression, a macro, hex, another cast) and any other prefix are not read. One number
with two names, in two headers or in one, fails the run; the same name for a number again is no error.
Known limits: the reader does not strip comments, so a `#define` or enum line inside a block comment is still read, and
so is one in an `#if 0` block; a `#define` followed by two comments (`/* a */ /* b */`, or `/* a */ // b`) is not read.


A catalogue code is covered by a probe that expects it (`status error` and `code`), or by a probe whose `dump` or
`dump-seq` line holds the tokens `code=<N> name=<NAME>`, as in a body error of a probe that is `status ok`. `<NAME>` must
be the catalogue's name for `<N>`; another name fails the run. `nodump` lines cover nothing.
Known limit: like every dump directive, such a line matches the output by substring, so `name=ANVL_ERR_A` in it also
matches the output `name=ANVL_ERR_AB`; the name check compares the probe's expect line with the catalogue, not with the
output.

The checker refuses, with exit 2 and before any build:

- naming the file and line: an unknown key, a key with no value, a second `target` or `tool`, any other `target` word, a
  `tool` or `header` path that is absolute, holds `..`, or (with `--src`) resolves outside `--src`, a `header` path that
  (with `--src`) goes through a symlink, a `header` that (with `--src`) is missing, is not a regular file or is not
  UTF-8, and, under `--check-current`, a `header` that git does not track;
- naming the file: a `check.conf` that is a symlink (also to a regular file), is not a regular file or is not UTF-8,
  and, under `--check-current`, one in a spec dir inside `--src` that git does not track.

A dump tool that is not a regular file is refused like one that is not executable.

Known limits: a symlink the build itself creates is not checked (the build is of `HEAD`); the pinned `MATCH` run
compares only `src/`, `include/`, `tools/` and `Makefile`, so it does not cover a `header` outside them (Part I, the one
pinned specification, has no `check.conf`); if `--src/build` is a symlink to somewhere outside `--src`, `tool build/...`
is refused (a false refusal).

The probe files are byte-exact (`.gitattributes`: `-text`). INC-003 includes `/dev/null`, so the
probes assume a POSIX system.
