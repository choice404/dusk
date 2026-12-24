#!/usr/bin/env bash
# dump-differential.sh: prove a compiler change is invisible in every observable
# output. Two compilers are run over the same source set and every dump the
# pipeline can print must be byte identical, with identical exit codes:
# lex, scan, parse, load, desugar, check, check --json, mono, esc, ir,
# ir --target=wasm32, doc, and doc --json.
#
# Both compilers read the same tree through DUSK_HOME, so two correct compilers
# must agree on every dump, the compiler roots included; the allow list (one
# "<stem> <command>" per line, the stem being the path with every "/" turned
# into "_" and the command with its spaces turned into "_", for example
# "tests_dawn_dusktoonew_src_main.dusk check_--json") exists for a deliberate,
# named exception and holds only what a release can name, such as the two
# fixtures whose refusal prints the compiler's own version. A comparison where
# both compilers fail counts as agreement only when their output agrees byte for
# byte, since compile-fail programs are part of the set; the tally also prints
# how many runs succeeded on the new side so a double failure cannot hide.
#
# A release line whose IR change touches nearly every module names a normalizer
# instead of thousands of allow rows: when DUSK_DUMP_NORM names an executable
# filter, both sides of the ir and ir --target=wasm32 commands pass through it
# before the compare, so the tally counts only what the filter does not explain.
# A change to the layout of a value nearly every module holds, which no filter can
# read back, sets DUSK_DUMP_NO_IR=1 instead: neither ir command runs, and the tally
# covers every other dump.
#
# A tree whose standard library reads surface the old compiler does not know makes
# the old compiler refuse inside lib/std/ for every program that imports it, so a
# whole row of such a program says nothing about the program. DUSK_DUMP_HOP_BIN
# names a second baseline for those rows, the previous hop's binary, which reads
# the tree's standard library: once the old compiler's `check` of a source, or the
# row itself, is a refusal inside lib/std/, a row that differs from the old side is
# compared with the hop's output instead, and counts as hop when it agrees. A row
# the hop cannot read either, its own refusal inside lib/std/, falls back to the
# allow list, and so does a row the hop reads and the new compiler prints another
# way, so a verdict a standard library importer moves stays a difference unless the
# allow list names it. The tally prints the three classes, same as the old side,
# same as the hop, and allowed. Before the first row the script holds its refusal
# test to planted outputs, three refusals inside lib/std/, by absolute and relative
# path and in JSON, and two that are not, and stops with exit 2 when one is
# misread.
#
# Usage: [DUSK_DUMP_NORM=filter] [DUSK_DUMP_NO_IR=1] [DUSK_DUMP_HOP_BIN=dusk] tools/dump-differential.sh <old-dusk> <new-dusk> [allow-file] [source-list]
#   source-list defaults to every .dusk under examples/, tests/dawn/*/src/main.dusk,
#   lib/std/*.dusk, tests/runner/testrun.dusk, compiler/dusk.dusk, compiler/dawn.dusk.
# Runs serially and caged; never start one beside a self build.
set -u

OLD=${1:?usage: dump-differential.sh <old-dusk> <new-dusk> [allow-file] [source-list]}
NEW=${2:?usage: dump-differential.sh <old-dusk> <new-dusk> [allow-file] [source-list]}
ALLOW=${3:-}
LIST=${4:-}
NORM=${DUSK_DUMP_NORM:-}
NO_IR=${DUSK_DUMP_NO_IR:-}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
OLD=$(realpath "$OLD"); NEW=$(realpath "$NEW")
if [[ -n "$NORM" ]]; then
  NORM=$(realpath "$NORM")
  [[ -x "$NORM" ]] || { echo "dump-differential: DUSK_DUMP_NORM is not executable: $NORM" >&2; exit 2; }
fi
HOP=${DUSK_DUMP_HOP_BIN:-}
if [[ -n "$HOP" ]]; then
  HOP=$(realpath "$HOP")
  [[ -x "$HOP" ]] || { echo "dump-differential: DUSK_DUMP_HOP_BIN is not executable: $HOP" >&2; exit 2; }
fi
export DUSK_HOME="$ROOT"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

std_refusal() { # <capture>: true when the capture is a refusal inside lib/std/, text or JSON
  # A module of lib/std/ given as the source itself is named by its relative path
  sed "s|$ROOT/lib/std/|lib/std/|g" "$1" > "$1.std"
  grep -Eq '^lib/std/[^:]*: [0-9]+:[0-9]+: error: ' "$1.std" && return 0
  grep -A1 -F '"file": "lib/std/' "$1.std" | grep -q '"severity": "error"'
}

# The refusal test's planted outputs, each read back through std_refusal
plant() { printf '%s\n' "$2" > "$WORK/plant"; std_refusal "$WORK/plant"; [[ $? -eq $1 ]] || { echo "dump-differential: self test misread: $2" >&2; exit 2; }; }
plant 0 "$ROOT/lib/std/string.dusk: 41:20: error: undefined name 'str_ptr'"
plant 0 "$(printf '    {\n      "file": "%s/lib/std/os.dusk",\n      "severity": "error",' "$ROOT")"
plant 0 "lib/std/string.dusk: 41:20: error: undefined name 'str_ptr'"
plant 1 "examples/a.dusk: 3:1: error: undefined name 'str_ptr'"
plant 1 "$ROOT/lib/std/string.dusk is read"

