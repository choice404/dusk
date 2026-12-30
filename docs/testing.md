# Testing

## About

`testrun` is a golden test runner for dusk, written in dusk. It reads a manifest
of test records, runs each one through a compiler you name, and checks the
program's stdout, stderr, and exit code against what the record expects. It is the
manifest driven successor to the golden suite that shipped with the retired Rust
implementation: that suite hard coded each case as a function, and `testrun`
reads the same kind of cases out of a flat text file so a case is data, not code.

The runner is itself a small dusk program under `tests/runner/`, so it doubles as
a working example of the language surface it exercises: records live in a growable
vector, values are compared with string equality and substring search, and the
whole command line is built with a string builder.

## Building and running

Build the runner with the compiler, the same way you build any dusk program. The
binary takes the stem of its root file, so it lands at `target/dusk-out/testrun`.

```sh
./target/dusk-out/dusk build --own=off tests/runner/testrun.dusk
```

The runner takes `--own=off` because the default is the owner check with its releases, and the runner's source stays on hand written frees until the compiler and the standard library adopt the check in the next minor release. The same goes for every build of the compiler, the package tool, and the tools written in dusk below.

Run it against a manifest. The compiler under test comes from `--bin` or the
`DUSK_BIN` environment variable, and there is no default, so every run names the
binary it exercised. Set `DUSK_HOME` so the compiler under test finds its stdlib,
and run from the repository root, since every path in a manifest is relative to
it.

```sh
DUSK_HOME=$PWD DUSK_BIN=target/dusk-out/dusk target/dusk-out/testrun tests/goldens.manifest
```

The command line is:

```
testrun <manifest> [--filter substr] [--timeout secs] [--bin path] [--limit-kb n] [--flags words]
```

- `--filter substr` runs only the records whose name contains `substr`.
- `--timeout secs` caps each command with `timeout`, defaulting to 60 seconds. A
  command that runs past the cap reports 124 and fails, naming the timeout. A
  record's own `timeout` field, where it is longer, takes its place.
- `--bin path` names the compiler under test, taking precedence over `DUSK_BIN`.
- `--limit-kb n` caps the child's virtual memory with `ulimit -v` in kilobytes, a
  guard against a runaway compile. It is off by default; set it deliberately,
  since a real compile and link can want a lot of memory. A record's own `limit_kb`
  field, where it is larger, takes its place.
- `--flags words` places build flags before every `run`, `run_raw`, and
  `build_fail` record's own `flags`, one argument split on spaces, so a whole
  manifest runs under a gate tool, `--flags "--layout-check"` among them. Check, tool, and special records take nothing from it.

Every record that builds a program links against the dusk runtime, and since
1.15.1 those runtime objects are cached under the build's output directory
instead of being recompiled at every link, so the first build of a run pays for
the runtime once and the rest of the run reuses it. The cache is keyed by the
runtime's own text, the `clang` version, and the optimization level, so nothing
carries across a toolchain change, and a cache that cannot be read or written
falls back to compiling the source rather than failing the record. Removing
`target/` removes it, which is what a run that means to measure a cold build
does first.

The runner prints the selected count first, then one line per failure to stderr,
then a tally to stdout:

```
testrun: selected 596 tests
testrun: 596 tests, 593 passed, 3 failed
```

The exit code is 0 when nothing failed and 1 when anything did. A malformed
manifest exits 1 after printing its errors, and a bad command line or an unreadable
manifest exits 2.

## Manifest format

A manifest is a flat text file of records. A line of exactly three dashes, `---`,
separates one record from the next. A line beginning with `#` is a comment, and a
blank line is ignored, so a record is the run of field lines between two
separators with comments and blanks skipped.

Each field line is a key, a single space, and a value. The value is the rest of
the line verbatim, so a value keeps its own leading and trailing spaces. A value
carries three escapes and no others:

- `\n` for a newline.
- `\t` for a tab.
- `\\` for a backslash.

Any other escape, or a backslash at the end of a value, is an error. A raw NUL
byte anywhere in the file is rejected before anything runs, the runner exiting 2
with `testrun: manifest '<path>' contains a NUL byte`, since a value has no escape
for one and an expected output never holds one. A manifest read shorter than its
`wc -c` byte count is refused the same way. `tools/testrun-selftest.sh` feeds the
runner a manifest holding a raw NUL and holds it to that exit.

The parser collects every error it can find and reports them all before the runner
executes a single command, so a malformed manifest fails loudly rather than
passing as an empty run. An unknown field, an unknown mode, a missing required
field, a bad escape, a duplicate scalar field, a duplicate test name, and a record
that does not begin with a `test` field are each named with the line they sit on.

### Fields

| field | meaning |
|---|---|
| `test` | the record name, required and first in the record |
| `mode` | the verdict mode, one of the seven below, required |
| `file` | the source file to compile, relative to the repository root |
| `args` | extra argv words appended after the file, split on spaces |
| `stdin` | text fed to the program on standard input |
| `out` | the exact expected stdout |
| `ok` | `true` or `false`, the expected clean exit for `run_raw` |
| `err_has` | a substring stderr must contain; repeatable, checked in order |
| `err_absent` | a substring stderr must not contain; repeatable, used by `check_fail`, `check_ok`, `run_raw`, and `build_fail` |
| `err_eq` | the exact expected stderr |
| `argv` | the words passed to the compiler in `tool` mode |
| `code` | the expected exit code in `tool` and `run_raw` mode |
| `special` | the name of a builtin check for `special` mode |
| `flags` | flags placed between the subcommand and the file, split on spaces; `run`, `run_raw`, `build_fail`, `check_fail`, and `check_ok` only |
| `env` | one `KEY=VALUE` environment variable set for the command; repeatable; `run`, `run_raw`, `build_fail`, and `tool` only |
| `timeout` | the seconds the record's command may run, where it needs more than `--timeout` gives; every mode but `special` |
| `limit_kb` | the kilobytes of address space the record's command may hold, where it needs more than the suite's cage gives; every mode but `special` |

