#!/usr/bin/env bash
# ratchet.sh: prove the ratchet rule at a release gate. The seed of this tree, the
# builder tools/seed-chain names on its tree line, must build the current compiler
# source and the package tool, and the binary it produces must pass the golden
# suite. Run this before cutting any release; success means a machine holding only
# the seed can reach this tree from source.
#
# usage: tools/ratchet.sh [--any-seed] [<seed-dusk-binary>]
#
# With no argument the seed comes out of the seed cache that tools/bootstrap.sh
# fills, ${DUSK_SEED_DIR:-${XDG_CACHE_HOME:-~/.cache}/dusk/seeds}/<tag>/dusk, checked
# against the sha256 its origin file recorded and the version it names itself by;
# when it is not there, or fails a check, the script stops with the command that
# fills the cache. A binary named on the command line must be the release binary
# the chain pins for that seed, by its version and its sha256, and is refused
# otherwise; --any-seed runs it anyway, with a warning and a PASS that says so.
# Every build passes the flags the tree line gives.
set -euo pipefail

usage() {
    echo "usage: tools/ratchet.sh [--any-seed] [<seed-dusk-binary>]" >&2
    exit 2
}

any_seed=no
seed_arg=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --any-seed)
            any_seed=yes
            shift
            ;;
        -*)
            usage
            ;;
        *)
            [[ -z "$seed_arg" ]] || usage
            seed_arg=$1
            shift
            ;;
    esac
done

original_pwd=$(pwd)
script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd "$script_dir/.." && pwd)
# shellcheck source=tools/seed-chain-lib.sh
source "$script_dir/seed-chain-lib.sh"
# shellcheck source=tools/stage-flags.sh
source "$script_dir/stage-flags.sh"
CHAIN_CALLER_PWD=$original_pwd

chain_load "$repo_root/tools/seed-chain" || { echo "ratchet: tools/seed-chain does not read; fix the lines above" >&2; exit 2; }
tree_flags=$(chain_flag_words "$TREE_FLAGS")
tree_index=$(chain_index_of "$TREE_BUILDER")

# A seed that is not the one the chain names stops the gate, or with --any-seed
# warns and lets it run, and the gate's PASS then says so.
off_chain=""
refuse_seed() {
    if [[ "$any_seed" == "yes" ]]; then
        echo "ratchet: warning: $1; running it because of --any-seed" >&2
        off_chain=yes
        return
    fi
    echo "ratchet: $1" >&2
    echo "seed the cache from the $TREE_BUILDER release artifact and rerun with no argument:" >&2
    seed_fill_commands "$TREE_BUILDER" >&2
    echo "or pass --any-seed to run this binary anyway" >&2
    exit 2
}

if [[ -z "$seed_arg" ]]; then
    prev=$(seed_cache_take ratchet "$TREE_BUILDER") || exit 2
    echo "ratchet: the seed is $TREE_BUILDER from the seed cache, $prev"
else
    case "$seed_arg" in
        /*) prev=$seed_arg ;;
        *) prev=$original_pwd/$seed_arg ;;
    esac
    [[ -x "$prev" ]] || { echo "ratchet: seed binary is not executable: $prev" >&2; exit 2; }
    named=$(binary_tag "$prev" || echo "an unknown version")
    sum=$(file_sha256 "$prev")
    if [[ "$named" != "$TREE_BUILDER" ]]; then
        refuse_seed "$prev is $named, and tools/seed-chain names $TREE_BUILDER as the seed of this tree"
    elif [[ "$sum" != "${CHAIN_BIN_SUMS[$tree_index]}" ]]; then
        refuse_seed "$prev calls itself $TREE_BUILDER, but its sha256 is $sum, and the $TREE_BUILDER release binary's is ${CHAIN_BIN_SUMS[$tree_index]}"
    fi
fi

cd "$repo_root"

# The self build overwrites target/dusk-out, so a previous binary living
# there would be replaced by the very build it is supposed to prove, and the
# gate would prove nothing. Refuse it.
case "$(realpath "$prev")" in
    "$repo_root"/target/dusk-out/*)
        echo "ratchet: the seed binary must live outside target/dusk-out; the self build overwrites that directory" >&2
        exit 2
        ;;
esac

# Every self build runs caged: 24GB address space, a CPU ceiling, lowest
# priority, and an outer wall clock timeout, so a runaway build cannot take
# the machine down. A seed that reads --own=off takes it under the hidden switch,
# see tools/stage-flags.sh.
caged_build() {
    local builder=$1
    local source=$2
    local own_words
    own_words=$(stage_own_words "$builder")
    # shellcheck disable=SC2086
    timeout 600 bash -c '
        ulimit -v 25165824
        ulimit -t 900
        exec nice -n 19 "$0" build "$@"
    ' "$builder" $tree_flags $own_words "$source"
}

# The source path is passed absolute: fault location strings embed the path
# as spelled, and the stage ladder builds absolute, so a relative spelling
# would emit IR that differs from the release's recorded hash.
echo "ratchet: the seed builds the compiler source"
DUSK_HOME="$repo_root" caged_build "$prev" "$repo_root/compiler/dusk.dusk" \
    || { echo "ratchet: FAIL: the seed cannot build compiler/dusk.dusk" >&2; exit 1; }
new_dusk="$repo_root/target/dusk-out/dusk"
[[ -x "$new_dusk" ]] || { echo "ratchet: FAIL: build produced no $new_dusk" >&2; exit 1; }

echo "ratchet: the seed builds the test runner"
DUSK_HOME="$repo_root" caged_build "$prev" tests/runner/testrun.dusk \
    || { echo "ratchet: FAIL: the seed cannot build the test runner" >&2; exit 1; }

echo "ratchet: the seed builds the package tool"
DUSK_HOME="$repo_root" caged_build "$prev" "$repo_root/compiler/dawn.dusk" \
    || { echo "ratchet: FAIL: the seed cannot build compiler/dawn.dusk" >&2; exit 1; }
new_dawn="$repo_root/target/dusk-out/dawn"
[[ -x "$new_dawn" ]] || { echo "ratchet: FAIL: build produced no $new_dawn" >&2; exit 1; }

echo "ratchet: golden suite against the freshly built compiler"
DUSK_HOME="$repo_root" DUSK_BIN="$new_dusk" DAWN_BIN="$new_dawn" timeout 3000 bash -c '
    ulimit -v 12582912
    ulimit -t 3600
    exec nice -n 19 target/dusk-out/testrun tests/goldens.manifest
' || { echo "ratchet: FAIL: golden suite failed under the new compiler" >&2; exit 1; }

if [[ -n "$off_chain" ]]; then
    echo "ratchet: PASS with --any-seed; the seed is not the $TREE_BUILDER release binary, so this does not prove the chain"
    exit 0
fi
echo "ratchet: PASS"
