#!/usr/bin/env bash
# bootstrap.sh: stand up a dusk compiler on a machine that has none. Feed it a
# release artifact, either the dusk binary itself or the compiler's own LLVM IR
# (dusk.ll, optionally xz compressed), and it produces target/dusk-out/dusk
# built from this tree's source. The .ll path trusts only text plus clang: the
# IR is linked against the C runtime of its own tag into a seed, and the seed
# rebuilds the compiler from source.
#
# usage: tools/bootstrap.sh [--from <tag>] [--no-tree] <dusk-binary | dusk.ll | dusk.ll.xz>
#
# The walk follows tools/seed-chain. The artifact names a hop: --from names it
# outright, a binary names itself through `dusk version`, and a .ll is taken to be
# the hop that builds this tree. The artifact must be that hop's release artifact:
# a binary's sha256, or the sha256 of a .ll once it is decompressed, must equal the
# sum the hop's chain line records, so a binary that only prints the right version
# never starts a walk. Every tag the walk reads out of git must name the commit its
# chain line pins. Every later hop is then built in order, each from a
# `git archive refs/tags/<tag>` under target/bootstrap-chain/<tag>/ with DUSK_HOME
# at that archive, by the binary before it; stage two and stage three of each hop
# must emit byte equal IR, and stage two is the hop's binary. Every binary the walk
# makes or starts from is copied into the seed cache,
# ${DUSK_SEED_DIR:-${XDG_CACHE_HOME:-~/.cache}/dusk/seeds}/<tag>/dusk, beside an
# origin file holding its sha256, where tools/ratchet.sh and tools/pyramid.sh
# --chain find the seed and check it again. Last, unless --no-tree, the last binary
# builds this checkout. Nothing here fetches: a hop the clone has no tag for stops
# the walk and names git fetch --tags.
#
# The artifacts are attached to each release tag, and the sha256sums file beside
# them lists the same two sums the chain records, so the .ll you link is the .ll
# the release proved. The IR pins x86_64 linux; on another platform take the audit
# path printed at the end instead.
set -euo pipefail

usage() {
    echo "usage: tools/bootstrap.sh [--from <tag>] [--no-tree] <dusk-binary | dusk.ll | dusk.ll.xz>" >&2
    exit 2
}

from_tag=""
build_tree=yes
artifact_arg=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --from)
            [[ $# -ge 2 ]] || usage
            from_tag=$2
            shift 2
            ;;
        --no-tree)
            build_tree=no
            shift
            ;;
        -*)
            usage
            ;;
        *)
            [[ -z "$artifact_arg" ]] || usage
            artifact_arg=$1
            shift
            ;;
    esac
done
[[ -n "$artifact_arg" ]] || usage

original_pwd=$(pwd)
script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd "$script_dir/.." && pwd)
# shellcheck source=tools/seed-chain-lib.sh
source "$script_dir/seed-chain-lib.sh"
# shellcheck source=tools/stage-flags.sh
source "$script_dir/stage-flags.sh"
CHAIN_CALLER_PWD=$original_pwd