The `test` field is required and must be the first field of a record. Depending on
the mode, `file`, `argv`, or `special` is also required. A `flags` field on `tool`
or `special` is a lint error, since the words would have nowhere to go. An `env` field is a lint error
on `check_fail`, `check_ok`, and `special` for the same reason, and its key must
match `[A-Z_][A-Z0-9_]*`; the value after the `=` is free text, empty included. One
record may set a key once, since a second would silently replace the first. A
`code` field is a lint error on any mode but `tool` and `run_raw`, a `code` outside
0 to 255 is one, since no exit status takes it, and a record with `ok true` may only
carry `code 0` while one with `ok false` may not carry it, since a clean exit is
exit 0. A field whose empty value
still means something, `out`, `stdin`, and `err_eq`, is distinguished from an
absent field: an empty `out` expects empty stdout, which is not the same as no
`out` field at all.

### Exact matches

An exact match, `out`, `err_eq`, and the `out` of a `tool` record, checks two
things: the bytes agree, compared by length so a NUL in the capture is one of its
bytes, and the capture is whole, its length equal to the byte count `wc -c`
measures on the file. A value the manifest expects never holds a NUL, so a stream
that holds one never reads equal to it, and a capture read short never passes.

A substring match, `err_has`, runs through the standard library's substring
search. The list is checked in order, and a failure names the first fragment that
did not appear.

A forbidden match, `err_absent`, is its negative counterpart: stderr must not
contain any of its fragments. A single fragment that appears is a failure, and the
report names which one. It reads the same way a Rust golden pins a diagnostic that
must not mention a wrong cause, for instance a collect reject that must name the
collect and must not mention a channel. `err_absent` applies to `check_fail`,
`check_ok`, `run_raw`, and `build_fail`, the modes that inspect stderr, and is
repeatable. On `check_ok` the two read the warnings a clean check still prints, so
a record pins a warning with `err_has` and proves a check quiet with `err_absent`.

## Modes

Each mode checks exactly what its contract promises and nothing more. A run mode
never inspects stderr, and a check mode never inspects stdout.

| mode | command | passes when |
|---|---|---|
| `run` | `<bin> run <flags> <file> <args>` | exit is 0 and `out` matches when present |
| `run_raw` | `<bin> run <flags> <file> <args>` | the clean bit matches `ok`, the exit code matches `code` when present, `out` matches when present, every `err_has` is present, no `err_absent` appears, and `err_eq` matches when present |
| `check_fail` | `<bin> check <flags> <file>` | exit is non zero, every `err_has` is present, and no `err_absent` appears |
| `check_ok` | `<bin> check <flags> <file>` | exit is 0, every `err_has` is present, and no `err_absent` appears |
| `build_fail` | `<bin> build <flags> <file>` | exit is non zero, every `err_has` is present, and no `err_absent` appears |
| `tool` | `<bin> <argv>` | exit matches `code` when present, `out` matches when present, every `err_has` is present, and no `err_absent` appears |
| `special` | a builtin | the builtin reports success |

`run` expects a clean exit, so a timeout, a signal death, or any non zero code
fails and the report names the reason. `run_raw` is for a program that faults on
purpose, so its `ok` field says whether a clean exit is expected: a use after free
or an out of range slice aborts with a non zero code, which `ok false` accepts,
and its fault message is then matched with `err_has`.

A `stdin` field writes its value to a file and redirects it into the command, for
any mode. An `args` field appends its words to a `run` command as the program's own
argv, after the file. A `flags` field places its words before the file, where `run`,
`build`, and `check` read their own flags, so a record can build with `--heap-sites` or a
sanitizer and still hand the program the words after the file, or check with
`--deny-warnings`. Each `env` field
sets one variable as a shell assignment ahead of `timeout`, `KEY='VALUE'`, so the
compiler and the program `run` starts both see it, `DUSK_HEAP_SIGNAL` and `DUSK_HEAP_POISON` among them,
and a compiler path holding `=` stays the command where `env(1)` would read it as
one more assignment. `DUSK_OWN_UNCOVERED` is the compiler's own: it names modules
separated by commas that the gate in front of automatic release reads as not covered,
so the records that show that refusal, `release_import_fail` and
`release_use_manual_fail` among them, still have a module to refuse now that the gate
covers every module of the standard library. A `code` field on
`run_raw` pins the exact status a program that ends on purpose exits with, beside
the clean bit `ok` already checks.

A `timeout` field raises the cap for one record, a whole number of seconds from 1
up. The longer of it and `--timeout` applies, so it never lowers a cap raised for the
whole run. It is there for a record whose own work is long, a check of the whole
compiler or tens of thousands of forked trials, and whose sixty seconds run out on a
busy machine with nothing wrong. A `special` runs its own commands under its own
caps, so the field is a lint error there.

A `limit_kb` field raises the address space cap for one record, a whole number of
kilobytes from 1 up, under the same rules: the larger of it and `--limit-kb` applies,
and it is a lint error on a `special`. It is there for a record that checks the whole
compiler. A suite caged by the shell around the runner needs that cage to be a soft
one, `ulimit -S -v 12582912` with `ulimit -H -v 16777216` after it, since no process
passes a hard limit; under a hard cage of 12 GiB the shell says it cannot raise the
limit and the record runs in the cage it has.

## Manifests

`tests/goldens.manifest` is the golden suite, and it holds only records the
previous release's runner can read, since `tools/runner-differential.sh` runs
that runner over it: no `flags` field and no special newer than the release. A
record holding an `env`, a `timeout`, or a `limit_kb` field stays in the suite, and the differential leaves it
out of the copy of the manifest both runners read, naming each one it drops.
`tests/gauge.manifest` holds the records that need the runner's 2.0.0 additions,
the `flags`, `env`, `timeout`, and `limit_kb` fields, `code` on `run_raw`, `err_has` and `err_absent` on
`check_ok` and `tool`, which the 1.17.3 runner reads and never compares, and the specials newer than 1.17.3, `release_out`, `lib_host_out`, `lib_host_out_owned`, `tree_ir_off_has_no_release`,
`symbols_internal`, `heap_sites_brackets`, the `runtime_sources_*` and
`seed_chain_*` families, `link_lib_prebuilt`, `directive_paths_at_cwd`,
`declsig_std`, `wasm_std_symbols`, `export_table_runtime`, `plan_reads_no_flow`, `ir_flags_equal`, and `tree_uses_no_manual_marker` among them. Run it
the same way:

