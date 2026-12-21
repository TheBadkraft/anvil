#!/usr/bin/env python3
"""Tests for require-memcap.py. Run (capped, STANDARDS section 8):
  systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 -p RuntimeMaxSec=120 -- \
      taskset -c 6-7 python3 .claude/hooks/test_require_memcap.py
"""
import importlib.util
import json
import os
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
HOOK = os.path.join(HERE, "require-memcap.py")
spec = importlib.util.spec_from_file_location("require_memcap", HOOK)
hook = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hook)


def run_hook(command):
    p = subprocess.run([sys.executable, HOOK], input=json.dumps({"tool_input": {"command": command}}), capture_output=True, text=True)
    return json.loads(p.stdout) if p.stdout.strip() else None


def refused(command):
    """True when the hook denies the command because it holds a heredoc."""
    out = run_hook(command)
    return bool(out) and out["hookSpecificOutput"]["permissionDecision"] == "deny" and "heredoc" in out["hookSpecificOutput"]["permissionDecisionReason"]


# FR-2612-anvl-tooling-002 (owner 2026-12-21, "tighten the hook to block heredocs"): every heredoc is refused, wherever it is.
HEREDOCS = [
    "cat <<EOF\nbody\nEOF", "cat <<-EOF\n\tbody\n\tEOF", "cat <<'EOF'\nbody\nEOF", 'cat <<"EOF"\nbody\nEOF', "cat << EOF\nbody\nEOF",
    "cat <<- EOF\nbody\nEOF", "cat << 'EOF'\nbody\nEOF", "cat <<\\EOF\nbody\nEOF", "cat > f.txt <<EOF\nbody\nEOF", "cat<<EOF\nbody\nEOF",
    "python3 - <<'PY'\nprint(1)\nPY", "bash <<EOF\nls\nEOF", "sh <<'X'\nls\nX", "node <<EOF\n1\nEOF",
    "git commit -F - <<'MSG'\nsubject\nMSG", "cat <<EOF | wc -l\nbody\nEOF", "ls && cat <<EOF\nbody\nEOF", "ls; cat <<EOF\nbody\nEOF",
    "false || cat <<EOF\nbody\nEOF", "echo $(cat <<EOF\nbody\nEOF\n)", 'echo "$(cat <<EOF\nbody\nEOF\n)"', "echo `cat <<EOF\nbody\nEOF\n`",
    "(cat <<EOF\nbody\nEOF\n)", "{ cat <<EOF\nbody\nEOF\n}", "if true; then cat <<EOF\nbody\nEOF\nfi", "ls | cat <<EOF\nbody\nEOF",
    "cat 3<<EOF\nbody\nEOF", "echo it's; cat <<EOF\nbody\nEOF", "echo $((1 << 2)) && cat <<EOF\nbody\nEOF",
    "systemd-run -p MemoryMax=4G -- python3 - <<'PY'\nprint(1)\nPY", "x=$(( 1 + 2 )); cat <<EOF\nbody\nEOF", "[[ a == b ]] && cat <<EOF\nbody\nEOF",
    "(( x <<= 1 )); cat <<EOF\nbody\nEOF",
    # a `#` comment with an apostrophe is not a quote that the body's apostrophe closes
    "echo ok # don't\ncat <<EOF\nit's\nEOF", "# don't do this\ncat > f <<EOF\nit's\nEOF", "echo a#b; cat <<EOF\nx\nEOF",
    "echo ${#x}; cat <<EOF\nx\nEOF", "echo $#; cat <<EOF\nx\nEOF", "echo \"#\" ; cat <<EOF\nx\nEOF",
    # delimiters that are not words
    "cat <<!\nx\n!", "cat <<.\nx\n.", "cat <<%EOF\nx\n%EOF", "cat <</\nx\n/", "cat <<-\nx\n", "cat <<~\nx\n~", "cat <<@\nx\n@",
    # a stray `[[` (not a command word) hides nothing
    "echo [[ ; cat <<EOF\nx\nEOF\necho ]]", "echo [[ a << b ]]",
    # a string that a shell runs
    "bash -c 'cat <<EOF\nx\nEOF'", 'sh -c "cat <<EOF\nx\nEOF"', "zsh -c 'cat <<EOF\nx\nEOF'", "eval 'cat <<EOF\nx\nEOF'",
    "ssh host 'cat <<EOF\nx\nEOF'", 'ssh -p 22 host "cat <<EOF\nx\nEOF"', "systemd-run -p MemoryMax=1G -- bash -c 'cat <<EOF\nx\nEOF'",
    "sudo bash -lc 'cat <<EOF\nx\nEOF'", "bash -c \"bash -c 'cat <<EOF\\nx\\nEOF'\"",
]
# Not heredocs: herestrings, `<<` in quotes or in arithmetic and test expressions, and commands without any.
NOT_HEREDOCS = [
    "cat <<< word", "cat <<<'a b'", 'python3 - <<< "print(1)"', "grep x <<<\"$y\"", 'git commit -m "a << b"', "git commit -m 'a <<EOF b'", "echo 'x<<y'",
    'echo "x<<y"', "echo $(( 1 << 2 ))", "echo $((1<<2))", "x=$((1 << 3)); echo $x", "(( x <<= 1 ))", "(( x << 1 ))", "(( y = x<<2 ))",
    "[[ $a -lt 1 ]]", "[[ a << b ]]", "if [[ $x == *'<<'* ]]; then echo y; fi", "grep -n '<<EOF' file", 'grep -n "<<-EOF" file',
    "sed -n '/<<EOF/p' file", 'sed "s/<<EOF/X/" file', "echo $(( 1 << 2 )) $(( 3 << 4 ))", 'echo "$((1 << 2))"', "git status", "ls -l",
    "echo a<<<b", 'echo "it\'s" "a << b"', "echo \\<<EOF", "cat f | node -e 1", "echo '<<' \"<<\"",
    # a comment is not code; `#` inside a word or a quote is text
    "echo x # <<EOF", "# just a comment <<EOF", "echo ok # don't\necho fine", "echo a#b", "echo ${#x} $# a#b", 'echo "# <<" x',
    "echo '#' <<< x", "cat <<< a#b",
    # `[[` as a command word is a test; `<<=` is not a heredoc
    "x && [[ a << b ]]", "if [[ a << b ]]; then echo y; fi", "let 'x<<=1'",
    # strings that a shell runs, without a heredoc
    "bash -c 'echo hi'", 'sh -c "echo a <<< b"', "eval 'echo 1'", "ssh host ls -l", "ssh -p 22 host 'echo \"x << y\"'",
    "bash -c 'echo \"a << b\"'", "systemd-run -p MemoryMax=1G -- bash -c 'echo 1'",
]


