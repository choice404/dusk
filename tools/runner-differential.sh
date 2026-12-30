#!/usr/bin/env bash
# runner-differential.sh: prove a rewrite of the test runner changed nothing the
# suite can see. The previous release's runner source is taken from git at the
# tag given, built with the previous release's compiler against that tag's own
# stdlib and runtime, and run over the
# current manifest beside the runner built from the current tree (each in its
# own scratch tree, so nothing under target/ moves); both reports must be byte
# identical and both must pass.
#
# Usage: tools/runner-differential.sh <prev-tag> <prev-dusk> <dusk-under-test> [dawn-under-test]
set -u
TAG=${1:?usage: runner-differential.sh <prev-tag> <prev-dusk> <dusk-under-test> [dawn-under-test]}
PREV=${2:?}; BIN=${3:?}; DAWN=${4:-$(dirname "$3")/dawn}
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
PREV=$(realpath "$PREV"); BIN=$(realpath "$BIN"); DAWN=$(realpath "$DAWN")
WORK=$(mktemp -d); trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/old/tests/runner" "$WORK/old/target/dusk-out"
for f in $(git ls-tree --name-only "$TAG" tests/runner/); do git show "$TAG:$f" > "$WORK/old/$f"; done
# Each runner builds with --own=off when its compiler reads the word, see
# tools/stage-flags.sh
# shellcheck source=tools/stage-flags.sh
source "$ROOT/tools/stage-flags.sh"
PREV_OWN_WORDS=$(stage_own_words "$PREV")
# The previous runner builds against its own tag's stdlib and runtime, since the
# tree's stdlib may use surface the previous compiler cannot read
git archive "$TAG" lib runtime | tar x -C "$WORK/old"
# shellcheck disable=SC2016,SC2086
( cd "$WORK/old" && DUSK_HOME="$WORK/old" timeout 600 bash -c 'ulimit -v 25165824; ulimit -t 900; exec nice -n 19 "$0" build "$@" tests/runner/testrun.dusk' "$PREV" $PREV_OWN_WORDS ) || { echo "runner-differential: FAIL: the previous runner does not build"; exit 1; }
OLDRUN="$WORK/old/target/dusk-out/testrun"
mkdir -p "$WORK/new/tests" "$WORK/new/target/dusk-out"
cp -r tests/runner "$WORK/new/tests/runner"
OWN_WORDS=$(stage_own_words "$BIN")
# shellcheck disable=SC2016,SC2086
( cd "$WORK/new" && DUSK_HOME="$ROOT" timeout 600 bash -c 'ulimit -v 25165824; ulimit -t 900; exec nice -n 19 "$0" build "$@" tests/runner/testrun.dusk' "$BIN" $OWN_WORDS ) || { echo "runner-differential: FAIL: the new runner does not build"; exit 1; }
NEWRUN="$WORK/new/target/dusk-out/testrun"
# Fields the previous runner's lint does not know, so a record holding one cannot be
# compared: the 1.17.3 runner reads test, mode, file, args, stdin, out, ok, err_has,
# err_absent, err_eq, argv, code, and special, and 2.0.0 adds flags, env, timeout, and limit_kb. Each such
# record is dropped from one shared copy of the manifest that both runners read, and
# named here, so the two still judge the same records and the new runner alone keeps
# the dropped ones in the suite proper
UNREAD_FIELDS="flags env timeout limit_kb"
MANIFEST="$WORK/goldens.manifest"
awk -v fields="$UNREAD_FIELDS" -v dropped="$WORK/dropped" '
BEGIN { n = split(fields, f, " "); for (i = 1; i <= n; i++) unread[f[i]] = 1 }
function flush() { if (!skip) printf "%s", block; else print name > dropped; block = ""; skip = 0; name = "" }
$0 == "---" { flush(); print; next }
{ block = block $0 "\n"; key = $1; if (key == "test") name = $2; if (key in unread && substr($0, 1, 1) != "#") skip = 1 }
END { flush() }' tests/goldens.manifest > "$MANIFEST" || { echo "runner-differential: FAIL: the manifest filter failed"; exit 1; }
touch "$WORK/dropped"
echo "runner-differential: $(wc -l < "$WORK/dropped") records hold a field the previous runner cannot read ($UNREAD_FIELDS), left out of both runs:"
sed 's/^/  /' "$WORK/dropped"
run_suite() { DUSK_HOME="$ROOT" DUSK_BIN="$BIN" DAWN_BIN="$DAWN" timeout 3000 bash -c 'ulimit -v 12582912; ulimit -t 3600; exec nice -n 19 "$0" "$1"' "$1" "$MANIFEST" > "$2" 2>&1; echo "exit=$?" >> "$2"; }
run_suite "$OLDRUN" "$WORK/old.report"
run_suite "$NEWRUN" "$WORK/new.report"
tail -2 "$WORK/old.report"; tail -2 "$WORK/new.report"
if cmp -s "$WORK/old.report" "$WORK/new.report" && [[ "$(tail -1 "$WORK/new.report")" == "exit=0" ]]; then echo "runner-differential: PASS"; else diff "$WORK/old.report" "$WORK/new.report" | head -20; echo "runner-differential: FAIL"; exit 1; fi
