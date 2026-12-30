#!/usr/bin/env bash
# seed-chain-selftest.sh: prove the seed chain tools refuse what they must, with no
# release artifact, no network, and no build. It makes a throwaway git repository
# under target/seed-chain-selftest holding copies of this tree's tools/bootstrap.sh,
# tools/ratchet.sh, tools/pyramid.sh, and tools/seed-chain-lib.sh, chain files of
# its own, and stub binaries, then drives the tools against them. A stub answers
# `version` and fails everything else, but for two that stand in for a compiler and
# take a build, so the commands a finished walk prints can be run as printed. Every
# case names the exit code and a fragment of the output it must give, and a refused
# walk must leave the seed cache empty.
#
# usage: tools/seed-chain-selftest.sh
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
WORK="$ROOT/target/seed-chain-selftest"
REPO="$WORK/repo"
STUBS="$WORK/stubs"
rm -rf "$WORK"
mkdir -p "$REPO/tools" "$STUBS" "$WORK/out"

passed=0
failed=0

# A stub binary that names itself by the version given and fails any other command.
# The note line lets two stubs of one version differ by their bytes alone.
make_stub() {
    local path=$1 version=$2 note=$3
    printf '#!/bin/sh\n# %s\nif [ "$1" = version ]; then echo "dusk %s"; exit 0; fi\necho "stub: $*" >&2\nexit 3\n' \
        "$note" "$version" >"$path"
    chmod +x "$path"
}

# A stub compiler that names itself by the version given. Its build writes an
# executable named for the source into target/dusk-out: a runner that passes only with
# a compiler named and the package tool beside it, or a copy of itself. A stub that
# reads the owner word refuses a build of tree code without it, as the check does, and
# one that does not refuses the word, as an older compiler does.
make_builder() {
    local path=$1 version=$2 reads=$3
    printf '#!/bin/sh\nversion=%s\nreads=%s\n' "$version" "$reads" >"$path"
    cat >>"$path" <<'EOF'
own=no
for word in "$@"; do
    if [ "$word" = "--own=off" ]; then own=yes; fi
    source=$word
done
case "$1" in
    version) echo "dusk $version"; exit 0 ;;
    ir) [ "$own" = "$reads" ]; exit ;;
    build) ;;
    *) echo "stub: $*" >&2; exit 3 ;;
esac
if [ "$own" != "$reads" ]; then
    echo "stub: build of $source with the owner word: $own, wanted: $reads" >&2
    exit 1
fi
out=target/dusk-out/$(basename "$source" .dusk)
mkdir -p target/dusk-out
cp "$0" "$out.part"
if [ "$(basename "$source")" = testrun.dusk ]; then
    cat >"$out.part" <<'RUNNER'
#!/bin/sh
[ -x "$DUSK_BIN" ] || { echo "stub: no compiler at '$DUSK_BIN'" >&2; exit 1; }
[ -x "$(dirname "$DUSK_BIN")/dawn" ] || { echo "stub: no package tool beside $DUSK_BIN" >&2; exit 1; }
echo "stub: the suite passed"
RUNNER
fi
mv -f "$out.part" "$out"
EOF
    chmod +x "$path"
}

sum_of() {
    local line
    line=$(sha256sum "$1")
    echo "${line%% *}"
}

# Runs one case: its name, the exit code it must give, a fragment its combined
# output must hold, and then the command.
expect() {
    local name=$1 want=$2 fragment=$3
    shift 3
    local out="$WORK/out/$name.txt" code=0
    "$@" >"$out" 2>&1 </dev/null || code=$?
    if [[ "$code" -ne "$want" ]] || { [[ -n "$fragment" ]] && ! grep -qF -- "$fragment" "$out"; }; then
        echo "seed-chain-selftest: FAIL $name: exit $code, want $want with '$fragment'" >&2
        sed 's/^/  /' "$out" >&2
        failed=$((failed + 1))
        return 0
    fi
    passed=$((passed + 1))
}

