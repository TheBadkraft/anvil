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

## The parity grid in Rivet

    scripts/parity/push-rivet.sh --dry-run                                     # print the datasets; push nothing
    RIVET_CREDENTIALS_FILE=<your file> scripts/parity/push-rivet.sh            # push both datasets of project anvil

**The Principal Engineer pushes after every merge that adds a ledger line or moves a pin.** Run it from `main`: the
Native row is the repo the script is in (its `HEAD` and `docs/changelog.md`). The script takes credentials only from
`RIVET_CREDENTIALS_FILE` in your environment, writes both datasets into a temporary folder that it deletes, and pushes
nothing if either cannot be written. Other options go to `parity-matrix.py`.

`parity-matrix.py --anvl summary|detail` writes the two datasets (flat records; bare literals, quoted only where needed).
An unreadable pin is warned about on stderr.

- **`parity`** (`summary`), list `variants`, Native first: `name`, `kind` (`core`, `port`, `binding`), `repo`, `version`
  (the newest release cut in the variant's `CHANGELOG.md` on its default branch; Native: `docs/changelog.md`; `null` when
  none), `pin` (short sha; Native: `HEAD`), `behind` (ledger entries the pin lacks; `null` for an unreadable pin),
  `frozen` (boolean) and `state` (`active` or `frozen`: a widget can colour by a word, not by `true`).
- **`parity-changes`** (`detail`), list `changes`, one record per ledger entry: `sha`, `ticket`, `kinds` (several joined
  with `/`) and one field per variant, `done`, `missing` or `na` (the pin cannot be read, or the entry is newer than a
  frozen variant's freeze). A field name is the variant's name with every other character than letters, digits and `_`
  turned into `_` (`anvil.js` is `anvil_js`).
- Rivet's limits are checked before anything is written: 10,000 records, 64 fields, 256 KiB.

The widgets are set once, after the first push (and again when a definition changes):

    rivet widget set anvil parity-grid --from scripts/parity/widgets/parity-grid.anvl
    rivet widget set anvil parity-changes --from scripts/parity/widgets/parity-changes.anvl

`parity-changes.anvl` names one column per variant: add one when a variant is added (a test fails until you do).

## Exit status

0 normally; 1 under `--strict REF` when any variant lacks an entry that is `REF` or an ancestor of it, or has no
readable pin; 2 for a bad ledger, config, override or ref, or a ledger commit Native lacks.

## Tests

`scripts/parity/test_parity_matrix.py` and `test_parity_rivet.py` (`rivet` is a stand-in; fixture repos are made in a temp dir; no real repo is read).