```sh
DUSK_HOME=$PWD DUSK_BIN=target/dusk-out/dusk target/dusk-out/testrun tests/gauge.manifest
```

One gauge record reaches past clang and `timeout`. `wasm_image_guard` compiles
the runtime for `wasm32-wasip1` and reads its symbols with `llvm-nm`, so it needs
a wasi sysroot, the one `WASI_SYSROOT` names or `/usr/share/wasi-sysroot`. On a
machine without one the program prints `wasm_image_guard: skipped, no wasi
sysroot at <path>` and the record passes without checking the guard.

`tests/sanitize.manifest` holds the records that build with `--sanitize` and so
need clang's sanitizer runtimes, the compiler-rt package. A sanitized binary
reserves far more address space than a `ulimit -v` cage allows, so run it under a
CPU limit and a timeout only. Its `release_flags_out` records are the one way a
record reaches a sanitizer build at `-O2`:

```sh
DUSK_HOME=$PWD DUSK_BIN=target/dusk-out/dusk target/dusk-out/testrun tests/sanitize.manifest
```

`tests/chain.manifest` holds the gate checks of the seed chain tools,
`chain_walk_root_ll`, `chain_walk_root_bin`, `ratchet_no_cache`,
`bootstrap_unknown_tag`, `bootstrap_ll_version_mismatch`, `bootstrap_tampered_bin`,
and `bootstrap_tampered_ll`. The two tampered checks copy the v1.17.3 binary and
its decompressed IR, change the byte at offset 4096, and pass when the walk refuses
each copy at its sha256 with exit 2 and caches nothing; the binary check first
requires the copy to still print `dusk 1.17.3`, so it proves the sum is what
refuses it. The two IR checks name the root with `--from v1.17.3`, since a bare
`.ll` is read as the tree's seed, and each walk from the root climbs every hop
after it to the tree's seed and stops there. A walk links and
builds compilers, so these run once per gate and never in the golden suite, each
with an empty seed cache of its own under `target/testrun/chain_<name>/`, and none
of them builds the tree, so the compiler under test stays in place.
`DUSK_CHAIN_ARTIFACTS` names the directory of release artifacts the walks start
from, holding `<tag>/dusk` and `<tag>/dusk.ll.xz` for v1.17.3 and v1.17.2:

```sh
DUSK_HOME=$PWD DUSK_BIN=target/dusk-out/dusk DUSK_CHAIN_ARTIFACTS=~/dusk-artifacts target/dusk-out/testrun tests/chain.manifest
```

## Specials

A special is a check that needs more than one command and so cannot be written as a
single run line. The special's name selects its handler.

- `installed_layout` builds a throwaway install prefix, copies the compiler under
  test into its `bin`, and copies the stdlib and runtime under
  `share/dusk-lang`, exactly the packaged layout. It then compiles and runs a
  hello program from inside the prefix with `DUSK_HOME` unset, so the only way the
  compiler finds its assets is the walk from its own executable up to the share
  directory. This mirrors the Rust golden of the same name.
- `embed_c_lib` builds `examples/embed_lib.dusk` with `build --lib`, links
  `examples/embed_host.c` against the archive with clang, runs it, and reads its
  output, so the whole embedding path is proved end to end. `embed_c_fault` does
  the same with `examples/embed_fault_lib.dusk` and drives each faulting export
  from C, so a dusk fault crossing the export boundary is a clean abort.
- `release_collector` builds `examples/gcrelease_ok.dusk` with `build --release`,
  the `-O2` link, runs it, and asserts the same output the plain build gives. The
  plain build of the same example is an ordinary `run` record beside it, so the
  pair covers both link modes. It is the one check in the suite that can see a
  collected root the optimizer moved: the collector scans the main thread stack up
  to the stack base, and a base read out of a slot in main's own frame is right at
  `-O0` and wrong at `-O2`, where the slot can land under every other local main
  holds and the scan stops below the roots it was meant to cover.
- `release_out` builds the record's `file` with `build --release`, runs the binary
  with no arguments, and compares its stdout with the record's `out`, the general
  form of `release_collector` for any program whose output the optimizer could
  change.
- `lib_host_out` builds the record's `file` with `build --lib`, compiles the C host
  its `args` names against the archive and the generated header, runs the host with
  no arguments, and passes when it exits 0 and its stdout is the record's `out`, the
  general form of `embed_c_lib`. The library build takes `--own=off`, since a special
  takes no `flags` to pin its example's hand written frees, and under
  `DUSK_OWN_DEFAULT=off` the build is the one 1.x ran.
- `lib_host_out_owned` is `lib_host_out` with the library built by
  `build --lib --own --release-bindings`, so a record holds an archive's exports to
  the releases they make whatever the default is.
- `symbols_internal` builds the record's `file` and a baseline program that
  defines `main` alone, lists both binaries' defined external symbols with
  `llvm-nm --defined-only --extern-only`, and passes when `main` is an external
  function of the record's binary and the binary has no external function the
  baseline lacks, so no function of the source reached the global symbol table,
  whatever it is named. Each function the record's `args` names must also be in the
  binary's full listing as a local function under its internal symbol, the name
  with the `.d` suffix, so a record pins the symbol form as well. Every dusk
  function but the C entry and an `export "C"` function has internal linkage and
  that suffix.
- `heap_sites_brackets` prints the record's `file`, and every further file its
  `args` names, with `dusk ir --heap-sites --own=off`, and reads the IR text. Every push of a
  call site must be followed by exactly one call and then the pop, and every pop
  must close such a push and call, so a bracket is one call wide. The guard that
  faults on an empty function value or interface value sits before the push, so
  each file must hold at least one bracket and one guard for the check to mean
  anything.
