#!/bin/sh
# testrun-selftest.sh: prove the dusk test runner itself. Builds the runner, runs
# it against tests/selftest.manifest, and asserts that the set of failing records
# is exactly the deliberate _bad set and that the tally is fourteen passed,
# fifteen failed. A green run here means the runner accepts a correct expectation
# and rejects a wrong one across every mode, the flags, env, and code fields, and
# the stderr checks of check_ok and tool, that it refuses a manifest holding a
# raw NUL byte with exit 2, that a record's timeout raises its cap and nothing
# but a whole number of seconds is one, and the same of a record's limit_kb and its
# address space.
#
# Run from anywhere; the script places itself at the repository root, which the
# runner requires since manifest paths are relative to it.

set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

DUSK="${DUSK:-$ROOT/target/dusk-out/dusk}"
if [ ! -x "$DUSK" ]; then
    echo "selftest: no compiler at $DUSK; build one first (see tools/bootstrap.sh) or set DUSK" >&2
    exit 1
fi

# The runner builds with --own=off under the hidden switch, see tools/stage-flags.sh
. "$ROOT/tools/stage-flags.sh"
OWN_WORDS=$(stage_own_words "$DUSK")

echo "selftest: building the runner"
# shellcheck disable=SC2086
DUSK_HOME="$ROOT" "$DUSK" build $OWN_WORDS tests/runner/testrun.dusk >/dev/null

OUT=$(mktemp)
trap 'rm -f "$OUT"' EXIT

set +e
DUSK_HOME="$ROOT" DUSK_BIN="$DUSK" target/dusk-out/testrun tests/selftest.manifest >"$OUT" 2>&1
CODE=$?
set -e

cat "$OUT"

FAILS=1

if [ "$CODE" -eq 0 ]; then
    echo "selftest: FAIL: the runner exited 0, but the manifest has deliberate failures" >&2
    FAILS=0
fi

EXPECTED="buildfail_bad checkfail_bad checkflags_bad checkok_bad checkokerrabsent_bad checkokerrhas_bad code_bad env_bad errabsent_bad flags_bad run_bad runraw_bad special_bad tool_bad toolerr_bad"
GOT=$(grep '^FAIL ' "$OUT" | awk '{print $2}' | sort | tr '\n' ' ' | sed 's/ *$//')
if [ "$GOT" != "$EXPECTED" ]; then
    echo "selftest: FAIL: failing set mismatch" >&2
    echo "  expected: $EXPECTED" >&2
    echo "  got:      $GOT" >&2
    FAILS=0
fi

if ! grep -q '^testrun: 29 tests, 14 passed, 15 failed$' "$OUT"; then
    echo "selftest: FAIL: summary line is not '29 tests, 14 passed, 15 failed'" >&2
    FAILS=0
fi

# A manifest holding a raw NUL byte is refused whole with exit 2 before any record
# runs, since the text after the NUL would otherwise parse as part of a value. The
# fixture is one good record with a NUL inside its expected output.
NULM=$(mktemp)
trap 'rm -f "$OUT" "$NULM"' EXIT
printf 'test nul_inside\nmode run\nfile examples/hello.dusk\nout Hello\000, world\\n\n' >"$NULM"
set +e
NULOUT=$(DUSK_HOME="$ROOT" DUSK_BIN="$DUSK" target/dusk-out/testrun "$NULM" 2>&1)
NULCODE=$?
set -e
if [ "$NULCODE" -ne 2 ]; then
    echo "selftest: FAIL: a manifest holding a raw NUL exited $NULCODE, not 2" >&2
    FAILS=0
elif ! printf '%s\n' "$NULOUT" | grep -q 'contains a NUL byte'; then
    echo "selftest: FAIL: a manifest holding a raw NUL was not refused by name" >&2
    echo "$NULOUT" >&2
    FAILS=0
else
    echo "selftest: a manifest holding a raw NUL is refused with exit 2"
fi

# A record's timeout field raises the cap of its own command. The program sleeps past
# the run's cap of two seconds, so the record with no field times out and the one with
# a longer cap of its own passes, while a cap shorter than the run's lowers nothing.
SLOWD=target/testrun-selftest
mkdir -p "$SLOWD"
cat >"$SLOWD/slow.dusk" <<'DUSK'
@paradigm procedural
@import std.concurrent.thread

func main() -> int32 {
    sleep_ms(3000)
    println("woke")
    return 0
}
DUSK
printf 'test short_cap\nmode run\nfile %s/slow.dusk\nout woke\\n\n---\ntest own_cap\nmode run\nfile %s/slow.dusk\ntimeout 60\nout woke\\n\n' "$SLOWD" "$SLOWD" >"$SLOWD/slow.manifest"
printf 'test low_cap\nmode run\nfile %s/slow.dusk\ntimeout 1\nout woke\\n\n' "$SLOWD" >"$SLOWD/low.manifest"
set +e
SLOWOUT=$(DUSK_HOME="$ROOT" DUSK_BIN="$DUSK" target/dusk-out/testrun "$SLOWD/slow.manifest" --timeout 2 2>&1)
LOWOUT=$(DUSK_HOME="$ROOT" DUSK_BIN="$DUSK" target/dusk-out/testrun "$SLOWD/low.manifest" 2>&1)
set -e
if printf '%s\n' "$SLOWOUT" | grep -q '^FAIL short_cap .*timed out' \
    && printf '%s\n' "$SLOWOUT" | grep -q '^testrun: 2 tests, 1 passed, 1 failed$' \
    && printf '%s\n' "$LOWOUT" | grep -q '^testrun: 1 tests, 1 passed, 0 failed$'; then
    echo "selftest: a record's timeout raises its own cap and lowers none"