class HeredocsAreRefused(unittest.TestCase):
    def test_every_heredoc_form_is_refused_wherever_it_is(self):
        for c in HEREDOCS:
            self.assertTrue(refused(c), c)

    def test_a_herestring_a_quoted_or_arithmetic_double_angle_and_a_plain_command_are_allowed(self):
        for c in NOT_HEREDOCS:
            self.assertIsNone(run_hook(c), c)

    def test_the_refusal_says_what_to_do_instead(self):
        out = run_hook("cat <<EOF\nx\nEOF")
        self.assertIsNotNone(out, "the hook must deny a heredoc")
        reason = out["hookSpecificOutput"]["permissionDecisionReason"]
        self.assertIn("Refused: heredocs are not allowed (owner 2026-12-21).", reason)
        self.assertIn("Write tool", reason)
        self.assertIn("git commit -F FILE", reason)

    def test_a_heredoc_is_refused_even_when_the_command_is_capped(self):
        self.assertTrue(refused("systemd-run -p MemoryMax=4G -- python3 - <<EOF\nx\nEOF"))

    def test_the_memory_cap_refusal_is_unchanged_without_a_heredoc(self):
        out = run_hook("node x.js")
        self.assertIsNotNone(out)
        self.assertIn("runs without a memory cap", out["hookSpecificOutput"]["permissionDecisionReason"])


class QuoteAwareSplitting(unittest.TestCase):
    def test_a_pipe_inside_a_quoted_pattern_is_not_a_separator(self):
        self.assertIsNone(hook.heavy_use('grep -E "a|node --test" file'))
        self.assertIsNone(hook.heavy_use("grep -E 'a|python3 run.py' file"))

    def test_a_semicolon_or_ampersands_inside_quotes_are_not_separators(self):
        self.assertIsNone(hook.heavy_use('echo "x; node app.js"'))
        self.assertIsNone(hook.heavy_use("echo 'a && python3 run.py'"))
        self.assertIsNone(hook.heavy_use('git commit -m "tidy; python3 adapter notes"'))

    def test_a_real_separator_after_a_quoted_one_still_splits(self):
        self.assertEqual(hook.heavy_use('echo "a|b" | node script.js'), "node")
        self.assertEqual(hook.heavy_use('echo "a;b"; python3 run.py'), "python3")