- `runtime_sources_extra`, `runtime_sources_missing`, `runtime_sources_malformed`,
  and `runtime_sources_lib` each build against a toolchain home of their own, a
  copy of `lib/` and `runtime/` under `target/testrun/rtsrc_<name>/`, so the
  runtime the suite itself links is never edited. `runtime_sources_extra` adds a C
  source defining one function to that home's `runtime/SOURCES` and runs a program
  that calls it through `foreign`, then removes the line and requires the same
  program to fail its link, so the list is shown to be what the link reads.
  `runtime_sources_missing` removes the file, and `runtime_sources_malformed`
  writes a path, a source listed twice, a source the directory lacks, and a list
  with no source in it; each build must fail with its own sentence.
  `runtime_sources_lib` builds a library against the extended home and requires
  the archive's runtime members to follow the list, every source the home's
  `runtime/SOURCES` names in its order and then the added one.
- `seed_chain_lint` runs `tools/seed-chain-lib.sh lint` over `tools/seed-chain`,
  which must pass, and over a chain whose hop is built by the wrong line, which
  must be refused by line.
- `seed_chain_selftest` runs `tools/seed-chain-selftest.sh`, which copies the
  chain tools into a throwaway git repository under `target/seed-chain-selftest`,
  writes chain files of its own, and drives the tools against stub binaries. A stub
  answers `version` alone, but for two that stand in for a compiler and take a
  build, so the commands a finished walk prints under `verify it:` are run as
  printed. Each of its checks names the exit code and a fragment of
  the output it requires: malformed pins refused by the lint, an artifact whose sum
  is not the release's, a moved tag, a replaced or renamed cache entry, and a seed
  on the ratchet's command line that is not the release binary among them, and a
  refused walk must leave its seed cache empty. It compiles nothing and reads no
  release artifact.
- `link_lib_prebuilt` compiles `examples/link_lib_prebuilt_obj.c`, an object that
  calls a dusk function by name, into `target/testrun/`, and builds three libraries
  over it with `--lib`: with a C source beside it and without one, each of which
  must be refused with the sentence for an object in the library, and with the
  dusk function declared `export "C"`, which must build.
- `stdout_hex` builds the record's `file`, runs the binary with no arguments and no
  stdin, and compares its stdout, dumped by `od` as two digit hex bytes separated
  by single spaces, with the record's `out`. A program whose output holds a NUL is
  checked this way, since a manifest value holds no raw NUL and an exact match of
  a capture holding one never passes.
- `release_fault` builds the record's `file` with `build --release --own=off`, runs the
  binary with the record's `args` and no stdin, and requires a non zero exit, the
  record's `out` on stdout, and every `err_has` on stderr, so a fault keeps its name
  and its line at `-O2`, where `run` cannot build.
- `directive_paths_at_cwd` copies `examples/csource_at_name_ok.dusk` and its C
  source, `@csource_at_name.c`, into `target/testrun/at_cwd/`, beside a file named
  `csource_at_name.c` that holds `--ld-path=` and a marker script. It runs and then
  library builds the example from that directory, where an `@csource_at_name.c`
  argument without `./` would be read as a response file, and passes when the
  program prints `47`, the library build exits 0, and the marker script never ran.
- `std_foreign_cool_only` walks `lib/std` and reads every `foreign "C"` block,
  and fails on any function whose name is not a `cool_` shim, naming each by file
  and line. The one allowance is the 22 libm names `std.math` binds directly,
  `sin` through `fmax`, in `math.dusk` alone. A scan that finds fewer than 50
  foreign functions fails too, since it then read nothing it was meant to.
- `declsig_std` prints the IR of `examples/std_every_module.dusk`, which imports
  every std module that binds C and calls nothing, so the module declares every
  foreign function std binds. It requires at least 100 `cool_` declarations
  there, then runs `tools/irlint/irlint.dusk declsig` over the module beside
  `compiler/rtdecl.dusk` and requires 0 mismatches and 0 undefined names, so a std
  declaration of a runtime function no program calls yet is still held to the C
  definition.