# A case that must leave nothing at a path, a seed cache a refused walk was handed.
expect_empty() {
    local name=$1 path=$2
    if [[ -n "$(ls -A "$path" 2>/dev/null)" ]]; then
        echo "seed-chain-selftest: FAIL $name: $path holds $(ls -A "$path" | tr '\n' ' ')" >&2
        failed=$((failed + 1))
        return 0
    fi
    passed=$((passed + 1))
}

# A case that must not print a fragment.
expect_absent() {
    local name=$1 fragment=$2
    if grep -qF -- "$fragment" "$WORK/out/$name.txt"; then
        echo "seed-chain-selftest: FAIL $name: the output holds '$fragment'" >&2
        failed=$((failed + 1))
        return 0
    fi
    passed=$((passed + 1))
}

# The fake repository: the tools under test, two commits, and a root tag and an
# alpha tag on different commits.
for tool in bootstrap.sh ratchet.sh pyramid.sh seed-chain-lib.sh stage-flags.sh; do
    cp "$ROOT/tools/$tool" "$REPO/tools/$tool"
done
git_in() {
    git -C "$REPO" -c user.name=selftest -c user.email=selftest@localhost -c commit.gpgsign=false "$@"
}
git -c init.defaultBranch=main init -q "$REPO"
echo "first" >"$REPO/marker.txt"
git_in add -A
git_in commit -q --no-verify -m first
git_in tag v9.0.0
commit_a=$(git_in rev-parse HEAD)
echo "second" >"$REPO/marker.txt"
git_in commit -q --no-verify -am second
git_in tag v9.0.1-alpha.1
commit_b=$(git_in rev-parse HEAD)

# The artifacts: the root's release binary and an impostor that prints the same
# version, a binary of another version, the root's IR and a copy with one byte
# changed, compressed and not.
make_stub "$STUBS/root" 9.0.0 "the root release binary"
make_stub "$STUBS/impostor" 9.0.0 "a round build that prints the root's version"
make_stub "$STUBS/dev" 9.1.0-dev "a development build"
printf '; the root release IR\n' >"$WORK/root.ll"
printf '; the root release IR!\n' >"$WORK/tampered.ll"
xz -kc "$WORK/tampered.ll" >"$WORK/tampered.ll.xz"
root_sum=$(sum_of "$STUBS/root")
ll_sum=$(sum_of "$WORK/root.ll")
zero_sum=0000000000000000000000000000000000000000000000000000000000000000

# Writes the chain file the copied tools read.
chain() {
    printf '%s\n' "$@" >"$REPO/tools/seed-chain"
}
tree_line="tree | v9.0.0 | - | this checkout | - | - | -"
root_line="v9.0.0 | - | - | root | $commit_a | $root_sum | $ll_sum"

# The tools run with a seed cache of the case's own.
in_cache() {
    local cache=$1
    shift
    env DUSK_SEED_DIR="$cache" "$@"
}

# The lint: this tree's chain passes, and each malformed pin is named by line.
expect lint_tree 0 "seed-chain: ok" bash "$ROOT/tools/seed-chain-lib.sh" lint
lint_case() {
    local name=$1 fragment=$2
    shift 2
    printf '%s\n' "$@" >"$WORK/$name.chain"
    expect "$name" 1 "$fragment" bash "$ROOT/tools/seed-chain-lib.sh" lint "$WORK/$name.chain"
}
lint_case lint_five_fields "a line holds 7 fields separated by ' | ', this one holds 5" \
    "v9.0.0 | - | - | root | $ll_sum" "tree | v9.0.0 | - | this checkout | -"
lint_case lint_short_commit "the commit 'v9.0.0' names is 40 lowercase hex digits" \
    "v9.0.0 | - | - | root | ${commit_a:0:39} | $root_sum | $ll_sum" "$tree_line"
