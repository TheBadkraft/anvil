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

`make check-spec` is the phase-2 gate: it checks the specification against the tree you are in, with no pin. It refuses a
dirty tree (an uncommitted or untracked change under `src/`, `include/`, `tools/`, `Makefile`, `spec/language/` or the
spec dir being checked: commit first), builds `anvil-dump` from `git archive HEAD` with `WITH_ASL=0` in a temporary directory it removes, and runs every probe
and the citation, uncited, catalogue and header checks. A failing probe is listed with the sections that cite it. The last
line is `CURRENT OK` (exit 0: everything passes), `CURRENT FAIL` (exit 1) or, for a run limited by `--area`, `CURRENT PARTIAL`
(exit 1: only part of the probes ran). It never prints `MATCH` and never touches the status line: a match against a named
commit is still the pinned run above. `--dump <anvil-dump>` uses a binary you built and skips the build. The caller applies
the memory cap.

The probe files are byte-exact (`.gitattributes`: `-text`). INC-003 includes `/dev/null`, so the
probes assume a POSIX system.