- `wasm_std_symbols` compiles the compiler's own wasm32 IR, `dusk ir
  --target=wasm32 compiler/dusk.dusk`, to an object, compiles `runtime.c` and
  `wasm_shim.c`, the two runtime files the playground links, for
  `wasm32-wasip1`, and requires every `cool_` name the module references
  (`llvm-nm -u`) to be defined by one of them, listing any that is not. A
  declaration nothing calls leaves no reference in the object and needs no
  definition. It needs a wasi sysroot like `wasm_image_guard`, and without one it
  prints `wasm_std_symbols: skipped, no wasi sysroot at <path>` and passes.
- `export_table_runtime` compiles every source `runtime/SOURCES` names three
  ways, plain, with `-DCOOL_HEAP_SITES`, and with `-DCOOL_LIB_BUILD`, each at
  `-O2 -pthread` as the driver does, into `target/testrun/export_table/`, and
  collects every name the objects import and none of them defines (`llvm-nm -u`
  against `llvm-nm --defined-only`). It compares that set with the names between
  the `Runtime imports begin` and `Runtime imports end` comments in
  `compiler/libcalls.dusk`, the list an `export "C"` function's name is refused
  against, and fails naming each name the runtime imports and the list lacks. A
  name the list holds and these objects do not import is printed and passes,
  since the list also holds what the runtime imports at `-O0` and under
  `-D_FORTIFY_SOURCE=2`. Where a wasi sysroot is present, `WASI_SYSROOT` or
  `/usr/share/wasi-sysroot`, it then compiles `runtime/runtime.c` and
  `runtime/wasm_shim.c` for `wasm32-wasip1` at `-O2` and `-O0` and fails naming
  any import, less the stack pointer, heap base, and function table wasm-ld
  defines, that no list between two `imports begin` and `imports end` comments
  holds; without one it prints `export_table_runtime: the wasm32 objects
  skipped, no wasi sysroot at <path>` and passes. Fewer than 100 native imports,
  or 20 wasm32 ones, fails too,
  since the compile then produced nothing it was meant to. The list is this
  host's, Linux with glibc, so another C library fails the record by name.
- `plan_reads_no_flow` walks the `@import` lines of `compiler/ownplan*.dusk`, the
  release plan behind `dusk drops`, to their closure over `compiler/`, and fails
  naming each module of the owner check's flow walk, `compiler/owno*.dusk`, the
  closure holds, since the plan must be read off the ownership summaries alone. A
  closure without `ownsumflow`, the summary walk the plan reads, fails too, since
  the walk then read nothing it was meant to.
- `ir_flags_equal` prints the IR of the record's `file` with no flags and again under
  the flags its `args` name, and passes when the two are byte for byte the same. A
  standard library body promises that under the owner check and automatic release,
  and so does a body on manual memory that frees and moves only its own bindings.
- `ir_default_off_equal` prints the IR of the record's `file` three times: under
  `DUSK_OWN_DEFAULT=off`, under the default with `--own=off`, and under the default
  alone. It passes when the first two are byte for byte the same and the third
  differs, so the hidden switch reached the compiler and `--own=off` is the 1.x
  compiler. A file whose IR releases nothing under the
  default fails the record, since the compare would then prove nothing.
- `tree_ir_off_has_no_release` prints the IR of the record's `file`, a root of the
  tree's own code, under `DUSK_OWN_DEFAULT=off` and again under
  the default with `--own=off`, the word the scripts build such a root
  with, and passes when the two are byte for byte the same and
  neither declares nor calls a release entry. It first prints
  `examples/release_scope_exits.dusk` under `--own --release-bindings` and fails
  when that IR calls none, so the test is seen to find a release where one is.
- `tree_uses_no_manual_marker` reads every source under `compiler/`, `lib/`, and
  `tests/runner/` and fails naming each line that declares `@memory` or writes
  `manual` at a func head, since the release before the tree builds all three and
  does not know the marker. Each pattern is first matched against an example that
  uses the marker, and a pattern that matches nothing fails the record, so a broken
  pattern cannot pass the scan by reading nothing.
- `release_flags_out` builds the record's `file` with `build --release` and the
  flags its `args` name, runs the binary with no arguments, and compares its stdout
  with the record's `out` byte for byte. A failed build, a non zero exit, and a
  sanitizer report, a fault, or a heap report on stderr each fail it by name.
- The `dawn_*` family drives the dawn package tool against a project, a directory
  holding a `package.dawn` manifest. Each of these builds its own git fixture
  repositories and its own consuming project under `target/testrun/dawn_<name>/`,
  requires the fixtures through a `file://` URL so no check touches the network, and
  reads the result off disk. `DAWN_CACHE` is pointed at `dawncache` inside that same
  work directory, which is emptied before the check runs, so the tool's bare mirror
  cache never reads or writes the machine's own and every check starts cold. An
  unrecognized special name, `dawn_*` or not, fails rather than passing as a no op.

The tool under test is `DAWN_BIN`, or the file named `dawn` beside the compiler under
test when `DAWN_BIN` is unset, since the suite builds both into the same output
directory. A tool that is missing or not executable fails every dawn special by name,
so build one before a full run:

```sh
DUSK_HOME=$PWD target/dusk-out/dusk build --own=off compiler/dawn.dusk
```

| special | proves |
|---|---|
| `dawn_get_lock` | `dawn get` clones the required package, stamps the clone in `dawn_modules/<alias>/.dawn` with the source, the ref, and the commit, writes one `@lock <alias> <source> <ref> <commit>` line whose commit is the one the tag resolves to, and a second `get` rewrites nothing |
| `dawn_run_alias` | a root that imports a required package as `<alias>.<module>` builds into `target/dawn-out` inside the project and runs, and the value the required module returns reaches the program's output |
| `dawn_run_args` | the words after `dawn run` reach the program as its own argv, in order |
| `dawn_transitive` | a required package's own requires are fetched into the same flat `dawn_modules`, locked beside the direct one, and a root composed across both packages runs |
| `dawn_update_moves_pin` | with the manifest edited to a newer tag, building is refused while the lock still pins the old commit, and `dawn update <alias>` moves the pin so the program prints the newer package's line |
| `dawn_missing_lock_refused` | a manifest that requires a package with no lock beside it is refused by `dawn build` and by `dusk build` with no file argument, each naming `run dawn get` |
| `dawn_stale_stamp_refused` | a clone whose stamp no longer matches the lock is refused by alias, naming `dawn get`, rather than built |
| `dawn_add_edits_manifest` | `dawn add <alias> <source> <ref>` writes the require into the manifest and then fetches it, so the manifest, the lock, and the clone all name the new package |
| `dawn_init_layout` | `dawn init <name>` writes a manifest declaring `@package <name>`, a `.gitignore` holding `dawn_modules/`, and a root that runs and prints a line naming the package |
| `dawn_ir_parity` | one fetched project copied into two directories emits byte identical IR, the required module's fault locations are spelled under `dawn_modules/<alias>/` relative to the manifest rather than by absolute path, and `dusk build` with no file argument takes the manifest root |
| `dawn_alias_collision` | one alias claimed by two different sources, one of them through a transitive require, is refused by that alias instead of resolved to whichever arrived last |
| `dawn_cache_offline_get` | the first fetch of a source leaves a bare mirror under `DAWN_CACHE`, and with the fixture repository moved out of reach a second project requiring that same source still fetches, locks, and runs, which only the mirror can answer |
| `dawn_tree_prints_graph` | `dawn tree` prints the package and its version, then every requirement at one step of indentation per level with the source, the ref, and the first twelve of the locked commit, marking a deleted checkout `(not fetched)` and a requirement no lock line pins `(not locked)` |
| `dawn_tampered_checkout_refreshed` | a checkout edited under the tool, detached at another commit, or deleted outright is replaced by the next `get`, which says `refreshing <alias>` rather than reporting the tree as cached on the strength of its stamp |
| `dawn_memory_manual` | a package whose own manifest declares `@memory manual` and one the project marks with `@memory manual <alias>` are both fetched and printed by `dawn tree` with `(manual memory)` at the end of their lines, the project builds and runs under `DUSK_OWN_DEFAULT=on` though both hold 1.x bodies the owner check refuses, and with the project's mark taken away the same build is refused inside the unmarked package |

A refusal is read on stderr, where dawn and the compiler both put their error lines,
and its exit code must be non zero. Two of the legs above are the compiler's side of
the contract rather than the tool's: a `dusk` invocation with no file argument builds
the manifest root, and a required package's files are registered by their manifest
relative path, so two machines with the same lock emit the same IR.

