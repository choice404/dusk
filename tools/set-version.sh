#!/usr/bin/env bash
# set-version.sh: move the toolchain version to the one given, everywhere it is
# spelled: the literal toolchain_version() returns and the two records that pin
# what `dusk version` prints. It edits the tree and stops; committing and tagging
# stay the caller's.
#
# usage: tools/set-version.sh <version>
#
# An alpha is tagged on the commit that names it, so the binary a hop builds calls
# itself by its own tag and a walk can map `dusk version` back to the tag. The
# commit after the tag moves the tree back to the development version, so a build
# between two alphas never claims to be one:
#
#   tools/set-version.sh 2.0.0-alpha.2     # then commit, then git tag v2.0.0-alpha.2
#   tools/set-version.sh 2.0.0-dev         # the next commit
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: tools/set-version.sh <version>" >&2
    exit 2
fi
new=$1
if ! [[ "$new" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-(dev|(alpha|beta|rc)\.[0-9]+))?$ ]]; then
    echo "set-version: '$new' is not a version such as 2.0.0, 2.0.0-dev, or 2.0.0-alpha.2" >&2
    exit 2
fi

script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd "$script_dir/.." && pwd)
cd "$repo_root"

version_file=compiler/version.dusk
records=(tests/goldens.manifest tests/selftest.manifest)

# The version the tree spells now, read from the one literal that defines it.
old=$(sed -n 's/^    return "\([^"]*\)"$/\1/p' "$version_file" | head -1)
if [[ -z "$old" ]]; then
    echo "set-version: cannot find the version literal in $version_file" >&2
    exit 1
fi
if [[ "$old" == "$new" ]]; then
    echo "set-version: the tree is already at $new"
    exit 0
fi

# Each file must spell the old version exactly once, so a record that moved or a
# second literal is named rather than edited by guess.
count_in() {
    grep -cF -- "$2" "$1" || true
}
if [[ "$(count_in "$version_file" "return \"$old\"")" -ne 1 ]]; then
    echo "set-version: $version_file does not return \"$old\" exactly once" >&2
    exit 1
fi
for rec in "${records[@]}"; do
    if [[ "$(count_in "$rec" "out dusk $old\\n")" -ne 1 ]]; then
        echo "set-version: $rec does not pin 'out dusk $old\\n' exactly once" >&2
        exit 1
    fi
done

old_re=${old//./\\.}
sed -i "s/^    return \"$old_re\"$/    return \"$new\"/" "$version_file"
for rec in "${records[@]}"; do
    sed -i "s/^out dusk $old_re\\\\n$/out dusk $new\\\\n/" "$rec"
done

echo "set-version: $old -> $new in $version_file ${records[*]}"
echo "next: commit, then rebuild before anything reads the version from a binary"