class UnquotedBehaviourIsKept(unittest.TestCase):
    def test_heavy_commands_are_found_after_separators(self):
        self.assertEqual(hook.heavy_use("cat f | node script.js"), "node")
        self.assertEqual(hook.heavy_use("echo hi; python3 run.py"), "python3")
        self.assertEqual(hook.heavy_use("ls && make all"), "make")
        self.assertEqual(hook.heavy_use("(cd x && npm test)"), "npm")
        self.assertEqual(hook.heavy_use("taskset -c 6-7 node x.js"), "node")
        self.assertEqual(hook.heavy_use("FOO=1 node x.js"), "node")

    def test_inline_checks_and_version_queries_are_allowed(self):
        for c in ("node -e '1'", 'python3 -c "print(1)"', "node --version", "python3 -", "make --version", "make -n all"):
            self.assertIsNone(hook.heavy_use(c), c)

    def test_a_heredoc_is_refused_whatever_its_body_says(self):
        # Owner 2026-12-21 ("tighten the hook to block heredocs") replaces the earlier ruling that a heredoc was allowed
        # and only its body lines were examined (BR-2612-anvl-tooling-002).
        self.assertTrue(refused("cat <<'EOF'\nyou run it with node x.js\nEOF"))


class HookOutput(unittest.TestCase):
    def test_denies_an_uncapped_runtime_with_the_cap_command(self):
        out = run_hook("node bench/x.js")
        self.assertEqual(out["hookSpecificOutput"]["permissionDecision"], "deny")
        self.assertIn("systemd-run", out["hookSpecificOutput"]["permissionDecisionReason"])

    def test_allows_a_capped_runtime_and_a_quoted_mention(self):
        self.assertIsNone(run_hook("systemd-run --user --scope -q -p MemoryMax=4G -- node bench/x.js"))
        self.assertIsNone(run_hook('grep -E "a|node --test" notes.md'))