else
    echo "selftest: FAIL: a record's timeout did not raise its own cap alone" >&2
    printf '%s\n%s\n' "$SLOWOUT" "$LOWOUT" >&2
    FAILS=0
fi

# A timeout that is no whole number of seconds, or that sits on a special, is a lint
# error, so nothing in the manifest runs.
printf 'test zero_cap\nmode run\nfile examples/hello.dusk\ntimeout 0\n---\ntest word_cap\nmode run\nfile examples/hello.dusk\ntimeout soon\n---\ntest special_cap\nmode special\nspecial seed_chain_selftest\ntimeout 90\n' >"$SLOWD/lint.manifest"
set +e
LINTOUT=$(DUSK_HOME="$ROOT" DUSK_BIN="$DUSK" target/dusk-out/testrun "$SLOWD/lint.manifest" 2>&1)
LINTCODE=$?
set -e
if [ "$LINTCODE" -eq 1 ] \
    && [ "$(printf '%s\n' "$LINTOUT" | grep -c 'timeout must be a whole number of seconds, 1 or more')" -eq 2 ] \
    && printf '%s\n' "$LINTOUT" | grep -q "mode 'special' takes no 'timeout'"; then
    echo "selftest: a timeout that names no cap is refused before anything runs"
else
    echo "selftest: FAIL: a bad timeout field was not refused, exit $LINTCODE" >&2
    printf '%s\n' "$LINTOUT" >&2
    FAILS=0
fi

# A record's limit_kb field raises the address space cap of its own command. The program
# prints the cap it runs under, so each record names the one it must see: the run's own,
# the larger one a record asks for, and the run's again where a record asks for less.
# The second run has no --limit-kb and a soft cage around it, which a record may pass.
cat >"$SLOWD/cage.dusk" <<'DUSK'
@paradigm procedural

foreign "C" {
    func getrlimit(resource: int32, rlim: *raw int64) -> int32
}

func main() -> int32 {
    lim: *raw int64 = alloc_bytes(16)
    if getrlimit(9, lim) != 0 { return 1 }
    println(lim[0] / 1024)
    free(lim)
    return 0
}
DUSK
printf 'test run_cage\nmode run\nfile %s/cage.dusk\nout 8000000\\n\n---\ntest own_cage\nmode run\nfile %s/cage.dusk\nlimit_kb 9000000\nout 9000000\\n\n---\ntest low_cage\nmode run\nfile %s/cage.dusk\nlimit_kb 4000000\nout 8000000\\n\n' "$SLOWD" "$SLOWD" "$SLOWD" >"$SLOWD/cage.manifest"
printf 'test shell_cage\nmode run\nfile %s/cage.dusk\nout 8000000\\n\n---\ntest past_shell_cage\nmode run\nfile %s/cage.dusk\nlimit_kb 9000000\nout 9000000\\n\n' "$SLOWD" "$SLOWD" >"$SLOWD/shell.manifest"
set +e
CAGEOUT=$(DUSK_HOME="$ROOT" DUSK_BIN="$DUSK" target/dusk-out/testrun "$SLOWD/cage.manifest" --limit-kb 8000000 2>&1)
SHELLOUT=$(ulimit -S -v 8000000; DUSK_HOME="$ROOT" DUSK_BIN="$DUSK" target/dusk-out/testrun "$SLOWD/shell.manifest" 2>&1)
set -e
if printf '%s\n' "$CAGEOUT" | grep -q '^testrun: 3 tests, 3 passed, 0 failed$' \
    && printf '%s\n' "$SHELLOUT" | grep -q '^testrun: 2 tests, 2 passed, 0 failed$'; then
    echo "selftest: a record's limit_kb raises its own cage and lowers none"
else
    echo "selftest: FAIL: a record's limit_kb did not raise its own cage alone" >&2
    printf '%s\n%s\n' "$CAGEOUT" "$SHELLOUT" >&2
    FAILS=0
fi

# A limit_kb that is no whole number of kilobytes, or that sits on a special, is a lint
# error, as a timeout of either kind is.
printf 'test zero_cage\nmode run\nfile examples/hello.dusk\nlimit_kb 0\n---\ntest word_cage\nmode run\nfile examples/hello.dusk\nlimit_kb 16g\n---\ntest special_cage\nmode special\nspecial seed_chain_selftest\nlimit_kb 9000000\n' >"$SLOWD/cagelint.manifest"
set +e
LINTOUT=$(DUSK_HOME="$ROOT" DUSK_BIN="$DUSK" target/dusk-out/testrun "$SLOWD/cagelint.manifest" 2>&1)
LINTCODE=$?
set -e
if [ "$LINTCODE" -eq 1 ] \
    && [ "$(printf '%s\n' "$LINTOUT" | grep -c 'limit_kb must be a whole number of kilobytes, 1 or more')" -eq 2 ] \
    && printf '%s\n' "$LINTOUT" | grep -q "mode 'special' takes no 'limit_kb'"; then
    echo "selftest: a limit_kb that names no cage is refused before anything runs"
else
    echo "selftest: FAIL: a bad limit_kb field was not refused, exit $LINTCODE" >&2
    printf '%s\n' "$LINTOUT" >&2
    FAILS=0
fi

if [ "$FAILS" -eq 1 ]; then
    echo "selftest: PASS"
    exit 0
fi
echo "selftest: FAIL"
exit 1