## Package fixtures

`tests/dawn/<case>/` holds a static fixture project, the compiler's side of the
package contract written as ordinary records. Each case carries a `package.dawn`, a
`dawn.lock` whose commits are invented 40 hex strings, a `src/main.dusk`, and, where
the case needs a dependency, a `dawn_modules/<alias>/` placed in the tree by hand
with a `.dawn` stamp whose commit matches the lock line. There is no `.git` anywhere
under `tests/dawn/` and nothing is ever fetched, so a case is just a project that is
already in the state a fetch would have left it in.

That makes the record ordinary. A `check_fail` or a `run` record names
`tests/dawn/<case>/src/main.dusk` as its `file`, and the compiler discovers the
manifest by walking up from that file the way it does anywhere else.

```text
test dawn_std_shadow
mode check_fail
file tests/dawn/std_shadow/src/main.dusk
err_has 'std' is reserved for the standard library
```

The two families split along the tool boundary. A static fixture proves what the
compiler does with a manifest, a lock, and a checkout it is handed, so every reading
rule, alias resolution, and refusal lives here and costs one process to check. A
`dawn_*` special proves what the tool does, builds real git repositories at run time,
and covers fetching, locking, updating, and stamping, which a static tree cannot
show.

## The layout tools

Two build flags, read by `build`, `run`, and `ir` alike, prove that a change to
how a string or an error is laid out reached every site that lowers one. Each is off
in a plain build, and a build with both off emits the same bytes as one that never
heard of them. A string and an error are the identified pairs `%dusk.string` and
`%dusk.error`, both `type { ptr, i64 }`, in every build, apart from each other and
from a slice or a managed pointer of the same layout, so a site that spells either
by hand, or passes one where the other belongs, is a clang type error on the path
that runs with no flag at all. The probe flag that once gave both a one member
body for the same purpose is retired, and `--layout-probe` is refused like any
other word the tools do not take.

