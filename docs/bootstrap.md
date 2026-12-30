# Bootstrap

## About

dusk builds itself, so the first compiler on a machine comes from a release artifact, and every compiler after it comes from source. This page covers the three tools that hold that line: `tools/bootstrap.sh`, which stands a compiler up, `tools/ratchet.sh`, which proves the tree's seed still builds the tree, and `tools/pyramid.sh`, which climbs the stage ladder to a fixpoint. All three read `tools/seed-chain`, and none of them touches the network.

## The seed chain

Through 1.x the rule was one sentence: the previous release builds this source. 2.0.0 is too large a step for one seed, so the tree moves its seed forward in recorded hops, and `tools/seed-chain` is the record:

```text
v1.17.3 | - | - | root: the last 1.x release | 71396325730bd3e738e3b3352c014455a548cff4 | 2a7e1bc05bf623e9b549cfe32a975a2ad68eaaee04d9bce6cad26e7e07e38878 | 81e49fa4891a0ce409b9fe109b436d7781036f6a59d8dc58f0ffe6403f73ff1e
v2.0.0-alpha.1 | v1.17.3 | - | planned: sizeof over every type, zero(), generic instances as fields and payloads, runtime/SOURCES, the chain tools | dee7da5e938879d7ae3d470f8caaa7f285b09e18 | 87aa2022800fabb05cc2ebd3af9c1dd1fb2c1c374fc659073f8b576b78ad2478 | d76c9b4be65922fd3451088d62cc91071b023b3d168ec31afdf05488c2ea899c
v2.0.0-alpha.2 | v2.0.0-alpha.1 | - | planned: strings and errors carry their length, s.len and the string builtins, the divisor check, the frame view and the tuple owner | eff0bdbd2d69a857353e1fcae39953e3e8a48b66 | f4235828b3af89189a8b76fd6bf3413a8700fe20b926f823941776346f69b121 | 8dd795c03f0464c10fc84fd2576dccec96eabbac065a87086c49755dafac0e0a
v2.0.0-alpha.3 | v2.0.0-alpha.2 | - | planned: the owner check and automatic release on by default, @memory manual and --own=off, handles that know when their object was freed, try and destructuring assignment, the signal, command, fault, linux, term, and bytes modules | 875cdad27abce58212b1974938cd32813e7cd5ae | 9333de66bd428bc1e71b1a40fc6154041198efba2ac0fd67ee32631bcb0ba2dc | 13fce8c8cf0da256747337f2847d42bce87ade0a47b35117a1afec25e586f42e
tree | v2.0.0-alpha.3 | --own=off | this checkout | - | - | -
```

Each line is `tag | built by | flags | reason | commit | binary sha256 | dusk.ll sha256`. The first line is the root, built by nothing. A hop is a gated `2.0.0-alpha.N` tag whose source the line before it builds with the flags given, `-` for none, and from the hop on its binary is the seed of the tree. The last three fields pin the hop: the commit its tag names, and the sha256 of the `dusk` binary and of the `dusk.ll` attached to its release, the same sums the release's `sha256sums` file lists. A walk compares the artifact it starts from against the two sums and every tag it reads against the commit. A binary the walk builds itself depends on the checkout path, so the walk proves its fixpoint rather than comparing its sum. The tree line is last, pins nothing, and says which seed builds this checkout and with what flags. The flags are `-`, `--own`, or `--own=off`, the word a seed whose default is the owner check takes to build the compiler, which stays on hand written frees. `v2.0.0-alpha.3` is the first such seed, so the tree line carries `--own=off`, while the hop's own line carries `-`, since `v2.0.0-alpha.2` builds it and does not read the word.

The default is the owner check with its releases, and the tree's own code stays on hand written frees until the compiler and the standard library adopt the check in the next minor release, so every build of it the scripts make, the compiler, the package tool, and the test runner, carries `--own=off` whenever the builder reads that word, which `tools/stage-flags.sh` asks it by printing the IR of an empty module. A seed older than the word reads no `--own=off` and builds as it always did, and under `DUSK_OWN_DEFAULT=off`, the hidden switch that moves the default back to 1.x, every build line is the 1.x one but for the tree line's own word, which asks for what the switch already gives. A build by hand takes the word too, `DUSK_HOME=$PWD target/dusk-out/dusk build --own=off compiler/dusk.dusk`, since the check refuses the compiler's source without it.

Lines are only ever appended, and a line is appended when its tag and its release artifacts exist, since all three pins are required. A planned hop never moves, and a gated alpha may be appended as an unplanned hop when the tree needs a fix on the seed's side, with the fix named in its reason. Check the format with:

```sh
tools/seed-chain-lib.sh lint
```

## Standing a compiler up

```sh
tools/bootstrap.sh <dusk | dusk.ll | dusk.ll.xz>
tools/bootstrap.sh --from v1.17.3 dusk.ll.xz      # the whole walk from the root
tools/bootstrap.sh --no-tree <artifact>           # fill the seed cache and stop
```

The artifact names its hop: `--from` names it outright, a binary names itself through `dusk version`, and a `.ll` is taken to be the tree's seed. The artifact must then be that hop's release artifact. A binary's sha256, or the sha256 of a `.ll` once `xz` has decompressed it, must equal the sum the hop's line records, so a round build that prints the right version, or a small program that only prints it, never starts a walk:

```text
bootstrap: ./dusk is not the v1.17.3 release binary: its sha256 is 266db102..., and tools/seed-chain records 2a7e1bc0...
```

Then the walk:

