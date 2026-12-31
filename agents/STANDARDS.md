# ANVL team standards

Every ANVL sub-agent reads this file at the start of every task. It holds the rules that used to
live in session memory. A sub-agent starts cold, so anything not written here or in its role file
does not exist for it.

The team is one session: the **ANVL Principal Engineer** (planning, architecture, merges) and the
sub-agents it starts for single tasks. See `agents/README.md` for the roles.

---

## 1. Chain of command

- **You report only to the Principal Engineer**, in your final message. You don't message other
  sessions, other roles or downstream teams (FlyWire, Rivet). The Principal Engineer relays.
- **Your task prompt is your assignment.** It names the ticket, the branch and the worktree. Do
  that task and nothing else. When you find more work, file it (§4) and list it in your report.
- **Owner approvals arrive as `AUTHORIZED: <action>` lines** in your task prompt. Tag pushes, site
  deploys, pushes of any repo, and updates to the Linode box need one. Without that exact line,
  stop before the action and report that it is ready. An `AUTHORIZED` line covers only the action
  it names, for this task only.
- **Stop and report** instead of guessing when:
  - the ticket and the code disagree;
  - a design question isn't settled in the ticket or the notes;
  - a gate fails for a reason outside your write scope;
  - finishing would need a change outside your write scope.

## 2. Git

- **Never switch branches in a shared checkout** (`~/Projects/repos/anvil` or any binding's main
  checkout). Work in the worktree your task names. If it names none, create one:
  `git worktree add -b <branch> ../<repo>.worktrees/<name> main`.
- Run `git branch --show-current` and `git status` before every commit. Never commit files you
  didn't write.
- Branch names: `fix/<BR-ID>`, `feat/<FR-ID>`, `chore/<SR-ID>`, `docs/<topic>`, `release/vX.Y.Z[-tag]`.
- **You don't merge to `main`.** The Principal Engineer merges after the Verification Engineer
  passes the branch.
- Leave underscore-prefixed legacy files (`src/core/_*.c`) alone. A missing one is usually the
  owner's deliberate deletion; ask before restoring it.

## 3. Development (strict TDD)

1. **Write the full test set for the requirement first.**
2. **Reach a genuine RED.** The test binary builds and runs, and every new case fails on an
   assertion. A case that fails to compile, link or run (a segfault, say) is not RED. Stub the
   functions under test so they compile and return a default.
3. **Implement test by test, RED to GREEN.** Don't write the whole implementation first; the
   ordering keeps scope from creeping.
4. **Never change a test's input to dodge a failure.** When a test and the code disagree, decide on
   the merits which one is wrong, and fix that one.
5. **Run the full suite after your last commit, not just the new tests.** Report the counts.
   - **Native:** every suite in `test/unit/` (`make test_<suite>`) and each under valgrind
     (`make test_<suite> val`). Then, from the repo root: `make check-exports check-tsan
     check-version check-reader-only check-test-release-fresh check-abi-level check-spec`.
     `check-abi-level` (FR-2612-anvl-api-006) fails when the public ABI (exports or `anvil_*.h`)
     changed but `ANVL_ABI_LEVEL` in `include/anvil_flat.h` did not. Fix it by bumping the level
     by exactly 1 for the change set, then `make abi-level-refresh`. Raise `ANVL_ABI_LEVEL_MIN`
     only for a break (a removal, or a changed signature or meaning). The rules are in
     `notes/abi-level.md`. The gate cannot see a change to documented behaviour a consumer
     relies on: the verifier checks every core merge for one and requires the bump by hand.
     `check-spec` (FR-2612-anvl-spec-002) fails when the parser disagrees with the ANVL Language
     Specification, Part I (`spec/language/anvl-spec.md`, authoritative since a86eaa90). It is required
     for every branch that touches `src/`, `include/`, `tools/` or `spec/language/`. Run it after
     committing, since it refuses a dirty tree. A behaviour change updates `spec/language/anvl-spec.md`
     and its probes first, in the same branch. A probe is never edited to fit the parser without an
     owner-approved spec change.
   - **Bindings:** that binding's full test command.
   `make test_<suite> val` exits with valgrind's own status (`--error-exitcode=42`; since
   BR-2612-anvl-tooling-006): a nonzero exit means a memory error or a definite, indirect or
   possible leak, and the details are in `bin/valgrind_test.log`. Before that fix the exit was
   always 0, so an older "valgrind rc=0" proves nothing. `make check-valgrind-gate` proves the gate
   itself (a clean binary passes, a leaking and an erroring one fail); run it when you touch
   `test/infra/valgrind-gate/run_test_bin.mk`, which `test/unit/Makefile` and `test/sigma/Makefile`
   share.