- `--layout-check` asks the type pass for the kind of every expression of the
  module codegen lowers, a string, an error, a `*raw char`, another type, or none,
  and holds what codegen lowers each to against it, at every expression, place,
  and static type walk, and holds every load and store through a recorded slot to
  the slot's own type. A mismatch stops the build by name, `layout check: this
  expression is a string but lowered as a raw char pointer at path:line`. Each
  `try` is held the same way: the ground pass records the shape it classified the
  operand as, a bare error, a `Result`, or a tuple with its error at one member,
  and the lowering, which derives the shape from the operand's layout on its own,
  must agree, `layout check: this try's operand is a Result but lowered as a bare
  error at path:line`. `build` and `ir` then print the counts on stderr, so a class
  the check skipped is seen beside the ones it held:

  ```
  layout check: 1644 kinds asserted, 50 unrecorded or untyped, 1492 recorded by the type pass, 938 slot accesses asserted, 0 through a noted address, 102 through an unrecorded address, 7 try shapes asserted, 0 unrecorded
  ```

  `run` prints no counts, so a program's own stderr stays its own and a record
  compared by `err_eq` passes under the flag. Without the flag the type pass builds
  no table.
- `--layout-check=plant` is the check's planted self test: the first expression
  the check asserts to be a string is held to a raw char pointer instead, and the
  first `try` to a shape it is not, so a check that works stops the build there.
  `layout_check_plant` and `layout_check_plant_try` in `tests/gauge.manifest` run
  it.
- `--layout-marks` writes `; dusk.layout plain` on the line before every `define`
  whose lowering touched no type, size, value, or call whose layout holds a string
  or an error. A function marked plain before and after a layout change must emit
  the same text, which is how the change is shown to have moved only what it
  touched.

- `--layout-exits` is a debug dump for the exit funnel, left out of the refusal's
  list. Every exit of a body outside the standard library, a `return`, a `break`, a
  `continue`, a failing `try`, a block's natural end, and a body's natural end,
  prints one line on stderr naming its kind, where it leaves, how many scopes it
  leaves, and how many exit actions it runs; the IR is the same with the dump on or
  off. The `exit_trace_*` records in `tests/gauge.manifest` pin it:

  ```
  exit return at examples/exit_trace_run.dusk:18: leaves 4 scopes, runs 2 actions
  ```

Any other word that opens with `--layout-` is refused by name, `dusk: unknown
layout flag '--layout-prob'; the layout tools are --layout-check and
--layout-marks`, so a gate script with a typo never passes as a plain build, and
`build --lib` takes none of them. A gate runs a manifest under the check through the
runner's `--flags`, and checks a module's IR directly:

```sh
DUSK_HOME=$PWD DUSK_BIN=target/dusk-out/dusk target/dusk-out/testrun tests/goldens.manifest --flags "--layout-check"
DUSK_HOME=$PWD target/dusk-out/dusk ir --own=off --layout-check compiler/dusk.dusk > /dev/null
DUSK_HOME=$PWD target/dusk-out/dusk ir --target=wasm32 examples/hello.dusk | clang -x ir -c --target=wasm32-wasi -o /dev/null -
```

## The signature lints

clang checks a module's types, but not two agreements a layout change leans on.
Under opaque pointers a direct call carries its own function type, so a call that
spells a return or an argument differently from its callee's `define` compiles and
runs; and nothing holds a module's `declare` of a runtime function to the C
definition the runtime really has. `tools/irlint/irlint.dusk`, built like the
runner, checks both:

```sh
./target/dusk-out/dusk build --own=off tools/irlint/irlint.dusk
target/dusk-out/irlint callsig target/dusk-out/dusk.ll
target/dusk-out/irlint declsig runtime compiler/rtdecl.dusk target/dusk-out/dusk.ll
```

- `callsig [--allow-empty] [--at-least N] <file.ll>...` holds every direct call,
  a tail call and a call that spells a function type included, to the `define` or
  `declare` of its callee in the same module: the return and argument types, and
  the attributes that change how a value is passed, `byval`, `sret`, and the
  extensions. A call through a register, a closure, an interface slot, a function
  value, or a callback, is outside it.
- `declsig [--allow-empty] [--at-least N] <runtime dir> <declaration source .dusk>... [<file.ll>...]`
  compiles each runtime source `runtime/SOURCES` names with `clang -S -emit-llvm
  -O0`, once plain and once as the heap sites build compiles it, and holds every
  `declare` of a runtime function to that definition with its attributes dropped:
  each `declare` of a module, and each declaration a `.dusk` source spells as a
  literal, pushed onto one of `compiler/rtdecl.dusk`'s lists or handed straight to
  `emit_declare`, so a declaration no example exercises is checked too. A `cool_`
  name the runtime does not define is reported as well.

Each mode runs a planted self test first, a file of known mismatches written and
read back through the same path as a real module, and stops with exit 2 when the
self test does not find them. A run exits 0 when nothing disagrees and 1 when
something does or when it checked nothing; `--allow-empty` passes an empty run, and
`--at-least N` fails a run that checked fewer than `N`, the floor a record pins so
a source that stops being read is seen. The goldens `irlint_callsig_planted`,
`irlint_declsig_runtime`, and their neighbors run both modes over planted files and
over the compiler's own declaration lists.

## The free lint

A standard library function that frees a field through a pointer, `free((*v).data)`,
or an element through an index, stores `zero()` into the same place on the next
line of code, so the place never holds a freed pointer: a second call frees null,
which does nothing, and a read finds the zero value rather than freed bytes.
`tools/std-free-lint.sh` holds `lib/` to that:

```sh
tools/std-free-lint.sh                 # lib
tools/std-free-lint.sh tests/lint/free_place
```

It reads every `.dusk` file under each directory it is given, `lib` when none is,
skips comments and quoted text, and finds each `free` whose argument is a place,
a dereference or an index and the fields after it, a dereference or an index
allowed inside either, with any spaces inside the parentheses and over as many
lines as the call takes. One passes when the lines right after the call, a run of
frees and stores, assign that exact place a new value or free the block it lies
in, the way a destructor frees each field and then the block. A `defer free` of a
place never passes, since it frees what the place holds after every store.
A `free` of a local name bound to such a place, `sv := (*f).specs` and later
`free(sv)`, frees the place too, and so does a local bound to such a local, a field
of a local holding a whole copy, `q: Pair = *pair` and `free(q.left)`, each name of
a destructured tuple literal, and a binding whose value sits on the next line or in
parentheses. It passes when a line after the binding in the same function, in the
block of the free or one around it, assigns the place a new value, before the free,
the way a grow reseats its buffer, or after it. A store of the place itself, of
the freed local, or of another local bound to the place is not a new value, and
neither is a store spelled the same after a name its index reads was reassigned.
Each one that does not is named, `lib/std/x.dusk:12: free((*p).f) leaves the place
holding a freed pointer; store zero() into it on the next line`, and the last line
counts both, `std-free-lint: 51 frees of a place, 0 left holding a freed pointer`.
A free through a local is named as `lib/std/x.dusk:12: free(sv) frees (*f).specs
through sv and leaves the place holding a freed pointer; store zero() into
(*f).specs`.
It exits 0 when none is left, 1 when one is, and 2 for a directory that is not
there. A free of a local bound to no place is outside it, and so is what it
cannot see from one function's text: a store through another pointer to the same
block or inside a call, a place reached through a call's result, a free inside a
helper, and a binding that picks one of two places, `c ? (*p).a : (*p).b`, which
it passes. Two forms that leave nothing readable are named anyway: a store on every
branch of an `if` with none in the block of the free, where the store goes after
the branches, and a free of a slot past a count that was just dropped.

The golden `std_free_lint` runs `examples/std_free_lint.dusk`, which runs the lint
over `lib`, where it must pass and find at least 40 places, and over
`tests/lint/free_place`, a fixture with a cleared free, a reseat before the free,
one free left of each kind, one of each shape above, and the destructor, the two
frees then two stores, and the store with no spaces that pass, where it must name
exactly the seventeen left.

A free function of a container clears the whole container with its buffer, the
length and the capacity zero beside a null buffer, so a later walk of its elements
finds none. `examples/std_free_each_balanced.dusk` closes a value of every free
function the standard library exports the way its documentation says to, the free
function and then `free` of the block, and the golden and its sanitizer twin
`asan_std_free_each_balanced` hold each closing to the blocks it gives back with no
block freed twice.

## The owner reader lint

The owner check answers what a binding views in one file, `compiler/ownoview.dusk`,
which joins the view the walk holds with the mode the summary kept for the
binding's `let` and for every whole assignment of it. A read of the `let`'s mode
alone is wrong once the name was reassigned, so `tools/ownlint/ownlint.dusk` holds
the rest of the check to the reader:

```sh
./target/dusk-out/dusk run --own=off tools/ownlint/ownlint.dusk compiler ownoview.dusk
```

Over every `owno*.dusk` in the directory it refuses a read of the context's bound
modes outside the reader, and a static mode read, `owno_mode` or the reader's
`owno_declared_mode` and `owno_assigned_mode`, without a note on the line above
that says why that mode holds after a reassignment, `// Reads the declared mode:
<why>`. It exits 0 when every read is in the reader or noted, 1 when one is not or
when it finds no static mode read at all, and 2 for a usage error. The records
`own_reader_lint` and `own_reader_lint_planted` in `tests/gauge.manifest` run it
over the compiler and over the planted reads in `tests/ownlint/`.

## The selftest

`tools/testrun-selftest.sh` proves the runner itself. It builds the runner and
runs it against `tests/selftest.manifest`, which carries one passing record and one
deliberately failing record for every mode, plus a pair each for the `err_absent`
assertion, the `flags` field, the `env` field, `code` on `run_raw`, and `flags` on a
check, and for `check_ok` a passing `check_ok_err_has_selftest` beside a deliberate
failure each for a missing `err_has` and a present `err_absent`, and for `tool` a
passing `toolerr_ok` that reads a refusal's stderr beside a deliberate failure
naming a fragment the refusal never prints. The script asserts that the failing set
is exactly the deliberate one and that the tally is fourteen passed and fifteen
failed, so
a green run means the runner accepts a correct expectation and rejects a wrong one
across every mode.

It then runs a program that sleeps past a two second cap, once as a plain record,
which must time out, and once with a `timeout` of its own, which must pass, and holds
the lint to refusing a `timeout` of 0, a word, and one on a `special`. A program that
prints the address space cap it runs under does the same for `limit_kb`: the run's
cap, a larger one of the record's own, a smaller one that lowers nothing, and one past
a soft cage of the shell's.

```sh
tools/testrun-selftest.sh
```

`tools/runner-differential.sh` proves the other direction, that a change to the
runner itself changed nothing the suite can see. It takes the previous
release's runner source out of git at the tag you name, builds it with the
previous release's compiler in a tree of its own, and runs it over the current
manifest beside the runner built from this tree. Both reports must be byte
identical and both must pass, so a reworded line or a comparison that drifted
shows up as a difference rather than as a suite that still says green. A record holding a field the previous runner's lint does not know, listed in the
script, is dropped from the shared copy both runners read, and the script prints
how many it dropped and their names.

```sh
tools/runner-differential.sh v1.15.0 /path/to/v1.15.0/dusk target/dusk-out/dusk
```

## The dump differential

`tools/dump-differential.sh` proves the other half of a change: not that the
suite still passes, but that two compilers cannot be told apart. It runs both
over one source set and requires every dump the pipeline can print to be byte
identical, with identical exit codes.

```sh
tools/dump-differential.sh <old-dusk> <new-dusk> [allow-file] [source-list]
```

Thirteen commands run per file: `lex`, `scan`, `parse`, `load`, `desugar`,
`check`, `check --json`, `mono`, `esc`, `ir`, `ir --target=wasm32`, `doc`, and
`doc --json`. Each run's stdout, stderr, and exit code are compared as one byte
stream, so a compiler that reaches the same verdict through a different fault
line, a different diagnostic order, or a different exit code still fails. Both
binaries read this tree through `DUSK_HOME`, which is what makes the comparison
fair: two correct compilers over one standard library and one runtime must agree
on every dump, the compiler's own roots included.

The default source set is every `.dusk` under `examples/`, each static package
fixture's root under `tests/dawn/`, every standard library module,
`tests/runner/testrun.dusk`, and both compiler roots, `compiler/dusk.dusk` and
`compiler/dawn.dusk`. Pass a file of paths, one per line, as the fourth argument
to run a narrower set while chasing one difference.

```sh
tools/dump-differential.sh /path/to/v1.15.0/dusk target/dusk-out/dusk
```

The script prints a `DIFF <file> [<command>]` line and the first lines of the
diff for every disagreement, then a tally, and exits non zero when anything
differed:

```
dump-differential: same=16559 allowed=16 differ=0
```

Use it where a change is supposed to be invisible: a refactor, a file split, an
idiom sweep, a rename that should not reach the emitted symbol. A change that is
meant to alter behavior fails this gate by design, and the golden suite, not
this script, is where that change is pinned.

The third argument is an allow list, one `<stem> <command>` line per tolerated
difference, with the stem being the source path with `/` replaced by `_`. It
exists so a deliberate exception can be written down and reviewed rather than
the gate being skipped around it, and it holds only what a release can name.
Across a version bump that is the version number itself: the two package
fixtures declaring a `@dusk` floor no compiler meets print the running version
in their refusal, so `tools/dump-allow-1.15.0.txt` carries those pairs and
nothing else. An allow list that is growing past that is the sign that a change
is not the invisible one it was described as.

A change that touches nearly every emitted module names a normalizer instead.
When `DUSK_DUMP_NORM` names an executable filter, both sides of the `ir` and
`ir --target=wasm32` commands pass through it before the compare, so the tally
counts only what the filter cannot explain. The 2.0.0 line compares against 1.17.3
through `tools/dump-norm-2.0.0.sh`, which reads every function head as it was
before internal linkage and `nobuiltin`, and its allow list,
`tools/dump-allow-2.0.0.txt`, names the programs whose IR moved for another reason
and the new refusals the old compiler accepted.

```sh
DUSK_DUMP_NORM=tools/dump-norm-2.0.0.sh tools/dump-differential.sh /path/to/v1.17.3/dusk target/dusk-out/dusk tools/dump-allow-2.0.0.txt
```

A change to the layout of a value nearly every module holds is past what a filter
can read back: since 2.0.0 lays a string and an error out as a data pointer and a
byte count, every module that names one moved. `DUSK_DUMP_NO_IR=1` leaves both `ir`
commands out, the tally covers every other dump and says the IR rows were left out,
and the IR is held by the suite, the stage ladder, and the IR lints instead.

```sh
DUSK_DUMP_NO_IR=1 tools/dump-differential.sh /path/to/v1.17.3/dusk target/dusk-out/dusk tools/dump-allow-2.0.0.txt
```

Once the standard library reads surface the old compiler does not know, the old
compiler refuses inside `lib/std/` for every program that imports it, and a whole
row of that program says nothing about the program. `DUSK_DUMP_HOP_BIN` names a
second baseline for those rows, the previous hop's binary from the seed cache,
which reads the tree's standard library. When the old compiler's `check` of a
source, or the row itself, is a refusal inside `lib/std/`, a row that differs from
the old side is compared with the hop's output instead and counts as `hop` when it
agrees. A row the hop cannot read either, or one the hop reads and the new compiler
prints another way, falls back to the allow list, so a verdict a standard library
importer moves is still a `DIFF` unless the allow list names it. An allow row the
hop explains prints as `HOP-EXPLAINS-ALLOW <stem> <command>`, the sign the list can
drop it. The script first holds its refusal test to planted outputs and exits 2
when one is misread.

```sh
DUSK_DUMP_NO_IR=1 DUSK_DUMP_HOP_BIN=~/.cache/dusk/seeds/v2.0.0-alpha.2/dusk tools/dump-differential.sh /path/to/v1.17.3/dusk target/dusk-out/dusk tools/dump-allow-2.0.0.txt
dump-differential: same=23562 hop=3264 allowed=630 differ=0
```

Each command runs caged, under an address space limit, a timeout, and low
priority, and the whole script runs serially. It compiles the compiler's own
roots many times over, so never start one beside a self build.