1. A `.ll` is linked against the runtime of its own tag, unpacked with `git archive refs/tags/<tag> runtime` under `target/bootstrap-chain/<tag>/`, using the list that tag's `runtime/SOURCES` gives, or the seven fixed names for v1.17.3, which predates the list. The tree's own `runtime/` is never used for it, since the tree's runtime moves on and an entry point the old IR calls may be gone. The script prints every source it links, and the seed must report the tag's version.
2. Every hop after the start is unpacked whole with `git archive refs/tags/<hop>` and built there, with `DUSK_HOME` at the archive, by the binary before it, and then twice more by itself. Stage two and stage three must emit byte equal IR, stage two is the hop's binary, and it must name itself by the hop's tag.
3. Every binary the walk starts from or makes is copied into the seed cache.
4. Unless `--no-tree`, the last binary builds this checkout into `target/dusk-out/dusk` with the tree line's flags.

Every tag the walk needs is checked before anything is linked: the clone must carry it, and it must name the commit its line pins, so a tag moved with `git tag -f` stops the walk by name rather than handing it another tree. The tag is read as `refs/tags/<tag>` everywhere, so a branch of the same name is never read in its place. A clone without the tags stops with `run git fetch --tags`, and a checkout that is not a git clone, a tarball, can bootstrap only from the tree seed's own binary. An artifact that lives in `target/dusk-out` or `target/bootstrap-chain` is refused, since the walk overwrites the first and empties each directory of the second before it unpacks a tag there. Exit 2 means the walk could not start, a usage error, an unknown tag, an artifact whose sum is not the recorded one, a moved tag, or a version mismatch; exit 1 means a link, a build, or a fixpoint failed.

## The seed cache

```text
${DUSK_SEED_DIR:-${XDG_CACHE_HOME:-~/.cache}/dusk/seeds}/<tag>/dusk
${DUSK_SEED_DIR:-${XDG_CACHE_HOME:-~/.cache}/dusk/seeds}/<tag>/origin
```

`origin` holds two lines. The first is `binary sha256 <sum>`, the sum of the binary as it was cached, and the second says how it was made: the release binary by name, linked from which release IR, or built by which hop from which commit with its stage two IR hash. A binary lands under a temporary name and is renamed into place, a hop's binary is cached only after its fixpoint holds, and the walk reads every entry back through the same check a later reader makes.

Every read of the cache checks the entry before it runs anything: the binary's sha256 must equal the sum on the first line of its `origin`, and the binary must name itself by the tag it is cached under. An entry that fails, a binary replaced since it was cached, one that calls itself another version, or one with no sum, is refused with the reason and the command that fills the cache again. The cache sits under `DUSK_SEED_DIR`, else `$XDG_CACHE_HOME/dusk/seeds`, else `$HOME/.cache/dusk/seeds`; with none of the three set the read stops by name.

## The ratchet and the pyramid

```sh
tools/ratchet.sh                      # the tree's seed, from the cache
tools/ratchet.sh <seed-dusk>          # a named seed, which must be the release binary the chain pins
tools/ratchet.sh --any-seed <dusk>    # any binary, with a warning and a PASS that says so
tools/pyramid.sh --chain compiler/dusk.dusk
tools/pyramid.sh <stage0-dusk> compiler/dusk.dusk
```

With no argument the ratchet takes the tree line's seed from the cache and checks it; when it is not there or fails the check, the script stops with exit 2 and the `tools/bootstrap.sh --no-tree` command that fills the cache. A binary named on the command line must be the tree line's seed by its version and by the release binary's sha256 the chain records, and anything else stops with exit 2. `--any-seed` runs a binary that is neither, a seed built by the audit path among them, with a warning, and a run that passes says `PASS with --any-seed` so it is never read as proof of the chain. Every build passes the tree line's flags. `pyramid.sh --chain` takes the seed from the cache through the same check, builds stage 0 the way the ratchet's first build does, the cached seed building the compiler root, and climbs the ladder from that build. Stage 0 there is the tree compiler, so it is what builds the test runner, and the fixpoint compares the third and fourth builds from the seed.

`tools/seed-chain-selftest.sh` proves the refusals with no artifact and no compile: it copies these tools into a throwaway git repository under `target/seed-chain-selftest`, writes chain files of its own, and drives the tools against stub binaries, through a moved tag, a changed IR, a replaced cache entry, and an off chain seed on the ratchet's command line among others. A stub answers `version` alone, but for two that stand in for a compiler and take a build, one that reads `--own=off` and one that predates it, and against each of the two the commands a finished walk prints under `verify it:` run as printed.

```sh
tools/seed-chain-selftest.sh
```

## Tagging a hop

An alpha is tagged on the commit that names it, so the hop's binary calls itself by its tag and a later walk can start from it by name. The commit after the tag moves the tree back to the development version, so a build between two alphas never claims to be one:

```sh
tools/set-version.sh 2.0.0-alpha.2     # sets the version and the records that pin it
git commit                             # the tag commit
git tag v2.0.0-alpha.2
tools/set-version.sh 2.0.0-dev
git commit                             # back to the development version, the hop's line appended
```

Once the tag and its release artifacts exist, a commit appends the hop's line to `tools/seed-chain`, with the commit `git rev-parse v2.0.0-alpha.2^{commit}` prints and the two sums from the release's `sha256sums`, and moves the tree line's builder to the new tag. A walk that meets a hop whose binary names another version stops, since every reader of the seed cache checks that name.

Alpha tags are prereleases. The AUR packages never pin one: `dusk-lang-git` builds `main` from the newest release seed, and its preflight ignores any tag with a `-` in it.