if [[ -z "$LIST" ]]; then
  LIST="$WORK/list"
  { find examples -name "*.dusk" | sort; ls tests/dawn/*/src/main.dusk 2>/dev/null; ls lib/std/*.dusk; echo tests/runner/testrun.dusk; echo compiler/dusk.dusk; echo compiler/dawn.dusk; } > "$LIST"
fi

allowed() { [[ -n "$ALLOW" ]] && grep -Fqx -- "$1 $2" "$ALLOW"; }

normalize() { # <file> <cmd>: rewrite an ir capture in place through the normalizer
  [[ -n "$NORM" ]] || return 0
  case "$2" in ir|"ir --target=wasm32") ;; *) return 0 ;; esac
  "$NORM" < "$1" > "$1.norm" && mv "$1.norm" "$1"
}

run_one() { # <bin> <cmd...> -> stdout+stderr file, exit code appended
  local bin=$1; shift
  timeout 120 bash -c 'ulimit -v 12582912; ulimit -t 300; exec nice -n 19 "$0" "$@"' "$bin" "$@" > "$WORK/out" 2>&1 < /dev/null
  echo "exit=$?" >> "$WORK/out"
}

# Under the hidden switch the new side's check and ir carry --own=off, the 1.x
# reading the two older compilers give every source, see tools/stage-flags.sh
# shellcheck source=tools/stage-flags.sh
source "$ROOT/tools/stage-flags.sh"
NEW_OWN=$(stage_own_words "$NEW")
new_words() { # <cmd>: the new side's spelling of one command
  case "$1" in
    check|"check --json"|ir|"ir --target=wasm32") echo "$1${NEW_OWN:+ $NEW_OWN}" ;;
    *) echo "$1" ;;
  esac
}

COMMANDS=(lex scan parse load desugar check "check --json" mono esc ir "ir --target=wasm32" doc "doc --json")
if [[ "$NO_IR" == 1 ]]; then
  COMMANDS=(lex scan parse load desugar check "check --json" mono esc doc "doc --json")
fi

same=0; differ=0; allowedn=0; okruns=0; hopn=0; hopblind=0
while read -r f; do
  [[ -f "$f" ]] || continue
  stem=$(echo "$f" | tr '/' '_')
  oldblind=0
  for cmd in "${COMMANDS[@]}"; do
    # shellcheck disable=SC2086
    run_one "$OLD" $cmd "$f"; mv "$WORK/out" "$WORK/old"
    # shellcheck disable=SC2086
    run_one "$NEW" $(new_words "$cmd") "$f"; mv "$WORK/out" "$WORK/new"
    grep -qx 'exit=0' "$WORK/new" && okruns=$((okruns+1))
    normalize "$WORK/old" "$cmd"; normalize "$WORK/new" "$cmd"
    # A source the old compiler's check refuses inside lib/std/ is one it cannot read
    if [[ -n "$HOP" && "$cmd" == check ]] && std_refusal "$WORK/old"; then oldblind=1; fi
    base="$WORK/old"
    if cmp -s "$WORK/old" "$WORK/new"; then
      same=$((same+1))
      continue
    fi
    if [[ -n "$HOP" ]] && { [[ $oldblind == 1 ]] || std_refusal "$WORK/old"; }; then
      # shellcheck disable=SC2086
      run_one "$HOP" $cmd "$f"; mv "$WORK/out" "$WORK/hop"
      normalize "$WORK/hop" "$cmd"
      if cmp -s "$WORK/hop" "$WORK/new"; then
        hopn=$((hopn+1))
        # An allow row the hop explains is one the list can drop
        allowed "$stem" "${cmd// /_}" && echo "HOP-EXPLAINS-ALLOW $stem ${cmd// /_}"
        continue
      fi
      base="$WORK/hop"
    fi
    if allowed "$stem" "${cmd// /_}"; then
      allowedn=$((allowedn+1))
      # An allowed row the hop cannot read either is counted on its own
      [[ "$base" == "$WORK/hop" ]] && std_refusal "$WORK/hop" && hopblind=$((hopblind+1))
    else
      differ=$((differ+1))
      against=""
      [[ "$base" == "$WORK/hop" ]] && against=" against the hop"
      echo "DIFF $f [$cmd]$against"
      diff "$base" "$WORK/new" | head -6
    fi
  done
done < "$LIST"

ir_note=""
[[ "$NO_IR" == 1 ]] && ir_note=", ir rows left out"
hop_note=""
[[ -n "$HOP" ]] && hop_note=" hop=$hopn"
blind_note=""
[[ -n "$HOP" ]] && blind_note=", $hopblind allowed rows the hop cannot read either"
echo "dump-differential: same=$same$hop_note allowed=$allowedn differ=$differ (new side succeeded in $okruns runs$ir_note$blind_note)"
[[ $differ -eq 0 ]]
