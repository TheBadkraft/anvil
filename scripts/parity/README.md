# parity-matrix

Which Native changes does each variant's pin lack? (STANDARDS section 10.) Read-only: it runs `git rev-parse`,
`ls-tree`, `merge-base` and `describe`, and never touches a variant's working tree, index or refs.

    make parity-matrix                                     # the text report
    make parity-matrix PARITY_ARGS="--json"                # machine-readable
    make parity-matrix PARITY_ARGS="--strict v0.14.1-rc"   # exit 1 when a variant lacks an entry at or before the tag
    scripts/parity/parity-matrix.py --variant anvil.js=/path/to/other/checkout --summary-only

(Under the agents' memory cap, wrap it as STANDARDS section 8 says.)

## Inputs

- `conformance/parity-ledger.txt`: one line per Native change a variant must mirror (the format is in its header). The
  identifying commit is the merge commit on main, so "the pin includes it" is `git merge-base --is-ancestor
  <commit> <pin>`. Every commit must exist in the Native repo (else exit 2).
- `scripts/parity/variants.conf`: `<name> <port|binding> <path> [<branch>] [frozen=<ref>]`. Every shipped repo with a
  `vendor/anvil` pin is listed (the test states the list; retired variants stay out). `frozen=<ref>` marks a variant
  frozen at that Native release (STANDARDS 10.8): the matrix says so, and `--strict` asks it only for the entries up to
  that release. A variant's pin is the `vendor/anvil`
  gitlink committed at the tip of its default branch (`<branch>` if given, else origin's HEAD, `main`, `master`),
  not the working tree or the checked-out branch. `--variant NAME=PATH` overrides a path; `--config` and
  `--ledger` name other files; `--native` names the Native repo (default: the one holding this script).

## Output

- A summary table: variant, `#`, kind, pin, missing count, `git describe` of the pin (in the Native repo).
- The entry matrix: one row per entry, one mark per variant (`+` mirrored, `-` missing, `?` unknown).
- `Missing, per variant`: the entries each variant lacks, with ticket, kinds and summary (the mirror tickets to file).
- `--json`: `{native, entries[], variants[{name, kind, path, branch, pin{status, sha, ref, detail, describe}, states[], missing}]}`.
- `--summary-only` leaves out the matrix and the detail.

A variant whose repo, branch or pin cannot be read, or whose pin Native does not have, is reported with its reason
(`no-repo`, `no-branch`, `no-pin`, `unknown-pin`) and its entries are `unknown`, never counted as mirrored or missing.
A pin on a branch that is not on Native's main still counts what it descends from.

## Exit status

0 normally; 1 under `--strict REF` when any variant lacks an entry that is `REF` or an ancestor of it, or has no
readable pin; 2 for a bad ledger, config, override or ref, or a ledger commit Native lacks.

## Tests

`scripts/parity/test_parity_matrix.py` (fixture repos are made in a temp dir; no real repo is read).