# Regression table (FR-2611-anvl-tooling-001): every command with the runtime the hook must name, or None to allow.
# The hook is a guardrail against a slip, not a security boundary: `eval "$x"` and aliases are out of scope.
BASE = [
    ("node x.js", "node"), ("python3 run.py", "python3"), ("python run.py", "python"), ("python3.11 run.py", "python3.11"),
    ("npm test", "npm"), ("npx tsc", "npx"), ("make all", "make"), ("dotnet build", "dotnet"), ("/usr/bin/node x.js", "node"),
    ("cat f | node script.js", "node"), ("echo hi; python3 run.py", "python3"), ("ls && make all", "make"),
    ("false || npm test", "npm"), ("(cd x && npm test)", "npm"), ("taskset -c 6-7 node x.js", "node"), ("FOO=1 node x.js", "node"),
    ("nice -n 5 python3 x.py", "python3"), ("timeout 60 node x.js", "node"), ("env A=1 B=2 make all", "make"),
    ("time node x.js", "node"), ("nohup node x.js", "node"), ("sudo make install", "make"), ("exec python3 x.py", "python3"),
    ("! node x.js", "node"), ("{ node x.js; }", "node"), ("if true; then node x.js; fi", "node"),
    ("for f in a b; do python3 $f.py; done", "python3"), ("while true; do make all; done", "make"),
    ('echo "a|b" | node script.js', "node"), ('echo "a;b"; python3 run.py', "python3"),
    ("node -e '1'", None), ('python3 -c "print(1)"', None), ("node --version", None), ("python3 -", None), ("npm -v", None),
    ("ls -l", None), ("git status", None), ("echo node x.js", None), ("cat node.js", None), ("grep -r node src", None),
    ('grep -E "a|node --test" file', None), ("grep -E 'a|python3 run.py' file", None), ('echo "x; node app.js"', None),
    ("echo 'a && python3 run.py'", None), ('git commit -m "tidy; python3 adapter notes"', None),
    ("systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 -p RuntimeMaxSec=60 -- node x.js", None),
    ("systemd-run --user --scope -q -p MemoryMax=4G -- taskset -c 6-7 python3 y.py", None),
]
SUBST = [
    ('echo "$(node x.js)"', "node"), ('x="$(python3 y.py)"', "python3"), ('x="$(make all)"', "make"), ("echo $(npm test)", "npm"),
    ("x=$(node y.js)", "node"), ("echo `node x.js`", "node"), ('x="`python3 y.py`"', "python3"), ("x=`make all`", "make"),
    ('echo "a $(echo "$(node x.js)") b"', "node"), ('echo "$(cat f | python3 y.py)"', "python3"), ('f() { echo "$(node x.js)"; }', "node"),
    ('git commit -m "$(npm test)"', "npm"), ('echo "$(ls)"', None), ('x="$(git rev-parse HEAD)"', None),
    ("echo '$(node x.js)'", None), ('echo "\\$(node x.js)"', None), ("echo '`node x.js`'", None), ('echo "$(node -e 1)"', None),
    ('echo "$(date)" "$(whoami)"', None), ("x=$(ls | wc -l)", None),
]
SAME_SEGMENT = [
    ('echo "systemd-run MemoryMax=4G"; node x.js', "node"), ("systemd-run --scope -- node x.js", "node"),
    ("systemd-run -p MemoryMax=4G -- true && node x.js", "node"), ("node x.js # systemd-run -p MemoryMax=4G", "node"),
    ("systemd-run -p MemoryMax=4G -- node a.js; node b.js", "node"), ("echo MemoryMax systemd-run | node x.js", "node"),
    ("systemd-run --user -p RuntimeMaxSec=9 -- python3 y.py", "python3"), ("MemoryMax=4G node x.js", "node"),
    ("systemd-run -p MemoryMax=4G -- node x.js", None), ("systemd-run --property=MemoryMax=2G --scope -- make all", None),
    ("systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 -- taskset -c 6-7 npm test", None),
]
SHELL_STRINGS = [
    ('bash -c "node x.js"', "node"), ("sh -c 'python3 y.py'", "python3"), ('bash -lc "make all"', "make"), ('eval "node x.js"', "node"),
    ("eval node x.js", "node"), ("xargs node", "node"), ("echo a | xargs -n1 python3 y.py", "python3"), ("xargs -I{} node {}", "node"),
    ("find . -name x -exec node {} \\;", "node"), ("find . -exec python3 y.py {} +", "python3"), ('bash -c "echo $(node x.js)"', "node"),
    ("sudo bash -c 'make all'", "make"), ('env X=1 bash -c "npm test"', "npm"), ("time bash -c 'node x.js'", "node"),
    ("bash -c 'bash -c \"node x.js\"'", "node"), ("find . -execdir make {} \\;", "make"),
    ('bash -c "echo hi"', None), ("xargs echo", None), ("find . -name x -exec ls {} \\;", None),
    ('eval "ls"', None), ("bash -c 'node -e 1'", None), ("xargs node -e 1", None), ('systemd-run -p MemoryMax=1G -- bash -c "node x.js"', None),
    ("xargs -n1 systemd-run -p MemoryMax=1G -- node", None), ("find . -type f | xargs grep node", None),
]


WRAPPER_OPTIONS = [
    ("sudo -u bob node x.js", "node"), ("sudo -u bob -g grp make all", "make"), ("sudo -E -u bob python3 x.py", "python3"),
    ("timeout -s KILL 5 node x.js", "node"), ("timeout 5 python3 x.py", "python3"), ("timeout --signal=KILL 5 node x.js", "node"),
    ("timeout -k 1 5s make all", "make"), ("env -u FOO make all", "make"), ("env -i node x.js", "node"), ("env -i A=1 node x.js", "node"),
    ("taskset 0x3 node x.js", "node"), ("taskset 3 python3 x.py", "python3"), ("taskset -c 6-7 node x.js", "node"),
    ("taskset -c 0,1 python3 x.py", "python3"), ("nice -n 5 node x.js", "node"), ("nice -5 make all", "make"),
    ("ionice -c 2 -n 4 node x.js", "node"), ("ionice -c3 python3 x.py", "python3"), ("chrt 10 node x.js", "node"),
    ("chrt -f 10 node x.js", "node"), ("stdbuf -oL node x.js", "node"), ("nohup nice -n 5 node x.js", "node"),
    ("sudo -u bob ls", None), ("timeout -s KILL 5 ls", None), ("env -u FOO ls", None), ("taskset -c 6-7 ls", None),
    ("nice -n 5 ls", None), ("sudo -u bob node -e 1", None), ("chrt 10 ls", None),
    ("systemd-run -p MemoryMax=1G -- sudo -u bob node x.js", None),
]
SCRIPTS = [
    ("bash script.sh", "bash"), ("sh script.sh", "sh"), ("./script.sh", "script.sh"), ("scripts/check-dump-valgrind.sh", "check-dump-valgrind.sh"),
    ("bash -x script.sh", "bash"), ("sudo bash script.sh", "bash"), ("sh -e ./a.sh arg", "sh"), ("env X=1 ./run.sh", "run.sh"),
    ("/abs/path/x.sh", "x.sh"), ("bash scripts/x.sh && true", "bash"), ("ls && ./build.sh", "build.sh"), ("bash -o pipefail x.sh", "bash"),
    ("bash -n script.sh", None), ("bash --version", None), ("bash", None), ("sh -c 'echo hi'", None), ("ls script.sh", None),
    ("cat x.sh", None), ("echo ./x.sh", None), ("grep foo x.sh", None), ("systemd-run -p MemoryMax=1G -- bash script.sh", None),
    ("systemd-run -p MemoryMax=1G -- ./x.sh", None),
]
CAP_FORMS = [
    ("systemd-run --description=MemoryMax -- node x.js", "node"), ('systemd-run --description "MemoryMax=4G" -- node x.js', "node"),
    ("systemd-run -E MemoryMax=1 -- node x.js", "node"), ("systemd-run -p MemorySwapMax=0 -- node x.js", "node"),
    ("systemd-run -p RuntimeMaxSec=MemoryMax -- node x.js", "node"),
    ("systemd-run --property=MemoryMax=4G -- node x.js", None), ("systemd-run -pMemoryMax=4G -- node x.js", None),
    ("systemd-run --property MemoryMax=4G -- node x.js", None), ('systemd-run -p "MemoryMax=4G" -- node x.js', None),
]