lint_case lint_upper_sum "the release binary's sha256 is 64 lowercase hex digits" \
    "v9.0.0 | - | - | root | $commit_a | ${root_sum^^} | $ll_sum" "$tree_line"
lint_case lint_hop_no_ll "the release dusk.ll's sha256 is 64 lowercase hex digits" \
    "$root_line" "v9.0.1-alpha.1 | v9.0.0 | - | hop | $commit_b | $root_sum | -" \
    "tree | v9.0.1-alpha.1 | - | this checkout | - | - | -"
lint_case lint_tree_pinned "the tree line pins no commit and no sums" \
    "$root_line" "tree | v9.0.0 | - | this checkout | $commit_a | - | -"

# The walk's start: an artifact is the hop's release artifact by its sum, or it is
# refused before anything is linked or cached.
chain "$root_line" "$tree_line"
expect start_impostor 2 "is not the v9.0.0 release binary: its sha256 is" \
    in_cache "$WORK/c_impostor" bash "$REPO/tools/bootstrap.sh" --no-tree "$STUBS/impostor"
expect_empty start_impostor_cache "$WORK/c_impostor"
expect start_tampered_ll 2 "is not the v9.0.0 release dusk.ll: its sha256 is" \
    in_cache "$WORK/c_ll" bash "$REPO/tools/bootstrap.sh" --no-tree "$WORK/tampered.ll"
expect_empty start_tampered_ll_cache "$WORK/c_ll"
expect start_tampered_xz 2 "is not the v9.0.0 release dusk.ll: its sha256 is" \
    in_cache "$WORK/c_xz" bash "$REPO/tools/bootstrap.sh" --no-tree --from v9.0.0 "$WORK/tampered.ll.xz"
expect_empty start_tampered_xz_cache "$WORK/c_xz"
mkdir -p "$REPO/target/bootstrap-chain/v9.0.0"
cp "$STUBS/root" "$REPO/target/bootstrap-chain/v9.0.0/dusk"
expect start_in_chain_dir 2 "the artifact must live outside target/bootstrap-chain" \
    in_cache "$WORK/c_dir" bash "$REPO/tools/bootstrap.sh" --no-tree "$REPO/target/bootstrap-chain/v9.0.0/dusk"
[[ -x "$REPO/target/bootstrap-chain/v9.0.0/dusk" ]] && passed=$((passed + 1)) \
    || { echo "seed-chain-selftest: FAIL start_in_chain_dir_kept: the walk removed the artifact" >&2; failed=$((failed + 1)); }

# The pins: a tag that names another commit than its line stops the walk, the
# start tag of a .ll and every hop after the start alike.
chain "v9.0.0 | - | - | root | $commit_b | $root_sum | $ll_sum" "$tree_line"
expect pin_start_tag 2 "tag v9.0.0 names commit $commit_a, and tools/seed-chain pins it to $commit_b" \
    in_cache "$WORK/c_pin_start" bash "$REPO/tools/bootstrap.sh" --no-tree "$WORK/root.ll"
expect_empty pin_start_tag_cache "$WORK/c_pin_start"
chain "$root_line" "v9.0.1-alpha.1 | v9.0.0 | - | hop | $commit_a | $zero_sum | $zero_sum" \
    "tree | v9.0.1-alpha.1 | - | this checkout | - | - | -"
expect pin_hop_tag 2 "tag v9.0.1-alpha.1 names commit $commit_b, and tools/seed-chain pins it to $commit_a" \
    in_cache "$WORK/c_pin_hop" bash "$REPO/tools/bootstrap.sh" --no-tree "$STUBS/root"
expect_empty pin_hop_tag_cache "$WORK/c_pin_hop"

# The cache: the root's release binary is cached with its sum, and reads back.
chain "$root_line" "$tree_line"
cache="$WORK/c_root"
expect cache_root 0 "bootstrap: cached v9.0.0 at $cache/v9.0.0/dusk, sha256 $root_sum" \
    in_cache "$cache" bash "$REPO/tools/bootstrap.sh" --no-tree "$STUBS/root"
