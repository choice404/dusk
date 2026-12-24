#!/usr/bin/env bash
# seed-chain-lib.sh: read tools/seed-chain, the recorded bootstrap hops, for the
# scripts that start from a seed. tools/bootstrap.sh, tools/ratchet.sh, and
# tools/pyramid.sh source this file; nothing here fetches, and nothing here builds.
#
# Run on its own it checks the chain's format, the same check every script makes
# before it reads the chain:
#
# usage: tools/seed-chain-lib.sh lint [chain-file]
#
# The format, one line per hop after any # comment lines and blank lines:
#   tag | built by | flags | reason | commit | binary sha256 | dusk.ll sha256
# The first line is the root, built by nothing and needing no flags. Every later
# line is built by the line before it. A hop pins the commit its tag names, 40
# lowercase hex digits, and the sha256 of its release binary and of its release
# dusk.ll, 64 lowercase hex digits each. The last line is the tree, this checkout,
# with - in all three. Flags are - for none, --own, or --own=off, the word a
# builder whose default is the owner check takes to build the tree's own code.

# The fixed runtime list of the root release, whose driver named its sources in
# code rather than in runtime/SOURCES. Only v1.17.3 takes it; any later tag carries
# the file.
CHAIN_ROOT_RUNTIME="runtime.c collect.c thread.c async.c reactor.c reactor_epoll.c reactor_kqueue.c"
CHAIN_ROOT_TAG="v1.17.3"

# The number of fields on a chain line.
CHAIN_FIELDS=7

# Every data line of a chain file as its line number, its field count, and its
# fields, joined by the unit separator byte so an empty field survives the read,
# with comments and blank lines dropped. The field separator in the file is exactly
# " | ", so a field keeps whatever spaces sit inside it.
chain_rows() {
    awk -F ' [|] ' '
        /^[[:space:]]*#/ { next }
        /^[[:space:]]*$/ { next }
        {
            printf "%d\037%d", NR, NF
            for (i = 1; i <= NF; i++) printf "\037%s", $i
            printf "\n"
        }
    ' "$1"
}

# The faults of the pins of one line, its commit and its two sums, one per output
# line. A hop pins all three; the tree line pins none.
chain_lint_pins() {
    local where=$1 tag=$2 commit=$3 bin_sum=$4 ll_sum=$5
    if [[ "$tag" == "tree" ]]; then
        [[ "$commit" == "-" && "$bin_sum" == "-" && "$ll_sum" == "-" ]] \
            || echo "$where: the tree line pins no commit and no sums, so its last three fields are -"
        return 0
    fi
    [[ "$commit" =~ ^[0-9a-f]{40}$ ]] || echo "$where: the commit '$tag' names is 40 lowercase hex digits"
    [[ "$bin_sum" =~ ^[0-9a-f]{64}$ ]] || echo "$where: the release binary's sha256 is 64 lowercase hex digits"
    [[ "$ll_sum" =~ ^[0-9a-f]{64}$ ]] || echo "$where: the release dusk.ll's sha256 is 64 lowercase hex digits"
    return 0
}