GRADLE = [
    ("gradle build", "gradle"), ("./gradlew test", "gradlew"), ("gradlew build", "gradlew"), ("/opt/g/bin/gradle assemble", "gradle"),
    ("gradle -q build", "gradle"), ("gradle -p java test", "gradle"), ("cd java && ./gradlew --no-daemon test", "gradlew"),
    ("timeout 60 gradle build", "gradle"), ("bash -c './gradlew test'", "gradlew"),
    ("gradle --version", None), ("./gradlew -v", None), ("gradle --help", None), ("gradle --stop", None), ("ls gradle", None),
    ("echo gradle build", None), ("systemd-run -p MemoryMax=4G -- ./gradlew test", None), ("cat gradlew", None),
]
# A bare `make` runs the default target, which builds: it is heavy. `make -n`, `--version` and the like stay allowed.
BARE_MAKE = [("make", "make"), ("ls && make", "make"), ("taskset -c 6-7 make", "make"), ("make -j8", "make"),
             ("make --version", None), ("make -n", None), ("make -q all", None), ("systemd-run -p MemoryMax=1G -- make", None)]
NO_CAP = [
    ("systemd-run -p MemoryMax=0 -- node x.js", "node"), ("systemd-run -p MemoryMax=infinity -- node x.js", "node"),
    ("systemd-run --property=MemoryMax=infinity -- python3 y.py", "python3"), ("systemd-run --property MemoryMax=0 -- make all", "make"),
    ("systemd-run -pMemoryMax=0 -- node x.js", "node"), ("systemd-run -p MemoryMax= -- node x.js", "node"),
    ("systemd-run -p MemoryMax=0G -- node x.js", "node"), ("systemd-run -p MemoryMax=max -- node x.js", "node"),
    ("systemd-run -p MemoryMax=0 -p MemoryMax=4G -- node x.js", None), ("systemd-run -p MemoryMax=50% -- node x.js", None),
    ("systemd-run -p MemoryMax=512M -- node x.js", None), ("systemd-run -p MemoryMax=1073741824 -- node x.js", None),
]
ENV_SPLIT = [
    ('env -S "node x.js"', "node"), ("env -S 'FOO=1 python3 y.py'", "python3"), ('env -S"node x.js"', "node"),
    ("env --split-string='make all'", "make"), ('env -S "node x.js" extra', "node"), ("env A=1 -S 'npm test'", "npm"),
    ('env -S "ls -l"', None), ('env -S "node -e 1"', None), ("systemd-run -p MemoryMax=1G -- env -S 'node x.js'", None),
]
WHICH = [
    ("$(which node) x.js", "node"), ("`which node` x.js", "node"), ("$(command -v python3) y.py", "python3"),
    ('"$(which node)" x.js', "node"), ("$(which -a node) x.js", "node"), ("$(readlink -f $(which node)) x.js", "node"),
    ("FOO=1 $(which make) all", "make"), ("x && $(type -p npm) test", "npm"), ("sudo $(which node) x.js", "node"),
    ("$(which ls) -l", None), ("echo $(which node)", None), ("ls -l $(which node)", None), ("$(which node) -e 1", None),
    ("systemd-run -p MemoryMax=1G -- $(which node) x.js", None),
]
# Arithmetic expansion (BR-2612-anvl-tooling-001): `$(( ... ))` runs no command, so it is part of its word and its parentheses
# are not separators; a `$( )` inside it, a `;` inside it (bash then reads a command substitution) and `$( (` are still commands.
ARITHMETIC = [
    ("systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 -- taskset -c 6,7 timeout -s INT 0.$((RANDOM%5+3)) python3 scripts/fuzz.py --mode reader", None),
    ("systemd-run -p MemoryMax=4G -- node x.js $((1+2))", None), ("systemd-run -p MemoryMax=4G -- python3 y.py --n=$(( 2 * 3 )) --x", None),
    ("x=$((1 + 2))", None), ("echo $(( 1 + 2 ))", None), ('echo "$((1+2))"', None), ("echo $((a && b || c))", None),
    ("echo $((python3 x.py))", None), ("echo $((node x.js))", None), ("echo $(( (1+2) * 3 ))", None), ("echo $((1+2)) $((3+4))", None),
    ("python3 x.py $((1+2))", "python3"), ("$((1+2))python3 x.py", "python3"), ("timeout 0.$((RANDOM%5+3)) python3 x.py", "python3"),
    ("node $((1+2)).js", "node"),
    ("echo $((1+2)); python3 x.py", "python3"), ("echo $((1+2)) && node x.js", "node"), ("x=$((1+2)); make all", "make"),
    ("echo $((1+2)) | node x.js", "node"), ("(echo $((1+2)); npm test)", "npm"), ("echo '$((1))'; python3 x.py", "python3"),
    ("echo $((1+2)) & python3 x.py", "python3"), ("echo $((1+2))\npython3 x.py", "python3"),
    ("echo $(( $(python3 x.py) + 1 ))", "python3"), ("echo $(($(node x.js)))", "node"), ('echo "$(( $(make all) + 1 ))"', "make"),
    ("echo $(( `node x.js` + 1 ))", "node"), ("echo $(( $(which node) ))", None), ("$(( $(echo 1) )) python3 x.py", "python3"),
    ("echo $( (python3 x.py) )", "python3"), ("echo $( (cd x && npm test) )", "npm"), ("echo $((python3 x.py); (ls))", "python3"),
    ("echo $((cd x; npm test))", "npm"), ("echo $((ls; node x.js))", "node"), ("echo $( (ls) )", None),
]