expect cache_origin 0 "binary sha256 $root_sum" head -n 1 "$cache/v9.0.0/origin"
expect cache_verify 0 "" in_cache "$cache" bash -c 'source "$1"; seed_cache_verify v9.0.0' _ "$REPO/tools/seed-chain-lib.sh"

# Every read of the cache checks the entry again: a replaced binary, one that names
# another version, and an entry with no sum are each refused before anything runs.
cp "$STUBS/impostor" "$cache/v9.0.0/dusk"
expect ratchet_replaced 2 "has sha256 $(sum_of "$STUBS/impostor"), and its origin recorded $root_sum when it was cached" \
    in_cache "$cache" bash "$REPO/tools/ratchet.sh"
expect pyramid_replaced 2 "the binary was replaced" \
    in_cache "$cache" bash "$REPO/tools/pyramid.sh" --chain "$REPO/compiler/dusk.dusk"
cp "$STUBS/dev" "$cache/v9.0.0/dusk"
printf 'binary sha256 %s\nhand written\n' "$(sum_of "$STUBS/dev")" >"$cache/v9.0.0/origin"
expect ratchet_renamed 2 "calls itself v9.1.0-dev" in_cache "$cache" bash "$REPO/tools/ratchet.sh"
rm -f "$cache/v9.0.0/origin"
expect ratchet_no_origin 2 "has no binary sha256 on the first line" in_cache "$cache" bash "$REPO/tools/ratchet.sh"

# A seed named on the command line must be the release binary the tree line names,
# by its version and its sum, unless --any-seed says to run it anyway.
expect ratchet_arg_version 2 "is v9.1.0-dev, and tools/seed-chain names v9.0.0" \
    in_cache "$WORK/c_arg" bash "$REPO/tools/ratchet.sh" "$STUBS/dev"
expect ratchet_arg_sum 2 "calls itself v9.0.0, but its sha256 is $(sum_of "$STUBS/impostor")" \
    in_cache "$WORK/c_arg" bash "$REPO/tools/ratchet.sh" "$STUBS/impostor"
expect ratchet_any_seed 1 "running it because of --any-seed" \
    in_cache "$WORK/c_arg" bash "$REPO/tools/ratchet.sh" --any-seed "$STUBS/impostor"

# The commands a finished walk prints under "verify it:" run as printed, from the
# checkout, on a machine that has built nothing else: once with a seed that reads the
# owner word, and once with one that predates it.
verify_case() {
    local name=$1 reads=$2 flags=$3
    local builder="$STUBS/$name"
    make_builder "$builder" 9.0.0 "$reads"
    chain "v9.0.0 | - | - | root | $commit_a | $(sum_of "$builder") | $ll_sum" \
        "tree | v9.0.0 | $flags | this checkout | - | - | -"
    rm -rf "$REPO/target/dusk-out"
    expect "$name" 0 "verify it:" in_cache "$WORK/c_$name" bash "$REPO/tools/bootstrap.sh" "$builder"
    sed -n '/^verify it:$/,/^$/s/^  //p' "$WORK/out/$name.txt" >"$WORK/$name.sh"
    expect "${name}_runs" 0 "stub: the suite passed" \
        env -C "$REPO" -u DUSK_BIN -u DAWN_BIN bash -e "$WORK/$name.sh"
}
verify_case verify_own_word yes --own=off
verify_case verify_older_seed no -

# With no cache location set at all the read stops by name rather than at the root.
expect cache_no_home 2 "HOME: is unset, so the seed cache has no home; set DUSK_SEED_DIR" \
    env -u HOME -u XDG_CACHE_HOME -u DUSK_SEED_DIR bash "$REPO/tools/ratchet.sh"
expect_absent cache_no_home "is not in the seed cache at /v9.0.0"

echo "seed-chain-selftest: $((passed + failed)) checks, $passed passed, $failed failed"
[[ "$failed" -eq 0 ]]
