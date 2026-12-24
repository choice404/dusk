#!/usr/bin/env bash
set -euo pipefail

usage() {
    echo "usage: tools/pyramid.sh <stage0-binary> <compiler-root>" >&2
    echo "       tools/pyramid.sh --chain <compiler-root>" >&2
}

fail() {
    echo "pyramid: $*" >&2
    exit 1
}

if [[ $# -ne 2 ]]; then
    usage
    exit 2
fi

original_pwd=$(pwd)
script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd "$script_dir/.." && pwd)
# The compiler, the package tool, and the runner build with --own=off under the
# hidden switch, through stage_own_words
# shellcheck source=tools/stage-flags.sh
source "$script_dir/stage-flags.sh"

abs_path() {
    case "$1" in
        /*) echo "$1" ;;
        *) echo "$original_pwd/$1" ;;
    esac
}

# With --chain the ladder starts where the ratchet does: the seed tools/seed-chain
# names for this tree, out of the seed cache and checked against the sha256 its
# origin recorded and the version it names itself by, builds stage 0 from the
# compiler root.
chain_mode=no
if [[ "$1" == "--chain" ]]; then
    chain_mode=yes
    # shellcheck source=tools/seed-chain-lib.sh
    source "$script_dir/seed-chain-lib.sh"
    CHAIN_CALLER_PWD=$original_pwd
    chain_load "$repo_root/tools/seed-chain" || { echo "pyramid: tools/seed-chain does not read; fix the lines above" >&2; exit 2; }
    chain_seed=$(seed_cache_take pyramid "$TREE_BUILDER") || exit 2
    stage0=""
else
    stage0=$(abs_path "$1")
    if [[ ! -x "$stage0" ]]; then
        fail "stage0-binary is not executable: $stage0"
    fi
fi
compiler_root=$(abs_path "$2")

if [[ ! -f "$compiler_root" ]]; then
    fail "stage ladder cannot run yet because the compiler root does not exist: $compiler_root"
fi

cd "$repo_root"

work="$repo_root/target/bootstrap-pyramid"
mkdir -p "$work/bin" "$work/ll" "$work/logs" "$work/examples/stage1" "$work/examples/stage2"

# Stage 0 in chain mode is the ratchet's first build, caged the same way: the
# cached seed builds the compiler root plainly, with the tree line's flags.
if [[ "$chain_mode" == "yes" ]]; then
    tree_flags=$(chain_flag_words "$TREE_FLAGS")
    seed_own=$(stage_own_words "$chain_seed")
    echo "stage 0: $TREE_BUILDER from the seed cache builds the dusk compiler source"
    # shellcheck disable=SC2086
    if ! DUSK_HOME="$repo_root" timeout 600 bash -c '
        ulimit -v 25165824
        ulimit -t 900
        exec nice -n 19 "$0" build "$@"
    ' "$chain_seed" $tree_flags $seed_own "$compiler_root"; then
        fail "the seed $TREE_BUILDER failed while building $compiler_root"
    fi
    stage0="$repo_root/target/dusk-out/$(basename "$compiler_root" .dusk)"
    [[ -x "$stage0" ]] || fail "the seed $TREE_BUILDER did not produce executable $stage0"
fi

# The seed is copied aside before anything builds. The compiler's own output
# path is target/dusk-out/dusk, so a seed handed in at that path would be
# overwritten by stage 1's build, and the runner below would then be built by
# stage1 rather than the seed. The copy keeps the trust ordering honest for
# any seed path.
cp "$stage0" "$work/bin/stage0"
chmod +x "$work/bin/stage0"
stage0="$work/bin/stage0"

stage1="$work/bin/stage1"
stage2="$work/bin/stage2"
stage3="$work/bin/stage3"
stage1_ll="$work/ll/stage1-from-stage0.ll"
stage2_ll="$work/ll/stage2-from-stage1.ll"
stage3_ll="$work/ll/stage3-from-stage2.ll"

stem_of() {
    local path=$1
    local base
    base=$(basename "$path")
    echo "${base%.dusk}"
}

first_diff_line() {
    local left=$1
    local right=$2
    local left_label=$3
    local right_label=$4
    local line

    set +e
    line=$(
        diff -u --label "$left_label" --label "$right_label" "$left" "$right" |
            awk '
                substr($0, 1, 3) == "---" { next }
                substr($0, 1, 3) == "+++" { next }
                substr($0, 1, 2) == "@@" { next }
                substr($0, 1, 1) == "-" || substr($0, 1, 1) == "+" { print; exit }
            '
    )
    set -e

    if [[ -n "$line" ]]; then
        echo "$line"
    else
        echo "files differ"
    fi
}

# Whether a compiler understands `build --release`, which arrived in 1.15.1. The
# toolchain builds itself with the flag wherever the builder is new enough and
# plainly wherever it is not, since a seed from an older release would refuse an
# argument it has never heard of. The version is read out of the binary itself
# rather than assumed from the tree it came from.
supports_release() {
    local bin=$1
    local line major minor patch
    line=$("$bin" version 2>/dev/null) || return 1
    line=${line##* }
    IFS=. read -r major minor patch <<<"$line"
    [[ "$major" =~ ^[0-9]+$ ]] || return 1
    [[ "$minor" =~ ^[0-9]+$ ]] || return 1
    [[ "$patch" =~ ^[0-9]+$ ]] || patch=0
    if [[ "$major" -gt 1 ]]; then return 0; fi
    if [[ "$major" -lt 1 ]]; then return 1; fi
    if [[ "$minor" -gt 15 ]]; then return 0; fi
    if [[ "$minor" -lt 15 ]]; then return 1; fi
    if [[ "$patch" -ge 1 ]]; then return 0; fi
    return 1
}

build_compiler_stage() {
    local builder=$1
    local output_bin=$2
    local output_ll=$3
    local label=$4
    local stem
    local emitted_bin
    local emitted_ll
    local release_flag=""
    local own_words

    stem=$(stem_of "$compiler_root")
    own_words=$(stage_own_words "$builder")
    emitted_bin="$repo_root/target/dusk-out/$stem"
    emitted_ll="$repo_root/target/dusk-out/$stem.ll"

    # A stage builds the next one optimized whenever the builder takes the flag.
    # A seed older than 1.15.1 does not, so the first stage off an old seed is a
    # plain build and every stage after it is a release build. Only the emitted
    # IR is compared across stages, and the flag reaches clang rather than the
    # compiler, so the ladder's collapse and fixpoint checks are untouched by it;
    # the binary sha is what moves, once, where the optimization starts.
    if supports_release "$builder"; then
        release_flag="--release"
        echo "$label (--release)"
    else
        echo "$label"
    fi
    [[ -z "$own_words" ]] || echo "$label builds with $own_words"
    # Every self build runs caged: 24GB address space, a CPU ceiling, lowest
    # priority, an outer wall clock timeout.
    # shellcheck disable=SC2086
    if ! DUSK_HOME="$repo_root" timeout 600 bash -c '
        ulimit -v 25165824
        ulimit -t 900
        exec nice -n 19 "$0" build "$@"
    ' "$builder" $release_flag $own_words "$compiler_root"; then
        fail "$label failed while building $compiler_root"
    fi

    [[ -x "$emitted_bin" ]] || fail "$label did not produce executable $emitted_bin"
    [[ -f "$emitted_ll" ]] || fail "$label did not produce LLVM IR $emitted_ll"

    cp "$emitted_bin" "$output_bin"
    cp "$emitted_ll" "$output_ll"
    chmod +x "$output_bin"
}

print_stage_sha256() {
    local label=$1
    local binary=$2
    local ll=$3

    echo "$label binary sha256: $(sha256sum "$binary" | cut -d' ' -f1)"
    echo "$label LLVM IR sha256: $(sha256sum "$ll" | cut -d' ' -f1)"
}

stage_supports_build() {
    local builder=$1
    local stdout_path="$work/logs/stage1-build-probe.stdout"
    local stderr_path="$work/logs/stage1-build-probe.stderr"
    local combined_path="$work/logs/stage1-build-probe.combined"
    local status

    set +e
    DUSK_HOME="$repo_root" "$builder" build /dev/null >"$stdout_path" 2>"$stderr_path"
    status=$?
    set -e

    cat "$stdout_path" "$stderr_path" >"$combined_path"

    if [[ "$status" -ne 0 ]] && grep -Eq "dusk1?: unknown command" "$combined_path"; then
        return 1
    fi

    return 0
}

build_example_ll() {
    local builder=$1
    local file=$2
    local output_ll=$3
    local label=$4
    local safe=$5
    local status

    # The ir command emits the same text a build writes to its .ll without
    # invoking clang, so the cross stage comparison stays link free.
    set +e
    DUSK_HOME="$repo_root" "$builder" ir "$file" \
        >"$output_ll" \
        2>"$work/logs/$label-$safe.stderr"
    status=$?
    set -e

    if [[ "$status" -ne 0 ]]; then
        rm -f "$output_ll"
    fi

    return "$status"
}

compare_example_ir() {
    local file=$1
    local rel
    local safe
    local ll1
    local ll2
    local status1
    local status2

    rel=${file#"$repo_root/"}
    safe=${rel//\//__}
    safe=${safe%.dusk}
    ll1="$work/examples/stage1/$safe.ll"
    ll2="$work/examples/stage2/$safe.ll"

    if build_example_ll "$stage1" "$file" "$ll1" "stage1" "$safe"; then
        status1=0
    else
        status1=$?
    fi

    if build_example_ll "$stage2" "$file" "$ll2" "stage2" "$safe"; then
        status2=0
    else
        status2=$?
    fi

    if [[ "$status1" -ne "$status2" ]]; then
        fail "stage1 and stage2 disagree on build status for $rel: $status1 vs $status2"
    fi

    if [[ "$status1" -ne 0 ]]; then
        rejected_examples=$((rejected_examples + 1))
        return
    fi

    if ! cmp -s "$ll1" "$ll2"; then
        echo "pyramid: LLVM IR mismatch for $rel" >&2
        echo "first diff: $(first_diff_line "$ll1" "$ll2" "stage1 $rel" "stage2 $rel")" >&2
        exit 1
    fi

    compared_examples=$((compared_examples + 1))
}

# Stage 1 proves the dusk compiler source can be translated by the trusted
# stage0 compiler. The resulting stage1 is trustworthy only through stage0.
build_compiler_stage "$stage0" "$stage1" "$stage1_ll" "stage 1: stage0 builds the dusk compiler source"
print_stage_sha256 "stage1" "$stage1" "$stage1_ll"

if ! stage_supports_build "$stage1"; then
    echo "stage 1 check: SKIP (stage1 has no build command)"
    echo "stage 2: SKIP (stage1 has no build command)"
    echo "stage 3: SKIP (stage1 has no build command)"
    echo "stage 2 check: SKIP (stage1 has no build command)"
    exit 0
fi

# The golden suite must pass when the compiler under test is stage1. The
# runner is built once by stage0, before stage1 is trusted, and honors DUSK_BIN
# like the old harness did. stage0 is the binary the script received, or with
# --chain the tree compiler the cached seed built, so there the runner comes
# from that compiler rather than the seed, and the fixpoint below compares the
# third and fourth builds from the seed instead of the second and third.
# Sequential by design, so the suite's own builds never run beside a stage.
echo "build the test runner with the stage0 compiler"
runner_release_flag=""
if supports_release "$stage0"; then
    runner_release_flag="--release"
fi
runner_own=$(stage_own_words "$stage0")
# shellcheck disable=SC2086
if ! DUSK_HOME="$repo_root" "$stage0" build $runner_release_flag $runner_own tests/runner/testrun.dusk; then
    fail "the stage0 compiler failed to build the test runner"
fi
testrun="$repo_root/target/dusk-out/testrun"
# The dawn records in the suite drive the package tool, so each stage under
# test builds dawn from the current source first and the suite is pointed at
# that build through DAWN_BIN, the same trust ordering as the compiler itself.
build_dawn_with() {
    local builder=$1
    local dest=$2
    local release_flag=""
    local own_words
    own_words=$(stage_own_words "$builder")
    rm -f "$repo_root/target/dusk-out/dawn"
    if supports_release "$builder"; then
        release_flag="--release"
    fi
    # shellcheck disable=SC2086
    if ! DUSK_HOME="$repo_root" timeout 600 bash -c '
        ulimit -v 25165824
        ulimit -t 900
        exec nice -n 19 "$0" build "$@"
    ' "$builder" $release_flag $own_words "$repo_root/compiler/dawn.dusk"; then
        fail "$(basename "$builder") failed to build the package tool"
    fi
    [[ -x "$repo_root/target/dusk-out/dawn" ]] || fail "$(basename "$builder") produced no package tool"
    cp "$repo_root/target/dusk-out/dawn" "$dest"
    chmod +x "$dest"
}
echo "stage 1 check: build the package tool with stage1"
build_dawn_with "$stage1" "$work/bin/dawn1"
echo "stage 1 check: run golden suite against stage1"
if ! DUSK_HOME="$repo_root" DUSK_BIN="$stage1" DAWN_BIN="$work/bin/dawn1" "$testrun" tests/goldens.manifest; then
    fail "golden suite failed against stage1"
fi

# Stage 2 is built by the now validated stage1. The build is timed and its
# peak resident set sampled, the recorded cost of a full self build.
stage2_t0=$(date +%s)
build_compiler_stage "$stage1" "$stage2" "$stage2_ll" "stage 2: stage1 builds the dusk compiler source" &
stage2_build_pid=$!
descendants() {
    local p
    for p in $(pgrep -P "$1" 2>/dev/null); do
        echo "$p"
        descendants "$p"
    done
}
stage2_peak_kb=0
while kill -0 "$stage2_build_pid" 2>/dev/null; do
    for pid in "$stage2_build_pid" $(descendants "$stage2_build_pid"); do
        rss=$(awk '/VmRSS/ {print $2}' "/proc/$pid/status" 2>/dev/null || echo 0)
        if [[ "${rss:-0}" -gt "$stage2_peak_kb" ]]; then stage2_peak_kb=$rss; fi
    done
    sleep 2
done
wait "$stage2_build_pid" || fail "stage 2 self build failed"
stage2_t1=$(date +%s)
echo "stage 2 self build: $((stage2_t1 - stage2_t0))s wall, peak resident ~$((stage2_peak_kb / 1024))MB"
print_stage_sha256 "stage2" "$stage2" "$stage2_ll"

# The collapse check: the IR stage1 emits for the compiler source must byte
# equal the IR stage0 emitted for it. A mismatch means the compiler's output
# depends on something other than the source and DUSK_HOME.
if ! cmp -s "$stage1_ll" "$stage2_ll"; then
    echo "pyramid: stage1 and stage2 compiler LLVM IR differ" >&2
    echo "first diff: $(first_diff_line "$stage1_ll" "$stage2_ll" "stage1 compiler IR" "stage2 compiler IR")" >&2
    exit 1
fi
echo "collapse check: stage2 compiler IR byte equals stage1's"

# Stage1 and stage2 should compile every golden example to the same LLVM IR.
# Examples that both compilers reject are counted separately; a status mismatch
# is still a bootstrap failure. The same loop doubles as the determinism run:
# stage1 emits each accepted example twice and the two dumps must byte match.
echo "stage 2 check: compare stage1 and stage2 emitted LLVM IR for examples"
compared_examples=0
rejected_examples=0
while IFS= read -r -d '' example; do
    compare_example_ir "$example"
done < <(find "$repo_root/examples" -type f -name '*.dusk' -print0 | sort -z)
echo "stage 2 check: matched $compared_examples compiled examples, $rejected_examples rejected by both"

echo "determinism check: stage1 emits each accepted example twice"
stable_examples=0
while IFS= read -r -d '' example; do
    rel=${example#"$repo_root/"}
    safe=${rel//\//__}
    safe=${safe%.dusk}
    ll_a="$work/examples/stage1/$safe.ll"
    [[ -f "$ll_a" ]] || continue
    if ! DUSK_HOME="$repo_root" "$stage1" ir "$example" >"$work/examples/stage1/$safe.rerun.ll" 2>/dev/null; then
        fail "stage1 accepted $rel once and rejected it on the rerun"
    fi
    if ! cmp -s "$ll_a" "$work/examples/stage1/$safe.rerun.ll"; then
        fail "stage1 emitted different IR for $rel across two runs"
    fi
    rm -f "$work/examples/stage1/$safe.rerun.ll"
    stable_examples=$((stable_examples + 1))
done < <(find "$repo_root/examples" -type f -name '*.dusk' -print0 | sort -z)
echo "determinism check: $stable_examples examples byte stable across two stage1 runs"

# Stage 3 is built by stage2. Once the bootstrap has converged, the compiler IR
# that produced stage2 and the compiler IR that produced stage3 are identical.
build_compiler_stage "$stage2" "$stage3" "$stage3_ll" "stage 3: stage2 builds the dusk compiler source"
print_stage_sha256 "stage3" "$stage3" "$stage3_ll"

# The fixpoint check compares two consecutive self builds of the same source. It
# compares the emitted IR rather than the binaries, which is what lets a stage be
# built at a different optimization level than the stage before it without saying
# anything about whether the compiler converged.
if ! cmp -s "$stage2_ll" "$stage3_ll"; then
    echo "pyramid: stage2 and stage3 compiler LLVM IR differ" >&2
    echo "first diff: $(first_diff_line "$stage2_ll" "$stage3_ll" "stage2 compiler IR" "stage3 compiler IR")" >&2
    exit 1
fi
echo "fixpoint check: stage3 compiler IR byte equals stage2's"

# The golden suite runs once more with stage2 as the compiler under test, the
# closing clause of the ladder: the self built compiler passes its own suite.
echo "stage 2 check: build the package tool with stage2"
build_dawn_with "$stage2" "$work/bin/dawn2"
echo "stage 2 check: run golden suite against stage2"
if ! DUSK_HOME="$repo_root" DUSK_BIN="$stage2" DAWN_BIN="$work/bin/dawn2" "$testrun" tests/goldens.manifest; then
    fail "golden suite failed against stage2"
fi

echo "pyramid complete: stage1, stage2, and stage3 matched the bootstrap checks"
print_stage_sha256 "stage1" "$stage1" "$stage1_ll"
print_stage_sha256 "stage2" "$stage2" "$stage2_ll"
print_stage_sha256 "stage3" "$stage3" "$stage3_ll"
