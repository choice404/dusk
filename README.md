# dusk

Dusk is a small systems language that compiles to native code through textual LLVM IR. Every file picks a paradigm with `@paradigm procedural`, `functional`, or `oop`, and that choice unlocks the matching builtins. Values are immutable by default, memory is explicit, and errors are values you handle. Since 2.0.0 every value has one owner, the compiler checks that and releases what a binding owns when its scope ends, and memory safety is checked, with known gaps listed in [the spec](spec.md#what-it-does-not-judge). The compiler is written in dusk itself, `compiler/*.dusk`, and links each program against a small C runtime.

Dawn is an accompanying package tool, also written in dusk. A dusk package is a git repository holding a `package.dawn` manifest, a version is a git tag pinned to a commit in a lock file, and there is no registry, an approach borrowed from the Go style of importing libraries and modules.

## Requirements

- clang and LLVM 22.x on your path. The textual IR targets one LLVM major version.
- coreutils' `timeout`, used to cage a self build with a wall clock limit.

## Install

```sh
# on Arch Linux, from the AUR, builds the latest main
paru -S dusk-lang-git
```

Installs the `dusk` and `dawn` binaries beside the standard library and C runtime they need, so a packaged install needs no `DUSK_HOME` override at all. The old Rust implementation is frozen and archived at [dusk-rust](https://github.com/choice404/dusk-rust) rather than installable from here; the AUR package and the bootstrap below both build the canonical compiler, the one written in dusk itself.

`compiler/dusk.dusk` resolves `lib/` and `runtime/` through a five step search: `DUSK_HOME`, checked against the specific asset being asked for, then the directory the running executable sits in, then a `share/dusk-lang` directory one level above that, then the directory `argv[0]` names, and finally the working directory as a source checkout fallback. A compiler installed at `prefix/bin` beside `prefix/share/dusk-lang`, the AUR package's layout, finds its own assets with no `DUSK_HOME` set at all. Point `DUSK_HOME` at a checkout root when running the compiler standalone against a different toolchain tree, such as the bootstrap below.

## Bootstrap

Each release tag carries three artifacts: the `dusk` binary itself, `dusk.ll.xz`, the compiler's own LLVM IR compressed, and a `sha256sums` file whose IR hash is the one the release's stage ladder printed. Either artifact stands up a compiler on a machine that starts with none. `tools/bootstrap.sh` accepts the artifacts of a release that `tools/seed-chain` lists, checks them against the sums recorded there, and builds each later step from its tag, so at the `v2.0.0` tag you start from the artifacts of `v2.0.0-alpha.3`, the last step in that list, in a clone with its tags fetched. The `dusk` binary attached to v2.0.0 is a finished compiler, so with it, or with the binary package, `dusk-lang-bin` on the AUR, there is nothing to bootstrap.

```sh
# from the v2.0.0-alpha.3 binary artifact
tools/bootstrap.sh dusk

# trusting only text: link the v2.0.0-alpha.3 IR, then the seed rebuilds from source
tools/bootstrap.sh dusk.ll.xz
```

The binary path trusts the binary outright. The IR path trusts only text plus `clang`: the IR links against the C runtime of its own release tag, read out of git, into a throwaway seed, and the seed rebuilds the compiler from source. Both paths land a fresh compiler at `target/dusk-out/dusk`, built from this tree's source, and leave the seed in a local seed cache under `~/.cache/dusk/seeds/` for the gate scripts.

On the way to 2.0.0 the seed of the tree moved forward in recorded steps. `tools/seed-chain` lists them from v1.17.3 on, and the bootstrap walks the list: given any step's release artifact, which it checks against the sha256 the list records, it builds every later step from its own tag, pinned to its commit, checks that each one reaches a fixpoint, and then builds this tree, all offline from the clone's tags. `tools/bootstrap.sh --from v1.17.3 dusk.ll.xz` is the full walk from the last 1.x release. See [docs/bootstrap.md](docs/bootstrap.md).

The IR pins x86_64 linux, so on another platform, or to trust neither artifact, take the audit path instead: clone [dusk-rust](https://github.com/choice404/dusk-rust), `cargo build --release` the Rust compiler it froze at `v1.3.0`, build `compiler/main.dusk` there with it, hand that binary to `tools/ratchet.sh --any-seed` here, and walk the release tags up to v1.17.3. Every tag in the archive carries the full Rust tree, so any earlier release re-derives the same way, from its own tag's Rust seed rather than by chaining binaries across releases.

## Build and test

```sh
tools/bootstrap.sh <artifact>          # first compiler on a fresh machine
target/dusk-out/dusk run examples/app.dusk
target/dusk-out/dusk build --release examples/app.dusk   # clang at -O2
DUSK_HOME=$PWD target/dusk-out/dusk build --own=off compiler/dawn.dusk   # the suite runs dawn too
DUSK_HOME=$PWD target/dusk-out/dusk build --own=off tests/runner/testrun.dusk
DUSK_HOME=$PWD DUSK_BIN=target/dusk-out/dusk target/dusk-out/testrun tests/goldens.manifest
tools/testrun-selftest.sh              # prove the runner itself
tools/ratchet.sh                       # release gate: the tree's seed builds this source
tools/pyramid.sh --chain compiler/dusk.dusk   # full stage ladder from the seed
tools/dump-differential.sh <old-dusk> <new-dusk>   # prove a change is invisible
tools/runner-differential.sh <prev-tag> <prev-dusk> <dusk>  # prove the runner unchanged
```

The default is the owner check with its releases, and the compiler, the runner, and dawn stay on hand written frees until the compiler and the standard library adopt the check in the next minor release, so a build of any of them takes `--own=off`, and the scripts pass it for you. `tools/bootstrap.sh` stands up the first compiler; everything after it runs standalone. `testrun`, built like any other dusk program, reads `tests/goldens.manifest`'s flat records and runs each one through the compiler named by `DUSK_BIN`, checking stdout, stderr, and exit code; see [docs/testing.md](docs/testing.md) for the manifest format. `tools/testrun-selftest.sh` proves the runner itself against a manifest with deliberate failures baked in. `tools/ratchet.sh` is the release gate: the seed `tools/seed-chain` names for this tree, taken from the seed cache or named on the command line, builds the current compiler source, the test runner, and dawn, and the golden suite must pass against what it produced, the proof that a machine holding only the seed can reach this tree from source alone. `tools/pyramid.sh` climbs the full stage ladder from a stage 0 binary, or with `--chain` from the ratchet's own build: stage 0 builds stage1, stage1 builds stage2, stage2 builds stage3, and the script checks that stage2's compiler IR collapses onto stage1's and that stage3 reaches the same fixpoint stage2 did. `tools/dump-differential.sh` is the gate for a change that is supposed to change nothing: it runs two compilers over every example, every standard library module, and both compiler roots, and requires all thirteen dump commands, `check --json` and `ir --target=wasm32` among them, to print the same bytes and exit the same way. `tools/runner-differential.sh` does the same for the test runner, building the previous release's runner from its tag and requiring its report over the current manifest to match the current runner's byte for byte.

The `dusk` binary has fifteen commands. `lex`, `scan`, `parse`, `load`, `desugar`, `check`, `mono`, and `esc` each stop the pipeline at that stage and dump its output, for inspecting a single pass, and `drops` runs the owner check and prints the release plan it accepts, the class of every binding and value and what each exit releases; `build`, `ir`, and `run` compile, and `ir` prints the generated LLVM IR straight to stdout with no `clang` invocation; `doc` renders a module's doc comments as markdown or JSON, `demo` builds and runs a hardcoded IR spine as a toolchain smoke test, and `version` prints the compiler version. `dusk run` forwards any trailing arguments to the program, so an argc and argv main sees them.

`build` takes `--release`, which compiles the emitted IR and every `@csource` at `-O2` where a plain build takes `-O0`; the C runtime compiles at `-O2` either way. It changes what `clang` does and nothing the compiler decided, so the IR is identical either way and only the machine code moves: the compiler built with the flag checks and emits about one and a half times as fast and lands a smaller binary, and pays for it in a `clang` step that runs several times longer. The default stays `-O0`, since that is the build you want while you are working, and the toolchain's own builds, the bootstrap's rebuild, the stage ladder, and the packaged install, take the flag. `run` does not take it in either tool, so an optimized program is a `build --release` and then the binary it named. The runtime objects a link consumes are cached under the output directory, keyed by the runtime's own text, the `clang` version, and the optimization level, so the runtime is compiled once per tree rather than once per program and a plain build and a release build share it, a cache that will not work falls back to compiling the source and never fails a build, and `rm -rf target/` is the whole of clearing it.

## A taste of the language

```text
@paradigm functional

func main() -> int32 {
    nums: int64[] = [1, 2, 3, 4, 5]
    doubled := map(nums, lambda (n: int64) -> int64 { return n * 2 })
    foreach(doubled, lambda (n: int64) -> void { println(n) })
    return 0
}
```

Browse `examples/` for runnable programs. `examples/app.dusk` is a multi module sample.

## Memory

You allocate with `alloc` and the compiler releases it, at the end of the block that owns it and on every early exit. `move` hands a value on, `str_dup` copies a string, and `ref` views without owning.

```text
struct User { name: string }

func main() -> int32 {
    u: *User = alloc(User { name: f"user{7}" })
    println((*u).name)
    return 0
}
```

A use after `free` or `move`, a view read after its owner is gone, and a copy of an owner are refused at build, and the refusal names the place and the fix. The check does not judge every form, a `*raw T` buffer among them, and [the spec](spec.md#what-it-does-not-judge) lists what it leaves out. When you want the frees by hand, as 1.x wrote them, `@memory manual` at the head of a file, `manual func` on one function, or `--own=off` for a whole build turns the check off there. A program the check accepts can still leak, and `dusk run --heap-sites` lists what is live at exit. Coming from 1.x, start at [docs/migrating.md](docs/migrating.md).

## Language

- Signed and unsigned ints and floats that never mix silently, `bool`, `char`, `rune`, slices `T[]`, fixed arrays `T[N]`, and a `string` that carries its length, so `s.len` costs nothing and a NUL byte is a byte like any other. A `char[N]` or `char[]` is text too: it prints as bytes, a `for` loop iterates it, and a string literal initializes a `char[N]` directly.
- `struct`, `enum` with payloads and exhaustive `match`, and `interface` with vtable dispatch.
- Monomorphized generics `<T>`.
- Lambdas and closures that capture outer variables by immutable copy.
- Functional builtins map, filter, reduce, fold, and foreach, plus monadic `do` notation.
- One owner per value with automatic release, plus `alloc`, `free`, `defer`, pointers, and the raw primitives `sizeof`, `alloc_bytes`, and `ptr_add`.
- `try` for the early return on an error, and destructuring assignment.
- Threads, channels, mutexes, atomics, a thread pool, and `async`/`await` over an event loop.
- Short circuit `&&`/`||`, a string `==`/`!=` compared by content and `+` to concatenate, explicit width casts like `int32(v)`, and `break`/`continue` in a loop.
- A `for` that counts a half open range, `for i in 0..n`, steps it by a literal with `for i in n..0 by -1`, or iterates an array, a slice, a string, a `*Vector`, or a `*Map`.
- Immutability by default with `mut`, errors as values, and per file paradigm gating.

The standard library under `lib/std` is written in dusk. It ships strings, vectors, maps, and sets, `io` and the filesystem, `bytes` for binary data, arenas and other allocators, `Maybe`, `Either`, and `Result`, JSON, flags, formatting, and logging, TCP, UDP, and HTTP/1.1 with bodies held as `Bytes`, and the process side, `process`, `command`, `signal`, `fault`, `term`, and `linux`. [docs/stdlib.md](docs/stdlib.md) is the reference.

## Packages with dawn

A project is a directory holding a `package.dawn` manifest, a package is a git repository with one at its root, and a version is a git tag, so there is no registry. The manifest pins each dependency under an alias, `dawn.lock` records the commit each pin resolved to, and `dawn_modules/` holds the checkouts.

```text
@package myapp
@root src/main.dusk
@require maybe github.com/choice404/dusk-maybe v0.3.0
```

An import spells the alias first, then a dotted path under that package's root directory, the same shape a stdlib or local import has. An export belongs to the package that declares it, so a name is in scope bare in the files that import it, `maybe.unwrap(x)` reaches it from anywhere, and two packages exporting one name coexist.

```text
@import std.io
@import maybe.maybe
```

```sh
target/dusk-out/dawn init myapp                                   # write package.dawn
target/dusk-out/dawn add maybe github.com/choice404/dusk-maybe v0.3.0
target/dusk-out/dawn get                                          # fetch and lock
target/dusk-out/dawn run                                          # build and run the root
target/dusk-out/dawn tree                                         # print the graph, offline
```

dawn owns the network and shells out to the system `git`, so git has to be on your path to fetch. It clones each source once per machine, keeping a bare mirror under `$DAWN_CACHE` or `~/.dawn/cache` and cloning every checkout after the first out of that, so a package this machine has already seen is fetched again with no network at all. The compiler never fetches: `dusk build`, `dusk run`, and `dusk check` read the manifest, the lock, and the checkouts and stay offline, and with no file argument they take the manifest's root. Commit `package.dawn` and `dawn.lock`, ignore `dawn_modules/`. The quoted git import from earlier releases, `@import "github.com/user/repo/module"`, is gone as of 1.15.1: an import whose value carries a `/` is refused wherever it is written, and a dependency is a `@require` in the manifest spelled through its alias.

See [dawn.md](dawn.md) for the manifest grammar, the lock, the resolution rules, and the tradeoffs.

## Status

See [CHANGELOG.md](CHANGELOG.md) for the release by release history.

2.0.0. The owner check and automatic release are on by default, strings and errors carry their length, handles know when their object was freed, and the standard library gains bytes, process, command, signal, fault, terminal, and Linux modules. It is a breaking release, and [docs/migrating.md](docs/migrating.md) walks a 1.x program across. Memory safety is checked, with known gaps listed in the spec, and the compiler and the standard library take the check on in 2.1.

1.3.1. The repository is pure dusk. The Rust implementation that seeded the bootstrap is archived at [dusk-rust](https://github.com/choice404/dusk-rust), frozen at the 1.2.0 surface, and everything here, the compiler, dawn, and the test runner, builds with the compiler itself. Fresh machines bootstrap from release artifacts through `tools/bootstrap.sh`, the golden suite runs through `testrun`, and the `v1.0.0` seed pin with the whole tag history stays reachable in both repositories.

1.0.0. The compiler runs the whole pipeline. It lexes, parses, resolves names, type checks, monomorphizes, and emits code, backed by a golden and unit test suite. The standard library and the multi module sample both build and run. The language surface froze for the bootstrap at 0.5.4, and the freeze held through the whole 0.6.x to 0.9.x rewrite: a program that compiled against that surface keeps compiling today with no source change. 1.0.0 declares the bootstrap done and opens the surface back up; a release past it is free to add to the language again.

The bootstrap arc ran from 0.6.0 to 0.9.4. dusk1, the compiler written in dusk itself, built its own roughly 25,000 line source into a second dusk1, that second one built it again into a third, and all three stages landed on byte identical binaries and byte identical compiler IR, the fixpoint a self hosting compiler eventually has to reach; that closed at 0.9.4. 1.0.0 is the declaration that follows: no language surface changes and no compiler behavior changes, only the handoff made official. `compiler/`, the compiler written in dusk, is the canonical dusk compiler from this release forward; `src/`, the compiler written in Rust, stays in the repository as the seed that rebuilds it. Both sides print `dusk 1.0.0` from their `version` command.

Releases 0.2.0 through 0.2.6 add memory safety. Strings have a growable `StringBuilder` with concatenation, the pointer layer splits into a managed `*T` and a raw `*raw T`, and the default heap is generational. Every managed pointer carries a generation that is checked at each dereference, so a use after free, a double free, or a stale pointer to a reused block faults instead of corrupting memory. A managed pointer is single owner, with `ref` for a non owning alias and `move` to transfer, and a return that lets a frame local escape is a compile error for the clear cases. A `foreign "C"` block then calls into libc across the raw pointer boundary, the first slice of the interop work.

The checker holds the line the spec draws. Integer and float widths never mix silently, immutability covers element and field stores, every array index and range slice is bounds checked, an allocation is sized by its declared type, a bound error must be handled, printing dispatches through `Display` or fails to compile, and a private name never leaves its file.

Release 0.3.0 adds threads, the first phase of concurrency. `spawn` starts an OS thread running a lambda whose captures copy into a private heap environment, `join` waits and retires the handle so a double join faults like a use after free, the generational heap is thread safe with the dereference check armed on every thread, and `std.concurrent.atomic` carries the sequentially consistent counter.

Release 0.3.1 adds channels. `std.concurrent.channel` carries a bounded, thread safe queue: `chan_send` blocks while the channel is full, `chan_recv` blocks while it is empty and errors once the channel is closed and drained, and `chan_send(c, move(p))` hands ownership of a heap record to the receiving thread with the sender's name dead at compile time.

Release 0.3.2 adds mutexes and condition variables. `std.concurrent.sync` guards shared memory with `lock`, `unlock`, and the `defer unlock(m)` idiom, `cond_wait` sleeps until a signal with the predicate rechecked in a loop, and every classic pthread misuse, relocking, unlocking without holding, freeing a held mutex, faults by name.

Release 0.3.3 completes the concurrency line with the thread pool and the async substrate. The `submit` builtin queues fire and forget tasks on a global worker pool without ever blocking the submitter, `chan_try_send`, `chan_try_recv`, and `chan_recv_timeout` refuse or time out instead of parking forever, and the offload example rehearses the park, wake, and offload loop the 0.4.x async releases build on.

Release 0.4.0 opens the async line with futures and the event loop. `std.async.future` carries a one shot `Future<T>` completed exactly once from any thread and consumed exactly once on the loop thread, `await` parks instead of polling with `await_timeout` and `try_poll` as the refusing forms, `sleep_async` turns timers into futures, and an await nothing can complete aborts by name instead of hanging. A consumed future retires in the generational heap, so awaiting it twice faults like a double join.

Release 0.4.1 adds the reactor, the second phase of the async line. `std.async.io` runs one C thread that turns file descriptor readiness into a one shot `Future<int64>` on the event loop, so `readable` and `writable` watches complete alongside timers and pool tasks with no polling loop anywhere. A non blocking byte surface over pipes, `read_nb`, `write_nb`, and friends, gives the watches something deterministic to test against, an armed watch raises a third gauge into the deadlock detector, and a watch left armed when the reactor stops faults by name rather than stranding a parked awaiter.

Release 0.4.2 is the largest of the 0.4.x line, two tracks landing together. The complete operator set arrives: bitwise `& | ^ ~ << >>`, the full compound assignment family `+= -= *= /= %= &= |= ^= <<= >>=`, postfix `++` and `--`, a right associative exponent `**`, the pipe `|>`, and an inclusive range `..=`, over a documented thirteen level precedence ladder. Alongside it, `async func`, `await`, and `async_run` land the keyword layer the async line has been building toward. An async func compiles to a state machine over a heap allocated task frame; `await` suspends inside one in exactly four statement positions, `x := await f`, `x, e := await f`, a void discarding `await f`, and `return await f`; and `async_run(f(args))` is the only bridge a synchronous `main` uses to crank the loop, one enqueue and one scheduler turn per await, run to completion with no cancellation, and a named fatal for every way it can go wrong, a double await, two tasks on one future, or an idle loop with work still pending. Underneath both tracks, the escape check that keeps a frame local slice or closure from being returned is completed to see through every carrier, tuples, structs, enums, fixed arrays, and generic fields, at any nesting depth, and interface values boxed inside a struct field, an enum payload, or an array element now dispatch correctly.

```text
@import std.async.future
@import std.async.loop

async func fetch(n: int64) -> int64 {
    return n * 2
}

func main() -> int32 {
    le := loop_init()
    le.ignore()
    rc := async_run(fetch(21))
    loop_free()
    println(rc)   // 42
    return 0
}
```

Release 0.4.3 rounds out the async line with networking, an awaitable channel, and the generic monad. `std.async.net` puts TCP over the reactor's readiness futures: `tcp_listen`, `tcp_accept`, `tcp_connect`, `tcp_read`, and `tcp_write` are async functions that await a socket the same way a task awaits any future, so a server accept loop and a client both compose under `async_run` with no polling. `chan_recv_async` makes a blocking channel receive awaitable on the loop, a detached helper completing the future off thread so the loop never stalls. `do` notation now composes over any generic monad, `Maybe`, `Either`, or a user `monad` block, monomorphizing a fresh `bind` and `unit` pair per `do` site, and `std.functional.io` ships an `IO<T>` that rides it. The same change closed an old seam in the checker: a width mismatch inside a generic `do` continuation, once silently truncated, is now caught by a second type check over the fully concrete program.

Release 0.4.4 is the second platform and the hardening pass. The reactor's poller splits behind a six function seam, `create`, `destroy`, `arm`, `disarm`, `wait`, and `wake`, over a normalized readiness mask, so a second backend sits beside the first. `reactor_epoll.c` is the Linux path, the existing epoll and eventfd code lifted verbatim so every reactor golden and the seam under ThreadSanitizer stay unchanged, and `reactor_kqueue.c` is a kqueue backend for the BSDs and macOS, written and statically reviewed against the same seam but not yet run on a BSD or macOS host, with a bring-up runbook in [docs/kqueue.md](docs/kqueue.md) for the person who runs it. The syscall surface hardens: `SIGPIPE` is ignored process wide so a write to a closed peer returns a `broken pipe` error instead of killing the process, every blocking call retries on `EINTR`, and file descriptor exhaustion surfaces as a handled `too many open files` error that leaks nothing and leaves the reactor usable. Four async stress goldens, 2000 timers, 1000 tasks, 100 connections, and 10000 pool sends, pin the runtime under load, the pool saturation and accept storm among them ThreadSanitizer clean.

Release 0.5.0 is the ledger, closing debt recorded across the 0.4.x line with no new language surface. Escape analysis becomes interprocedural: a summary computed for every function and lambda tracks which parameters a return value may alias, expose through a pointer, store into another parameter's place, or hand to a channel send, so a frame view laundered out through a call, a store, a send, a closure, or a pointer alias is now caught, not only one returned directly. The alias model became scope stacked and binding driven too, so a view does not have to keep its own name to keep the checker's attention. Alongside it, an interface bound as a generic type argument is rejected instead of hanging the compiler, the parser terminates on malformed or deeply nested input with a diagnostic instead of a hang or a stack overflow, a future minted by a direct async call can be passed as an argument, annotated, and stored in a container, a mutable tuple's fat member survives a reassignment, and a bare function value called in return position lowers correctly.

Release 0.5.1 activates the `collector<T>` syntax the spec reserved from 0.1.0: a second, conservative mark and sweep heap sits beside the generational one, opted into per value through `collector<T>(e)` and never ambient. A plain, a closure, and a slice kind cover a scalar or managed pointer, a lambda whose environment moves to the collected heap, and a deep copied slice source. Minting is escape neutral, a collected value returns cleanly, but the mint itself is an outliving sink that rejects a frame view the same way a `return` already does, and a `collector<F>` closure carries its own capture rule requiring every capture to be immortal safe. A collected value is never freed, moved, or borrowed with `ref`, since the collector reclaims it, and it stays confined to the single thread it anchors to: a channel, a spawned or submitted capture, and an interface box are all rejected at compile time, while a `Future<collector<T>>`, an async func returning one, and a same thread `Vector<collector<T>>` are allowed, since the loop and the collector share one thread and the vector's own buffer is a scanned root. `collector` is a contextual reserved word, so a variable named `collector` compared against something, `collector < n`, still parses as an identifier. `std.memory.collector` adds `gc_collect`, `gc_live_blocks`, `gc_live_bytes`, and `gc_collections` as control and gauges over the collected heap; a `Collector` type implementing `Allocator` was drafted and withheld, since the allocator interface's untyped pointer would erase the tracking the checker needs to keep a collected reference on its own thread.

Release 0.5.2 adds Unicode strings. A new `rune` primitive holds a single 4 byte Unicode scalar value, distinct from the 1 byte `char`, with a `r'...'` literal and the same widen and truncate rule against `int` that `char` already follows, though a `rune` and a `char` never mix with each other directly. `\u{...}` names a scalar by its hex codepoint inside a string or rune literal, and a string literal that is not valid UTF-8 is now a compile time rejection rather than a silent replacement. `std.unicode`, written entirely in dusk, decodes and encodes UTF-8 over the string's existing NUL terminated byte view with `decode_rune`, `encode_rune`, `rune_len`, `rune_count`, `utf8_valid`, and `sb_push_rune`, every one total and never reading past what a malformed sequence resyncs from. Alongside the surface work, a codegen fix funnels every sync mode stack slot into the function's entry block instead of allocating fresh at each loop iteration, so a decode loop over an unbounded input no longer overflows the stack.

Release 0.5.3 is the stdlib. `std.functional.io`'s `IO<T>` is rebuilt as a true lazy monad over a collected thunk: `bind` and `unit` now build a suspended chain instead of running anything, so a `do IO { ... }` block performs no effect until `run` forces it on the calling thread, no event loop or thread pool required, replacing the eager form's pool offload. `std.functional.result` ships `Result<T, E>`, an `Ok` or `Err` enum with a `do Result { ... }` block fixed to string errors and a `result_from` bridge off the `(value, error)` pair a fallible call returns, and `Maybe` and `Either` each round out with `map`, `and_then`, and `or_else` style helpers. `std.logging` adds level gated logging to stderr, `Debug` through `Error`, ranked and gated behind one process wide atomic threshold. Underneath the stdlib work, two checker gaps close: an ambiguous generic enum constructor, `Opt.None` at a struct field, a call argument, an assignment, or an array element, now instantiates from its surrounding expected type or names the ones it still can't instead of defaulting silently and dying inside `clang`, and an error handed to a parameter declared `error` now discharges the caller's must handle obligation while binding that same obligation onto the callee's own parameter, closing a launder where the hand-off ended with no one accountable.

Release 0.5.4 is polish and the freeze, finishing up 0.5 with an audit of the spec against the compiler and no new language. Diagnostics now render three lines, the header, the source line, and a caret run measured in Unicode columns; `e.message` reads through the same null guarded path `toString` uses instead of a silent zero; and the last slice covariance case that could panic the compiler, a concrete element erased before the sema check could see it, is downgraded to a named build error so a missed sink can never miscompile. An audit hardening batch tightens ten checks the spec claimed but the compiler had left open, among them a constructor payload literal ranged against its field width, a rejected string index assignment, a rejected whole fallible tuple bind, the `@paradigm oop` gate on `interface` and `impl`, the `bind` and `unit` requirement on a `monad` block, a rejected method call on an enum value, and a compile time reject for an async body that pumps the loop's blocking `await`, `await_timeout`, or `try_poll` by hand. The unsigned integer names and the `u` suffixes are reserved out of the surface until after 1.0.0. The spec declares the bootstrap freeze, and the changelog carries a permanent ledger folding every 0.5.0 through 0.5.3 deferral into one accounted list.

Release 0.6.0 opens the bootstrap line the freeze made room for: the language holds still and the compiler starts being rewritten in itself. `compiler/` is new, a tree of dusk source that is dusk1, the stage1 compiler's front end scaffold, built and run today by stage0 the same way any other dusk program is. It carries a command line front end, a diagnostic renderer over a located source buffer, the driver that finds the toolchain and shells out to `clang`, and a full lexer, every literal form, the complete escape set, and span tracking, all `@paradigm procedural` with no collector, async, interface, or lambda in it yet. A parity gate, `tools/differential.sh`, holds it to the bar the rest of the bootstrap will run on: `dusk1`'s `lex` and `scan` dumps match stage0's byte for byte, and every lexer reject lands at the same file and line, across all 579 `.dusk` files in `examples/` and `lib/std`. The dump formats behind that gate are now a documented interchange contract, `docs/dumps.md`, and `tools/pyramid.sh` climbs the stage ladder itself, building each stage from the one under it toward a fixpoint. Building the scaffold surfaced real bugs along the way, in the stdlib growing to support it, `std.os` and new `std.string` and `std.map` helpers among them, and in stage0's own pre scan, all fixed and recorded in the changelog rather than folded quietly into the feature list.

Release 0.6.1 writes `else if` into the spec. The parser has always read an `else` followed by an `if` as one nested conditional, so a chain takes any number of arms with no new syntax; the release pins that behavior with a golden and a compile fail twin, checks each chained condition as a bool, and stops a runaway chain at the same expression depth ceiling every other nested form respects.

Release 0.7.0 gives dusk1 a parser, a loader, and a desugar pass, so the front end that used to stop at a token dump now carries the whole surface grammar through to a merged, monad expanded module. The parser reads the AST into a set of parse order arenas, a fixed slot record per expression, statement, type, and pattern kind, with every variable length list living in one shared slice backed vector and every name interned once, and it holds the same 500 deep nesting guard and the same async and collector position checks stage0's own parser does. The loader ports the full import search, beside the file, then the stdlib root or `DUSK_HOME`, then the dawn cache for a git path, with the same private name renaming and qualified call folding, and desugar expands `do` notation into `bind` and `unit` calls the same way stage0's does. `dusk1 parse`, `load`, and `desugar` now match stage0's dumps byte for byte, `parse` over the full corpus and `load` and `desugar` over all but the one file whose difference is a paradigm gate that lands with the sema port still to come, and a 63 file fixture tree pins the edge cases the corpus alone doesn't reach. No language surface changes here; this is the bootstrap line doing what the freeze promised.

Release 0.8.0 gives dusk1 its first verdict. The per-file paradigm gate that 0.7.0 deferred now lives in `compiler/loader.dusk`, closing the one file `load` and `desugar` used to carve out, so both agree with stage0 across the whole corpus with no exclusion. A full port of name resolution lands beside it, the builtin table, duplicate and undeclared name rejects, unused variable reporting, and the rule that a closure may read an outer scope's variable but never mutate it, rendered through a caret diagnostic renderer that is itself a straight port of stage0's own. `dusk1 check` runs all of it in sequence and reaches the same accept or reject verdict stage0 does, though type checking and monomorphization still stand ahead of it. On the stage0 side, `dusk mono` and `dusk esc` join `parse`, `load`, and `desugar` as oracle dumps, the ground module monomorphization produces and the interprocedural escape summary underneath ownership and escape enforcement, and `tools/differential.sh` gains `check` and `mono` modes to hold dusk1 to both. A 250 program sema corpus, mined from stage0's own reject paths, pins the verdict a checker reaches on each one.

Release 0.8.1 gives dusk1 the type checker itself, wired into `check` right after resolve. A hash consed type arena, a signature table, and full expression, statement, ownership, and intraprocedural escape checking now run in dusk against every program the parser and loader hand it, reaching the same verdict stage0 does on 235 of the 250 program sema corpus; the rest turn on the interprocedural escape summary and monomorphization, both still ahead of the port. Along the way, an old gap on the Rust side closes too: a struct literal's integer field now has its width checked the same way a binding or a return already does, instead of wrapping silently at runtime.

Release 0.8.2 gives dusk1 the interprocedural escape summary, the last piece its checker was still borrowing from stage0. A native summary pass computes, per function and per lambda, how a view typed parameter relates to a return value, to another parameter's place, to a channel send, and to a collector mint, settling the whole call graph by worklist fixpoint the same way stage0's own summary does, and `dusk1 check` now enforces it at every call site: a view laundered through a call result, a pointer that borrows a parameter, a lambda bound to a name, and a method call's own receiver are each tracked and charged to the parameter they actually reached. `dusk1` picks up its own `esc` command alongside `check`, and the two compilers' escape dumps now agree byte for byte across the full corpus, closing the one class of check that still diverged. Against the 250 program sema corpus, `dusk1 check` over rejects nothing and matches stage0's exact verdict on 238 of the 250, with the rest turning on monomorphization alone. Monomorphization and the ground type pass that follows it are what's left of the port.

Release 0.8.3 closes the 0.8.x line: dusk1 gains monomorphization and the ground type pass behind it, so `dusk1 check` now reaches stage0's exact verdict across the full 250 program sema corpus, no exclusion left. The judgment is done; dusk1's own checker, written in dusk, disagrees with the Rust compiler on nothing left in the corpus, and the mono command's ground module dump agrees with stage0's byte for byte on all 585 corpus files, including a 77.7 megabyte dump of the compiler's own source checking itself. A genuine stage0 miscompile turned up along the way, a method call that could lower its receiver twice when dispatch found no match, and it is fixed at the root. Release 0.9.x picks up codegen next, the last stage between dusk1 and compiling itself.

Release 0.9.0 opens the codegen line: dusk1 gains a code generator of its own, though only for the scalar spine of the language so far. `dusk ir <file>` is new on the stage0 side, lowering a program straight to LLVM IR text on stdout with no `clang` invocation, so the generated module can be inspected or diffed without touching the native toolchain; `tools/differential.sh` grows a matching `ir` mode, and `tools/pyramid.sh` is new, a stage ladder script that builds dusk1 with stage0 and prints each stage's own binary and IR checksum as it climbs. On the dusk1 side, `compiler/emit.dusk` and `compiler/emitfb.dusk` are a small textual LLVM IR builder, a module with four ordered sections and a function body with its own temporary and label counters, and `compiler/gen.dusk` and the eight files behind it, `cty`, `genctx`, `genfn`, `genstate`, `genexpr`, `genlet`, `genstmt`, `genprint`, and `gencall`, lower every scalar construct a function body can hold: arithmetic, comparisons, bitwise and shift operators with the same runtime guarded shift fault stage0 raises, both forms of exponentiation, locals, `if`, `while`, `return`, `defer`, and the print family's format string expansion. Anything past the scalar spine, a struct, an enum, an interface, a closure, or an aggregate parameter or return type, is a named build error rather than a crash or a silent miscompile, the same discipline stage0 itself holds. `dusk1 build` and `dusk1 run` exist as full commands sharing the exact front end gate `dusk1 check` already runs. Sixteen of the fixture corpus's programs lower to LLVM IR byte identical to stage0's, and a matching binary links and runs identically; the rest of the corpus, and the compiler's own source, still name their gap rather than compile, so dusk1 cannot build itself yet.

Release 0.9.1 carries dusk1's codegen across memory and aggregates: structs and their methods, arrays, tuples, and slices with bounds checks on every index and range, the generational fat pointer discipline behind `alloc`, `free`, and every dereference, `for` over an array or a slice, enum constructors and exhaustive `match` lowered to a `switch` with payload binding, and error values with `exists`, `toString`, and `ignore`. `compiler/genagg.dusk`, `genptr.dusk`, `genmeth.dusk`, `genplace.dusk`, `genenum.dusk`, `generr.dusk`, and `genio.dusk` are the new files carrying it, and `main(argc, argv)`'s C ABI wrapper, dormant since 0.9.0 for want of a working `string[]`, is reachable at last. A crash closes too: a static type helper's dereference arm used to read an unrelated field off a non pointer node and index the codegen type table out of bounds; it now checks the node's own kind first, and every construct codegen still doesn't reach, a closure, `await`, a `collector<T>` expression among them, stays a named build error rather than a fault. Of the 302 `examples/` programs stage0 accepts, dusk1 now lowers 160 to LLVM IR byte identical to stage0's, up from 16 at 0.9.0, with no byte level differences among the programs both sides accept and no crashes anywhere in the corpus.

Release 0.9.2 finishes interfaces and carries closures, the functional builtins, threads, and the collector, the rest of the language's value-carrying machinery and the layer async and the compiler's own source both stand on. `compiler/genclos.dusk` lowers a lambda to its own top level function plus a captured environment and calls it through the `{ ptr, ptr }` closure value everything else, a bare function name passed as one included, calls the identical way; `compiler/genhof.dusk` drives `map`, `filter`, `fold`, `reduce`, and `foreach` over that same calling convention; `compiler/genthread.dusk` spawns, submits, and joins threads with their capture environments packed the same way a closure's own is, while a mutex and a condition variable needed no dedicated codegen at all, an ordinary struct over a `foreign "C"` handle; and `compiler/gencollect.dusk` mints a `collector<T>` value in its plain, closure, and slice shapes. Two bugs surfaced and closed before shipping: a bare function value's closure type carried no parameter or return shape, so an indirect call through it adapted nothing, and a lambda indexing a captured variable directly by name, `buf[0] = buf[0] + 1` inside a spawned task, never captured it at all, since the capture walk read an index node's base off the wrong field. Of the 305 `examples/` programs stage0 accepts, dusk1 now agrees byte for byte on 264 with zero differences among the rest and zero crashes anywhere in the corpus, and every non-networked program dusk1 can build, 231 of them, runs to the identical output and exit code as stage0.

Release 0.9.3 gives dusk1 the last piece of the codegen line, `async func`, `await`, and `async_run`, lowering a suspending function to a heap task frame and a poll state machine the same way stage0's own generator does. `compiler/frame.dusk` lays out a task frame's fixed prefix, the runtime owned header, the pending future's slots, and the return and parameter region, then rounds the whole thing up for the runtime to allocate raw; `compiler/genasync.dusk` lowers an async func's signature onto that layout, and `compiler/genawait.dusk` carries `gen_await_take`, the one routine every await site shares, storing the pending future, minting a resume state, and suspending with a bare `ret void`. This closes the codegen line: every construct the language surface froze at 0.5.4 now lowers under dusk1, and the compiler's own source builds under itself for the first time. Of the 305 `examples/` programs stage0 accepts, dusk1 now agrees byte for byte on all 305, up from 264 at 0.9.2, and `dusk1` building `compiler/main.dusk`, its own roughly 25,000 line source, produces LLVM IR byte identical to stage0's build of the same source, the self hosting proof the bootstrap line has been working toward since 0.6.0.

Release 0.9.4 climbs `tools/pyramid.sh`'s stage ladder to the top. stage0 builds `compiler/main.dusk` into stage1, stage1 builds the identical source into stage2, and stage2 builds it once more into stage3, and this release is the first time all three stages run to completion and agree: stage1, stage2, and stage3 land on the identical binary and the identical compiler IR. The collapse, stage2's own compiler IR byte equaling stage1's, and the fixpoint, stage3's byte equaling stage2's, both hold at once, the proof a self hosting compiler eventually has to pass. The ladder script itself grows to prove it directly rather than assuming it: a collapse check compares stage2's compiler IR against stage1's before anything else runs, a determinism check asks stage1 for the same file's IR twice and requires the two dumps to match, and the golden suite runs a second time at the close of the ladder with stage2 itself as the compiler under test. This is the last release of the codegen line that opened at 0.9.0, and the bootstrap arc that opened at 0.6.0 is done.

Release 1.0.0 declares the bootstrap closed. No language surface changes and no compiler behavior changes: `compiler/`, the compiler written in dusk, becomes the canonical dusk compiler, and `src/`, the compiler written in Rust, stays in the repository as the seed whose one remaining job is rebuilding stage1 from dusk source. Both compilers print `dusk 1.0.0` from their `version` command. dusk 1.0.0 itself is built by the seed at tag `v1.0.0`, and the fixpoint reproduces under `tools/pyramid.sh` at that tag, stage1, stage2, and stage3 landing on the identical binary and the identical compiler IR, with the golden suite passing in full against both stage1 and stage2 as the compiler under test. The spec's frozen surface, unchanged since 0.5.4, is the 1.0.0 surface; new language surface is open to propose again starting with the releases after it.

## License

Dual licensed under MIT or Apache 2.0. Pick whichever one fits your use. The full text lives in LICENSE-MIT and LICENSE-APACHE.