# The faults of the fields of one full line, one per output line. where is the
# file and line prefix, first says whether this is the chain's first line, and prev
# is the tag of the line before it.
chain_lint_fields() {
    local where=$1 first=$2 prev=$3 tag=$4 builder=$5 flags=$6 reason=$7
    if [[ "$first" == "yes" ]]; then
        [[ "$tag" != "tree" ]] || echo "$where: the first line is the root release, not the tree"
        [[ "$builder" == "-" ]] || echo "$where: the root is built by nothing, so its builder is -"
        [[ "$flags" == "-" ]] || echo "$where: the root takes no flags, so its flags are -"
    elif [[ "$builder" != "$prev" ]]; then
        echo "$where: '$tag' is built by '$builder', but the line before it is '$prev'"
    fi
    if [[ "$tag" != "tree" ]] && ! [[ "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$ ]]; then
        echo "$where: '$tag' is not a release or alpha tag such as v2.0.0-alpha.2"
    fi
    [[ "$flags" == "-" || "$flags" == "--own" || "$flags" == "--own=off" ]] || echo "$where: flags are -, --own, or --own=off, not '$flags'"
    [[ -n "$reason" && "$reason" != "-" ]] || echo "$where: the reason names why the hop exists"
    return 0
}

# Prints one line per format fault of the chain file, naming its line, and returns
# nonzero when there is any.
chain_lint() {
    local file=$1
    local rows=0 prev="" seen=" " last_tag="" last_line=0 out=""
    local lineno nf tag builder flags reason commit bin_sum ll_sum first
    [[ -f "$file" ]] || { echo "$file: no such chain file"; return 1; }
    while IFS=$'\037' read -r lineno nf tag builder flags reason commit bin_sum ll_sum; do
        rows=$((rows + 1))
        last_tag=$tag
        last_line=$lineno
        if [[ "$nf" -ne "$CHAIN_FIELDS" ]]; then
            out+="$file:$lineno: a line holds $CHAIN_FIELDS fields separated by ' | ', this one holds $nf"$'\n'
        else
            [[ "$rows" -eq 1 ]] && first=yes || first=no
            out+=$(chain_lint_fields "$file:$lineno" "$first" "$prev" "$tag" "$builder" "$flags" "$reason")
            [[ "$out" == "" || "$out" == *$'\n' ]] || out+=$'\n'
            out+=$(chain_lint_pins "$file:$lineno" "$tag" "$commit" "$bin_sum" "$ll_sum")
            [[ "$out" == "" || "$out" == *$'\n' ]] || out+=$'\n'
        fi
        [[ "$seen" != *" $tag "* ]] || out+="$file:$lineno: '$tag' is listed a second time"$'\n'
        seen="$seen$tag "
        prev=$tag
    done < <(chain_rows "$file")
    if [[ "$rows" -lt 2 ]]; then
        out+="$file: the chain holds at least the root and the tree line"$'\n'
    elif [[ "$last_tag" != "tree" ]]; then
        out+="$file:$last_line: the last line is the tree line, 'tree | <builder> | <flags> | this checkout | - | - | -'"$'\n'
    fi
    printf '%s' "$out"
    [[ -z "$out" ]]
}

# Loads a linted chain into CHAIN_TAGS, CHAIN_BUILDERS, CHAIN_FLAGS, CHAIN_COMMITS,
# CHAIN_BIN_SUMS, and CHAIN_LL_SUMS (every hop, root first, the tree line left out)
# and TREE_BUILDER and TREE_FLAGS. Prints the faults and returns nonzero on a chain
# that does not lint.
chain_load() {
    local file=$1
    local lineno nf tag builder flags reason commit bin_sum ll_sum
    chain_lint "$file" >&2 || return 1
    CHAIN_TAGS=()
    CHAIN_BUILDERS=()
    CHAIN_FLAGS=()
    CHAIN_COMMITS=()
    CHAIN_BIN_SUMS=()
    CHAIN_LL_SUMS=()
    TREE_BUILDER=""
    TREE_FLAGS=""
    while IFS=$'\037' read -r lineno nf tag builder flags reason commit bin_sum ll_sum; do
        if [[ "$tag" == "tree" ]]; then
            TREE_BUILDER=$builder
            TREE_FLAGS=$flags
        else
            CHAIN_TAGS+=("$tag")
            CHAIN_BUILDERS+=("$builder")
            CHAIN_FLAGS+=("$flags")
            CHAIN_COMMITS+=("$commit")
            CHAIN_BIN_SUMS+=("$bin_sum")
            CHAIN_LL_SUMS+=("$ll_sum")
        fi
    done < <(chain_rows "$file")
}

# The index of a tag among CHAIN_TAGS, or -1.
chain_index_of() {
    local i
    for i in "${!CHAIN_TAGS[@]}"; do
        if [[ "${CHAIN_TAGS[$i]}" == "$1" ]]; then
            echo "$i"
            return
        fi
    done
    echo "-1"
}

# The flags field as build arguments: nothing for -, the words otherwise.
chain_flag_words() {
    if [[ "$1" != "-" ]]; then
        echo "$1"
    fi
}

# The sha256 of a file, as 64 hex digits.
file_sha256() {
    local line
    line=$(sha256sum "$1") || return 1
    echo "${line%% *}"
}

# The seed cache: one directory per tag holding the hop's dusk binary and an origin
# file whose first line is the binary's sha256 and whose second says how it was
# made. DUSK_SEED_DIR overrides the location; a relative one is read against the
# directory the script was started from, CHAIN_CALLER_PWD. With none of
# DUSK_SEED_DIR, XDG_CACHE_HOME, and HOME set there is no cache, and the read stops
# by name rather than landing at the filesystem root.
seed_cache_root() {
    local root
    if [[ -n "${DUSK_SEED_DIR:-}" ]]; then
        root=$DUSK_SEED_DIR
    elif [[ -n "${XDG_CACHE_HOME:-}" ]]; then
        root=$XDG_CACHE_HOME/dusk/seeds
    else
        root="${HOME:?is unset, so the seed cache has no home; set DUSK_SEED_DIR}/.cache/dusk/seeds"
    fi
    case "$root" in
        /*) echo "$root" ;;
        *) echo "${CHAIN_CALLER_PWD:-$PWD}/$root" ;;
    esac
}

# The cached binary of a tag, whether or not it is there.
seed_cache_bin() {
    local root
    root=$(seed_cache_root) || return 1
    echo "$root/$1/dusk"
}

# The tag a dusk binary names itself by: v and the last word of its version line.
binary_tag() {
    local line
    line=$("$1" version 2>/dev/null) || return 1
    echo "v${line##* }"
}

# The first line an origin file holds: the cached binary's sha256.
origin_sum_line() {
    echo "binary sha256 $1"
}

# Checks the cached binary of a tag before anything runs it: the binary is there,
# its sha256 is the one its origin file recorded when it was cached, and it names
# itself by the tag. Returns 0 when it holds, 1 when the tag has no cached binary,
# and 2 when the entry is there but fails a check, printing the reason to stderr.
seed_cache_verify() {
    local tag=$1
    local bin dir origin first want got named
    bin=$(seed_cache_bin "$tag") || return 2
    dir=${bin%/dusk}
    [[ -e "$bin" ]] || return 1
    if [[ ! -x "$bin" ]]; then
        echo "the cached $tag seed at $bin is not executable" >&2
        return 2
    fi
    origin="$dir/origin"
    first=""
    if [[ -f "$origin" ]]; then
        IFS= read -r first <"$origin" || true
    fi
    if ! [[ "$first" =~ ^binary\ sha256\ ([0-9a-f]{64})$ ]]; then
        echo "the cached $tag seed has no binary sha256 on the first line of $origin, so nothing says it is the binary that was cached" >&2
        return 2
    fi
    want=${BASH_REMATCH[1]}
    got=$(file_sha256 "$bin") || return 2
    if [[ "$got" != "$want" ]]; then
        echo "the cached $tag seed at $bin has sha256 $got, and its origin recorded $want when it was cached; the binary was replaced" >&2
        return 2
    fi
    named=$(binary_tag "$bin" || echo "an unknown version")
    if [[ "$named" != "$tag" ]]; then
        echo "the cached $tag seed at $bin calls itself $named" >&2
        return 2
    fi
    return 0
}

# The commands that fill the seed cache with a tag's seed: from the seed's own
# artifact, or, for a hop past the root, by walking from the root's IR.
seed_fill_commands() {
    local tag=$1
    echo "  tools/bootstrap.sh --no-tree <the $tag dusk binary or dusk.ll.xz>"
    if [[ "$tag" != "${CHAIN_TAGS[0]}" ]]; then
        echo "  tools/bootstrap.sh --no-tree --from ${CHAIN_TAGS[0]} <the ${CHAIN_TAGS[0]} dusk.ll.xz>"
    fi
}

# The checked cached seed of a tag on stdout, for a script about to run it; who
# names the script in its messages. A seed that is missing, or that fails
# seed_cache_verify, prints why and the commands that fill the cache, and returns 2.
seed_cache_take() {
    local who=$1 tag=$2
    local bin reason rc=0
    bin=$(seed_cache_bin "$tag") || { echo "$who: the seed cache has no location" >&2; return 2; }
    reason=$(seed_cache_verify "$tag" 2>&1) || rc=$?
    if [[ "$rc" -eq 0 ]]; then
        echo "$bin"
        return 0
    fi
    if [[ "$rc" -eq 1 ]]; then
        echo "$who: the seed of this tree, $tag, is not in the seed cache at $bin" >&2
        echo "fill the cache with one of:" >&2
    else
        echo "$who: $reason" >&2
        echo "fill the cache again with one of:" >&2
    fi
    seed_fill_commands "$tag" >&2
    return 2
}

# The runtime sources an archived tree links, one path per line under its runtime
# directory: the list its runtime/SOURCES gives, read by the compiler's own rules,
# or the root release's fixed list when the archive is the root and has no file.
# Prints the fault and returns nonzero when neither applies or the list is bad.
runtime_list() {
    local dir=$1 tag=$2
    local list="$dir/runtime/SOURCES" line entry n=0 out=()
    if [[ ! -f "$list" ]]; then
        if [[ "$tag" != "$CHAIN_ROOT_TAG" ]]; then
            echo "runtime/SOURCES is missing from the $tag archive; only $CHAIN_ROOT_TAG links its fixed list" >&2
            return 1
        fi
        for entry in $CHAIN_ROOT_RUNTIME; do
            echo "$dir/runtime/$entry"
        done
        return 0
    fi
    while IFS= read -r line || [[ -n "$line" ]]; do
        n=$((n + 1))
        entry=$(echo "$line" | sed 's/^[[:space:]]*//; s/[[:space:]]*$//')
        [[ -z "$entry" || "$entry" == \#* ]] && continue
        if ! [[ "$entry" =~ ^[A-Za-z0-9_][A-Za-z0-9_.-]*\.c$ ]]; then
            echo "the $tag archive's runtime/SOURCES line $n names '$entry', which is not a C source basename" >&2
            return 1
        fi
        if [[ " ${out[*]} " == *" $dir/runtime/$entry "* ]]; then
            echo "the $tag archive's runtime/SOURCES line $n names '$entry' a second time" >&2
            return 1
        fi
        if [[ ! -f "$dir/runtime/$entry" ]]; then
            echo "the $tag archive's runtime/SOURCES line $n names '$entry', which is not in its runtime directory" >&2
            return 1
        fi
        out+=("$dir/runtime/$entry")
    done <"$list"
    if [[ "${#out[@]}" -eq 0 ]]; then
        echo "the $tag archive's runtime/SOURCES lists no C source" >&2
        return 1
    fi
    printf '%s\n' "${out[@]}"
}

if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    set -euo pipefail
    lib_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
    if [[ $# -lt 1 || $# -gt 2 || "$1" != "lint" ]]; then
        echo "usage: tools/seed-chain-lib.sh lint [chain-file]" >&2
        exit 2
    fi
    chain_file=${2:-$lib_dir/seed-chain}
    if chain_lint "$chain_file"; then
        echo "seed-chain: ok"
        exit 0
    fi
    exit 1
fi