class RegressionTable(unittest.TestCase):
    def table(self, rows):
        got = {c: hook.heavy_use(c) for c, _ in rows}
        self.assertEqual(got, dict(rows))

    def test_the_corpus_has_at_least_eighty_commands(self):
        self.assertGreaterEqual(len(BASE) + len(SUBST) + len(SAME_SEGMENT) + len(SHELL_STRINGS), 80)

    def test_base_behaviour(self):
        self.table(BASE)

    def test_substitutions_in_and_out_of_double_quotes(self):
        self.table(SUBST)

    def test_the_cap_exempts_only_the_command_it_wraps(self):
        self.table(SAME_SEGMENT)

    def test_shell_strings_xargs_and_find_exec_are_commands(self):
        self.table(SHELL_STRINGS)

    def test_wrapper_options_with_values_are_skipped(self):
        self.table(WRAPPER_OPTIONS)

    def test_a_script_run_uncapped_is_heavy(self):
        self.table(SCRIPTS)

    def test_only_a_property_memory_max_caps(self):
        self.table(CAP_FORMS)

    def test_gradle_is_heavy(self):
        self.table(GRADLE)

    def test_a_bare_make_is_heavy(self):
        self.table(BARE_MAKE)

    def test_a_memory_max_that_does_not_limit_is_not_a_cap(self):
        self.table(NO_CAP)

    def test_env_split_string_is_a_command_line(self):
        self.table(ENV_SPLIT)

    def test_a_command_named_by_which_is_that_command(self):
        self.table(WHICH)

    def test_an_arithmetic_expansion_is_part_of_its_word_and_runs_no_command(self):
        self.table(ARITHMETIC)

    def test_the_capped_fuzz_command_with_an_arithmetic_timeout_is_allowed(self):
        self.assertIsNone(run_hook(ARITHMETIC[0][0]))


if __name__ == "__main__":
    unittest.main(verbosity=1)
