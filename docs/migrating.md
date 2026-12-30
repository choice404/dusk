# Migrating to 2.0

## About

dusk 2.0 checks ownership by default and releases what each binding owns when its scope ends, so most of the `free` calls a 1.x program writes are no longer needed, and a few of them, along with some copies 1.x let through, are refused at check. This page gets a 1.x program building on 2.0 with one line, then walks you through taking that line back out file by file, with the three refusals a program meets first and the five fixes that cover most of what the check asks for.

A 1.x program with no owner word is judged as 2.0 judges it, so one that writes a `free` the check refuses stops at `dusk check` or `dusk build` with the place and the fix. There are two ways in. Put `@memory manual` at the head of each file, which keeps the file on 1.x memory, and take it out one file at a time, or build the whole program under `--own=off`, which turns the check and its releases off for the run:

```sh
dusk run --own=off app.dusk
```

## Contents

- [One line](#one-line)
- [File by file](#file-by-file)
- [The three refusals you meet first](#the-three-refusals-you-meet-first)
- [The five common fixes](#the-five-common-fixes)
- [Strings std.flags hands back](#strings-stdflags-hands-back)
- [A pointer read back out of a *void](#a-pointer-read-back-out-of-a-void)
- [Swaps, shifts, and an index that steps](#swaps-shifts-and-an-index-that-steps)
- [What still needs the line](#what-still-needs-the-line)

## One line

A file that declares `@memory manual` beside its `@paradigm` keeps 1.x memory: the owner check does not judge it, nothing in it is released automatically, and every `free` it writes means what it meant in 1.x.

```dusk
@paradigm procedural
@memory manual

struct Rec { name: string, id: int64 }

func main() -> int32 {
    r := Rec { name: f"rec{7}", id: 7 }
    n := r.name
    println(n)
    free(n)
    return 0
}
```

```sh
dusk run rec.dusk
```

For a package, write the line once in `package.dawn` instead and every file of the package is kept on hand written frees, as if each declared it. `dusk check` names the line once so it never goes unnoticed:

```text
@package app
@version 0.1.0
@root src/main.dusk
@memory manual
```

```text
package.dawn:4: warning: @memory manual keeps every file of this package on hand written frees, so the owner check judges none of them and releases nothing in them automatically
```

`--own=off` does the same for one command with no edit to a file, `dusk build --own=off app.dusk`, and it is the way to build code the check was never meant to judge yet, as the compiler's own source is. `dawn` takes no such word, so a package goes through the `package.dawn` line above.

A dependency that is still 1.x is kept the same way by its alias, `@memory manual <alias>` naming the alias its `@require` line declares, so your own files move to 2.0 without waiting for it. A `package.dawn` line that names an alias no `@require` declares is refused.

## File by file

Once the program builds, take the line back out a piece at a time. For a package, drop the `package.dawn` line and put `@memory manual` at the head of each file, then remove it from one file and check:

```sh
dusk check
```

Every refusal names the place and the fix, and the list ends with a line that counts them and names their files:

```text
rec.dusk: 9:10: error: cannot free 'n': it views r.name, which 'r' owns; release it with free(r.name), or take it with move(r.name)
      free(n)
           ^
help: the owner check refused 1 place in rec.dusk, and the error above names its fix; to keep a function on hand written frees instead, write 'manual func' at its head, or '@memory manual' at the top of its file, where nothing is released automatically
```

Fix what it names, check again, and move to the next file. A function you cannot fix yet keeps 1.x memory on its own with `manual func` at its head, while the rest of its file moves on:

```dusk
manual func legacy_parse(line: string) -> Rec {
    // hand written frees, as in 1.x
}
```

## The three refusals you meet first

Three refusals cover most of what a 1.x program hits on its first check, and each has a one line fix. The five fixes below say more about each and add two.

### A copy of an owner, then a hand free

A 1.x program could put a string into a struct and then free the original by hand. Under 2.0 the struct literal and the name would be two owners of one block, so the literal is refused.

```dusk
name := "a" + "b"
r := Rec { name: name, id: 1 }
free(name)
```

```text
error: cannot copy the owning string 'name' into this Rec literal; store move(name) there to hand it over, or str_dup(name) to keep 'name'
```

Hand the string over with `move`, and delete the `free`, since `r` releases it when its block ends:

```dusk
name := "a" + "b"
r := Rec { name: move(name), id: 1 }
```

### A value handed to a keeper with no move

A function that stores what it is handed, `vec_push` among them, takes its argument. A parameter is only borrowed from the caller, so storing it would leave two owners.

```dusk
func add(v: *Vector<string>, s: string) -> void {
    vec_push(v, s)
}
```

```text
error: vec_push takes argument 2, and 's' is borrowed from the caller, which still owns it and releases it; write move(s) there, so this function takes 's' and each of its callers hands it over with move(...), or pass str_dup(s)
```

When the caller should keep its string, store a copy of your own, with `str_dup` from `std.string`:

```dusk
func add(v: *Vector<string>, s: string) -> void {
    vec_push(v, str_dup(s))
}
```

### A free of a view

A binding that reads a member of something a parameter points at is a view of it, and the caller still owns the member, so a `free` of the view is refused.

```dusk
func show(r: *Rec) -> void {
    n := (*r).name
    println(n)
    free(n)
}
```

```text
error: cannot free 'n': it views (*r).name, which 'r' owns; release it with free((*r).name) and store a new value into (*r).name before this call returns, since the caller reads it after
```

The caller releases the name with the record, so drop the `free`:

```dusk
func show(r: *Rec) -> void {
    n := (*r).name
    println(n)
}
```

## The five common fixes

### Hand an owner over with move

A copy of a value that owns something is refused, since two names would then release one block. `move(...)` hands the value over and the old name is used no more.

```dusk
r := Rec { name: "a" + "b", id: 1 }
p := alloc(r)
```

```text
error: alloc(r) would copy the owner 'r' onto the heap; pass move(r)
```

```dusk
p := alloc(move(r))
```

### Keep a copy with str_dup

When you still need the value after a store, store a copy of your own instead. A store into a field takes its value, so the name it came from would release it a second time.

```dusk
s := "a" + "b"
(*b).label = s
println(s)
```

```text
error: a store into (*b).label takes its value, and 's' is a named owner; store move(s), or str_dup(s) to keep 's'
```

```dusk
(*b).label = str_dup(s)
println(s)
```

### Drop a hand free

A `free` of something its owner already releases is refused, so delete it. Here `n` views the name `r` owns, and `r` releases it at the end of `main`.

```dusk
r := Rec { name: f"rec{7}", id: 7 }
n := r.name
println(n)
free(n)
```

```text
error: cannot free 'n': it views r.name, which 'r' owns; release it with free(r.name), or take it with move(r.name)
```

```dusk
r := Rec { name: f"rec{7}", id: 7 }
n := r.name
println(n)
```

A `free` of a binding you own outright still works and releases it early, and the check then refuses any later read of it, `'s' was released by free at line 6; it has no value here`.

### Bind the temporary first

A value a call returns and nothing names is a temporary, released at the end of its statement. A name that views into one would outlive it, so bind the call's result first and view that, or copy what you need.

```dusk
s := make(1).a
```

```text
error: 's' would view make(1).a, and make(1) is a temporary released at the end of this statement; bind make(1) to a name first and view that, or copy it with s := str_dup(make(1).a)
```

```dusk
p := make(1)
s := p.a
```

### Follow the thread rules

A value a thread captures is the thread's from then on, so the frame that started it cannot read it again, and a thread that still holds something its frame owns is joined before that frame releases it. Capture an owned copy when both sides need the value.

```dusk
name := "a" + "b"
t, e := spawn(lambda () -> void {
    println(name)
})
e.ignore()
println(name)
```

```text
error: 'name' was moved into the thread at line 7, which holds it from then on; use it inside the thread, or capture an owned copy and keep 'name' here
```

```dusk
name := "a" + "b"
copy := str_dup(name)
t, e := spawn(lambda () -> void {
    println(copy)
})
e.ignore()
println(name)
```

The other thread refusals read the same way: each names the value, the thread, and the join or the channel that makes it safe.

## Strings std.flags hands back

Through 1.17.3 a `Flags` kept the strings you handed it, your literals and the `argv` words, so the string `flag_get_str` or `flags_pos_at` handed back was your own and outlived `flags_free`. In 2.0 a `Flags` owns a copy of every string it keeps, and a getter hands back a view of that copy, which lasts until `flags_free`. A 1.x program that reads one after `flags_free` reads freed memory, and nothing at run time says so.

The owner check refuses that read by name:

```dusk
name := flag_get_str(f, "name")
flags_free(f)
println(name)
```

```text
error: 'name' views flag_get_str(f, "name"), and flags_free at line 2 may release it; read name before that, or copy it, as in str_dup(name) for a string
```

Copy the string with `str_dup` while the parser still holds it, and the copy is yours:

```dusk
name := str_dup(flag_get_str(f, "name"))
flags_free(f)
println(name)
```

A file under `@memory manual` and a `manual func` are not judged, so there the check cannot catch the read, and you look for it yourself: a string from `flag_get_str` or `flags_pos_at` read after `flags_free`. Run the program with `DUSK_HEAP_POISON=1` and the heap overwrites each block as it frees it, so a read like that prints poison in place of the old text:

```sh
DUSK_HEAP_POISON=1 dusk run main.dusk
```

## A pointer read back out of a *void

Through 1.17.3 you could hand a `*void` straight to a managed pointer, `p: *Rec = v`, and the pointer you got back had no generation, so a read through it after the owner's `free` went unnoticed. In 2.0 that is refused, whatever the file says about ownership, so `--own=off` and `@memory manual` do not bring it back:

```dusk
struct Rec { count: int64 }

func show(v: *void) -> void {
    p: *Rec = v
    println((*p).count)
}
```

```text
error: 'p' has a type annotation that does not match its value; a *void never becomes a managed pointer, which carries a generation the bytes behind a *void never had; take it as a raw pointer, as in p: *raw Rec = void_to_raw(v), or keep the managed pointer it was made from
```

Take it as a raw pointer with `void_to_raw`, and read it by index:

```dusk
func show(v: *void) -> void {
    p: *raw Rec = void_to_raw(v)
    println(p[0].count)
}
```

That covers what `arena_alloc` hands back, `p: *raw int64 = void_to_raw(arena_alloc(a, 8))`, and the user data a C callback carries. Handing a managed pointer to a `*void` parameter still needs nothing written. Where the function on the far side should own or free the record, pass the `*Rec` itself and leave the `*void` out of it.

## Swaps, shifts, and an index that steps

An element taken out of an array leaves its slot empty until a store fills it, and the check cannot tell whether `a[i]` and `a[j]` are one slot, nor that a slot this turn of a loop empties is filled by the next. So three everyday forms that run right are refused, the swap, the insertion shift, and the store that steps its own index:

```dusk
t := move(a[i])
a[i] = move(a[j])      // refused, a[j] may name the slot a[i] left empty
a[j] = move(t)

while i > 0 {
    a[i] = move(a[i - 1])      // refused, a[i - 1] is empty until the next turn
    i--
}

free(xs[i])
xs[i++] = v            // refused, the index steps before the store
```

Leave a value in the slot as you empty it, `""` for a string, and `zero()` for a pointer or a struct. Nothing is copied, and neither value costs an allocation:

```dusk
func swap(a: *string[4], i: int64, j: int64) -> void {
    if i == j { return }
    held := move((*a)[i])
    (*a)[i] = ""
    other := move((*a)[j])
    (*a)[j] = move(held)
    (*a)[i] = move(other)
}
```

The early return matters, since with `i` and `j` equal the last store would put the placeholder's `""` over the value. A reverse is this swap in a loop, and a shift or an insertion sort leaves the placeholder at `i - 1`:

```dusk
held := move(a[i - 1])
a[i - 1] = ""
a[i] = move(held)
```

Give the step a statement of its own, `free(xs[i]); xs[i] = v; i++`. Where automatic release is on you can drop the `free`, since a store into the slot releases what it held, and then `xs[i++] = v` passes as it is.

A vector hands out views, so a swap through `vec_get` and `vec_set` stores copies, `held := str_dup(vec_get(v, i))` and the same for the other. Sort one with `vec_sort`, and reverse one into another with `vec_push(out, vec_take(v, vec_len(v) - 1))`, neither of which copies an element. The library has no swap of its own.

To keep the three lines as they are, write them in a `manual func`, which the check does not judge inside, and keep the moves:

```dusk
manual func swap(a: *string[4], i: int64, j: int64) -> void {
    held := move((*a)[i])
    (*a)[i] = move((*a)[j])
    (*a)[j] = move(held)
}
```

`examples/own_index_swap_ok.dusk` runs every one of these:

```sh
dusk run examples/own_index_swap_ok.dusk
```

## What still needs the line

A few forms are refused because automatic release does not cover them yet, not because the program is wrong, and the refusal says so with `yet`. Keep the files that hold them on `@memory manual` for now:

- a body that uses `try`, `automatic release does not lower a body that uses try yet`;
- a thread or a future consumed by `await`, `join`, or `detach`, and a thread or collected closure that captures an owner;
- a call of `http_serve_stream` over a `Reader` other than `fd_reader(fd)` or `stdin_reader()`, `automatic release does not cover http_serve_stream of std.net.http.server yet`, since the server never releases what that `Reader` holds; a `manual func` around the call is enough here;
- a serve of `std.net.http.server` whose context is a pointer, which the owner check refuses at the call, since it reads the handler as a function value that may release through each argument it is handed; keep that file on `@memory manual`, since the refusal moves out through a `manual func` to the checked call that reaches it.

`dusk check` reports each of these as `build` would, so a file that checks clean builds, but for a few forms codegen refuses as it lowers, such as a failing `try` whose operand holds an owned value and a view in one member, which `build` names the same way.