6. In `test/unit/`, a suite is the target and the action is a second goal: `make test_header`
   (build and run), `make test_header build`, `make test_header val`. A bare `make test` does
   nothing.
7. VM and bytecode work uses larger, functional test cases. The RED-first ordering still applies.
8. **check-tdd is mandatory (since 2026-11-02) and the merge guard enforces it (since 2026-11-06).**
   - Before you report a branch, run the checker over its whole range, in the foreground under the
     cap: `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 -p RuntimeMaxSec=900 --
     taskset -c <your cores> python3 scripts/tdd/check-tdd.py <worktree> <base>..HEAD`
     (it picks the adapter, native, python, node, pypackage, gradle or dotnet, from the repo). Report its verdict line.
   - Commit shape: a RED commit adds failing tests (stubs only); the GREEN that follows names the tests
     it flips in `[tests: name, name]` and flips at most 10. A test name may contain commas and any whitespace (a theory row's arguments, a
     record's `Locator { NameHint = , Key = k }`): write the id exactly as the runner prints it, and the checker
     joins the comma-separated pieces back to the exact text of a real test id (the longest id first; ids that
     differ only in whitespace stay different tests). Brackets nest, so `@[x]` is safe. Other
     commits touch no tests (an untagged commit that touches tests FAILs, and so does a REFACTOR).
   - **Correcting a wrong pending test (since 2026-12-21, FR-2612-anvl-tooling-001).** A RED's test can turn out
     wrong, and the corrected expectation may already pass against the code. Without a declared shape that RED
     fails as a "weakened" open RED. Declare it in a RED commit: `[corrects: name, name]` (names as in
     `[tests: ...]`; the subject or the body) and a `Reason: <why>` line in the body. Rules:
     - Only a RED may correct (not GREEN, PERF or REFACTOR), and it stays a RED commit.
     - Every name must match a test that is still pending (failing) in an open RED, and a `Reason:` line is
       required; a stray name or a missing reason is a FAIL. On the dotnet adapter a name may be `Class.Method`, as in
       `[tests: ...]`.
     - A named pending test must pass or disappear (it may be changed, renamed or removed). A named test that still
       fails or is skipped is not a correction: FAIL. A pending test that is not named and weakens still FAILs.
     - The RED needs no newly failing test when it corrects at least one; it may add new failing tests as usual,
       and those must fail on an assertion. A RED that corrects nothing keeps the old rules.
     - The notes and the pass record (`corrections`: commit, tests, reason) list every correction for the reviewer.
     - **A real ruling is required.** Section 3 item 4 applies: decide which side is wrong, the test or the code. A correction
       is for a test a ruling on the merits found wrong (by the repo owner, the spec or the ticket's owner). `Reason:` must cite
       that ruling (who, where), never convenience: "the code passes now" is not a reason.
     - **One name, one test.** Name each test. A name that covers several pending tests (a test file path, a Java class name)
       is refused with "name each test".
     - **No collateral.** A test that passed at the parent must still exist and still pass, and the RED may change only the
       test files that contain the corrected tests (it may add new test files; another file of the same open RED is
       not allowed). Where an id carries its file (`file > name`, `file::name`) the file is exact; for ids that do not
       (JUnit, dotnet) every test file of the RED that made the test pending counts. The checker sees outcomes, not intent, so a
       passing test weakened inside a corrected test's own file is for the reviewer to read in the diff.
     - **Where it is read.** `[corrects: ...]` and `Reason:` are read only from the subject line and the trailer paragraphs (the
       final paragraph, plus the one before it when the final one is only `Co-Authored-By` / `Signed-off-by` lines). Earlier body
       text never declares a correction, so a literal example in prose is harmless. `[tests: ...]` is unchanged: it is read
       anywhere in the message, so do not write a literal `[tests: ...]` example in a commit message.
     Example:
     ```
     BWS-12: RED. negative inflate is valid [corrects: Inflate_rejects(-1), Inflate_rejects(-2)]

     Reason: the repo owner ruled on 2026-12-20 that a negative inflate value is valid.
     ```
   - **An enabling GREEN (since 2026-12-21, FR-2612-anvl-tooling-004; owner-approved).** Switching a real component on behind a
     seam can flip dozens of pending tests at once, because every test document holds every value kind; keeping to 10 per GREEN would
     need throwaway gating scaffolding. A GREEN may declare `[enabling]` and a `Reason: <why>` line in the body (same
     reading rule as `[corrects: ...]`: the subject line and the trailer paragraphs only, never earlier prose). Rules:
     - Only a GREEN may be enabling. `[enabling]` on a RED, REFACTOR or PERF is a FAIL, and so is a missing `Reason:`.
     - The changed lines are at most 30 (`--max-enabling-lines`, default 30). The ordinary 150-line limit does not apply to it. Every
       changed line of every non-test file counts, whatever the adapter calls product (config, build and docs files too), and a
       changed line counts max(1, ceil(characters / 120)); a rename is an add plus a delete, and a bare CR counts as a line break (CRLF is one). A binary change or a gitlink (submodule
       pin) change is refused: a pin bump is an ordinary GREEN. The message names the rule, for example
       `enabling: changed lines 31 (limit 30; every non-test file counts, long lines count per 120 chars)`, and the notes repeat it.
       The merge guard refuses a pass record made with a larger value, as it does for `batch_limit` and `max_green_lines`.
     - Every flipped test was pending (failing) in an open RED. A test that failed at the parent but is in no open RED, or
       that was added by the GREEN, is a FAIL. No test that passed at the parent may fail, be skipped or disappear.
     - The GREEN changes no test file, on every adapter (not only gradle and dotnet).
     - `[tests: ...]` must still cover every flipped test, and every named test must flip. Under `[enabling]` only, a test file or
       class name may cover more than 10 tests: node `test/x.test.js`, python `scripts/x/test_y.py`, gradle/JUnit `RowsTest` or
       `com.acme.RowsTest`, dotnet `RowsTests` or `Fx.RowsTests`. A `file > name`, `file::name` or dotnet `Class.Method` still names
       one test. Ordinary GREENs keep the 10-test batch limit, the 150-line limit and their names; the 150 counts the adapter's product lines
       weighed as above (a line counts max(1, ceil(characters / 120)), a bare CR is a line break, CRLF is one; a binary file weighs 0), so
       statements cannot hide behind CRs or one very long line (BR-2612-anvl-tooling-010).
     - The notes and the pass record (`enabling`: commit, flip count, changed lines, reason; and `options.max_enabling_lines`) list
       every enabling GREEN, so the reviewer reads each reason. Treat it as a ruling to check: the reason must say why the flips
       cannot be split, never "the batch is big".
     Example:
     ```
     BWS-31: GREEN. switch the real inflate component on [enabling] [tests: test/inflate.test.js]

     Reason: every test document holds every value kind, so all 39 pending tests pass only once the component is on.
     ```
   - A PASS writes `<git-common-dir>/check-tdd/pass/<head>.json`. `.claude/hooks/require-tdd-pass.py`
     refuses `git merge` / `git pull` of a branch whose tip has no such record. Never write a record or
     an override by hand: an override (`check-tdd/override/<sha>`) is written only by the Principal
     Engineer, only on the owner's explicit words.
   - Adapters: `native` (test/unit), `node` (package.json), `python` (tooling: `scripts/`, `.claude/hooks/`) and
     `pypackage` (a repo with `pyproject.toml`, `src/` and `tests/`, as anvil.py; builds `vendor/anvil` from
     each commit's pin). `pypackage` needs a python that has pytest: `--python PATH` or `CHECK_TDD_PYTHON`
     (else `<repo>/.venv/bin/python`).
   - `gradle` (a Gradle/JUnit repo with `build.gradle(.kts)` and `src/test/`, as anvl-java-binding and the pure anvil.java): product is every source set under `src/`
     except `src/test/` (`src/main/`, a harness set such as `src/harness/`, `src/testFixtures/`) and the `vendor/anvil` pin; tests are
     `src/test/` only. It runs the repo's own `./gradlew --no-daemon test` in the checker's scratch clone (never your checkout) and reads
     the JUnit XML of every Test task, `build/test-results/*/` (`test`, `conformance`, `fuzz`, ...). Gradle writes every failed test the
     same way, so the exception type decides: a failure is an assertion (a valid RED) only when its type name is `java.lang.AssertionError`,
     `AssertionFailedError`, `MultipleFailuresError`, `ComparisonFailure`, or ends in `AssertionError` / `AssertionFailedError`.
     Any other throwable (a custom runtime or checked exception, a JUnit infrastructure exception such as
     `ParameterResolutionException`, an NPE, a `StackOverflowError`) and any build failure (test sources that do not compile, a
     missing class, a crashed test JVM) is an error and not a valid RED: a Java RED compiles, with stubs instead of missing symbols. The
     hierarchy is not consulted, so an assertion subclass with an unrelated name counts as an error. A skipped or `@Disabled` test is
     reported (`data.skipped`, a note) and never counts as a pass; in every adapter a test that passed at the parent and is skipped after
     a GREEN, PERF or REFACTOR is a regression. On this adapter a GREEN changes no test file at all (other adapters keep the rule that
     only a GREEN may not touch the files of an open RED: native GREENs do change tests). `[tests: ...]` names a test as
     `Class::method()`, `method` (plain tests), the simple or full class name (all its tests: display-named, parameterised and
     dynamic tests are reported by display name, so the class is their name). A repo without `./gradlew` needs `--gradle BIN` (or
     `CHECK_TDD_GRADLE`); `--gradle-task` and `--gradle-arg` (e.g. `--gradle-arg=--offline`) adjust the run. A killed gradle or a
     network failure is not cached as a verdict; only a compile failure is. `GRADLE_OPTS` defaults to `-Xmx1g`; `JAVA_HOME`,
     `GRADLE_OPTS` and `GRADLE_USER_HOME` are part of the cache key.
   - `dotnet` (a .NET solution repo with a `*.sln` or `*.slnx` at its root and a test project under `test/` or `tests/`, as anvil.net): product is `src/`, `harness/` and the
     `vendor/anvil` pin; tests are `test/` and `tests/` only (a repo may have either or both). It runs `dotnet test --logger trx` on every project under them in the checker's scratch clone and reads the
     TRX. Restore is offline: the restore source is an empty directory, so only the NuGet global packages folder can satisfy it, and a package that
     folder lacks is a setup error (exit 2), never a verdict. The TRX has no field for the exception type, so the message decides: xunit and NUnit write
     `Type : message` for an exception and leave the type out of their own assertion exceptions, MSTest names it after `threw exception:`. A failure is an
     assertion (a valid RED) only when no type is named (an elided assertion exception; a failure with no message at all is one too, since every other
     exception is written `Type : message`) or the named type is exactly `Xunit.Sdk.*Exception` (directly in `Xunit.Sdk`),
     `NUnit.Framework.AssertionException` or MSTest's `AssertFailedException`, and only for an outcome `Failed`: a `Timeout`, `Aborted`, `Error`,
     `Disconnected` or unknown outcome is an error whatever its message. xunit elides the type of every `Xunit.Sdk` exception whoever throws it, so a
     product stub that throws `XunitException`, `TrueException`, a class derived from them or one declared in `Xunit.Sdk` looks like an assertion; the stack
     decides: the type counts only when the first stack frame that has a file path (xunit trims its own frames; the paths come from a PDB, so the build must emit one; Release builds emit portable PDBs too) is
     under the checkout and not under `src/`, `harness/` or `vendor/anvil`. With no frame that has a path (no PDB, an empty stack) or a path outside
     the checkout nothing says where it was thrown, and the failure is an error (fail safe). An xunit cleanup failure (`[Test Class|Collection|Assembly
     Cleanup Failure (X)]: Type : message`, a fixture's `Dispose` threw) is an error. Any other type (a custom exception, `ArgumentOutOfRangeException` or
     `NotImplementedException` from a stub) and an infrastructure failure xunit reports without a type (a test timeout, a fixture that threw, constructor
     parameters with no fixture) is an error, and so is a build failure (a `<build:project>` entry, the sources do not compile) and any outcome the parser does not know: a .NET RED compiles, with stubs instead of missing symbols. An assertion whose own message starts `Name : ` reads as the type `Name` and is an
     error: strict. A `NotExecuted` or `Inconclusive` test is reported (`data.skipped`, a note) and never counts as a pass; in every adapter a test that
     passed at the parent and is skipped after a GREEN, PERF or REFACTOR is a regression. A GREEN changes no test file at all. `[tests: ...]` names a test as
     `Class.Method`, `Class::Method`, the bare method, or the simple or full class name; a theory's rows (named `Class.Method(a: 1, b: 2)`) and a `DisplayName`
     test are named by any of those, or by their display name (the `Class.Method` forms are for the dotnet adapter's ids only). A killed `dotnet`, a crashed test host and a network failure are not cached as a verdict. The SDK
     version (`dotnet --version`, run in the repo), the `dotnet` binary, `--dotnet-arg` and every `DOTNET_*` and `NUGET_*` variable are part of the cache key.
     A repo with no `vendor/anvil` (the pure anvil.net port) skips the pin build; a solution of many assemblies (`src/<Assembly>/`, `test/<Assembly>.Tests/`) runs every test project, and a failure of a test id is never hidden by a pass of the same id in another project. xunit v2 is exercised by the fixtures; xunit v3 is read through the same VSTest TRX (its assertion texts carry no type either), but no v3 package is in the offline cache, so a real v3 run is unverified (and v3 on Microsoft.Testing.Platform, which `--logger` does not drive, is not supported).
     The pin, when there is one, is built first, as its harness documents (`make so-release anvil-dump` in `vendor/anvil`; a pin whose `so-release` fails is a setup error, a pin
     with no `anvil-dump` target still runs). Options `--dotnet BIN` (or `CHECK_TDD_DOTNET`) and `--dotnet-arg` (e.g. `--dotnet-arg=-c --dotnet-arg=Release`). The fixture tests in
     `scripts/tdd/test_check_tdd.py` generate a tiny xunit project per case and need the .NET SDK and xunit 2.9.2, Microsoft.NET.Test.Sdk 17.12.0,
     xunit.runner.visualstudio 2.8.2 and coverlet.collector 6.0.2 in `~/.nuget/packages` (offline).
   - A branch that touches `scripts/tdd/` runs the checker's own tooling suite, whose `pypackage` fixture tests need that
     python: run the checker on it with `CHECK_TDD_PYTHON` set (e.g. anvl-py-binding's `.venv/bin/python`). Without it those
     tests fail, naming the variable.
   - `OK (skipped=N)` from the checker's own suite is not a pass: a skipped test proved nothing. Fix the setup and rerun.

## 4. Tickets (Rivet only)

- All tickets live in Rivet. `BR/`, `FR/` and `SR/` (and `anvl-java-binding/FR/`, the old `anvil.java/FR/` before the 2026-12-15 rename) are frozen history:
  read them, never edit them.
- Use **only your own role's handle**. Never read another role's credentials file.
- **Put the credentials inline on every Rivet command, reads and writes alike.** Never use a separate
  `export`. Each Bash call is a fresh shell, and the permission check looks at one command at a time. So a write
  whose own command line doesn't name the credentials is denied ("Identity Not Given"), even after an earlier
  export. This is the Rivet Project Engineer's guidance, 2026-10-30. Run `whoami` first:
  ```sh
  RIVET_CREDENTIALS_FILE=~/.config/rivet/agents/anvl-<role>.anvl rivet whoami   # e.g. anvl-coder.anvl; handle anvl-<role>.badkraft
  RIVET_CREDENTIALS_FILE=~/.config/rivet/agents/anvl-<role>.anvl rivet resolve <ID> --resolution - <<'EOF'
  ...
  EOF
  ```
  `rivet` is on PATH. If it isn't, use `node ~/Projects/repos/rivet-live/src/cli/main.js` in the same command;
  don't rely on an alias. If a Rivet write is denied, fix the command and retry it yourself. Never ask another
  agent to do it for you.
- The guide is `~/Projects/repos/rivet-live/docs/agent-guide.md`. Read §3, "The one ANVL gotcha":
  a backtick blob ends at the first backtick inside it, so add sections containing backticks with
  `rivet section set <ID> <key> --from f.md`.
- Work on your ticket: `rivet transition <ID> in-progress` at the start; comments with progress;
  `rivet resolve <ID> --resolution f.md` and a comment
  `branch …, head …, tests N/N` at the end.
- File new work for another role in Rivet: project `anvil` for native work; `anvil.node`,
  `anvil.py`, `anvil.net` or `anvil.java` for binding work; `anvil.js` for the pure-JS implementation. (`anvil.node` and `anvil.wasm` are frozen: file nothing new there.) List it in your report.
  The Rivet project `anvil.java` keeps its name for now: the tickets of both Java products, the binding
  (`anvl-java-binding`) and the pure port (`anvil.java`), live under it. The same holds for the Rivet project
  `anvil.net`: the .NET binding (`anvl-net-binding`) and the pure port (`anvil.net`) share it (NET-R0, 2026-12-22).
  Don't assign it.
- Questions belong on the ticket (`rivet block`, or a comment with an @mention), not in your
  report alone.

## 5. Finish rules (every task)

- **Changelog.** Every finished task ends with a changelog entry: in anvil, `docs/changelog.md`
  under `## [Unreleased]` (Keep a Changelog headings: `### Added`, `### Changed`, `### Fixed`, …);
  in a binding, its own changelog. Name the ticket ID and the user-visible effect. Planning and
  documentation work count.
- **Notes.** Check `notes/deferred-work.md` at the start of a task. Treat every note as a claim to
  verify against the code, not as ground truth. Mark a superseded note in place.
- **Report** in your final message:
  - what changed;
  - the branch and head commit;
  - the test counts;
  - any tickets you filed;
  - anything that needs the owner or the Principal Engineer.

## 6. Design principles (owner rulings)

- **Primitives, not policy.** Anvil Native provides general tools; consumers (FlyWire, Rivet, …)
  build their own policy on top. A consumer's code is evidence that a need is real, not the spec.
- **A binding adapts to native**, using its own language's idioms. Change native only for a real
  defect that doesn't depend on one binding. Examples: an ABI gap, a wrong result, a
  memory-safety issue, or the same friction in two unrelated paradigms.
- **The official bindings stay consistent.** Same names, same shapes, same semantics. Bindings
  differ only where their runtime forces it (wasm's async `ready()`).
- **Internal code is always the optimal choice; the public API trusts the caller** with general
  tools.
- **Enumeration uses Sigma's HPS iterator** (`include/sigma/query.h`; an opaque
  `…_iterator_next`/`…_iterator_dispose` cursor), not count + index accessor pairs. Read
  `query.h` and `query.c` directly before deciding.
- **Reuse `include/constants.h` tokens** directly. Never add an alias constant.
- **A public module gets its own specific error codes**, one per reason, numbered independently.
- **"No demonstrated demand" is not an argument against a feature.** Argue from cost, API surface,
  reversibility or consistency.
- The vendored `src/sigma/` subset is ours to research with. Draft Sigma requests in
  `../sigma.anvil/FR|BR/`, never in the upstream Sigma repos.

## 7. Public text

Nothing published (the `site/` directory, release notes, public changelog) names ticket IDs,
`notes/` paths, agents or roles, private ops (hosts, internal paths, Linode details), or the
internal projects Rivet, Sigma, CabNet and q-or. **FlyWire may be named.** The owner treats it as
deliberate marketing. `docs/` and `notes/` are internal and may name anything.

## 8. Infrastructure

- **Linode box** (`ssh linode`, root): `emcc` lives there, so anvil.wasm builds there
  (`source ~/emsdk/emsdk_env.sh && ./build.sh`). FlyWire's server follows the box's checkouts
  `/root/projects/anvil.node` and `/root/projects/anvil.wasm`. To update one:
  `git pull --ff-only && git submodule update --init`, then build and test. That needs an
  `AUTHORIZED` line. `vendor/anvil` comes from GitHub, so the pinned core commit must be pushed
  first.
- **CI**, when it comes, is built on the Linode box, not a hosted service.
- **Browsers: only through anvil.wasm's contained harness**, `test-browser/run-browser.sh <chromium|firefox> <glue|bundle>`
  (install once with `test-browser/install-browsers.sh`; prove with `test-browser/prove-harness.sh`). It runs each
  browser in a systemd user scope (1.5 GB memory, 256 processes, 180 s), one run at a time, with all state in
  `/tmp/anvl-browser-test/`. **Never launch a browser directly, never use snap Firefox, never wrap one in `timeout`.**
  On 2026-10-30, leaked headless browsers filled the owner's home directory and froze the workstation.
- **Heavy or long-running commands run under a hard memory cap.** That covers fuzzing, benchmarks, corpus
  generation, big builds, and anything that loops over thousands of cases or runs more than about a minute.
  Run them as
  `systemd-run --user --scope -p MemoryMax=4G -p MemorySwapMax=0 -p RuntimeMaxSec=<s> -- <command>`
  (lower the cap if you can). **Agents run inside the owner's VS Code process group.** On 2026-10-30 a fuzz
  run grew to 28 GB, and the out-of-memory killer took VS Code and every agent down with it, twice. Never
  start background jobs (`&`, `nohup`, `setsid`) that outlive your command; run in the foreground under the
  cap, in bounded chunks. Generators must cap the size of each case, and drivers must stream results.
- **Speed gate: 1.02x triggers an investigation, 1.05x needs the owner (owner policy, 2026-12-26).** For
  any slowdown of a gated comparison (native vs native, a port or binding vs its previous release):
  - **At or below 1.02x:** pass.
  - **Above 1.02x, up to 1.05x:** investigate. Compare instruction counts (callgrind Ir, or an equivalent
    operation count) to decide whether the change does more work.
    - **More work:** validate and justify it in the ticket. Then pass, and accept it.
    - **Not more work:** find the cause, then make one or two reasonable attempts to get below 1.02x. If
      it is still above, log the ratio and the cause in the ticket and the changelog and move on. The
      Principal Engineer notifies the owner of the cause and, where there is one, the fix.
  - **Above 1.05x:** needs the owner's OK, recorded in the ticket.
- **Every speed figure names both sides and the direction.** Write ratios as "<subject> vs <baseline>
  (<version or commit>)", in time taken, and say which way is better: "anvil.js vs anvil-node v0.10.0-rc:
  0.26x time (lower is faster)", or "native acb4602 vs native v0.11.0-rc: 1.007x". Never give a bare "1.02x" or
  "0.5x". Put the label on every table header, report, changelog entry and ticket. Native-vs-previous-native
  (the 1.02x gate), anvil.js-vs-anvil-node (the ≤1.00x gate) and anvil.js-vs-`JSON.parse` (a target, not a
  gate) are different comparisons and must never share a table without labels.
- **The cap is enforced, not just asked for (2026-10-31).** A project hook, `.claude/hooks/require-memcap.py`, refuses
  any Bash command that starts `node`, `python3`, `npm`, `npx`, `make`, `dotnet` or `gradle` (`./gradlew`) on a script or
  target (a bare `make` counts: it builds the default target) without `systemd-run … -p MemoryMax=<limit>` on the same
  command line (`MemoryMax=0` and `infinity` are not limits). `node -e`, `python3 -c`, `python3 -` (script on stdin from a pipe or herestring) and `--version`
  are allowed.
- **No heredocs (owner 2026-12-21).** The same hook refuses any Bash command that contains a heredoc: `<<EOF`, `<<-EOF`,
  `<<'EOF'`, `<< EOF`, a delimiter that is not a word (`<<!`, `<<~`), in a pipeline, after `&&`, `;` or `||`, in `$( )`,
  backticks or a subshell, and in the string of `bash -c`, `sh -c`, `eval` or `ssh`. Write the content to a file with the
  Write tool and use the file (`git commit -F FILE`; a script file run under the cap). Herestrings (`<<<`), `<<` in
  quotes or a `#` comment, `$(( ))`, `(( ))` and `[[ ]]` are not heredocs. Known gaps (a guardrail, not a boundary): a
  shell string built at run time (`eval "$x"`, an alias) and a `$( )` in double quotes after a comment's apostrophe.
- VS Code's scope also runs with `OOMPolicy=continue`, so a runaway kills only itself. Don't work around
  either guard. On 2026-10-30 an uncapped `node` profiling script grew to 26 GB and took VS Code and every agent down.
- **The owner's home directory is not scratch space.** Put temporary state in your session scratchpad or under
  `/tmp`, clean it up on exit, and leave no processes running. Before reporting, `ls -A ~` must be unchanged and
  `pgrep -fa 'firefox|chrom|playwright'` must show nothing of yours.
- **anvldata.com** deploys with `cd site && npx wrangler deploy`. The command publishes everything
  on disk under `site/` except what `.assetsignore` lists, so run `ls -la` first. Only the Technical
  Writer deploys.

## 9. Ports (compliance with Native)

Owner ruling, 2026-12-11. A port is any ANVL implementation that is not Native itself: the pure ports
(Python, then Java, then .NET) and anvil.js. Native is the reference. A port that disagrees with Native is
wrong, whatever the port's own tests say. The grammar is fixed (section 6), and a port never "fixes" Native
behaviour on its own.

1. **Pin.** Every port release names the one Native tag it matches (its `vendor/anvil` pin, or the tag its
   harness was run against). A port never claims to match an untagged Native commit.
2. **Pass everything at the pin, through the public API.** At that tag, a port release must pass 100% of:
   - the reader, writer, builder and schema conformance corpora, byte-exact against Native's expected output.
     The reader is compared through the public-API projection, and also byte-exact through the port's
     internal dump (the full `anvil-dump 2` form, spans included);
   - `conformance/drift-tables.txt`: every error code, name, message and enum. The codes are stable public ABI
     (section 6), so a port mirrors them exactly and never invents its own;
   - the differential fuzzer against Native's `anvil-dump`, with zero differences on the recorded seeds plus a
     fresh run. Every difference found becomes a minimised corpus case before it is fixed;
   - the corpus walker (no loops), and the port's own full suite.
3. **The only exclusions are C-API-only cases.** A case is excluded only when the language's public API cannot
   express it. The list is exact and enforced by a test: an expressible case on the list fails, a missing entry
   fails, and the list never grows to hide a failure. Every other kind of skip is a FAIL.
4. **Moving the pin.** A port moves to a newer Native tag only after it passes rule 2 there. A Native change a
   port has not mirrored yet (a new code, a new vtable slot, a behaviour change) blocks that port's pin move.
   It never ships behind a skip.
5. **TDD and verification as everywhere else.** Section 3 item 8 applies: check-tdd passes every commit, the
   merge guard holds, and an independent verifier passes the branch before it is merged.
6. **Speed is reported, not gated** (owner D3, 2026-11-04). Every port release carries a labelled speed report
   against Native (section 8), but speed alone never blocks it.
7. **What the corpus doesn't pin is not yet guaranteed.** When a port and Native differ on something no corpus
   case covers, the fix starts with a new Native corpus case. If the gap is in an area a port phase is about to
   build, pin it in Native first (for example FR-2611-anvl-conformance-001 before the Python builder phase).
8. **AnvilScript is out of scope until Native finishes it.** Ports cover the data dialects (AML, AMP). Until
   then, a port refuses a `#!asl` document exactly as a `WITH_ASL=0` Native build does: the same code,
   `ANVL_ERR_HEADER_ASL_NOT_SUPPORTED`.

## 10. Parity across every variant (bindings and ports)

Owner ruling, 2026-12-12: "we need bindings and ports to all be on the same page ... when ANVL Native gets an
update, enhancement, fix, etc, we need to be able to know we are working from parity across all variants."
A variant is anything that exposes ANVL outside Native's C API: the pure ports (anvil.js, anvil.py, and
the pure anvil.java port, listed since its last feature phase merged (2026-12-17), and the coming pure anvil.net) and the native-backed bindings (anvl-py-binding, anvl-java-binding (the Java FFM
binding, renamed 2026-12-15) and anvl-net-binding, the .NET binding, renamed 2026-12-22 (assembly Anvil.Net.Interop)). anvil.node and anvil.wasm are retired (owner 2026-12-12: retired with the anvil.js port, which
covers Node and the browser); they are not variants, get no mirror tickets, and their published downloads stay.

1. **A pin is a parity claim.** A variant's `vendor/anvil` pin (or the Native commit its harness runs against)
   moves only after the variant passes 100% of its harness there and mirrors every public change up to it:
   new calls, vtable slots, error codes, behaviour. Section 9 rules 2-4 apply to bindings as well as ports.
   A pin that includes a Native change therefore means "this variant has it".
2. **The parity ledger.** `conformance/parity-ledger.txt` in Native has one line for every Native change that a
   variant must mirror: public behaviour, ABI (calls, vtable slots, structs), error codes, or a new corpus mode.
   The Principal Engineer adds the line when the change merges. Internal refactors, speed work and tooling with
   no public effect get no line.
3. **The parity matrix** is generated from the ledger and each variant's pin (`scripts/parity/`; run `make parity-matrix`, see `scripts/parity/README.md`). For each
   variant it lists the ledger entries its pin does not include. It is the one place to see who lacks what.
4. **Mirror tickets at merge time.** When a ledger line is added, every variant that lacks it gets a Rivet
   ticket in its project, linked to the Native ticket. A variant whose pin is behind has open mirror tickets,
   never a silent gap.
5. **Releases state parity.** A Native release's notes carry the matrix at its tag. A variant release names its
   Native tag and passes everything there (section 9 rule 1).
6. **A fix in any variant is checked in every other.** Owner direction 2026-12-20: "any fixes in one paradigm are
   tested against in the others". Rules 2-4 cover Native changes. This rule covers a defect found and fixed anywhere:
   in Native, a port, a binding, or a harness or tool that several variants each have their own copy of.
   - **Behaviour defects.** These concern what a reader, writer, builder or schema accepts, rejects, reports
     (code, category, position, message) or produces. The fix adds a case to Native's conformance corpus, so that
     every variant runs it. A fix made outside Native comes with a proposed case, and the Principal Engineer
     schedules it. Every variant that fails the case gets a mirror ticket.
   - **Defects in a shared design.** These are in a part that each variant builds for itself: an API layer, the
     failed-document contract, a fuzz driver, a test harness, packaging. The Principal Engineer files a check
     ticket in every variant that has that part, with the reproduction. Each variant either fixes it test-first or
     closes the ticket with evidence that it is not affected: the reproduction it ran and the result.
   - **Closing the loop.** The fix's resolution lists every variant and its result: covered by corpus case X,
     mirror ticket Y, or not affected (with the evidence). A fix is not resolved while any variant is unaccounted for.
7. **Bindings move only to full Native releases** (owner, Rivet Q-121, 2026-12-30: "we only bring bindings to parity
   with full releases"). A binding's `vendor/anvil` pin is a Native release tag, so its parity claim is "100% of
   Native release X". Its mirror tickets are filed when a Native release is cut, not at each merge (rule 4 still
   applies to the ports). A pin between tags is moved to the next release tag at that binding's next pin move.
8. **Frozen variants.** A variant with no consumer may be frozen at a full Native release: it gets no mirror
   tickets, its repo and downloads stay, and the parity matrix marks it frozen. A revived variant moves to the
   then-current release. Frozen since 2026-12-30 (Q-121): anvl-java-binding and anvl-net-binding
   (Anvil.Net.Interop), both at full parity with Native 0.14.1-rc (`parity-matrix.py --strict v0.14.1-rc`).
