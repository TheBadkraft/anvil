# ANVL Language Specification

- `anvl-spec.md`: Part I, the core language (AML and AMP documents). The grammar is
  `spec/grammar/anvl.ebnf`, which the specification cites and does not repeat.
- `probes/`: the conformance probes, one folder per area. Each normative sentence of the
  specification cites the probes that show it, as `[LEX-012]`.
- `tools/spec_check.py`: runs every probe against `anvil-dump` and cross-checks the text: every
  citation names a probe, every probe is cited, every error code in the catalogue (section 12)
  has a probe or is marked untestable, and the catalogue agrees with
  `include/anvil_error_codes.h`. Its docstring defines the probe format.

## Status

The specification is descriptive until it is verified in full against the reference parser at a
named commit; from then on it is the authority, and changes are made here first. The commit it
was matched against is recorded in `anvl-spec.md`.

## Running the check

Build `anvil-dump` without AnvilScript (the 2012 probes expect a reader built without it), then,
from the repository root:

    make anvil-dump
    python3 spec/language/tools/spec_check.py spec/language build/tools/anvil-dump --src . --pin <commit>

The run ends in `MATCH 100%` (exit 0) only when every probe passes, no citation is missing, every
catalogue code is covered, and every header code in the catalogue scope is in the catalogue.
`--src` is required for that claim. `--area LEX` runs one area; `-v` lists every pass.

The probe files are byte-exact (`.gitattributes`: `-text`). INC-003 includes `/dev/null`, so the
probes assume a POSIX system.