case "$artifact_arg" in
    /*) artifact=$artifact_arg ;;
    *) artifact=$original_pwd/$artifact_arg ;;
esac
[[ -e "$artifact" ]] || { echo "bootstrap: no such artifact: $artifact" >&2; exit 2; }

cd "$repo_root"

# The self build overwrites target/dusk-out, and the walk empties each
# target/bootstrap-chain/<tag> it unpacks into, so a seed living in either would
# be replaced or deleted mid boot by the walk's own work. Refuse it.
case "$(realpath "$artifact")" in
    "$repo_root"/target/dusk-out/*)
        echo "bootstrap: the artifact must live outside target/dusk-out; the self build overwrites that directory" >&2
        exit 2
        ;;
    "$repo_root"/target/bootstrap-chain/*)
        echo "bootstrap: the artifact must live outside target/bootstrap-chain; the walk empties each directory there before it unpacks a tag into it" >&2
        exit 2
        ;;
esac

chain_load "$repo_root/tools/seed-chain" || { echo "bootstrap: tools/seed-chain does not read; fix the lines above" >&2; exit 2; }

case "$artifact" in
    *.ll.xz | *.ll) kind=ll ;;
    *)
        [[ -x "$artifact" ]] || { echo "bootstrap: artifact is neither .ll nor executable: $artifact" >&2; exit 2; }
        kind=bin
        ;;
esac

# The hop the artifact is. A binary says so itself; a .ll cannot be asked before it
# is linked, so without --from it is taken to be the seed of this tree.
start_tag=$from_tag
if [[ -z "$start_tag" && "$kind" == "bin" ]]; then
    start_tag=$(binary_tag "$artifact") || { echo "bootstrap: $artifact did not answer 'version'" >&2; exit 2; }
fi
if [[ -z "$start_tag" ]]; then
    start_tag=$TREE_BUILDER
fi
start_index=$(chain_index_of "$start_tag")
if [[ "$start_index" -lt 0 ]]; then
    echo "bootstrap: $start_tag is not a hop of tools/seed-chain; the hops are: ${CHAIN_TAGS[*]}" >&2
    exit 2
fi

# The artifact must be the start hop's own release artifact, by the sum its chain
# line records: a binary by its own sha256, a .ll by the sha256 of its text, read
# through xz when it is compressed. Nothing is unpacked, linked, or cached first.
if [[ "$kind" == "bin" ]]; then
    artifact_sum=$(file_sha256 "$artifact")
    want_sum=${CHAIN_BIN_SUMS[$start_index]}
    what="release binary"
elif [[ "$artifact" == *.ll.xz ]]; then
    artifact_sum=$(xz -dc "$artifact" | sha256sum) || { echo "bootstrap: $artifact does not decompress" >&2; exit 2; }
    artifact_sum=${artifact_sum%% *}
    want_sum=${CHAIN_LL_SUMS[$start_index]}
    what="release dusk.ll"
else
    artifact_sum=$(file_sha256 "$artifact")
    want_sum=${CHAIN_LL_SUMS[$start_index]}
    what="release dusk.ll"
fi
if [[ "$artifact_sum" != "$want_sum" ]]; then
    echo "bootstrap: $artifact is not the $start_tag $what: its sha256 is $artifact_sum, and tools/seed-chain records $want_sum" >&2
    exit 2
fi

# Whether the clone can hand out the tree of a tag, and whether the tag still names
# the commit the chain pins. The walk reads tags and never fetches them, so a clone
# made without tags stops here by name, and a tag moved since the chain was written
# stops here too, before anything is unpacked from it.
require_tag() {
    local tag=$1
    local index pinned found
    if ! git -C "$repo_root" rev-parse --git-dir >/dev/null 2>&1; then
        echo "bootstrap: $tag is read out of git, and this checkout is not a git clone; bootstrap from a clone that carries the release tags" >&2
        exit 2
    fi
    if ! found=$(git -C "$repo_root" rev-parse -q --verify "refs/tags/$tag^{commit}"); then
        echo "bootstrap: this clone has no tag $tag; run git fetch --tags and rerun" >&2
        exit 2
    fi
    index=$(chain_index_of "$tag")
    pinned=${CHAIN_COMMITS[$index]}
    if [[ "$found" != "$pinned" ]]; then
        echo "bootstrap: tag $tag names commit $found, and tools/seed-chain pins it to $pinned; the tag moved, so fetch the tag the release published or check where this clone's tag came from" >&2
        exit 2
    fi
}

# Unpacks the whole tree of a tag, or only its runtime directory, into a fresh
# directory under target/bootstrap-chain. The tag is spelled in full, so a branch
# of the same name is never read in its place.
archive_tag() {
    local tag=$1 dest=$2
    shift 2
    require_tag "$tag"
    rm -rf "$dest"
    mkdir -p "$dest"
    git -C "$repo_root" archive "refs/tags/$tag" "$@" | tar -x -C "$dest"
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

# One caged self build: 24GB address space, a CPU ceiling, lowest priority, an
# outer wall clock timeout. It runs in the directory given with DUSK_HOME at that
# directory, so the compiler finds the stdlib and runtime of the tree it builds.
# The source path is passed absolute because fault location strings embed the path
# as spelled, and the stage ladder builds absolute; a relative spelling here would
# emit different IR. The builder takes --release whenever it knows the flag, and
# --own=off under the hidden switch whenever it reads that, see tools/stage-flags.sh.
caged_build() {
    local builder=$1 dir=$2 flags=$3
    local release_flag=""
    local own_words
    if supports_release "$builder"; then
        release_flag="--release"
    fi
    own_words=$(stage_own_words "$builder")
    # shellcheck disable=SC2086
    (cd "$dir" && DUSK_HOME="$dir" timeout 600 bash -c '
        ulimit -v 25165824
        ulimit -t 900
        exec nice -n 19 "$0" build "$@"
    ' "$builder" $release_flag $flags $own_words "$dir/compiler/dusk.dusk")
}

# Copies a binary into the seed cache under its tag, with an origin file whose
# first line is the copy's sha256 and whose second says how it was made. Both land
# beside the cache entry first and are renamed onto it, so a reader never sees half
# a binary, and the entry is read back through the same check a later reader makes.
cache_seed() {
    local tag=$1 bin=$2 origin=$3
    local root dir sum
    root=$(seed_cache_root) || { echo "bootstrap: the seed cache has no location" >&2; exit 2; }
    dir="$root/$tag"
    mkdir -p "$dir"
    cp "$bin" "$dir/.dusk.$$"
    chmod +x "$dir/.dusk.$$"
    sum=$(file_sha256 "$dir/.dusk.$$")
    printf '%s\n%s\n' "$(origin_sum_line "$sum")" "$origin" >"$dir/.origin.$$"
    mv -f "$dir/.dusk.$$" "$dir/dusk"
    mv -f "$dir/.origin.$$" "$dir/origin"
    seed_cache_verify "$tag" || { echo "bootstrap: FAIL: the $tag seed did not read back from the cache" >&2; exit 1; }
    echo "bootstrap: cached $tag at $dir/dusk, sha256 $sum"
}

# Every tag the walk reads is checked before anything is linked or built: the start
# tag when its runtime has to come out of git, and every hop after it.
if [[ "$kind" == "ll" ]]; then
    require_tag "$start_tag"
fi
for ((i = start_index + 1; i < ${#CHAIN_TAGS[@]}; i++)); do
    require_tag "${CHAIN_TAGS[$i]}"
done

chain_root="$repo_root/target/bootstrap-chain"
mkdir -p "$chain_root"

# Stage the start seed. A .ll is linked against the runtime sources of its own tag,
# the list that tag's runtime/SOURCES gives, never against this tree's runtime,
# whose entry points may have moved on since the IR was written.
seed=""
if [[ "$kind" == "ll" ]]; then
    start_dir="$chain_root/$start_tag"
    archive_tag "$start_tag" "$start_dir" runtime
    ll="$artifact"
    if [[ "$artifact" == *.ll.xz ]]; then
        echo "bootstrap: decompressing the compiler IR"
        xz -dkc "$artifact" >"$start_dir/seed.ll"
        ll="$start_dir/seed.ll"
        # The copy clang reads is the text whose sum was checked above
        [[ "$(file_sha256 "$ll")" == "$want_sum" ]] || { echo "bootstrap: FAIL: the decompressed IR changed under the walk" >&2; exit 1; }
    fi
    list_text=$(runtime_list "$start_dir" "$start_tag") || { echo "bootstrap: no runtime to link the $start_tag IR against" >&2; exit 1; }
    mapfile -t runtime_srcs <<<"$list_text"
    echo "bootstrap: linking the compiler IR against the $start_tag runtime:"
    printf '  %s\n' "${runtime_srcs[@]}"
    clang "$ll" "${runtime_srcs[@]}" -pthread -lm -o "$start_dir/seed" \
        || { echo "bootstrap: FAIL: the IR does not link against the $start_tag runtime; if it is another hop's IR, name it with --from" >&2; exit 1; }
    seed="$start_dir/seed"
    origin="$start_tag: linked from $(basename "$artifact") (IR sha256 $artifact_sum, the release dusk.ll) against git archive refs/tags/$start_tag runtime"
else
    seed="$artifact"
    origin="$start_tag: the release binary $(basename "$artifact")"
fi

seed_tag=$(binary_tag "$seed") || { echo "bootstrap: the seed did not answer 'version'" >&2; exit 1; }
echo "bootstrap: seed version: $("$seed" version)"
if [[ "$seed_tag" != "$start_tag" ]]; then
    if [[ "$(chain_index_of "$seed_tag")" -ge 0 ]]; then
        echo "bootstrap: this artifact is version ${seed_tag#v}, not $start_tag; rerun with --from $seed_tag" >&2
    else
        echo "bootstrap: this artifact is version ${seed_tag#v}, not $start_tag, and $seed_tag is not a hop of tools/seed-chain; the hops are: ${CHAIN_TAGS[*]}" >&2
    fi
    exit 2
fi
cache_seed "$start_tag" "$seed" "$origin"

# Walk every hop after the start, each built by the binary before it.
prev="$seed"
prev_tag="$start_tag"
for ((i = start_index + 1; i < ${#CHAIN_TAGS[@]}; i++)); do
    hop=${CHAIN_TAGS[$i]}
    hop_flags=$(chain_flag_words "${CHAIN_FLAGS[$i]}")
    hop_dir="$chain_root/$hop"
    echo "bootstrap: hop $hop, built by $prev_tag${hop_flags:+ with $hop_flags}"
    archive_tag "$hop" "$hop_dir"
    out="$hop_dir/target/dusk-out"
    caged_build "$prev" "$hop_dir" "$hop_flags" || { echo "bootstrap: FAIL: $prev_tag cannot build the $hop source" >&2; exit 1; }
    cp "$out/dusk" "$hop_dir/stage1"
    caged_build "$hop_dir/stage1" "$hop_dir" "" || { echo "bootstrap: FAIL: stage one of $hop cannot build its own source" >&2; exit 1; }
    cp "$out/dusk" "$hop_dir/stage2"
    cp "$out/dusk.ll" "$hop_dir/stage2.ll"
    caged_build "$hop_dir/stage2" "$hop_dir" "" || { echo "bootstrap: FAIL: stage two of $hop cannot build its own source" >&2; exit 1; }
    cp "$out/dusk.ll" "$hop_dir/stage3.ll"
    if ! cmp -s "$hop_dir/stage2.ll" "$hop_dir/stage3.ll"; then
        echo "bootstrap: FAIL: $hop does not reach a fixpoint: stage two and stage three IR differ" >&2
        exit 1
    fi
    ir_sum=$(file_sha256 "$hop_dir/stage2.ll")
    echo "bootstrap: $hop fixpoint holds, stage two IR sha256 $ir_sum"
    # A hop's tag commit sets the version to the tag, so its binary names itself by
    # the tag, and every reader of the cache checks that name before it runs the
    # seed. A binary that names another version would be refused at each read.
    hop_named=$(binary_tag "$hop_dir/stage2" || echo "an unknown version")
    if [[ "$hop_named" != "$hop" ]]; then
        echo "bootstrap: FAIL: the $hop binary calls itself $hop_named; the commit tagged $hop must set the version to the tag" >&2
        exit 1
    fi
    cache_seed "$hop" "$hop_dir/stage2" "$hop: built by $prev_tag from git archive refs/tags/$hop at ${CHAIN_COMMITS[$i]}, stage two of a fixpoint, IR sha256 $ir_sum"
    prev="$hop_dir/stage2"
    prev_tag=$hop
done

if [[ "$build_tree" == "no" ]]; then
    echo "bootstrap: done. the seed for this tree is $prev_tag, cached at $(seed_cache_root)/$prev_tag/dusk"
    exit 0
fi

# The compiler this stands up is built optimized whenever the seed can be asked
# for it, since it is the compiler the machine will use from here.
tree_flags=$(chain_flag_words "$TREE_FLAGS")
echo "bootstrap: $prev_tag builds the compiler source${tree_flags:+ with $tree_flags}"
caged_build "$prev" "$repo_root" "$tree_flags" || { echo "bootstrap: FAIL: the seed cannot build compiler/dusk.dusk" >&2; exit 1; }

# The runner and the package tool are tree code, so the lines printed carry the same
# owner words the build above took. The suite looks for dawn beside the compiler.
verify_own=$(stage_own_words "$prev")
verify_build="DUSK_HOME=$repo_root $prev build${verify_own:+ $verify_own}"

echo "bootstrap: done. the compiler is at target/dusk-out/dusk"
echo
echo "verify it:"
echo "  target/dusk-out/dusk version"
echo "  $verify_build compiler/dawn.dusk"
echo "  $verify_build tests/runner/testrun.dusk"
echo "  DUSK_HOME=$repo_root DUSK_BIN=target/dusk-out/dusk target/dusk-out/testrun tests/goldens.manifest"
echo
echo "audit path (no artifact trusted at all): clone github.com/choice404/dusk-rust,"
echo "cargo build --release the Rust compiler it froze at v1.3.0, build"
echo "compiler/main.dusk there with it, then hand that binary to tools/ratchet.sh"
echo "--any-seed here and walk the release tags up to v1.17.3. Every archive tag"
echo "carries the full Rust tree, so any release re-derives from its own tag's Rust"
echo "seed. A binary built that way is not the release binary byte for byte, which"
echo "is why the ratchet needs --any-seed to run it."
