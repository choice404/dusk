# dusk Language Specification

## Status

This is the language reference for dusk. It describes the language as of 1.17.3: the paradigm system and the type system, signed and unsigned integer widths that never mix silently, immutability by default with `mut` to opt in, explicit memory with `alloc`, `free`, `defer`, and pointers, a generational heap that checks every managed dereference and faults on a use after free or a double free, an opt in collected heap through `collector<T>`, errors as values with a must handle rule, threads with channels, mutexes, and a thread pool, blocking sockets with name lookup and an HTTP/1.1 client and server in the standard library, an async line with futures, an event loop, a readiness reactor, and TCP, `do` notation over any generic monad, Unicode strings with the `rune` primitive, and a foreign boundary that now crosses in both directions, reaching variadic C functions, third party libraries, and structs by value, taking a dusk function as a C callback, and compiling a dusk module into a C library any C ABI language can link, and a package system where a project is a directory holding a `package.dawn` manifest, a dependency is a git repository pinned to a reference, and a lock file makes the build repeat. The spec is kept current with each release, so where it describes a rule the rule is the one the compiler enforces today, not an earlier core.

### The bootstrap freeze

The surface described in this spec was frozen as of 0.5.4 for the bootstrap. The releases from 0.6.x through 0.9.4 changed the compiler, not the language, as dusk was rewritten in itself, so a program that compiled against this spec at 0.5.4 kept compiling across that whole line without a source change. Three kinds of work stayed live during the freeze: diagnostics could improve, the standard library could grow, and a soundness fix could land, since none of those change the surface a correct program relies on.

The freeze closed with the bootstrap itself: 0.9.4 reached the fixpoint, the compiler written in dusk building itself to a byte identical result three stages deep, and 1.0.0 declares that compiler canonical with no language surface change of its own. The 0.5.4 surface 1.0.0 carried forward is unchanged start to finish across the whole line that held the freeze. 1.1.0 is the first release to add to the surface since: a `char`, a `char[N]`, and a `char[]` are now printable text, a string literal initializes a `char[N]` directly, and a `for` loop and a range slice both treat a string's bytes with the same discipline described in [Strings](#strings), [Arrays and Slices](#arrays-and-slices), and the [Builtins](#builtins) chapter. 1.2.0 keeps adding to it: `&&` and `||` now short circuit instead of evaluating both operands unconditionally, `==` and `!=` on a string compare content instead of pointer identity while comparison closes on a named list of comparable types, `+` concatenates two strings, a width cast converts an integer explicitly, `break` and `continue` are new statement keywords, and a runtime fault now names the source line that raised it. Each is a genuine change to what a program can write and what it means, recorded in full in [Expressions and Operators](#expressions-and-operators), [Strings](#strings), the [Builtins](#builtins) chapter, and [Memory Management](#memory-management). 1.4.0 opens the foreign boundary further: a `foreign` block may declare a variadic C function, a `@link` directive names a library for the linker and a `@csource` directive compiles a C file in alongside the runtime, and `!=` between two floats is corrected to the unordered comparison IEEE 754 defines. 1.4.1 through 1.4.3 open it the rest of the way: a C plain struct crosses by value as a `foreign` parameter or return, a capture free lambda or a named function crosses as a C callback, and `export "C"` with `dusk build --lib` compiles a dusk module into a static archive and a generated header any C ABI language links. Recorded in full in [Foreign Functions](#foreign-functions), [Linking and C Sources](#linking-and-c-sources), and [Comparison](#comparison). 1.5.0 widens the cast: `rune`, `float32`, and `float64` join the cast builtins and a cast now crosses between the integer and float families, a float to an integer saturating rather than leaving an out of range input undefined, recorded in [Numeric Casts](#numeric-casts). 1.5.1 adds the `hash` builtin, a deterministic 64-bit hash of a hashable scalar or string, the groundwork for a generic keyed map, recorded in [Hash](#hash). 1.5.2 delivers that map: `std.map` is generic over its key, `Map<K, V>`, K any hashable type. 1.5.3 rounds out `std.string` with the everyday manipulation set, a library change with no new surface. 1.6.0 adds the block comment: `/* */` nests, evaporates before parsing, and a comment containing a newline terminates a statement the way the newline itself does, recorded in [Comments](#comments), which also writes down the line comment the language has carried since the beginning. The same release teaches `dusk ir` a second target: `ir --target=wasm32 <file>` cross-emits the module's LLVM IR for wasm32-wasip1, the form a wasi toolchain links, with the native triple staying the default everywhere else; alongside it `std.os`'s errno read is renamed `os_errno`, recorded in [The errno convention](#the-errno-convention). 1.6.1 adds the doc comment and the `doc` command, recorded in [Doc Comments](#doc-comments). 1.7.0 changes no surface a correct program relies on: it closes an escape hole where a frame view buried in a call's returned aggregate crossed the frame boundary unseen, turns a misplaced type declaration into one recovering error instead of a cascade, lets `@param` name a generic type parameter and a doc comment bind to an `impl` head, and writes down rules long enforced, the interface-as-generic-argument rejection, the top level declaration rule, and the ownership boundary that sends a reclaiming tree to the collected heap. 1.7.1 gives the compiler a machine face, `check --json` reporting diagnostics as one deterministic JSON document with file local byte spans, and span keys joining the doc model, recorded in [The Machine Face](#the-machine-face). 1.8.0 gives dusk owning removal from a container: `vec_take` and `map_take` take an element out and hand the caller the owner, the checker's borrow net around containers settles into one model across every spelling, and a program can now hand write the deep free of a heap tree, recorded in [Memory Management](#memory-management). 1.8.1 is a standard library release with no new surface: `std.flags` parses a command line as a register then parse builder, `std.set` is a set over the generic map, `std.vector` gains `vec_map` and `vec_filter`, `std.time` gains `weekday` and a strict `parse_iso8601` that inverts `format_iso8601`, and `std.json` ships the hand written deep free of a parse tree as `json_free`, the first in-tree caller of the owning takes 1.8.0 introduced, recorded in [Imports and Standard Library](#imports-and-standard-library) and [Memory Management](#memory-management). 1.9.0 generalizes the owning take into a declared marker: an `owning func` head declares that its call result is the caller's own value, the checker blesses that result exactly as it blesses `vec_take`, and a `match` used as an expression now types its result and judges the ownership of its arms with one voice, recorded in [Memory Management](#memory-management). The same release closes a batch of checker gaps that previously reached `clang` or the generation backstop: a ground `free` of a non pointer, a `match` arm that yields a lambda, a pattern or constructor naming a variant its enum lacks, and an argument of the wrong type spelled as a field access are each now a named check error, and `dusk doc` binds a doc comment to a `foreign` function head, recorded in [Doc Comments](#doc-comments), [Sum Types (Enums)](#sum-types-enums), and [Functions](#functions). 1.10.0 makes block scoping and shadowing sound the whole way down: a binding introduced inside a nested block shadows an outer name only to the end of that block, the outer name is visible again after it with its own value and type, a lambda captures the bindings visible where it is written, and a `defer` resolves the names it reads in the function frame it was registered in rather than in whatever block is open at the return, recorded in [Blocks, Scopes, and Shadowing](#blocks-scopes-and-shadowing) and [Scope Cleanup with `defer`](#scope-cleanup-with-defer). The same release reserves the ambient allocator's name, refusing a binding that shadows a `using` allocator parameter since `alloc` and `free` in that body resolve through it, recorded in [`alloc` and `free` Are Sugar Over the In Scope Allocator](#alloc-and-free-are-sugar-over-the-in-scope-allocator). 1.10.1 rides the fixed scoping to finish the match expression: an arm body that ends in a bare `match` now value-izes into the enclosing match, so a nested match is the arm's value with no name to bind it to, every arm of a match expression must yield a value or diverge, and an inferred bind of a match records the ownership its arms agreed on so a borrowed result is refused a free even without an annotation, recorded in [Memory Management](#memory-management). 1.11.0 lets `for` iterate the two standard containers: `for x in v` over a `*Vector<T>` binds each element and `for k in m` and `for k, v in m` over a `*Map<K, V>` bind a key and a key with its value, all lowered before monomorphization into the index loop a program would write by hand against the containers' own accessors, and the `for` binder is now typed rather than a wildcard, recorded in the [Builtins](#builtins) chapter. 1.11.1 adds opt-in string interpolation: `f"total: {n}"` is an expression of type `string` whose holes render inline, byte-identical to what `println("{}", v)` writes for each value, checked against the same printable set a `println` argument takes, recorded in [Strings](#strings). 1.12.0 is a consolidation release that tightens a batch of rules a systematic sweep of the whole surface found silently loose, every one of them raise-only so the previous release still builds this source: inside a generic body a value of a bare type parameter borrows, so `free` and `move` on one are refused exactly as on a concrete borrow at every binding position, a builtin call name is reserved from a function declaration and from every other binding site, an interface value embedded at any depth inside a returned type is refused like a bare interface return, a brace written as a Unicode escape in a format string is a literal brace distinct from a placeholder brace typed directly, a lambda literal cannot be called where it is written, and `sizeof` of an inline tuple type is refused, a refusal 2.0.0 lifts. The same release widens one rule: an `async func` may now take a `using` allocator, which lands in the task frame and backs `alloc` across every suspension. Each is recorded in [Memory Management](#memory-management), [Functions](#functions), [Strings](#strings), and the [Builtins](#builtins) chapter. 1.13.0 makes the four unsigned widths real surface after reserving their names since 0.5.4: `uint8`, `uint16`, `uint32`, and `uint64` are types an annotation names, `u8` through `u64` are literal suffixes that pin a literal to one, and the four names join the cast builtins. Signedness never mixes silently, the same rule width already carried, so a `uint32` beside an `int32` is a compile error naming which of the two rules broke, a negative literal never adapts into an unsigned type, unary minus on an unsigned value is refused, an unsigned index is refused, and division, remainder, right shift, the ordered comparisons, printing, and `hash` each take their unsigned form. Recorded in [Type System](#type-system), [Arrays and Slices](#arrays-and-slices), [Expressions and Operators](#expressions-and-operators), [Numeric Casts](#numeric-casts), and [Hash](#hash). 1.13.2 closes a batch of rules the implementation had left looser than the language means them: a `ref` marker on a destructuring binding borrows every name it binds, down the member paths of a nested tuple, a constant an expression of bare literals folds to is ranged against its target width exactly as a written literal is, a tuple literal member that names an owner hands the binder a borrow rather than the ownership, and an interface method signature naming a generic instance dispatches through the vtable instead of dying in `clang` while an interface declared with type parameters of its own is refused. An array literal whose element count is not the annotated `N` is refused rather than handed to `clang` as a differently sized aggregate, and a field access or an index whose base has no fields and no elements is refused with it. An enum's own name is reserved at every binding position, since a field read through such a binding lowers to that enum's constructor. The same release writes down the parser's nesting budget, which now charges each link of a folded chain and reports once. Recorded in [Memory Management](#memory-management), [Type System](#type-system), [Object Oriented Concepts](#object-oriented-concepts), [Arrays and Slices](#arrays-and-slices), and [Expressions and Operators](#expressions-and-operators). 1.13.3 adds four spellings the surface had gone without, none of them a new idea and each of them a shape a program reaches for constantly: `++` and `--` are expressions now, in a prefix and a postfix form and legal anywhere an expression is, so `arr[idx++]` steps the index in place and yields the old one; a `;` ends a statement exactly where a newline does, two statements fit on one line, and an empty statement is refused rather than dropped; an `if` used as a value types its branches and judges their ownership with the one voice a `match` expression already speaks, with an `else` required and each branch's value read off its block's tail; and `c ? a : b` spells that same selection as the loosest operator on the ladder, right associative and parsed into the same node, so the two spellings are one construct with one set of rules. Recorded in [Expressions and Operators](#expressions-and-operators) and [Statements and Semicolons](#statements-and-semicolons). The same release closes three judgments the checker had been letting through on a type it never resolved: a constructor call of a non generic enum carries that enum's type on the surface pass, so an annotation, a return, an assignment, an argument, a print, and a comparison against one are each judged where they are written rather than reaching `clang` or running on a value nobody meant, a generic type parameter spelled in a value position is that parameter rather than a like named variant of some enum elsewhere in the program, and an enum handed where an interface is expected is refused instead of reaching code generation with no vtable to dispatch through. Recorded in [Sum Types (Enums)](#sum-types-enums), [Functions](#functions), and [Object Oriented Concepts](#object-oriented-concepts). The same release changes one thing an existing program's output says, a `bool` printing as `true` or `false` where it printed `1` and `0`, and settles four smaller shapes around it: a `match` written as a statement takes an optional comma after an arm whose body is a braced block, a doc comment ends at its first `*/` rather than nesting the way a plain block comment does, `export impl` is refused since an impl declares no name to export, and a struct field read answers with the field's declared type. Recorded in [Strings](#strings), [Sum Types (Enums)](#sum-types-enums), [Comments](#comments), [Doc Comments](#doc-comments), [Exports](#exports), and [Object Oriented Concepts](#object-oriented-concepts).

The one exception the freeze carried was a soundness hole. A hole found during the bootstrap could force a surface change to close it, and when that happened the change was named in the changelog of the release that made it.

A shape the compiler already accepts can also be written into this spec for the first time without breaking the freeze, since a program's meaning does not change when the reference catches up to what the parser has always done. The `else if` chain is the first such note, recorded in 0.6.1: `if a { } else if b { } else { }` has always parsed as an `else` branch whose whole body is a single nested `if`, so a chain of any length is ordinary nested `if`s carrying no new node, no new keyword, and no new rule. Each `else if` condition is a bool and is checked like any `if` condition, and a chain longer than the parser's nesting ceiling is refused with the same too deep diagnostic every deep nesting meets rather than overflowing the stack.

---

## Table of Contents

1. [Core Philosophy](#core-philosophy)
2. [Source Files, Directives, Imports, Exports](#source-files-directives-imports-exports)
3. [Packages](#packages)
4. [Paradigm System](#paradigm-system)
5. [Type System](#type-system)
6. [Expressions and Operators](#expressions-and-operators)
7. [Memory Management](#memory-management)
8. [Functions](#functions)
9. [Object Oriented Concepts](#object-oriented-concepts)
10. [Functional Concepts](#functional-concepts)
11. [Error Handling](#error-handling)
12. [Threads and the Memory Model](#threads-and-the-memory-model)
13. [Builtins](#builtins)

---

## Core Philosophy

- Immutability by default. All values are immutable unless explicitly declared mutable. (I don't like mutability in languages ¯\\_(ツ)_/¯)
- Explicit over implicit. Allocations, dereferences, paradigm usage, and error handling are never hidden.
- Multiple paradigms with enforced discipline. Paradigms are opt in per file through directives. Undeclared paradigm features are compile errors in that file.
- Systems level control. Manual memory management by default. A collected heap exists, but only by explicit opt in through the `collector<T>` type; nothing is collected unless a program names `collector` itself.
- All declared variables must be used. An unused variable is a compile error. This is never suppressible.
- All errors must be handled. Ignoring an error return is a compile error.

---

## Source Files, Directives, Imports, Exports

A source file has two kinds of top of file syntax. Directives start with `@` and configure the file. Declarations define types, functions, and values, and can carry modifier keywords like `export` and `mut`. A type declaration is a top level item: an `enum`, `struct`, `interface`, or `impl` inside a function body is rejected with a single error naming the rule, and the parser skips the misplaced block so the rest of the body still checks.

A source file is UTF-8 text with no NUL byte. A file holding a NUL anywhere is refused when it is loaded, `<path>: read error: source contains a NUL byte`, before it is lexed, since the front end reads the file as a string and a string ends at its first NUL. Before 1.17.3 the same file stopped at the NUL with `unexpected character`.

### Comments

dusk has two comment forms. A line comment starts with `//` and runs to the end of the line. A block comment starts with `/*`, ends with `*/`, and nests: each `/*` inside an open block comment opens another level, and the comment ends only when every level has closed, so a block comment can comment out code that itself contains block comments. Both forms are stripped before parsing and produce no tokens.

```text
// a line comment
/* a block comment */
/* nests: /* inner */ still inside, now closed */
x: int64 = 1 /* a comment can sit between tokens */ + 2
```

Three rules give comments their exact meaning.

- A comment opener inside a string, char, or rune literal is text, not a comment: `"/*"` is a two byte string. Symmetrically, inside a block comment only `/*` and `*/` are significant, so a quote or a `//` inside one neither opens a string nor extends the comment.
- A block comment that contains a newline terminates a statement exactly the way the newline itself would, and a block comment that opens and closes on one line does not, so wrapping a comment around code never silently glues two statements together.
- A doc comment does not nest. The `/**` form [Doc Comments](#doc-comments) describes ends at the first `*/`, since its body is prose rather than code, so a sentence inside one may spell `cmd/*.dusk` or `a /* b` without opening a level nothing closes. The plain `/* */` form nests exactly as described above.
- An unterminated block comment is a lexical error reported at its opening `/*`.

Comments interleave freely with the directive prologue, and a directive inside a block comment is dead in every consumer: the loader does not load a commented `@import`, and the linker does not see a commented `@link` or `@csource`.

### Doc Comments

A block comment that opens with `/**`, with the next byte after the second star neither `*` nor `/`, is a doc comment: `/**/` is an empty plain comment, and `/***/` or a `/****` banner stays plain. In every other way it is an ordinary block comment, stripped before parsing and producing no token, so a doc comment never changes what `check`, `build`, or `ir` does. It differs from the plain form in one rule: a doc comment does not nest and ends at the first `*/`, because what it holds is prose, and prose that mentions a path like `cmd/*.dusk` would otherwise open a level the writer never closes and swallow the rest of the file. An unterminated one is the lexical error a plain block comment gives, `unterminated block comment`, reported at the opening `/**` rather than wherever the reader noticed. What it adds is a binding: the compiler remembers the block and attaches it to the declaration it precedes.

```text
/** Scales every element in place.
 * @param v the vector to scale
 * @param k the factor applied to each element
 * @return the new element count
 */
export func scale(v: *Vector<int64>, k: int64) -> int64 {
```

Binding follows the token gap: a doc block binds to the item whose first token is the next token after it, including a modifier like `export`, and blank lines or plain comments between the doc and the item do not break the binding, since neither adds a token. A block on the same line as the item's first token binds the same way. A doc block before the directive prologue is the module's doc; in a file with no directives a leading doc block binds to the first item instead, since there is no prologue to document. The bindable targets are a function, a struct, an enum, an interface, an interface method signature, an `impl` head, an impl method, a monad method, and a foreign function head inside a `foreign` block. An `impl` head takes a doc since 1.7.0, so a block documenting the whole implementation binds to it and `dusk doc` renders it above the impl's methods. A doc block anywhere else, inside a function body, before a `foreign` or `monad` block head, or trailing at the end of the file, binds nothing and is dangling, and a dangling doc inside a `foreign` block is reported like any other.

The body carries prose, not facts: the compiler already knows every name, type, and signature from the declaration itself, so the doc never restates them and cannot drift from them. The first paragraph is the summary and later paragraphs are the body. Three tags are recognized at the start of a line: `@param <name> <description>` describes one parameter, `@return <description>` describes the return value, and `@example` opens a verbatim block that runs to the next tag or the end of the comment: an unknown `@` word inside example code is content, while a line that starts with one of the three tag words ends the example. A leading gutter of aligned `*` columns is stripped; without one, the common indentation is.

`dusk doc <file>` renders the module as markdown: every function, struct, enum, interface, and impl in source order, each with its signature built from the declaration and its prose from the doc, an undocumented item listed with its signature alone. A file with a `foreign` block also renders a Foreign Functions section, each declaration's head with its bound prose. Prose is copied verbatim. The command reads the one file, without loading imports or type checking, so an imported name renders as written. `dusk doc --json <file>` emits the same model as JSON with a stable shape, the form a language server or a doc pipeline consumes; a foreign function carries its own kind and the byte span of its head, keys added to the model without disturbing the existing ones, so a consumer that does not know them ignores them. Both forms refuse to emit from a broken module: a dangling doc block, an unknown tag outside an example, an `@param` that names no parameter of its item or repeats one, an `@return` on a function returning `void`, and an `@param` or `@return` on anything without parameters are each reported with the doc's own source position, and the command exits nonzero with nothing on stdout. The checks live in `dusk doc` alone; `check` and `build` accept a program regardless of what its doc comments say.

### The Machine Face

Two commands emit machine readable output under a stable contract, the form a language server or an editor tool consumes. The shared rule for both: a consumer must ignore keys it does not know, which is what lets a later release add a key without breaking the contract, and the key order, indentation, and escaping are fixed, so the same input bytes always produce the same output bytes.

`dusk check --json <file>` runs the same pipeline as `check` and reports the diagnostics as data. stdout carries exactly one JSON document plus one trailing newline in every outcome, clean or broken, and the exit code mirrors the human command, 0 clean and 1 on any diagnostic, a read error on the root included, reported inside the envelope. The envelope is `{"file": <the path as given>, "ok": <bool>, "diagnostics": [...]}`, each diagnostic `{"file": <the path of the file the span lands in>, "severity": "error", "message": <the message verbatim>, "span": {...} | null}`. A span carries `lo` and `hi`, byte offsets local to the named file and clamped to UTF-8 boundaries, plus `line`, `col`, `end_line`, and `end_col`, 1 based with columns counted in Unicode scalars, `line`/`col` at `lo` and the `end` pair at the true `hi`. Byte offsets are the primitive a tool converts from; the line and column pairs serve a consumer that wants them precomputed. A diagnostic with no source position, an unresolvable import for one, carries `span: null`. A fault in a `package.dawn` or a `dawn.lock` has a line but no byte span, since the file it names is not dusk source, so it carries `span: null` beside a `"line": <n>` key, the manifest's own line number; that key appears only where there is a line and no span, so every diagnostic that had a span before is byte identical to what it was, and a consumer that does not know the key ignores it under the shared rule above. `severity` is always `"error"` today; the key exists so a warning can arrive later without a schema break. Diagnostics appear in the order the human command prints them.

`dusk doc --json <file>` is described in [Doc Comments](#doc-comments); since 1.7.1 every item object carries a `span` key holding the item's name token position, `{"lo", "hi", "line", "col"}` in the same file local, scalar counted convention, the impl object carrying its `impl` keyword position, and every doc object opens with the `span` of its whole doc block, delimiters included. `dusk doc` reads a single file, so its offsets are file local by construction.

### Directives

Directives appear at the top of the file, before declarations.

```text
@paradigm functional
@paradigm procedural

@import std.io
@import std.functional.maybe
```

0.1.0 has two directives.

- `@paradigm <name>` declares a paradigm the file uses. It can be repeated to stack paradigms. See [Paradigm System](#paradigm-system).
- `@import <path>` brings a module or a symbol into the file. See below.

Later releases add `@link` and `@csource`, described below. A project's `package.dawn` manifest carries a directive set of its own, spelled the same way and read by the same kind of line sweep, and [Packages](#packages) covers it.

### Imports

Imports are based on directories and files. A dotted path walks the project tree.

```text
/
  myLib/
    myFile.dusk
  main.dusk
```

In `main.dusk`.

```text
@import myLib.myFile.someFunc   // import a leaf symbol
```

A dotted path resolves to one of two things.

- A module, a directory or a file. You then call through the qualified name.
- A leaf symbol, a function, type, or value inside a file. The leaf name is then in scope unqualified.

```text
@import std                 // module: call std.io.println(...)
@import std.io              // module: call std.io.println(...)
@import std.io.println      // symbol: call println(...)
```

Resolution walks directories, then files, then symbols, so the compiler can tell where the file path ends and the symbol name begins.

A module is called through its full path, `std.io.println(...)`, never through its last segment alone. A short qualifier that names no binding, type, or import of the file is refused with the path spelled out, `'io' names no module; an imported module is named by its full path, std.io.println`, where it read as an undefined name, or as a builtin taken as a value when the segment spells one, `hash.mix(2)` after `@import mod.hash`.

A dotted path whose first segment is an alias a `package.dawn` manifest declares resolves inside that dependency instead, by these same rules under the dependency's root directory. See [Packages](#packages).

Imports are independent of paradigm directives. Importing a module does not grant any paradigm. The two systems do not interact.

> The source file extension is `.dusk`.

### Exports

By default every declaration is private to its file. The `export` keyword makes a declaration visible to other files.

```text
export struct Point { x: float64, y: float64 }

export func area(s: Shape) -> float64 { ... }
```

Only exported names can be imported elsewhere. There is no paradigm restriction on exports. An exported function or type is usable from any file regardless of either file's paradigm directives. This keeps the cross file story simple and matches the rule that user defined names are paradigm agnostic.

`export` marks a declaration that carries a name, so an `impl` block cannot take it: `export impl Display for Point` is refused, `an impl takes no export; its methods follow the receiver type`. An impl declares no name of its own and its methods are reached through the receiver type, so exporting the struct is what makes them callable from another file and the word on the block would mean nothing. A `foreign` block is refused for the same reason, `a foreign block takes no export; its functions are reached by their own names`, since the declarations inside it name C symbols the linker resolves rather than dusk names a file hands out.

A private name never crosses a file boundary, neither as a qualified call nor as a bare one, and two imported modules may each keep a private helper of the same name without colliding.

`export` is visibility between dusk files and says nothing to the linker. Since 2.0.0 every function the compiler emits has internal linkage and a symbol no C identifier can spell, its dusk name with a `.d` suffix, so `func getpid()` is the local symbol `getpid.d`. Three keep their names and external linkage: the C entry, `main` natively and `__main_argc_argv` on wasm, and an `export "C"` function. So a dusk function may be named `getpid`, `write`, `sqrt`, `memcpy`, `strlen`, or a runtime `cool_` name, and the two sides never meet: a dusk call by that name reaches the dusk function, and a call by the C name reaches C, whether the runtime, the C library, a `@csource`, or the code the compiler itself emits makes it. Internal linkage alone would not give that. A call the backend emits by name for an operation, `memcpy` for an array copy, `memset`, `fmod` for a float remainder, or `pow` for `**`, binds inside the object to any function the module defines under that name, so it is the spelling no C name can take that keeps the two apart. Through 1.17.3 every function was external, so a dusk `getenv` answered the runtime's own call to the C library's `getenv`. The suffix shows wherever a symbol does, in `llvm-nm`, a debugger, and a sanitizer's stack, `#0 in poke.d`. An interface's dispatch table takes a `.vt` suffix of its own, `vtable.Shape.Circle.vt`, so it never meets the symbol of a method of a struct named `vtable`. The few names where a program would mean two things by one name are refused at check; [Reserved Function Names](#reserved-function-names) lists them. One case is still open: an `export "C"` function keeps its C name, so one named for a call the backend makes by name, `memcpy`, `memset`, `memmove`, `fmod`, or `pow`, answers the compiler's own calls for the module's array copies, fills, and float operators. Until the checker compares such an export with the C function's prototype, give it another name.

An export that crosses a package boundary carries one rule more. A dependency's exported names are scoped to the files that import them rather than reaching the whole program, so two packages may each export one name; [Exports Across Packages](#exports-across-packages) states it.

### Linking and C Sources

Added in 1.4.0. Two more top of file directives reach the link line a build's `clang` invocation runs, alongside a `foreign` block's own bound symbols.

```text
@link "m"
@csource "adder.c"
```

- `@link <value>` names something for the linker. A value containing a path separator, or ending in `.a`, `.o`, or `.so`, is passed to `clang` as a file argument, a relative one with `./` written before it; every other value is a bare library name, turned into a `-l` flag, so `@link "m"` becomes `-lm` and `@link "curl"` becomes `-lcurl`. There is no third form: a value is always read as a library name or a path, never spliced in as an arbitrary flag. A value that begins with `-` would read as an option, and one that begins with `@` as a response file, a file `clang` reads more arguments from, the linker to run among them, so both are refused at check where they are written, `a link value names a library or a path; it cannot begin with '@', which clang reads as a response file; write ./ before a file whose name starts with '@'`. A file whose name does begin with `@` is spelled `./@name.o`.
- `@csource "<path>"` names a C source file, resolved against the directory of the file that declares it, that `clang` compiles and links in beside the dusk runtime's own C sources. A `foreign` block in the same file, or any file, then binds against whatever that source defines. A path that names no file is a build error before `clang` runs, `@csource 'adder.c' was not found (looked for /home/me/src/adder.c)`; `dusk check` reads no C and does not look. A path that begins with `-` or `@` is refused at check the way a link value is, `a csource value names a C source path; it cannot begin with '@', ...`, and `./@fast.c` names a file called `@fast.c`. The resolved path reaches `clang` with `./` before it when it is relative, so the file is compiled as itself whatever the directory it was resolved against.

A C source reaches a dusk function in one of two ways: by name, when the function is declared `export "C"`, or through a function value dusk hands it, a callback, whose address C calls. Since 2.0.0 a plain `export func` or any other dusk function has an internal symbol no C file can spell, so a C call by a name a dusk function also takes reaches C, whatever defines it there: the C library, the runtime, another `@csource`, or the `memcpy` clang calls for a struct copy. A C file that calls `write` means the C library's `write`, and gets it, beside a dusk `write` every dusk call still reaches. When nothing in C defines the name the link fails on it, and the build reports the call at the first place a C source spells the name in place of the linker's own text, `C source calls dusk function 'dusk_twice' by name; declare it export "C"`. A name no C source spells is a call from an object the link reads, a prebuilt object, an archive, or a C source that never writes the name whole, and the build says so, `dusk: an object the link reads calls 'on_event', and nothing in C defines it; declare the dusk function export "C" if the call means it`, beside the linker's own lines, which name the object. The linker's lines print whenever they say anything besides those undefined references, so a second definition or a missing library beside a bare call is never hidden, and every report prints as the bytes the tools wrote, text that is not valid UTF-8 included. A dusk function here is a function of the program's own files: a C call by a name only a standard library function takes is left to C. A library build, `build --lib`, links nothing itself, since its link happens at the host, so it reads with `llvm-nm` the names its merged object leaves undefined and the names every `@link` file on disk leaves undefined, a prebuilt object, an archive, or a shared object, and for each one a dusk function of the program's own files takes, a trial link of a probe that references only those names, against the runtime objects and the C library and then, when those do not answer, its `@link` libraries, decides whether C defines it. The probe's own symbols, `dusk.trial.entry` and `dusk.trial.refs`, are spellings no C identifier takes, so a dusk function of any C name, `_start` among them, is judged like every other. The archive is written only when a trial link exits 0: a name the trial reports undefined is refused the same way, and a trial that stops before it can tell, at a `@link` library the build machine lacks or past a linker's error cap, is refused by name, `the library's trial link failed before it could tell whether C defines 'lib_helper', ...`, with the linker's lines above it. The reading fails closed too. A `@link` file `llvm-nm` cannot read, a linker script among them, is refused by name, and since every exported function calls the runtime's `cool_lib_init`, a library that exports one and gets back a list naming no `cool_` symbol stops the build, `llvm-nm listed none of the runtime's cool_ names the library's merged object calls, ...`, rather than read an empty list from a tool that is not LLVM's as nothing to check. Any other undefined name is the host's to provide, as it always was. Through 1.17.3 such a call linked by accident of external linkage.

Both directives are collected the same way `@import` is, at the top of a file before any declaration, and both fold into one module wide, deduplicated, order preserving list: a `@link` or `@csource` value already seen in an earlier file is not repeated on the command line, and first appearance, in the loader's own file walk order, wins. The clang invocation itself is a pure function of that list, every runtime source first, then each `@csource` file, then each `@link` value as a file argument or a `-l` flag, then the fixed `-pthread -lm` and the output path; it carries no flags any directive did not name, and no directive can inject one, since a value is always read as a bare library name or a bare path, never interpreted as an arbitrary argument, and a relative path reaches the command line with `./` before it, so its first byte is never `-` or `@`.

```text
@csource "adder.c"

foreign "C" {
    func add(a: int64, b: int64) -> int64
}
```

The runtime sources are the ones the toolchain home's `runtime/SOURCES` lists, added in 2.0.0: one basename per line, in the order the clang line takes them, with blank lines and lines starting with `#` skipped. A `build --lib` archive numbers its runtime members in the same order. An entry is a C source basename, a letter, digit, or underscore and then letters, digits, `_`, `.`, and `-`, ending in `.c`, and the runtime directory must hold it. A list that is missing, empty, names a path or a source twice, or names a source the directory does not hold is a build error at the file, before `clang` runs. `dusk check` and `dusk ir` never read it.

Since 1.14.0 a `package.dawn` manifest carries both directives too, with the same reading of a value and the same fold into the one module wide list. See [Packages](#packages).

### The Release Build

Added in 1.15.1. `dusk build --release <file>` compiles the emitted `.ll` and every `@csource` at `-O2`. Without the flag both compile at `-O0`, which is what a plain `dusk build` and a plain `dusk run` still do. The C sources of the dusk runtime compile at `-O2` under either since 1.17.3: the runtime is the same C under every program, nobody steps through it while debugging their own code, and its hot paths, the string index check, the allocator, and the collector, run inside every program, where at `-O0` the index check alone cost more than twice its `-O2` time. The flag reaches `clang` and reaches nothing else: the pipeline ahead of the link is untouched, so `dusk ir` prints the same bytes under the flag and without it, `dusk check` reaches the same verdict, and two builds of one program differ only in the machine code `clang` chose. Optimization is what the C compiler does with the IR, never what dusk emits, so no rule in this spec means anything different under it.

Every function the compiler emits carries the `nobuiltin` attribute, so the optimizer reads a call to a dusk function as a call to that body and never as the C library function of the same name. Through 1.17.3 it did not: a dusk `sqrt(x: float64) -> float64`, `abs(x: int32) -> int32`, or `floor(x: float64) -> float64` called with a constant was folded at `-O2` as the library function, so a program printed its own values at `-O0` and the library's at `--release`.

The flag composes with `--lib`. `dusk build --lib --release <file>` writes the same archive and header the plain library build writes, with the module object and every `@csource` object inside the archive built at `-O2`, and the runtime objects at `-O2` in every archive; the generated header is byte identical either way, since a prototype states the ABI and the ABI does not depend on an optimization level. `dawn build --release` passes the flag through to the compiler unchanged, so a package build takes it with the same spelling. `dusk ir --target=wasm32` is unaffected, since it emits IR and never invokes `clang`. Neither tool's `run` takes the flag: `dusk run --release <file>` is refused, `dusk: run takes no --release; build --release <file>, then run target/dusk-out/<stem>`, and every word after `dawn run` belongs to the program's own argv as it always did. An unrecognized flag on `build` is refused by name rather than read as a path, `dusk: unknown build flag '--relase'; build takes --release, --lib, --heap-sites, and --sanitize=<list>`, and so is a second file, which through 1.17.3 was dropped unread, `dusk: build takes one file; build 'a.dusk' and 'b.dusk' one at a time`; `ir` refuses one the same way.

The runtime objects a link consumes are cached rather than recompiled. The first link in a tree compiles the runtime's C sources and every link after it reuses the objects on disk. An object lands beside the build's other output, `target/dusk-out/runtime-<source>-<key>.o` for a compiler build and the same spelling under `target/dawn-out/` for a package build, one object per runtime source. The key is 16 hex digits over the first line of `clang --version`, the flags the runtime compiles with, and a hash of the runtime's own text, every runtime header folded into every key and each source's own bytes folded into its own, so an edited header misses on all of them, an edited source misses on exactly one, and a `clang` upgrade misses on all of them alike. The runtime compiles with one set of flags for a plain build and a release build, so the two share one set of objects, and an object an older compiler cached at `-O0` stays on disk under its own key and is never linked. A sanitized build and a heap sites build compile the runtime with flags of their own, see [Sanitizer Builds](#sanitizer-builds) and [Heap Sites](#heap-sites), and so cache their own objects beside the plain ones. An entry is written under a temporary name and renamed into place, so a reader sees a whole object or none, and two builds running in one tree cannot hand each other a partial file. A cache that cannot be read or written is never a failed build: every step falls back to handing `clang` the source directly, the way a link worked before the cache existed. A runtime source handed over that way rides the module's own `clang` line and so compiles at the module's level. What the key does not cover is anything outside the tree, a system header or an include path among them. The cache lives entirely under the build's output directory and has no expiry and no pruning command: removing `target/` removes it with everything else the build wrote, and that is the reset when the machine's own headers moved under a `clang` that did not.


### Sanitizer Builds

Added in 2.0.0. `dusk build --sanitize=<list> <file>` builds a binary instrumented by clang's sanitizers, and `dusk run` and `dusk ir` take the same flag before the file. The list is a comma separated subset of `address`, `undefined`, and `thread`, and `address` and `thread` do not combine, since clang refuses the pair.

| Word | Dusk code | The runtime and every `@csource` |
| ---- | --------- | -------------------------------- |
| `address` | every define carries `sanitize_address`, so every load and store a dusk function makes is checked | compiled with `-fsanitize=address` |
| `thread` | every define carries `sanitize_thread`, so every access a dusk function makes is seen | compiled with `-fsanitize=thread` |
| `undefined` | nothing: UndefinedBehaviorSanitizer is inserted by clang's C front end and a `.ll` has none, and dusk's own checks, bounds, null, shift, and generation, already make those operations defined | compiled with `-fsanitize=undefined` |

With `address` or `thread` every define also carries a frame pointer and an unwind table, so a report's stacks walk through dusk frames, each named by its symbol, `poke.d`. The module, every `@csource`, and the link compile with `-fsanitize=<list> -fno-omit-frame-pointer -g`, and `--release` adds `-O2` as usual. The runtime compiles at `-O1` with the sanitizer, a frame pointer, and debug info, the level the sanitizers document their reports at, and caches under a key of its own.

```text
==902367==ERROR: AddressSanitizer: heap-buffer-overflow on address 0x7bd7921e0015
WRITE of size 1 at 0x7bd7921e0015 thread T0
    #0 0x55c7a4e96be4 in poke.d asan_c_overflow.ll
    #1 0x55c7a4e96cf4 in main.d asan_c_overflow.ll
```

Under `address` the generational heap hands its blocks to the C allocator. An allocation is one `malloc` of exactly the bytes asked for behind the header, so the redzone starts at the first byte past the request, and a `free` is a real `free`, so AddressSanitizer quarantines the block and reports the next touch of it, a read after a free, a second free, and a managed pointer used after its block is gone each as `heap-use-after-free` with the dusk functions on its stacks. Generations still move: every block takes its first generation from one process wide counter that never repeats, so a block minted at an address a freed block held starts above every generation that address carried. The guard against a stale reference in this build is the quarantine and the report on the load, not the generation, since once the C allocator hands a freed address to something that is not a generational block the word in front of it is no longer a generation. The runtime's own records, the record behind a future and the join record of a thread, stay on the parking path, so a completion after the awaiter consumed the future and a second `join` read a retired record exactly as they do in a plain build. The collector scans the live blocks as roots with no lock held; under `address` a real free waits for a scan in progress, and the scan is left uninstrumented. Under `thread` and `undefined` the heap parks its blocks as in a plain build, and ThreadSanitizer reports a race on any memory, the heap's included.

Every object of an address build, the module, each `@csource`, and the runtime, compiles with `-fsanitize-address-use-after-return=never`, so every local stays on the real stack, where the collector's conservative scan finds a `collector<T>` value held only in a local; a fake stack would hide such a value and it would be swept while it is live. With the check compiled out, no `ASAN_OPTIONS` setting can turn fake stacks on. A sanitized runtime also sets two AddressSanitizer options of its own, `detect_stack_use_after_return=0`, which the compiled code no longer needs, and `detect_leaks=0`, which turns LeakSanitizer off, since every live block is reachable through the heap's registry; `--heap-sites` is the leak tool. `ASAN_OPTIONS` applies on top one option at a time. The options are one strong `__asan_default_options` in the runtime, so a `@csource` that defines its own fails to link.

Before anything compiles, a sanitized build links an empty C program against the sanitizer runtimes, and when clang cannot it is refused, `dusk: --sanitize=address needs clang's sanitizer runtimes (the compiler-rt package), and clang could not link against them`, so compiler-rt is a dependency of a sanitized build and of nothing else. A sanitized binary reserves far more address space than it uses and does not run under a `ulimit -v` cage. `dusk check` takes no flag, its verdict never depends on one, and a sanitized program prints on stdout what the plain build prints.

The refusals, each by name and exit 1: `dusk: unknown sanitizer 'adress'; --sanitize takes address, undefined, and thread`, `dusk: --sanitize=address and --sanitize=thread cannot be combined; build one binary for each`, `dusk: build --lib takes no --sanitize and no --heap-sites yet`, and `dusk: --sanitize and --heap-sites are native only; ir --target=wasm32 takes neither`. An unknown word on `ir` is refused the way one on `build` is, `dusk: unknown ir flag '--bogus'; ir takes --target=wasm32, --heap-sites, and --sanitize=<list>`.

### Heap Sites

Added in 2.0.0. `dusk build --heap-sites <file>`, and `run` and `ir` with the same flag, builds a binary whose generational heap records where each block was allocated. Each block carries two more words in front of its header, the innermost call site recorded when it was allocated and an interned chain of up to eight, filled from a per thread stack of call sites. `heap_report()` prints the live blocks grouped by chain to stderr, by bytes and then by blocks, largest first, and the same report prints at exit whenever a block is still live, so a program that frees everything prints exactly what it prints without the flag:

```text
dusk heap: 1043 blocks, 51212 bytes live, 3 sites
   1000 blocks    48000 bytes  src/util.dusk:12
        from src/net.dusk:88
        from src/main.dusk:40
     42 blocks     3200 bytes  src/parse.dusk:301
        from src/main.dusk:52
      1 block        12 bytes  (no site)
```

Codegen brackets every call a function of the program's own files makes with a push of the call's line and a pop after it, one instruction wide, so the chain is the program's lines that led to the allocation, innermost first. A bracket is decided per call when the module is compiled, so an early return, a `defer`, a lambda, a method or interface call, a thread, a pool task, and an async task across its awaits each leave the stack as they found it. The standard library's files are never bracketed, so a block a `+`, an f-string, `str_split`, or a container makes is reported at the program's line that asked for it. The stack is per thread and holds 1024 lines; a recursion deeper than that records nothing more until it unwinds back under the cap. A block allocated with nothing on the stack reads `(no site)`. The brackets cost about half again the time of a plain build at `-O0` and about a tenth at `--release`. Groups of equal size order by their chains, path by path and each line as a number, so `file:12` sorts before `file:100`. Every report walks the heap and checks the walk against the counters, and prints `dusk heap: counter drift, blocks <a> against <b>, bytes <c> against <d>` if the two disagree. Without the flag `heap_report()` prints the totals and `dusk heap: build with --heap-sites to see allocation sites`.

Three environment variables, read once at startup, adjust the report. `DUSK_HEAP_EXIT=0` silences the report at exit. `DUSK_HEAP_DEPTH=1` through `8` cuts the chain the report groups by, eight by default, so `1` groups by the innermost line alone. `DUSK_HEAP_SIGNAL` names a signal that prints a report whenever it arrives, `USR1`, `USR2`, `HUP`, `INT`, `QUIT`, or `TERM`, with or without the `SIG`, or a number; it is off unless set. Its handler writes one byte to a pipe and a detached report thread prints, so nothing in the report runs in signal context, and no signal mask changes, so a process the program starts inherits no blocked signal and a caught signal's disposition returns to its default at `exec`. Both ends of the pipe sit above descriptor 2 and close at `exec`, so a program started with stdin or stdout closed never takes one for its own stream. A number for a signal no handler may catch or one a fault or the runtime raises, `KILL`, `STOP`, `SEGV`, `BUS`, `FPE`, `ILL`, `TRAP`, `ABRT`, `PIPE`, or `CHLD`, or one the C library keeps for its own threads, `32` and `33` under glibc, is refused once on stderr, `dusk heap: DUSK_HEAP_SIGNAL '9' names a signal the report cannot take; use USR1, USR2, HUP, INT, QUIT, or TERM`, and text that names no signal, `10x`, is said once, `dusk heap: DUSK_HEAP_SIGNAL '10x' names no signal; no report signal`; either way every signal is left alone. A handler the system refuses all the same is said once with the reason, `dusk heap: DUSK_HEAP_SIGNAL '<spec>' could not take a handler (<reason>); no report signal`. A caught signal lands on whichever thread is running, so a blocking call of the program's own that the system does not restart, a `poll` or a socket read with a timeout, may return early with `EINTR` while the report signal is set; the runtime's own waits, `sleep_ms` among them, resume. A depth outside 1 to 8 is said once too, `dusk heap: DUSK_HEAP_DEPTH '12' is not a depth from 1 to 8; the report reads 8`.

The report covers what the heap gauges of `std.memory.heap` cover, see [Debug Allocator](#debug-allocator), and nothing they do not: a `using` allocator's blocks, the collected heap, task frames, closure environments, and channel rings are outside it. A fault aborts the process and prints no report. The report holds the heap lock while it prints, so a report written into a pipe nobody reads stalls every allocation. The runtime of a heap sites build compiles under its own cache key, and a build without the flag compiles none of it: no prefix, no stack, no call.
---

## Packages

Added in 1.14.0. A project is a directory holding a `package.dawn` manifest, and a package is a git repository with one at its root. The manifest names the package, points at its root source file, and pins every dependency to a git source and a reference; `dawn.lock` beside it records the commit each reference resolved to; `dawn_modules/` holds the checkouts those commits produced. The compiler reads all three and never opens a socket. Fetching is dawn's job and building is the compiler's, and that split is what makes a build offline by construction, with the lock the only thing standing between two machines and the same bytes.

Discovery walks upward from the directory of the root source file, not from the working directory, to the filesystem root, and the first `package.dawn` found on the way up is the project's manifest. A command given no file argument has no source file to start from and starts at the working directory instead, which is the one shape where the two differ. A file with no manifest above it compiles exactly as it did before 1.14.0, so nothing in this chapter reaches a single file program or a checkout that has not adopted one.

### Manifest Syntax

`package.dawn` is a directive file, not dusk source, and every line in it is one of three things: blank, a comment, or a directive with its arguments. Arguments split on whitespace, a space, a tab, a carriage return, a vertical tab, and a form feed alike. A double quote opens a literal run and the next one closes it, both stripped, so whitespace inside a quoted run is part of the value; there are no escapes, so a value cannot contain a quote at all, and a quote that never closes is `unterminated quoted value; a double quote opened and never closed`. A `//` opens a comment only at an argument boundary, at the start of a line or straight after whitespace, and anywhere inside an argument it is ordinary text. That rule is what keeps a URL readable: `@require gh https://github.com/a/b v1` is three arguments and no comment, with no quoting needed. A line that is none of the three is `expected a directive`, and every diagnostic a manifest earns carries the manifest's own path and the line number.

```text
@package json
@version 1.2.0
@dusk 1.14
@root src/json.dusk
@require maybe github.com/choice404/dusk-maybe v0.3.0
@link "m"
@csource "vendor/fast.c"
```

| Directive  | Arguments                        | Meaning                                                     |
| ---------- | -------------------------------- | ----------------------------------------------------------- |
| `@package` | a name                           | the package's own name, independent of any alias            |
| `@version` | a text                           | the package's version, informational, not parsed as semver  |
| `@dusk`    | `<major>.<minor>`                | the oldest compiler this package builds with                |
| `@root`    | a path relative to the manifest  | the entry file, or the library root a dependent imports     |
| `@require` | an alias, a git source, a ref    | one dependency, one line                                    |
| `@link`    | a library name or a path         | folded into the link line the way the source directive is   |
| `@csource` | a path relative to the manifest  | a C source compiled and linked into a build of this package |

- `@package <name>` is the name the package carries wherever a name is needed: `dusk doc`, dawn's own output, and the header stem `build --lib` writes when the build comes from a manifest. The name is letters, digits, `_`, and `-`, and nothing else, `@package value '../evil' is not a package name; use letters, digits, _ and -`, since that name reaches a file path as the header stem and a path is not a thing a manifest gets to spell there. It is not what a dependent spells at an import. That is the alias, and the alias is the dependent's to choose.
- `@version <text>` is informational. dawn suggests it as the tag when you cut a release and prints it where a version belongs, and nothing parses it, compares it, or resolves against it. Versions are git tags, and a tag is a name a repository already has.
- `@dusk <major.minor>` is the minimum compiler. The two numbers compare numerically against the running compiler's own and an older compiler refuses the build, `package.dawn asks for dusk 1.99, this is 1.14.0`. The floor is a major and a minor and nothing else, so a third number is refused rather than rounded off, `@dusk value '1.14.0' is not a version like 1.14`. A newer compiler is always accepted, since the language only widens. Since 1.14.1 a dependency's own floor is checked the same way, when its alias is first reached, and reported under its own manifest, `dawn_modules/<alias>/package.dawn: package.dawn asks for dusk 9.9, this is 1.14.1`, with nothing resolving through that dependency afterward; 1.14.0 read a dependency's floor and enforced only the project's, so a checkout written against a newer language failed somewhere in the middle of its source instead of at the line that said which language it was.
- `@root <path>` resolves against the manifest's directory. It is the file a bare `dusk build` compiles, and the file whose directory a dependent's dotted import walks under. Without one the root is `main.dusk`, then `src/main.dusk`, and a manifest naming neither and holding neither is `no root file; add @root, or put the entry at main.dusk or src/main.dusk`. A `@root` that names a file that is not there is `@root names 'src/gone.dusk', which is not a file`, refused at the manifest rather than deeper in a load.
- `@require <alias> <source> <ref>` declares one dependency per line. The alias is an identifier, the name every import in this package spells, and anything else is `'9bad' is not a valid alias; an alias is an identifier like my_pkg`. Two names are reserved, `'std' is reserved` and `'dawn_modules' is reserved`, and one alias declared twice in one manifest is `duplicate alias 'x'`. The source is either `host/owner/repo`, where https is assumed, or a full URL beginning `https://`, `git@`, `ssh://`, or `file://`. The reference is a tag, a branch, or a commit, and dawn resolves whichever of the three it is to one commit.
- `@link <value>` and `@csource <path>` are the manifest's package wide form of the two source file directives [Linking and C Sources](#linking-and-c-sources) describes, with the same reading of a value as a bare library name or a path and the same refusal to splice in an arbitrary flag or a response file: a value that begins with `-` or `@` is refused at its manifest line, `package.dawn:4: a link value names a library or a path; it cannot begin with '@', ...`. A manifest's values fold into the same module wide deduplicated list a file's do, in manifest order, after the runtime's own C sources, and a `@csource` path resolves against the directory of the manifest that declares it, so a dependency's C source is found wherever its checkout landed. One C source named twice, by a manifest and by a source file directive, deduplicates on the real path both spellings reach and compiles once.

Arities are fixed. `@package`, `@version`, `@dusk`, `@root`, `@link`, and `@csource` take one argument, `@require` takes three, and `@lock` takes four, with the count named on a miss, `@package takes 1 argument, got 0` and `@require takes 3 arguments (alias source ref), got 2`. `@package`, `@version`, `@dusk`, and `@root` are single valued, so a second one is `duplicate @package` rather than a silent override, and an unknown directive is `unknown directive '@nope'`, which is deliberate: a manifest written against a later release fails loudly here rather than building with half of what it asked for. The manifest and the lock do not share a directive set either, so `@lock belongs in dawn.lock, not package.dawn` and, the other way, `dawn.lock holds @lock lines only`.

### The Lock File

`dawn.lock` sits beside the manifest and is committed. It carries one `@lock` line per `@require`, in declaration order, the alias, the source as the manifest wrote it, the reference as the manifest wrote it, and the 40 hex commit the reference resolved to, which is checked as it is read, `@lock commit must be a 40 character git hash`.

```text
@lock maybe github.com/choice404/dusk-maybe v0.3.0 3f2ad4c1b90e7a5f6c2d8e14b7a03f95d6e1c2b8
```

`dawn get` writes the file when it is missing and rewrites the line whose reference changed; `dawn update` re-resolves a reference to whatever it names today. Nothing else moves a lock line, so a tag repointed under you changes the build only when you ask it to. The lock mirrors the manifest only through dawn: a `@require` deleted by hand leaves its `@lock` line standing, and a lock line still asks for its checkout, `dependency 'f' is not fetched; run dawn get`, so the run that clears the stale line is the same one that would have fetched it.

A `@require` with no matching `@lock` line stops a build before any source is read, in `dawn build` and in `dusk build` alike, `'maybe' is not locked; run dawn get`. The compiler has no way to resolve a reference itself, since it has no network, so an unlocked requirement has no answer other than the one that names the command that supplies it.

### Layout

Every dependency of the project lands in `dawn_modules/<alias>/` beside the manifest, a git checkout at the locked commit with the head detached, plus a one line stamp at `dawn_modules/<alias>/.dawn` holding the source, the reference, and the commit. The stamp is what lets a build tell a checkout that matches the lock from one that does not without running git: a directory that is not there is `dependency 'maybe' is not fetched; run dawn get`, and a stamp that disagrees with the lock is `dependency 'maybe' does not match dawn.lock; run dawn get`. A checkout that is present and stamped but has no root file to offer is `dependency 'util' has no root file; add @root to its package.dawn`. `dawn init` writes the directory into `.gitignore`, since the lock is what a repository carries and the checkouts are what the lock reproduces.

```text
myproject/
  package.dawn
  dawn.lock
  src/
    main.dusk
  dawn_modules/
    maybe/
      .dawn
      package.dawn
      src/maybe.dusk
```

The graph is flat. dawn reads each dependency's own `package.dawn` and resolves that package's `@require` lines into the same `dawn_modules`, so a dependency of a dependency is a sibling of it rather than nested underneath. Four rules settle what happens when two manifests ask for the same thing, or for different things under one name, and each refusal names both manifests that asked. A source and reference pair already resolved is reused, so a package two dependents share is fetched and checked out once. One alias naming two different sources is refused, `alias 'p' is required from 'github.com/a/p' by package.dawn and from 'github.com/b/p' by dawn_modules/util/package.dawn; one alias names one package`. One alias naming one source at two references resolves to the root manifest's pin when the root declares that requirement, which is how a project overrides what a dependency asked for, and is refused otherwise, with the fix in the message, `alias 'p' is required at 'v1.0.0' by dawn_modules/a/package.dawn and at 'v2.0.0' by dawn_modules/b/package.dawn; add a @require for it in package.dawn to settle the version`. One source and reference reached under two different aliases is refused too, `'github.com/a/p' at 'v1.0.0' is required under two aliases, 'p' by package.dawn and 'q' by dawn_modules/util/package.dawn; one package has one alias`, since one checkout cannot answer to two names. The alias namespace is one namespace across the whole graph, unchanged through 1.14.1, so a dependency's choice of alias is visible to the project resolving it.

### What a Dependency May Ask For

A dependency is confined to its own checkout. Its `@root` and each of its `@csource` paths normalize before they are used and must land under `dawn_modules/<alias>/`, so an absolute path and one that climbs out with `..` are both refused, `dependency 'greet' names a root outside its checkout; fix @root in its package.dawn` and `dependency 'greet' names a C source outside its checkout; fix @csource in its package.dawn`. Its `@link` may name a library and nothing else, `dependency 'greet' names a link path; a dependency may only link a library by name`, since a path in a dependency's link line would reach a file on your machine that the lock says nothing about. The root package's own `@csource` and `@link` keep the full reading [Linking and C Sources](#linking-and-c-sources) describes, path forms included: your own manifest is yours to write, and a dependency's is not.

A dependency's `package.dawn` and `dawn.lock` are read by the same grammar and their faults are reported at the file they are in, spelled the way every other path from a checkout is spelled, `dawn_modules/greet/package.dawn:3: expected a directive`. A dependency whose manifest does not read does not resolve, so an import through its alias earns that error rather than a vaguer one about a module that could not be found.

A dependency's own `@dusk` floor is checked when its alias is first reached, by the same reading the project's own floor gets, and a checkout asking for a compiler this is not stops there, `dawn_modules/greet/package.dawn: package.dawn asks for dusk 9.9, this is 1.14.1`, with nothing resolving through that dependency afterward. A package pins the language surface it was written against, so what sits in the checkout is source for a language this compiler does not speak and reading it as if it were this one's is the worse answer.

A dependency's own `@require` lines are checked against the lock that drove the resolution. The source and the reference a dependency asks for must be the ones the lock recorded for that alias, and a disagreement is `dependency 'util' of 'mid' does not match dawn.lock; run dawn get`, which is the case where a checkout moved underneath a lock that still describes what it used to ask for.

### Importing From a Package

An import through an alias is a dotted path like any other. The first segment is the alias a `@require` declared and the rest is a path under that package's `@root` directory, read by exactly the rules [Imports](#imports) states, so both the module form and the file plus leaf symbol form work through an alias the way they work locally.

```text
@require maybe github.com/choice404/dusk-maybe v0.3.0
```

```text
@import maybe.maybe             // module: call maybe.unwrap(x)
@import maybe.maybe.unwrap      // symbol: call unwrap(x)
@import maybe.unwrap            // symbol exported by the root file: call unwrap(x)
```

The third form is the short one a package's root file earns. An alias followed by one name reads that name as a symbol the dependency's `@root` exports, so a package that presents its surface from one file is imported without naming that file twice. It lives beside the `alias.file.symbol` form rather than replacing it, and a name the root file does not export is refused where it is written, `import 'greet.no_such' names 'no_such', but 'greet' exports no such symbol`.

An alias wins over a local file or directory of the same name. What an import means is fixed by the manifest, not by the shape of the tree the file happens to sit in, so adding a directory beside your source cannot quietly capture an import a `@require` already answers. An import whose first segment is an alias no `@require` declares is the ordinary unresolved import error.

Two names are reserved everywhere, with a manifest above the file or without one. An import whose first segment is `dawn_modules` is refused, `'dawn_modules.maybe.src.maybe' imports through dawn_modules; import a dependency through the alias its @require names`, since a checkout is reached through the alias that pinned it and a path into the directory would name a file the lock does not stand behind. And a local directory named `std` no longer shadows the standard library: it is `'std' is reserved for the standard library; rename the local directory` rather than a quiet answer to an `@import std.io`. The old behavior made the meaning of a stdlib import depend on the shape of the tree around the file, which is exactly the kind of resolution a project should not have to reason about.

### Exports Across Packages

Since 1.14.1 an export belongs to the package that declares it. Every name a dependency exports is renamed to `<name>__<alias>`, with the alias the requiring manifest declared, throughout that dependency's own files, and every use inside the package follows the rename, so a package goes on calling its own functions by their own names while the merged module carries one distinct symbol per package. The rename reaches the emitted symbol: a dependency's exported `parse` is `@parse__maybe` in the IR, which is what lets two packages that both export `parse` land in one module and link. An alias is manifest text, so the symbol a build emits stays a function of the lock rather than of the machine.

What a bare name means is decided by the file that writes it, and what one file may spell bare is a scope of four layers. Its own declarations. Every other file of the project, since the project is one package and its files reach each other's exports with no import between them, exactly as they did in 1.14.0. The standard library the project reached, which is every std module any file of the project imported, since the project is one scope. And the exports of each dependency the file's own `@import` reached, the module form and the leaf symbol form alike, a leaf import bringing the one symbol it named and not the rest of that package's surface. A dependency's file has the same shape with the project's layer taken out and its own std layer in place of the project's: its own package's exports, sibling files included and no import needed between them, the std modules that package's own files imported, and the exports of the dependencies it imports itself. A project name is not visible inside a package.

Where two layers answer one name, a package's own wins. A name any file of the project declares beats a dependency's export of that name, statically and everywhere, so adding a `@require` cannot change what a name in the project already means, and the rule is symmetric: a package's own export, a sibling file's included, beats any standard library name, so a package that names a function after one of its own is not answered by std inside its own files. What is left is the conflict between two scopes neither of which owns the file: an export of an imported package against a standard library name, on either side of the boundary. A std module only a dependency imported is in the program without the project ever having reached for it, and a std module only the project imported is in it without the dependency having reached for it, so neither answers a name an imported package also claims. A file spelling such a name is told about both and picks, and nothing is ever chosen for it silently.

The qualified call folds through the same rename. `alias.name(x)` becomes `name__alias` when `name` is one of that package's renamed exports, and stays the bare name when it is not, which is what keeps a qualified call reaching a function whose spelling the rename deliberately left alone: `cnum.cabi_tag()` reaches a dependency's `export "C"` function under the name the linker knows it by. Resolution follows the order a program reads in, so a `do` step's initializer is resolved before the binder that step introduces and `value <- value()` calls a dependency's `value` and binds the new name after it.

Six refusals fall out of the scope. Each is raised at the reference that spelled the name, and each names its fix.

- `'parse' is exported by both 'a' and 'b'; qualify it`, for a bare name two of this file's imports both export. The file asked for both, so the compiler picks neither. One package exporting the name through `export "C"`, whose spelling the rename leaves alone, and the other through an export the rename moved is the same refusal: two imports answer the name and the file has to say which.
- `'maybe_tag' is exported by package 'maybe'; import it`, for a bare name a package this file's own package requires exports and this file did not import.
- `'leaf_tag' is exported by package 'leaf', which this package does not require; add a @require for it, then import it`, the same shape where the package is only in the build because something else pulled it in, so there is a manifest line to write before there is an import to add.
- `'trim' is exported by package 'su' and declared by 'lib/std/string.dusk'; import one or qualify it`, for the case above, an imported package's export meeting a standard library name. The package that claims the name is the one named, and the file that declares the other is spelled out beside it. It is raised in a project file, where the std module came in with a dependency, and in a dependency's own file, where it came in with the project, and it never fires for a name the file's own package exports, since that one is already settled.
- `'app_helper' is declared by the project, not by this package; a package cannot reach it`, for a dependency spelling a name only the project declares. The project's declarations are physically in the program the dependency compiles into, and a package written without them cannot depend on them.
- `'util' names two modules; import the one this file means`, for a qualified prefix two of the program's imports gave two different meanings, written in a file that imported neither.

Inside a dependency's own file the three shapes read this way. Its own package's export, moved by the rename or fixed as an `export "C"`, against a standard library name of that spelling is settled by the package, statically and with no sentence raised. The package's own scope is the innermost one its files read, so a bare use inside that package names the package's export and never the standard library's, whatever the standard library also spells. Its own package's export against an imported package's export of that name is `'foo' is exported by both 'p' and 'q'; qualify it`, since a sibling file's claim and an import's stand on equal footing where neither is the file's own declaration. And an imported package's export against a standard library name is the `import one or qualify it` sentence above.

The remedy each of those names is a spelling that always resolves. A qualified call reaches through a collision from either side, `ca.foo()` for a package's `export "C"` function and `std.vector.vec_len(v)` for the standard library's, so a file with two claims on one bare name says which it means and builds.

One package cannot export one name twice. A package exporting `foo` as an ordinary export and again through `export "C"` puts two claims on one name inside a single scope, which no import and no qualification can tell apart, so it is refused at the second declaration, `'foo' is exported twice by package 'p', once as export "C"; a package exports a name once`.

One more is earned by a manifest rather than by a reference. The loader gives a file's own private names a suffix of the form `<file stem>_<number>`, and an alias spelled like one of those would make one symbol out of two declarations, so it is refused at the line that declared it, `package.dawn:4: alias 'json_1' collides with an internal name; choose another alias`, rather than left to surface as a duplicate definition inside someone else's file.

Five kinds of name keep their spelling, each because the rename would break what the name stands for. A function declared `export "C"` and every declaration in a `foreign` block name a C symbol the linker resolves, so the name in the object file is the contract and not the compiler's to decorate; within a package a file reaching its sibling's `export "C"` function gets that function, and `ca.foo()` reaches it through the alias. A struct field, a method, and an enum variant are reached through a value whose type already says which package it came from. An exported `bind` and `unit`, declared as `T.bind` or bare, are the shape `do` notation rewrites into and resolve by that spelling, so the pair a package exports keeps it. An unexported pair is untouched by any of this and keeps the per file renaming it has had since before 1.14.0, so one file's private `bind` is not another file's to use, `undefined name 'bind'`, exactly as it was, and two files each keeping a private pair of their own stay legal. And a builtin, `print`, `println`, `alloc`, `free`, and `hash` among them, along with every primitive type name, is never renamed, so a package exporting one is refused by the reservation rule that already governs the name rather than scoped into coexisting with it. A file's own unexported function may carry a builtin's name as it always could, since nothing outside that file ever spells it. Two packages colliding on one of these is refused the way every cross package collision was in 1.14.0, the loader naming both files, `'json_tag' is also exported by 'src/main.dusk'; two packages cannot export one name`.

Three limits are named here rather than implied. A diagnostic about a dependency's export may spell the name with its suffix, `parse__maybe`, where the message is built from the merged module's own name rather than from what the file wrote. The alias qualified form is call shaped: `alias.name(x)` reaches a function, while `alias.Type` in a type position and `alias.Enum.Variant` in a pattern are not spellings the parser takes, so a dependency's type, enum, and variant are reached by their bare names through an `@import` of the module or the symbol. And the sentences above are raised at identifier positions, an expression, a variant path like `Color.Red`, and the head of a struct literal among them; a type annotation carries no span the load pass can raise at, so a dependency's exported type spelled bare in a file that did not import it reaches the type pass and is reported there as an unknown type rather than with the sentence naming the package that exports it.

### Deterministic Builds

A fault location carries the path of the file it happened in, and that path is emitted into the program, so the path spelling is an input to the bytes a build produces. A dependency's files register under a manifest relative spelling, `dawn_modules/<alias>/<path>`, never the absolute path of the checkout, so two machines with the same `dawn.lock` emit identical IR for identical source however differently their home directories are laid out. The absolute path stays the key the loader deduplicates on, and only the display spelling is relative; the two are kept apart deliberately, since collapsing them would either break deduplication under a symlink or leak the checkout's location into the output. A display spelling is normalized before it is registered, a `./` prefix stripped among the other no ops, so two writings of one path cannot produce two different strings in the emitted program.

The root package's own files follow the same rule in the shape where the compiler chose the file: a command given no file argument spells its root manifest relative, `src/main.dusk`, whatever directory it ran in. A command given a file argument keeps the spelling the command line wrote, since that spelling is the user's and reproducing it is what a diagnostic pointing back at the command needs.

### Building From a Manifest

`dusk build`, `dusk run`, `dusk check`, and `dusk ir` each take the manifest's `@root` when no file argument is given, discovering the manifest from the working directory upward, and with a file argument they compile that file and discover the manifest from its directory upward. Neither a file nor a manifest is `dusk: this command needs a file argument, or a package.dawn to build`. In all four commands and in both shapes the compiler reads the manifest, the lock, and the checkouts, and reaches the network in neither: a missing checkout, a stamp that disagrees with the lock, and an unlocked requirement are each a named error telling you to run `dawn get`, not a fetch the compiler performs on its own.

### The Quoted Git Import

Removed in 1.15.1. Before 1.14.0 a dependency was named by a quoted git path at the import itself, `@import "github.com/user/repo/module"`, resolved against a global clone cache with no reference and no lock behind it. 1.14.0 refused the form inside a project holding a `package.dawn` and left it resolving outside one for a release; 1.15.0 carried it one release further, since removing a way to spell an import is a behavior change and that release made none. It resolves nowhere now.

An import whose value carries a `/` is refused wherever it is written, inside a project and outside one alike, `'example.com/user/repo/mod' is a url import; declare it with @require in package.dawn`. That is the sentence 1.14.0 already printed inside a project, and it is now the answer everywhere, since there is one way a dependency reaches the compiler and it is a `@require` in a manifest with a commit in the lock beside it. The loader no longer reads the `DAWN_CACHE` root at all, so no import resolves against a directory outside the project that no lock stands behind. dawn keeps its own use of that variable for the bare mirror cache a fetch clones out of, which is a fetch time optimization and never an import path; the two shared a name and were never the same mechanism.

A program on the old form moves in two steps, both of them ordinary: write a `@require` for the repository at the reference you want, and spell the import through the alias the require declared.

---

## Paradigm System

### Overview

Each source file declares which paradigms it uses with `@paradigm` directives. A file with no directive defaults to procedural. Directives unlock the builtins, syntax, and keywords associated with each paradigm. They do not affect which functions from other files can be called. Only builtins and syntax are gated within the current file.

### What Each Paradigm Unlocks

| Directive              | Unlocks                                                                                     |
| ---------------------- | ------------------------------------------------------------------------------------------- |
| `@paradigm functional` | map, filter, reduce, fold, foreach, do notation, `monad` keyword, pure function enforcement |
| `@paradigm procedural` | for, while, do while, `mut` variables                                                       |
| `@paradigm oop`        | interface, composition syntax                                                               |

Directives stack. The set of available builtins and syntax is the union of all declared paradigms.

```text
@paradigm functional
@paradigm procedural
```

This file can use functional builtins like map, filter, and reduce, and procedural constructs like for, while, and mutable state.

### Default Behavior

If no `@paradigm` directive is present, the file defaults to procedural.

### Cross File Rules

- Functions and types defined in any file are paradigm agnostic. They can be called or used from any other file regardless of paradigm directives.
- Gating is per file and covers builtins and syntax. A file without `@paradigm functional` cannot call `map` directly, but it can call a user defined function that internally uses `map`.
- The check is intra file and runs during semantic analysis. There is no link time paradigm check, since calls through user defined functions are never gated.

---

## Type System

### Primitive Types

| Type    | Size    | Description                        |
| ------- | ------- | ---------------------------------- |
| int8    | 1 byte  | signed 8 bit integer               |
| int16   | 2 bytes | signed 16 bit integer              |
| int32   | 4 bytes | signed 32 bit integer              |
| int64   | 8 bytes | signed 64 bit integer              |
| uint8   | 1 byte  | unsigned 8 bit integer             |
| uint16  | 2 bytes | unsigned 16 bit integer            |
| uint32  | 4 bytes | unsigned 32 bit integer            |
| uint64  | 8 bytes | unsigned 64 bit integer            |
| float32 | 4 bytes | 32 bit floating point              |
| float64 | 8 bytes | 64 bit floating point              |
| bool    | 1 byte  | true or false                      |
| char    | 1 byte  | single ASCII character             |
| rune    | 4 bytes | a Unicode scalar value             |
| string  | one ptr | built in string type (see Strings) |
| error   | builtin | built in error type (see Errors)   |

#### Unsigned widths

Added in 1.13.0, after the four names spent the bootstrap reserved. `uint8`, `uint16`, `uint32`, and `uint64` hold a nonnegative value of their width, and the suffixes `u8`, `u16`, `u32`, and `u64` pin a literal to one without an annotation, the way `i8` through `i64` already do for the signed widths. Arithmetic wraps at the width exactly as signed arithmetic already wraps, so an unsigned type adds no new trap and no new fault.

An unsigned type is a distinct type, not a signed one wearing a flag. `uint32` and `int32` both ride an LLVM `i32` and still never mix, never compare, and never assign across each other, and a generic instantiated at an unsigned width is its own instantiation with its own emitted body, distinct from the signed one of the same width. Everything sign sensitive follows the type: division and remainder take their unsigned form, `>>` shifts a zero into the top bit rather than copying the sign bit down, the four ordered comparisons read the top bit as magnitude rather than as a sign, widening zero extends, an unsigned value crossing to a float goes by its magnitude, printing writes unsigned decimal, and `hash` widens by zero extension. Addition, subtraction, multiplication, the bitwise trio, `<<`, and equality are the same instruction under either signedness and answer the same for the same bits.

```text
count: uint32 = 4000000000            // no signed 32 bit width holds this
tag := 7u8                            // a uint8, pinned by the suffix
top := 18446744073709551615u64        // the top of uint64, written directly
mask: uint16 = 0u16 - 1u16            // wraps to 65535, the same wrap a signed width takes
```

An unsuffixed integer literal is read as an `int64`, so a bare decimal above `9223372036854775807` is `invalid integer literal`. A `u` suffixed literal names a bit pattern rather than a signed magnitude and ranges against the unsigned top instead, which is what lets `18446744073709551615u64` be written at all; above `2^64 - 1` the reject stands whatever the suffix says. A suffixed literal too wide for the type it lands in meets the ordinary fit rule and names the value it read, so `w: uint32 = 18446744073709551615u32` is `literal 18446744073709551615 does not fit in uint32`.

Unary minus takes a signed integer or a float. Negating an unsigned value would wrap to the top of its range rather than going below zero, which is almost always a width bug, so it is rejected at check, `cannot negate uint32; an unsigned value has no negation, cast to a signed width first`. Write the cast when the wrap really is the intent.

An unsigned value crosses the foreign boundary as the same LLVM `i<w>` the signed width of that size crosses as, so a `foreign` declaration may name one as a parameter or a return type. The generated C header a `dusk build --lib` writes spells it `uint<w>_t`, since the header is what a C caller compiles against and `int<w>_t` there would make the C side read a large unsigned value as negative.

### Type Inference

Compile time inference uses the `:=` operator. The compiler infers the type from the right hand side. There is no runtime type resolution.

```text
x := 5          // inferred as int64 (default integer type)
y := 3.14       // inferred as float64 (default float type)
z := true       // inferred as bool
```

Explicit type annotation is always available.

```text
x: int32 = 5
```

Inference uses these defaults.

- Integer literals become `int64`.
- Float literals become `float64`.
- For other types such as `float32`, use a literal suffix or an annotation.
- An array literal's unsuffixed elements default the same way when the binding fixes its type, so `xs := [1, 2, 3]` is an `int64[3]` and `fs := [1.5, 2.5]` a `float64[2]`, nested arrays included. Its slice is an `int64[]` and each element an `int64`, so `xs[0..3]` passed where an `int8[]` or a `char[]` is wanted, `n: int32 = xs[0]`, a store of an `int32` into an element, and the whole array passed or returned as an `int32[3]` are each refused like any other mismatch; annotate the binding, `xs: int32[3] = [1, 2, 3]`, for a narrower element.

Numeric widths never mix silently, and neither does signedness. Arithmetic, comparison, assignment, and argument passing take operands of one width and one signedness, so an `int32` next to an `int64` is a compile error rather than a truncation, and an `int32` next to a `uint32` is a compile error rather than a reinterpretation. The diagnostic names which of the two rules broke: a width disagreement ends `; match the widths`, as in `arithmetic mixes int32 and int64; match the widths`, and a signedness disagreement at one width ends `; cast to one signedness`, as in `arithmetic mixes int32 and uint32; cast to one signedness`. Both tails carry across every operator family that takes two integers, so a comparison, a bitwise operator, a shift, and `**` each report the same way, `comparison mixes uint32 and int32; cast to one signedness`, `'&' mixes uint32 and int32; cast to one signedness`, `'**' mixes uint32 and int32; cast to one signedness`. The conversion between two signednesses is an explicit cast and nothing else. An element read through a pointer, `p[i]` over a `*raw T` or a managed `*T`, has the pointee's type and answers to these rules as a binding of `T` does, so `r[0] + n` over a `*raw int32` and an `int64` is refused, `arithmetic mixes int32 and int64; match the widths`, rather than truncating `n`, and a `char` read through a `*raw char` takes no arithmetic, bitwise, or shift operator, as a `char` binding takes none: `p[0] ^ q[0]` is refused, `bitwise operators need integer operands`, and widening each operand, `int64(p[0]) ^ int64(q[0])`, is the spelling.

A bare literal adapts to the width and the signedness beside it, so `5u32 + 1` is a `uint32` and the unsuffixed operand never drags the result back to a signed twin of the same width. A literal that cannot fit its annotated type is rejected, a signed width taking the range `[-2^(w-1), 2^(w-1)-1]` and an unsigned width taking `[0, 2^w - 1]`: `x: int8 = 300` is `literal 300 does not fit in 8 bits`, and `x: uint8 = 256` is `literal 256 does not fit in uint8`, the unsigned form naming the type rather than a bit count since the bit count alone would read as though the bit pattern were the question. A negative literal has no unsigned value at any width and is refused outright, `counter: uint32 = -1` giving `literal -1 does not fit in uint32; an unsigned type holds no negative value, cast if the wrap is meant`. The rule follows the type into every position a literal adapts into: an annotated binding, an assignment or a compound assignment, a call argument, a return, a struct literal field, an enum constructor payload, an array or slice literal element at any nesting depth, a tuple literal member against an annotation or a return, a destructured binder, the tail of a `match` arm, a bare operand beside an unsigned value, so `-1 + u` is refused where `u` is a `uint32`, and a `collector<T>` mint.

Since 1.13.2 the same range judges a constant an expression of bare literals folds to. Codegen computes such an expression at `int64` and truncates the result into the target, so the folded value is exactly the value the target width has to hold, and ranging it asks precisely whether that store would truncate. `x: uint8 = 128 + 128` is `constant 256 does not fit in uint8` exactly as the written `256` is, `y: int8 = 100 + 100` is `constant 200 does not fit in 8 bits`, `m: uint64 = 0 - 1` is `constant -1 does not fit in uint64; an unsigned type holds no negative value, cast if the wrap is meant`, and the rule follows the fold into every position above, so a call argument written `take(2 * 200)` against a `uint8` parameter is `constant 400 does not fit in uint8`. The noun is the only difference from the written form's message, `constant` for a value computed rather than typed, and the caret covers the whole expression, since no single literal in it is the one that did not fit. The fold reads `+`, `-`, `*`, `/`, `%`, and unary minus over bare literals and nothing else. A suffixed operand stops it, so `0u64 - 1u64` computes in its own width, where wrapping to the top of the range is the deliberate spelling of that value, and stays legal; a cast stops it the same way, so `uint8(0) - uint8(1)` is the explicit wrap; a name and a call stop it because neither carries a value the pass knows. A fold that leaves `int64`'s own range is judged apart from the ordinary fit: a `uint64` holds every `int64` bit pattern and the store keeps the bits the fold computed, so `a: uint64 = 9223372036854775807 + 1` is `9223372036854775808` and is accepted, while a target that cannot hold the result is refused, `constant expression overflows int64 and does not fit in uint8; cast if the wrap is meant`, naming the target and the cast rather than a value, since what the fold holds after an overflow is a wrapped pattern and not the number anyone wrote. A fold that never overflowed and simply names a negative is refused at `uint64` as it is at every other unsigned width, so `0 - 1` stays `constant -1 does not fit in uint64; an unsigned type holds no negative value, cast if the wrap is meant`. A shift, the bitwise operators, and `**` are never folded, since a mask written as a shift is the ordinary way to name a value at the top of a width. The two shapes with no `int64` answer, a zero divisor and the one signed overflow of `int64`'s low value over `-1`, are left unfolded and stay with the runtime, which is where codegen already leaves them.

Literal suffixes select a non default type without an annotation. The `i` spellings name a signed width, the `u` spellings an unsigned one, and `f32` or `f64` a float.

```text
a := 3.14f32    // float32
b := 5i8        // int8
c := 200i16     // int16
d := 200u8      // uint8, a value no int8 holds
e := 5u64       // uint64
```

### Strings

A string is a read only view of bytes that carries its length: a data pointer and a byte count, two machine words, so `sizeof(string)` is `16` and a struct, tuple, enum payload, array element, frame slot, closure environment, channel element, or future value holding a string sets aside sixteen bytes for it. String literals do not heap allocate, since the literal bytes live in static storage, and a literal's length is the byte count it decodes to.

```text
s: string = "hello"   // the static bytes and their length, 5
```

- A string value is immutable. Indexing a string, `s[i]`, is a read and stays legal; an index assignment, `s[i] = c`, is rejected at check, `a string is immutable; build a new one with a StringBuilder`, since the bytes live in read only storage. The growable `StringBuilder` in `std.string`, added in 0.2.0, builds and concatenates strings on the heap.
- A string's length is part of the value. `==`, `!=`, `hash`, `+`, printing, an f-string, `for c in s`, an index, and a range read it, so none of them scans the bytes for a NUL, and a NUL inside the length is one of the string's bytes like any other. A string the dusk heap or the program image holds keeps a NUL just past its length, so its bytes stay a valid C string when they hold no NUL of their own.
- `s.len` is that length, an `int64` byte count read off the value with no walk, so a multibyte character counts each of its bytes, a NUL inside counts as one, and the zero string's is `0`. It reads off any string, a place or a value: a local, a parameter, a field, `(*p).name.len`, an element, a call's result, `substring(t, 0, 3).len`, a concatenation, `(a + b).len`, and an f-string. `len` is a string's one field. A read of any other name is refused, `string has no field 'size'; a string has one field, len`, and a store to it is refused, `a string's len is read only; str_view(s, lo, hi) is a string over part of it`, since the count belongs to the bytes. A string has no methods but the built in `ignore()` discard every value takes, so another method call on one is refused at check, pointing at the field access it calls, `t.len()` with `string has no methods; len is a field, read it as .len with no parentheses` and `t.size()` with `string has no method 'size'; its length is the field .len, and std.string has the helpers`.
- `std.string`'s helpers, `str_len` among them, still walk a string to its first NUL in this release, so on a string with a NUL inside it `str_len` answers the offset of that NUL while the operators above use the whole length. So do the helpers that build through `sb_push`, and `std.io`'s `write_string` and a `string_reader` read with `read_to_end`; an error's `message` reads its whole length. On every string with no NUL inside, which is every string a program reads from text, the two agree.
- The `cstr` builtin makes a string over a NUL terminated `*raw char`, `*raw uint8`, or `*raw int8` buffer, measuring it once with one scan at the call. The string keeps that length: bytes written into the buffer afterwards do not grow it, so an index past the length it was made with faults even when the buffer now holds more. `cstr` of a null pointer is the zero string.
- Printing a string writes exactly the bytes its length covers. The literal text of a format string around its holes, `println("a\u{0}b {}", 7)`, and the literal text of an f-string are user text the same way, so an escaped NUL in either is written or kept: that `println` writes `a`, a NUL, `b`, a space, and `7` before its newline, and `f"a\u{0}b{n}"` with `n` at `7` holds four bytes.
- The zero string, a null data pointer and a length of 0, is the string `zero()` gives. It indexes, prints, compares, hashes, concatenates, iterates, and slices as the empty string.
- A string is not a raw pointer, so `ptr_add` refuses one at check, `ptr_add takes a raw pointer; for part of a string use str_view(s, lo, hi), for its bytes str_ptr(s)`. Its result would start in the middle of the string's block, and a `free` of it would free the middle of a block. `ptr_add` steps a `*raw T` or a `*void`.
- A string never crosses to C by value: a foreign function cannot take or return one, and an `export "C"` function cannot either. `cbuf(s)` copies a string into a fresh NUL terminated `*raw char` for a call, `cptr(s)` hands C an owned or static string's own bytes with no copy, and `str_ptr(s)` with `s.len` hands it any string's bytes as a pointer and a count; see [The string builtins](#the-string-builtins). A struct a `*raw` pointer hands to C keeps its string field as the string itself, so C reads it as `struct { const char *p; int64_t n; }`, sixteen bytes, and the fields after it sit past both words.
- A raw pointer to a string is not C's `char **`: each element is a data pointer and a byte count, sixteen bytes, where C writes and reads eight. A foreign or `export "C"` signature that takes or returns a `*raw string`, through any number of raw pointer layers, a callback's parameter or return in a foreign signature, a field of a struct passed to C by value, and an argument past a variadic foreign function's fixed parameters are refused at check, `foreign function 'strtol' uses a raw pointer to a string; its elements are each a data pointer and a byte count, not C's char *; C's char ** is *raw *raw char, and cstr(p[i]) reads one element`. A raw pointer to an array or a slice of strings is refused the same way in each of those places, `*raw string[1]` and `*raw *raw string[2]` among them, since C reads `char *(*)[1]` as the same memory as `char **`. A raw pointer to a struct is not judged by its fields: `*raw S` and `*raw S[2]` where `S` holds a string still cross, since C reads the struct's own layout, two words for the string field, as the bullet above says. C's `char **` is `*raw *raw char`, an out parameter like `strtol`'s end pointer or a table of C strings, and `cstr(p[i])` reads one element into a string. A `*raw string` handed to C through a `*void` parameter, or converted from another raw pointer inside dusk and handed to C as that pointer, is past what the checker sees; such a program has to spell the C side `*raw *raw char` itself.

An index into a string is held to the string's length. `s[i]` with `i` from `0` below the length reads byte `i`, and `s[n]` at the length itself reads `0` without reading any memory, since `while s[i] != 0` is how a string is walked to its end and a view's bytes may end exactly at its length. Any other index, a negative one among them, aborts with `fatal: index out of bounds at path:line`. The zero string's index `0` reads `0` and its index `1` faults. A byte past an embedded NUL is inside the length, so `s := "ab\u{0}cd"` followed by `s[3]` reads the `c`. The check is a compare against the length the string carries, inline, with no runtime call. An index through a `*raw char` or a managed `*char` is pointer arithmetic over a buffer with no length and is not checked. That is the layer a buffer holding NUL bytes is read through, the way `std.net.http` carries a body as a `*raw char` beside its `body_len`.

```text
s := substring("abcdef", 0, 3)
println(int64(s[3]))     // 0, the index at the length
println(int64(s[200]))   // fatal: index out of bounds at x.dusk:3
buf: *raw char = alloc_bytes(16)
println(int64(buf[15]))  // a raw buffer has no length, so this is not checked
```

A string and a `*raw char` lower to different types, so whether an index is checked is decided by the base's type alone. Through 2.0.0-alpha.1 the two lowered to the same pointer, the check measured a string up to its first NUL and remembered the measurement, and an index whose base the type pass left unresolved stopped the build, `an index over a char pointer was left unclassified at path:line; annotate the base`. No index is refused that way now, and none is measured.

Added in 1.2.0: `==` and `!=` compare two strings by content, not by the pointer each one happens to hold: two strings are equal when their lengths are equal and their bytes match, so a string never equals its own prefix and the compare reads no byte past the shorter one. The zero string, an error's empty `message` among them, reads as the empty string rather than crashing. `<`, `<=`, `>`, and `>=` between two strings reject, since a string carries no ordering; see [Comparison](#comparison). `+` and `+=` concatenate: `a + b` allocates a fresh heap string holding both operands' bytes back to back with one NUL at the end, the same allocation `substring` already returns, so the result frees with an ordinary `free` and a `mut string` grows across repeated `+=` calls. `+` is the only arithmetic operator a string accepts; mixing a string with a non string operand on either side of any operator is still a type mismatch.

```text
a := "hi" + "!"          // a fresh heap string, "hi!"
mut s: string = "x"
s += "y"                 // s is now "xy", a fresh heap string
free(a)
free(s)
println("ab" == "ab")    // true, by content, not by address
println("ab" < "cd")     // rejected: strings compare with == and != only
```

A string's representation never changed to add Unicode support. It is a byte view, UTF-8 by convention rather than by any different layout. `s[i]` reads one byte, exactly as it always has, not one character and not one scalar. Iterating scalar by scalar is a decoding walk over that byte view, not an indexing operation: `std.unicode`'s `decode_rune(s, i)` reads the bytes starting at `i` and returns the decoded scalar paired with its width in bytes, so a caller steps forward by the width it gets back.

```text
mut i: int64 = 0
while s[i] != 0 {
    r, w := decode_rune(s, i)
    // r is the scalar at this position, w is how many bytes it took
    i = i + w
}
```

A string literal is checked at compile time and rejected if it is not valid UTF-8, `string literal is not valid UTF-8`; a source file with a malformed byte sequence inside a string literal no longer compiles silently with the bad bytes replaced.

A string literal also initializes a `char[N]` directly, in `let` and assignment position, when its byte length is exactly `N`.

```text
s: char[5] = "Hello"   // ok, 5 bytes into a 5 element array, no NUL, no padding
mut m: char[3] = "abc"
m = "xyz"              // reassignment through the same rule
m[0] = 'q'             // an element write after the copy is an ordinary place store
```

No NUL is appended and no padding happens; the array holds exactly the literal's bytes. A byte count that does not match `N` is rejected and names both counts, `the string literal has 6 byte(s); the annotation says char[5]`. Only a literal converts this way; a `string` typed value never does, since the rule reads the literal's own bytes at the site that holds the expression rather than living in the general type compatibility relation, so the conversion cannot be laundered through a binding: `t := "x"; s: char[1] = t` is `'s' has a type annotation that does not match its value`. The conversion applies at a `let` binding and an assignment, a struct field or an index place among them, and nowhere else; a call argument, a return, a struct literal field, and a tuple member all keep the ordinary type mismatch a `string` and a `char[N]` otherwise have. An embedded `\u{0}` inside the literal is an ordinary byte the array keeps; the same escape inside a plain `string` literal is likewise an ordinary byte, counted in the string's length, printed, compared, and indexed like any other, while `std.string`'s helpers, `str_len` among them, still stop at the first zero in this release.

A `char`, a `char[N]`, and a `char[]` print as the text they are, not as numbers. `print`, `println`, and `printerr` write a `char`'s single byte, a `char[N]`'s `N` bytes, or a `char[]`'s bytes straight to the stream, exactly as given, so `s := "hi"; println(s[0])` prints `h` and a `char[5]` holding `['H','e','l','l','o']` prints `Hello`. A format hole, `{}`, prints the same way when the value behind it is one of these three types. The bytes are written whole, not scanned for a NUL and not decoded, so an embedded NUL prints through and a multibyte UTF-8 sequence prints its glyph intact rather than one raw byte's worth of garbled text. Reading the numeric value behind a `char` is one annotated binding away, `b: int64 = c`, unchanged from before. `rune` does not follow this rule; see [Runes and Unicode](#runes-and-unicode) for why `println(rune)` still prints a codepoint number. The `{}` format hole and the interpolation hole [Interpolated Strings](#interpolated-strings) describes share one printable set and one rendering, so a value prints the same bytes whichever writes it.

A `bool` prints as `true` or `false`. `print`, `println`, and `printerr` write the word, and a `{}` format hole and an interpolation hole write the same bytes, so `println(x > 0)` prints `true` where it printed `1` before 1.13.3. The words are what the value means, and a program that reads its own printed output reads them now.

A brace a `println` format string produces through a Unicode escape is a literal brace, distinct from a placeholder brace typed directly. `\u{7b}` and `\u{7d}` name the codepoints for `{` and `}`, so each decodes to one literal brace the format scan writes straight through rather than reading as a placeholder or a doubled brace: `println("A\u{7b}B")` prints `A{B`, `println("\u{7b}\u{7b}")` prints two braces with no fold to one, and a real placeholder still expands between escaped braces, so `println("val=\u{7b}{}\u{7d}", 5)` prints `val={5}`. A brace typed directly still carries its format meaning, `{}` a placeholder and `{{` a doubled literal brace, so only the escape spelling names a literal brace unambiguously. This matches the interpolated string rule, where a chunk's escapes decode before its braces are read, and it distinguishes a brace that is text from a brace that is syntax rather than folding or misreading the two together.

### The string builtins

Six builtins, added in 2.0.0, move between a string and the raw bytes under it. Each is always available, gated behind no paradigm, and a reserved name, so `func str_view` is refused, `'str_view' is a builtin; a function cannot take its name`, and so is a function a `foreign` block declares under one, `'str_view' is a builtin; a foreign function cannot take its name`; see [Functions](#functions).

| Builtin       | Signature                                           | Result                                                                    |
| ------------- | --------------------------------------------------- | ------------------------------------------------------------------------- |
| cptr          | cptr(s: string) -> \*raw char                       | the string's own bytes as a C string, no copy; the zero string gives `""` |
| str_ptr       | str_ptr(s: string) -> \*raw char                    | the address of the string's first byte, no NUL promise                    |
| str_view      | str_view(s: string, lo: int64, hi: int64) -> string | a borrowed view of bytes `lo` up to `hi`, no allocation                   |
| str_from_raw  | str_from_raw(p: \*raw char, n: int64) -> string     | a borrowed view of the `n` bytes at `p`, no copy                          |
| str_copy_from | str_copy_from(p: \*raw char, n: int64) -> string    | a fresh copy of the `n` bytes at `p` with a NUL after them                |
| str_adopt     | str_adopt(p: \*raw char, n: int64) -> string        | the caller's own string over the buffer at `p`, no copy                   |

`str_view(s, lo, hi)` clamps both offsets as `substring` does: a negative `lo` or `hi` is `0`, a `hi` past the length is the length, and a `lo` past `hi` makes an empty view, so a view is never a fault. An offset may be any integer type, and one written unsigned is never negative, so a `uint64` past 2^63 is an offset past the length. `str_from_raw` and `str_copy_from` take a `*raw char` or a `*raw uint8`, and `str_adopt` a `*raw char`. A count that names no bytes faults by name at the call, before any string is made: a negative count, `fatal: a string length cannot be negative, got -3 at path:line`, a count written unsigned at or past 2^63, `fatal: a string length cannot exceed 9223372036854775807, got 18446744073709551615 at path:line`, and a count above 0 at a null pointer, `fatal: a null pointer holds no bytes, got a length of 3 at path:line`. A count of 0 at a null pointer is the zero string. `str_from_raw` trusts that the `n` bytes are there, the honor system `cstr` already keeps.

`cptr(s)` is the zero copy way to hand C a string. An owned or static string keeps a NUL just past its length, so its data pointer is already a C string unless a NUL sits inside it; `cptr` checks for one with a single scan and faults by name when it finds one, `fatal: string holds a NUL byte at offset 5; a C string cannot carry it at path:line`. The zero string has no bytes, and `cptr` of it hands C a pointer to a static empty C string, never null. A borrowed string may end anywhere, with no NUL after it, so `cptr` of a parameter, a lambda literal's string parameter or a binding made from one, a view, an `sb_cstr` result, a `ref` binding, or any value the borrow verdict joins over, an `if` used as a value with a view in a branch or a `mut` binding assigned one, is refused at check, `a string view may not end in a NUL; cbuf(s) copies it into a C string`. A string read out of a field, an array element, a dereference, a channel, or an error's message carries no borrow record, so `cptr` of it passes the check and is the honor system: the program keeps a NUL after such a string's bytes, or hands C `cbuf(s)`, a copy that always ends in one. `str_ptr(s)` makes no such promise and takes any string: it names the first byte, null for the zero string, and `s.len` is the count, the way a view crosses to a C function that takes a pointer and a length.

`str_adopt(p, n)` makes no block of its own: the string owns the buffer at `p`, which `alloc_bytes(n + 1)` made, and a `free` of the string releases it. The buffer must hold a NUL at byte `n`. That is the honor system in a plain build; a build with `--sanitize=address` reads the byte at the call, so a letter there faults by name, `fatal: str_adopt takes a buffer with a NUL after its 3 bytes at path:line`, and a buffer too short to hold it is a sanitizer report from inside the check.

The result of `str_view` or `str_from_raw` is a borrow by definition, so a `free` of it is refused, `cannot free a borrowed string; only its owner frees it`, and so is a `move`. A function that may return one returns a borrow, whatever the view is of, its parameter, a local, a temporary, or a local buffer, through any number of wrappers that hand its result back, called directly or through a function value the checker ties to it, whichever of them is declared first, and an `owning func` alike: after `func mid(s: string) -> string { return str_view(s, 1, 3) }`, `v := mid(t)` followed by `free(v)` is refused with the string sentence, and so is `free(mid(t))`, and `cptr(mid(t))` is refused as `cptr` of a view is. A binding's initializer is judged before the binding enters scope, so a binder spelled like the function it calls, `mid := mid(t)`, borrows as `v := mid(t)` does, and so does one spelled like an argument or a function value its initializer hands on. A destructure judges every member before any of its binders takes a record, so `x, y := (fresh(), x)` hands `y` what the outer `x` holds. A view of a local is a borrow too, though nothing the caller holds owns its bytes: after `func tail(pool: *Vector<string>) -> string`, which pushes a fresh `line` onto `pool` and returns `str_view(line, 8, 13)`, `free(tail(pool))` is refused, where the free would release the middle of a block `pool` still holds. The borrow joins over an `if` used as a value, a ternary, a `match` used as a value, a tuple literal member, a lambda literal bound once, and a `mut` reassignment, as any borrowed string's does; see [Ownership, Borrows, and Freeing a Tree](#ownership-borrows-and-freeing-a-tree). A function value that may return a view carries it through what calls it: a local bound once to a lambda literal, inside the function that binds it and at every caller of that function, a lambda literal that returns a view it captured, a call of a captured lambda or function value that returns one, or an owning function's view, `fold` and `reduce` over a lambda literal, a local bound to one, or a named function, the value `reduce` hands back with its error taking the pointer sentence while the binder's type is still open, and a function that calls a function value it is handed and returns the result. A lambda literal's captures are judged where it is written, since a capture is a copy the literal takes when it is made: a name that is a module function there stays that function whatever a later binding is named, a captured local is judged by what it holds there, and a chain of captured lambdas too deep to follow is taken to return a view. `fold` and `reduce` over a function the checker cannot see, one read out of a field, an array element, or a call's result, or a local it cannot tie to one lambda literal or one named function, take what it returns to be a view, whatever function it holds, and a refused `free` names where the function came from, `cannot free this string; fold calls a function read out of a field, which may return a view; hand fold the named function instead`. A lambda literal that captures a view and returns fresh text made from it, a concatenation, an f-string, or a `substring`, returns the caller's own string, and a view's `.len` is a count that carries nothing of the view. A callee that stores a view it made through a pointer it is handed, into a field of the struct it points at, through a `*string` cell, or into `self`, leaves the view in the caller's memory, and a read of it back through the binding passed, or through another binding of the caller that names the same memory, is a borrow: after `func set_head(p: *Rec, s: string)` stores `str_view(s, 0, 5)` into `(*p).name`, a function that calls it on a block it allocated and returns `(*r).name` returns a borrow, through a function, a method, and a lambda bound once to a local alike. The mark lands on the binding the caller passes and on every binding of the caller that names the same memory, a `ref` alias, the pointer a struct literal, a struct local, an array, or another block holds, and the block behind an interface value. It is per binding, not per field, so after such a call a read of another field through the same binding is refused too, and so is a fresh copy stored over the view and read back. A callee is walked for such a store when a view builtin is reachable from its body and it is handed a pointer, a slice, an interface value, a function value, or a value that reaches a managed pointer. A method called on a receiver the walk cannot type may be any method of its name, so its result is a view when one of them may return one and it leaves the stores any of them makes, while a `for` binder over an array, a slice, a vector, or a map and a payload binder take the type of what they bind, and a binding annotated with its type resolves the method too. The mark reaches only what can hold a string by value, so a payload binder of a call's result that is a pointer, `Some(t)` over a `Maybe<*Tok>` whose token's text is a view, is the caller's own block to free, while a string payload is a borrow and its free takes the string sentence.

The rest is the honor system a `ptr_add` result keeps, and passes the check: a view stored into a field, an array element, or a container element and freed from there; a field or an element of a call's result, `free(packet(t).text)` or `free(rows(t)[0])`; a string a callee stores through a pointer it is handed when no view builtin is reachable from its body, its own parameter or an `sb_cstr` result of one, read back by the caller, so a view the caller made and handed to a helper that makes none and stores it, `keep(r, str_view(line, 3, 9))` over a `keep` that stores its string through `r`, is not seen; a stored view read back through what a call returns, a container read such as `vec_get`, the array a slice handed to the callee views, or the element a builtin's callback stored into; a store a callee makes through a named function it is handed as a value, `run_setter(fill, r)`, or of what a function value it is handed returns; the result of an `await` or of `async_run`, and a view received from a channel; a member destructured out of a binding of a call's tuple result, `pair := cut(t)` and then `a, b := pair`; and a call through a function value the checker cannot tie to one lambda literal or one named function, called directly, `(*r).step("", t)`, or handed to a function the program writes. `str_copy_from(str_ptr(v), v.len)` makes a view the caller's own.

```text
t := substring("hello world", 0, 11)
v := str_view(t, 6, 11)            // "world", no allocation
println(v.len)                     // 5
w := str_copy_from(str_ptr(v), v.len)
free(w)                            // the copy is the caller's own
free(v)                            // rejected: v is a borrow of t
puts(cptr(t))                      // t's own bytes, no copy
puts(cptr(v))                      // rejected: a view may not end in a NUL
```

### Interpolated Strings

Added in 1.11.1, an interpolated string is a `string` valued expression written with an `f` prefix on the opening quote, `f"total: {n}"`, following the `r'...'` rune prefix precedent. It renders each hole inline and produces an ordinary heap `string`, the same allocation class `+` and `substring` return, so the result frees with an ordinary `free` and feeds the string `+` operator directly.

A chunk is the literal text between holes and reads exactly like a plain string literal: the same escapes decode, `\n`, `\t`, and `\u{...}` among them, and a doubled brace is a literal brace, `{{` cooking to `{` and `}}` to `}`. A hole is `{` an expression `}`, and that expression is an ordinary expression of any shape, a call, a field chain, an index, arithmetic, a struct literal, or a nested plain string literal whose own braces the lexer balances so the hole closes at the matching brace rather than the first one. Holes may sit adjacent, `f"{a}{b}"`, and a chunk may be empty, so a leading, trailing, or between-holes empty chunk renders nothing. A holeless `f"abc"` is still an interpolated string, a single cooked chunk with no hole; it produces a fresh heap `string` like any f-string and stays a value rather than a format string, so its doubled braces cook the same way and `println(f"{{}}")` prints a literal `{}`.

```text
n: int64 = 5
s: string = "hi"
msg := f"n={n} s={s} and a literal {{brace}}"   // "n=5 s=hi and a literal {brace}"
free(msg)
```

A hole's value is written with the same printable set a `println` argument takes: an integer of any width, signed or unsigned, a float, a `bool`, a `char`, a `char[N]`, a `char[]`, a `rune`, a `string`, an `error`, and a struct with a `Display` `toString`. The rendered bytes are byte-identical to what `println("{}", v)` writes for the same value, minus the newline, for every one of these types, a struct rendered through the same `toString` path. A value with no printable form is rejected at the hole with the same diagnostic the format hole gives: an enum is `cannot print the enum '<name>'; match on it and print its parts`, a managed or raw pointer is `cannot print a pointer; dereference it or print its fields`, and a `void` value is `cannot print a void value`, so `f"c={c}"` over an enum, `f"p={p}"` over a pointer, and `f"x={nothing()}"` over a void call each fail at check.

An interpolated string is not a format string. It carries no `{}` placeholder and no trailing argument list; every brace pair either doubles to a literal brace or holds an expression. As a `println` argument, `println(f"x{n}")`, it is one already-rendered string value passed down the ordinary value path, not a format string the call expands, so `println` never scans it for holes.

An interpolated string is rejected at five points, each with a named diagnostic. An empty hole has no expression to write and is refused at parse, `an interpolation hole needs an expression; '{}' is the format placeholder for println, an f-string writes the expression inline`, which distinguishes it from the `{}` a format string uses. A second interpolated string inside a hole is refused at lex, `an interpolated string cannot nest inside another; bind the inner one first`, so a nested `f"..."` binds to a name first. A bare closing brace in a chunk is refused at lex, `unmatched '}' in an interpolated string; write '}}' for a literal brace`, stricter than the format language, which passes a lone `}` through, a deliberate asymmetry that keeps a stray brace from reading as text. An interpolated string with no closing quote is `unterminated string literal`, the same reject a plain string gives. And an `await` inside a hole is refused where every mid-expression `await` is, `'await' cannot appear mid-expression; give the awaited value a name, as in v, e := await f`, since a hole is an ordinary expression and `await` is legal only in statement position; bind the awaited value first.

### Runes and Unicode

`rune` is a 4 byte primitive holding one Unicode scalar value, the codepoint alone with no encoding attached. Where `char` is one byte and stands for a single ASCII byte in a string, `rune` is wide enough to name any character in Unicode, `中`, `😀`, or an ASCII letter alike.

A rune literal is written `r'...'`: `r'a'`, `r'中'`, or with an escape, `r'\u{1F600}'`. Every ordinary char escape works inside one, and `\u{...}` besides.

`rune` and `int` interconvert both ways under the same rule a `char` and an `int` already follow: a rune assigns to or from any integer width, with a wide integer silently truncating the way it does for `char`. `rune` and `char` do not mix in either direction, a byte and a scalar are different things even though both eventually ride an integer register: assigning a `char` to a `rune`, or a `rune` to a `char`, is `type annotation that does not match its value` at the annotation and `argument N has the wrong type` at a call. The conversion between a `char` or a `rune` and an integer moves one value: a binding, an argument, a return, a store, and each member of a tuple, which converts member by member. It does not reach inside a type that is read in place, so a `char[]` is not an `int64[]`, a `char[4]` is not an `int64[4]`, a `*char` is not a `*int64`, a `rune[][]` is not an `int16[][]`, and a `() -> char` is not a `() -> int64`, since the elements, the pointee, and the function's result keep the width their own declaration gives. Each is refused like any other mismatch, `argument 1 has the wrong type` at a call. An unsuffixed integer literal is converted where it is written, so `xs: char[2] = [104, 105]` still holds `hi`, and so is each member of an array or tuple literal, a value written at its own site: in a binding, an assignment, an argument, a return, a struct field, an enum payload, a generic enum's constructor, and the literal handed to `alloc` for an annotated pointer, `x: int64[4] = ['a', 'b', 'c', 'd']` widens each char, `y: char[1] = [n]` narrows the integer `n`, `arr: (int64, int64)[1] = [ct]` converts a `(char, char)` member by member, and `E.A([c, 'd'])`, `m: Maybe<int64[2]> = Maybe.Some([c, 'a'])`, and `p: *int64[2] = alloc([c, 'a'])` widen theirs. A member that is itself a slice or an array a name holds keeps its element width, so `[cs[0..2]]` over a `char[2]` is no `int64[][1]`.

```text
c: char = 'A'
b: int64 = c          // ok, char widens to int
x := r'中'
v: int64 = x           // ok, rune widens to int
y: rune = v + 1        // ok, arithmetic happens on the int, then narrows back
// bad: y2: rune = c   // char does not assign to rune
```

A rune carries no arithmetic of its own. Adding, subtracting, or otherwise computing on codepoints happens by binding the rune to an `int64`, doing the arithmetic there, and assigning the result back to a `rune`. Comparison is allowed directly between two runes, and between a rune and an int literal, the same as `char`. `sizeof(rune)` is 4. Across the foreign function boundary a `rune` passes as a C `i32`. No user defined type may be named `rune`; the name is reserved for the primitive.

`println(rune)` prints the scalar's codepoint number, not a glyph: `println(r'中')` prints `20013`. Printing the character itself goes through `std.unicode`'s `encode_rune`, which writes the scalar's UTF-8 bytes into a buffer for display. This is the opposite of what `println` does for a `char`, a `char[N]`, or a `char[]`, which print their bytes as text directly: a `char` is one byte of a string's own text and a `rune` is a 4 byte scalar with no text form of its own, so the two types print by different rules even though both ride an integer register underneath.

A `match` pattern does not bind a rune literal, a char literal, or an int literal; the pattern grammar covers a wildcard, a bound name, and an enum variant only. Comparing a rune scrutinee against a literal is written as an `if` chain, not a `match` arm.

The `\u{...}` escape names a Unicode scalar by its hex codepoint, 1 to 6 hex digits between the braces, `\u{9}`, `\u{4E2D}`, `\u{1F600}`. It is legal inside a string literal and a rune literal, where it may name any scalar up to the Unicode maximum `0x10FFFF`, excluding the surrogate range `0xD800..0xDFFF`. Inside a char literal it is legal only for a value that fits one byte, `0x7F` and under; a wider `\u{...}` inside a char literal is rejected, `a char is one byte; this escape does not fit, use a rune literal or a string`. A malformed `\u{...}` is rejected at each of its failure points: an empty or over 6 digit body (`\u escape needs 1 to 6 hex digits`), a missing closing brace (`unterminated \u escape; expected '}'`), a surrogate value (`\u escape is a surrogate code point, not a scalar value`), and a value above the maximum (`\u escape is above 0x10FFFF, the Unicode maximum`).

`std.unicode` carries the decode and encode layer over the byte view: `decode_rune`, `encode_rune`, `rune_len`, `rune_count`, `utf8_valid`, and `sb_push_rune`. See the standard library reference for the full signatures. Case folding, normalization, and grapheme clustering sit outside this layer and are not part of it.

### Arrays and Slices

Two aggregate forms hold a sequence of a single element type `T`.

- Fixed array `T[N]`. `N` elements stored inline. The size is known at compile time. Stack allocated like any value, passed by value as a copy.
- Slice `T[]`. A fat pointer `{ ptr: *T, len: int64 }` that views a contiguous run of elements without owning them. A `string` has the same two word shape, a data pointer and a length, as the Strings section describes, though it is its own type rather than a `char[]`.

```text
xs: int32[4] = [1, 2, 3, 4]   // fixed array, 16 bytes inline
s:  int32[]  = xs[1..3]       // slice viewing xs[1], xs[2], length 2
argv: string[]                // slice of strings, as passed to main
```

- An array literal fills a fixed array exactly. A literal builds at its own length, so a count that is not `N` stores a differently sized aggregate into the slot and is rejected at check: `r: int64[8] = [0]` is `the array literal has 1 element(s) but int64[8] holds 8; a short literal is not padded, write every element`, and `r: int64[2] = [1, 2, 3]` is `the array literal has 3 element(s) but int64[2] holds 2; drop the extra elements or widen the type`. A short literal is not padded and there is no fill form, nor an initializer less declaration to reach for instead, so every element of a fixed array is written. The count rides the same target directed literal walk the numeric fit rule rides, so it lands at every position that walk reaches, an annotated binding, a destructured binder, an assignment, a return, a call argument, a struct literal field, and a `collector<T>` mint, at any nesting depth inside another literal, and the elements are still checked against the element type after a wrong count reports once. A slice target counts nothing, since a slice takes the literal's own length, and a `char[N]` filled by a string literal keeps its own byte count rule; see [Strings](#strings).
- Slice length is always known. No scanning, no null terminator.
- Every array and slice index is bounds checked and traps when it misses, negatives included, naming its own file and line since 1.2.0; see [Runtime Faults](#runtime-faults).
- An index and a range endpoint are `int64` offsets. An unsigned one is rejected at check, `cannot index with uint32; an index is int64, cast the index`, at both `xs[at]` and `xs[from..2]`, rather than left for the widening to pick an extension by a signedness the index position never states. The cast is the one word fix, `xs[int64(at)]`.
- A range slice validates `lo <= hi <= len` against its base, so a slice can never claim a length past its backing. A `string`'s own range slice, `s[lo..hi]`, validates the same way against the length the string carries, so `"abc"[1..9]` faults, `index out of bounds`, rather than minting a slice over whatever bytes sit past its end. A chained range, `s[0..4][1..3]`, and every base shape a range can sit on, a bound name, a literal, and a call result, all validate the same way.
- A raw pointer, `*raw T`, and `*void` have no length to validate a range against, so the range form on either is rejected at check, `cannot take a range slice of a raw pointer; it has no length to check the range against`. An ordinary index read through either stays legal; only `p[lo..hi]` is refused.
- A dynamic array is provided in the standard library as `std.vector`, a heap backed generic type.

`.len` and an index apply to any expression of array, slice, or string type, not only to a place: a call's result, `pick(xs).len` or `three()[2]`, a range slice, `arr[0..2].len` or `xs[0..2][1]`, a member of a struct a call returns, `mkh(xs).xs[2]`, a vector element, `vec_get(v, 0)[1]`, and a substring, `substring("abc", 0, 2)[1]`. The base is evaluated once, by value. An array's `.len` is its constant count; a slice's is its stored length; a string's is the byte count it carries. An index into such a base takes the same bounds check an index into a place takes and faults the same way, `fatal: index out of bounds at path:line`. Through 1.17.3 a `.len` or an index over a base that was not a place passed `dusk check` and failed the build, `unsupported field expression` or `unsupported index expression`.

### Immutability and Mutability

All variables are immutable by default. Mutability is declared with `mut`.

```text
x: int32 = 5       // immutable, cannot be reassigned
mut y: int32 = 5   // mutable, can be reassigned
```

Function scope restriction on mutability.

A mutable variable is only mutable within the function it was declared in. A lambda created inside that function can read it but cannot mutate it. The language has lambdas, not nested function declarations, so there is no inner `func` to reach back and write the outer local.

Immutability covers projections. An element or field store, `xs[i] = v` or `p.x = v`, needs its root binding declared `mut`, the same as the bare `xs = v` form. A store through a pointer dereference or through a slice writes the buffer the binding views, not the binding, so it is governed by the pointee's rules instead.

```text
func outer() -> void {
    mut x: int32 = 5
    x = 10             // allowed, same function

    bump := lambda () -> void {
        x = 15         // COMPILE ERROR, x not mutable inside a lambda
        y := x + 1     // allowed, reading x is fine
    }
}
```

Scope here means the declaring function body. Ordinary blocks in the same function, such as loop bodies and `if` branches, can mutate the variable. Only a lambda body loses mutation rights. So `mut x = 0` followed by a `for` loop that runs `x = x + 1` is allowed, while mutating `x` from inside a lambda is not. This forces explicit data passing into inner scopes and prevents hidden state mutation through closures.

### Blocks, Scopes, and Shadowing

A binding is visible from its declaration to the end of the block that introduces it. A nested block opens its own scope: the body of an `if` branch, a `while` or `for` body, and a `match` arm each hold their own bindings, and a binding there shadows an outer binding of the same name for the rest of that block. When the block ends the outer name is visible again with its own value and type. Name resolution walks from the innermost open block outward to the function frame, so the nearest binding of a name wins.

```text
x: int64 = 1
if true {
    x: int64 = 2      // shadows the outer x inside this branch
    println(x)        // 2
}
println(x)            // 1, the outer binding is visible again
```

Shadowing is unrestricted across a block boundary. The inner binding may take a different type than the one it shadows, an inner `string x` over an outer `int64 x`, and the outer binding keeps its type after the block, so `x + 1` after the branch reads the outer `int64`. A `for` loop variable, a `match` arm's payload binder, and an ordinary binding inside a branch are block scoped the same way, so reading the outer name after the construct reads the outer value, not the last one the block bound.

A lambda captures the bindings visible at the lambda's position. A name a lambda reads resolves against the scope open where the lambda is written, so a lambda placed after a shadowing block captures the outer binding the block restored, not the block's binding that has already ended.

Name resolution is one model across the whole compiler. The type checker and code generator resolve every identifier against the same scope chain, in every construct, at every capture site, and at a `defer` replay, so a program that checks clean lowers against the identical bindings. Monomorphization follows the same scopes: a local binding that shadows a generic function of the same name, `id := lambda (n: int64) -> int64 { return n + 100 }` over a module `func id<T>(x: T) -> T`, is the callee, so `id(1)` prints 101, and so is a `for` variable, `for id in fs`, and a local whose initializer the expansion cannot type, one bound from a `match`, a method, an interface method, a call of a call, or a function name. Through 1.17.3 the generic function was instantiated and called instead, a silent wrong value. A `defer` is the one place resolution deliberately does not follow the innermost open block, and its rule is stated with [`defer`](#scope-cleanup-with-defer) below.

### Statements and Semicolons

A statement ends at a newline, the rule dusk has carried since the beginning, and since 1.13.3 a `;` ends one too, exactly and only where a newline would. `a = 1; b = 2` is two statements written on one line, and a `;` at the end of a line is a terminator the newline was going to supply anyway, so writing it changes nothing about what the line means.

```text
a: int64 = 1; b: int64 = 2      // two statements, one line
c: int64 = 3;                   // a terminator the newline already gave
return x;                       // a return takes the terminator like any statement
```

A `return` ends with a `;` the way every other statement does, and a bare `return;` is legal beside `return x;`: the `;` terminates the statement and never stands in for the value a bare `return` deliberately does not carry.

The `;` is strict about having a statement to end. An empty statement is refused wherever a statement begins, `;;`, a line holding a lone `;`, and a `;` written immediately after a `{` among them, `stray ';'; a semicolon ends a statement, and there is no statement before it`, and the same message answers a stray `;` at the head of a `do` block's step, the other position a statement starts at. A `;` after a top level declaration answers to its own message, since the terminator has no meaning there at all rather than merely nothing in front of it: `stray ';'; a top level declaration does not end in a semicolon`. The stray token is consumed either way, so each one is named once and the loop reading the file still makes progress, and a run of them reports a diagnostic apiece instead of derailing into an unrelated fault. There is no other way to write an empty statement in dusk, so the language has one answer for the shape rather than a token it silently drops.

There are no insertion rules. dusk never supplies a `;` a program did not write, and a `;` never changes how a line continues, so the newline rule stands exactly as it stood: it is what ends a statement when no `;` is present, and a construct that spans lines spans them for the reasons it always did. Nothing here resembles the automatic semicolon insertion JavaScript performs, where the language guesses at a terminator the source omitted and a program's meaning turns on the guess.

Two declaration forms keep an optional `;` they have always admitted, an interface method signature and a `foreign func` declaration, each of which may carry one after its return type. Both are declarations rather than statements, so the terminator rule leaves them exactly as they were and the empty statement refusal does not reach them.

### Pointers

Pointers are immutable. Once a pointer is assigned it cannot be reassigned to a different address. Pointers exist only as the result of an explicit heap allocation through `alloc`. There is no address of operator for stack variables. Stack variables are passed by value.

```text
p: *int64 = alloc(100)   // p points to a heap int64 initialized to 100
```

After `free(p)`, the binding `p` is consumed. Using it again is a compile error where statically determinable, and a trapping poison value in debug builds.

### Foreign Functions

Added in 0.2.4. A `foreign` block declares functions that live outside dusk, so dusk code can call into C. The functions have no body. Each binds at link to a C symbol of the same name in anything the binary links, which is libc and the dusk runtime today. The standard library uses this to bind the runtime's `cool_*` shims.

```text
foreign "C" {
    func abs(n: int32) -> int32
    func write(fd: int32, buf: *raw int8, count: int64) -> int64
}
```

The boundary is the raw pointer layer only. A parameter or return type is a scalar, a `*raw T`, or a `*void`. A managed `*T` is rejected, since it is a fat value carrying a generation that C cannot read, so a buffer crosses as `*raw T` and an opaque pointer as `*void`. Once declared, a foreign function is called like any other function. A `*raw T` passes anywhere `*void` is expected, both are the same bare word. The reverse binding is rejected, since a `*void` that could become a typed `*raw T` would let a managed pointer launder through `*void` into a dereferenceable alias the generation check cannot see. A managed `*T` that round trips through `*void` back to a managed annotation comes back untracked, with no generation for the check to read, so everything through it afterward is the raw layer's honor system. Keep managed pointers on the managed layer. A named struct also crosses by value under a narrower rule; see [Struct by value](#struct-by-value) below. A function type crosses too, as a callback under a narrower rule of its own; see [Callbacks](#callbacks) below.

- Only the `"C"` calling convention is supported.
- A struct passed by value, and a dusk function handed to C as a callback, now both cross on the import side, a `foreign` declaration's own parameter and return types. Exporting a dusk function so arbitrary C code outside the boundary calls it directly now crosses on the export side too; see [Exporting to C](#exporting-to-c). A struct by value on an export, parameter or return, is the one boundary shape still deferred, since the classification the import side runs does not yet drive the export define side.

#### Struct by value

Added in 1.4.1. A named struct may be declared as a `foreign` function's fixed parameter type or return type when every one of its fields is C plain: an integer of any width, `char`, `rune`, `float64`, a `*raw T`, a `*void`, a nested struct that is itself C plain, or a fixed array of any of those. A field of any other type is rejected by name at the struct, `field '<name>' is <kind>; <advice>`:

- `bool`, `field '<name>' is bool; use char or int8 at the boundary`, since an `i1` field has no settled one byte storage rule at the boundary.
- `float32`, `field '<name>' is float32; use float64 or pass by pointer`, since coercing an eightbyte that packs two `float32` fields is not classified.
- a managed pointer, `field '<name>' is a managed pointer; use *raw T or *void, since a managed *T carries a generation C cannot read`.
- a string, a slice, a tuple, a closure, a collected value, a future, an error value, a thread handle, an interface, or an enum, each named outright, `field '<name>' is <kind>; the C boundary takes scalars, raw pointers, and nested plain structs`.
- a generic struct, `field '<name>' is a generic struct; instantiate it or pass a pointer to it`.

A variadic foreign function never takes a struct by value at all, fixed parameter or vararg tail, `foreign function '<name>' is variadic and cannot take a struct by value; a variadic foreign function takes only scalars and raw pointers`, since C reads a vararg positionally with no type information of its own to classify a struct against.

A C plain struct crosses the way clang's own classification places it, not as a flat memory copy. The struct is split into eight byte pieces; a piece holding only floating point data is an SSE register, anything else is an INTEGER register, and each register is coerced to the narrowest type that covers the data inside it, the same coercion clang emits at `-O0`. A struct of two eight bytes or fewer rides in registers, up to a pair of them; a struct larger than sixteen bytes falls back to memory entirely, passed by a hidden pointer, `byval` on a parameter and `sret` on a return. This is byte exact against clang, so the `.ll` dusk emits for a call or a `declare` links cleanly against an object a C compiler produced, from either side of the boundary.

The classification above is the System V x86_64 ABI, and `x86_64-pc-linux-gnu` is the only target triple dusk emits today. Struct by value across a different target's own calling convention is future work, on the same footing every other target already stands on.

#### Callbacks

Added in 1.4.2. A `foreign` function's parameter may be declared with a function type, meaning a bare C function pointer, one LLVM word carrying no environment, the shape a C API's own callback parameter, `qsort`'s comparator among them, already expects. This is narrower than a dusk closure, which carries a code pointer and an environment pointer together as a two word `{ ptr, ptr }` value; a callback drops the second word entirely, since C has nowhere to put it.

```text
foreign "C" {
    func qsort(base: *raw int64, n: int64, w: int64, cmp: (*raw int64, *raw int64) -> int32) -> void
}
```

A callback's own parameters and return type must themselves be C legal, the boundary's ordinary scalar, `*raw T`, or `*void` set. A struct by value inside a callback signature is refused the same as everywhere else the boundary classifies a type, since a struct is not one of the accepted shapes; a function type nested inside a callback's own signature is refused outright, `foreign function '<name>': a C callback's own parameters and return must be scalars or raw pointers; a nested function type cannot cross`, since C carries a callback as one function pointer word with no room underneath it for a second, nested closure word. A foreign function cannot itself return a function pointer, `foreign function '<name>' cannot return a function pointer; a returned C function pointer has no dusk value to call, only an argument callback is supported`; a callback only ever crosses as an argument, the one direction dusk can actually supply a code pointer for. A variadic foreign function cannot take a callback parameter either, `foreign function '<name>' is variadic and cannot take a function pointer parameter; a C callback and a varargs tail cannot be combined`, since a callback rides the direct call's exact signature check, a path the variadic call never runs.

At the call site a callback argument takes exactly one of two forms: a capture-free lambda literal, or the bare name of a top level, non-generic, non-foreign dusk function, each checked against the callback's declared parameter type by strict equality, no integer width widening and no wildcarding, since C reads the two mismatched widths as different registers. A lambda that captures a local is refused, naming the capture, `this callback captures '<var>'; C has no environment for it, pass state through the *void user data argument the API carries`. A signature mismatch names both sides, `callback argument N: expected <sig>, found <sig>`. A generic function name is refused before it has one concrete symbol to point a bare code pointer at, `callback argument N cannot be the generic function '<name>'; a C callback needs one concrete function, and a generic function has none until it is instantiated`. Anything else in that position, a closure value, a local, an arbitrary expression, is refused as the wrong shape entirely, `callback argument N must be a capture-free lambda literal or the name of a top-level function; a closure value has no bare C function pointer`.

A foreign function that takes a callback parameter cannot itself be taken as a value; it can only be called directly, `'<name>' is a foreign function that takes a C callback; call it directly, it cannot be taken as a value`, the same rule a variadic foreign function and a struct passing foreign function already carry. Taken as a value the call would route through a funcval thunk shaped for an ordinary closure, dropping the bare function pointer ABI a direct call preserves and silently miscompiling the call.

Codegen lowers both accepted forms with no trampoline. A capture-free lambda literal is lifted to a fresh top level function with no environment parameter at all, its LLVM signature exactly the callback's own, and the argument becomes that function's bare address. A named top level function already has that signature, so it crosses as its own bare address with no intermediate thunk either. Since C carries no closure environment, the sanctioned way to thread state through a callback is the same `*void` user data argument a C API's own callback registration typically carries alongside it, passed through untouched from the call site to every invocation:

```text
@csource "callback_fixture.c"

foreign "C" {
    func call_n(n: int64, user: *void, fn: (int64, *raw int64) -> int64) -> int64
}

func scale(i: int64, user: *raw int64) -> int64 {
    return i * user[0]
}
```

**Safety posture.** A callback body is ordinary dusk, checked and compiled exactly like any other function, and every runtime guarantee inside it, the generational dereference check, bounds checking, a named fault on abort, holds exactly as it does anywhere else. What changes is the thread: a callback runs on whichever thread the C code holding its pointer calls it on, and for a library that keeps its own worker threads that is not necessarily the thread that made the foreign call at all. Off the anchor thread a callback is governed by the same rules as a spawned thread's body: the generational heap stays thread safe, but the collector does not, and a `collector<T>` mint or a forced collection reached from a callback running off the anchor thread aborts by name, `fatal: the collector runs on the main thread only`, the identical fault a spawned thread hits. A callback body is never itself an async func, so it may call the loop's blocking primitives, `await`, `await_timeout`, and `try_poll`, directly; the rule that refuses them inside an async func body governs an async func specifically, not a plain synchronous callback the foreign boundary calls back into. The mechanism reaches a third party C library; it is not a way to install a dusk function into dusk's own reactor, which is C machinery the async substrate alone drives and exposes no callback shaped foreign entry point of its own.

#### Opaque handles

Added in 1.4.1. A C library commonly hands back an opaque pointer, a database handle or a stream, whose layout its own header does not expose. The convention at the boundary is to carry it as a `*void`: the library's own open call returns it, every later call the library exposes takes it back, and the boundary already keeps this safe end to end, since a `*void` can never be dereferenced and never launders into a typed pointer.

`std.fs`'s `Dir` follows the same convention with one substitution: its `h` field is an `int64` carrying the directory stream's underlying pointer as a bit pattern, not a `*void`. The substitution is not a style choice; it follows from a rule the language itself enforces. `==` on any pointer type is rejected outright, `pointers do not compare; compare the values they point to`, so a wrapper holding a `*void` would have no way to test a failed open against NULL the way a C caller tests `opendir`'s own return. Every call that can fail on such a handle reports failure through a separate status value instead, and the handle itself is read only by the same library's own next call. Read the `*void` form above as the convention proper and the `int64` form here as its equivalent under a constraint the pointer comparison rule imposes; neither exposes an unsafe read, since a bit pattern `int64` is exactly as opaque to dusk as the `*void` it stands in for.

#### Variadic foreign functions

Added in 1.4.0. A `foreign` block's parameter list may end in a bare `...`, marking the function variadic in the C sense.

```text
foreign "C" {
    func printf(fmt: *raw char, ...) -> int32
}
```

`...` is legal only as the last parameter; writing it anywhere else is rejected, `'...' must be the last parameter of a variadic foreign function`. Only a `foreign` declaration can take `...` at all, an ordinary dusk function cannot be variadic. A call must supply at least the fixed parameters; falling short of that count is rejected by name, `expected at least N argument(s), found M`, before a single argument is checked against a type.

Every fixed argument checks against its declared parameter type exactly as an ordinary call does. An argument beyond the fixed parameters, the vararg tail itself, is checked against the same admitted set the boundary already enforces: a scalar (an integer of any width, a `float32` or `float64`, `bool`, `char`, `rune`), a `*raw T`, or a `*void` rides across; everything else is rejected by name at the argument that carries it:

- a managed pointer: `argument N to a variadic foreign function is a managed pointer; pass a *raw T or *void, since a managed *T carries a generation C cannot read`
- a string: `argument N to a variadic foreign function is a string; pass a *raw char, a string view cannot cross a C vararg directly`
- a slice or an array: `pass its backing as a *raw T`
- a tuple: `pass its elements individually`
- a struct: `pass a pointer to it`
- a closure, a collected value, a future, an interface value, or an error: each named outright, none of them may ride a C vararg

An interface value is named by the interface it was declared with, since its own type is open to the checker: a binding declared with an interface type, a struct field of one, and a call to a declared function returning one are each refused, `argument N to a variadic foreign function is an interface value; a variadic foreign function takes only scalars and raw pointers`. Through 1.17.3 the interface value passed check and C read its two pointers as garbage. An inner binding that shadows an interface value is judged as its own type, so `k := id(int32(7))` inside a block passes `printf(f, k)` over an outer `k: Named`, and the outer `k` is refused again past the block. An unannotated copy of an interface binding, `j := k`, is not yet named and passes as it did.

C reads a vararg positionally with no type information of its own to check against, so a fat or generation carrying value handed across would read as garbage or corrupt the read; the reject list keeps every value on the wire a bare word C's own calling convention already knows how to place.

A value beyond the fixed parameters also takes the C default argument promotions before it is passed, the same widening a C compiler applies to its own variadic call sites:

| Argument type            | Crosses as                    |
| ------------------------- | ------------------------------ |
| `int8`, `int16`          | `int32`, sign extended         |
| `char`, `bool`           | `int32`, zero extended         |
| `float32`                | `float64`                      |
| `int32`, `int64`, `rune`, a raw pointer, `*void` | unchanged |

A fixed parameter never promotes; only a value riding the `...` tail does, since a fixed parameter's own declared type already tells C exactly what to expect at that position.

#### The errno convention

Added in 1.4.0. dusk never sets the C library's `errno` itself; a read only ever reports whatever the most recent foreign call, a libc function or a third party one, left behind. `std.os` exposes it directly: `os_errno() -> int64` reads the current value, and `errstr(code: int64) -> string` returns `strerror`'s message for a code, copied off `strerror`'s own static buffer into a fresh heap string the caller owns. `errno` is thread local under the pthreads runtime dusk links, so a read never races another thread's foreign call, only the calling thread's own next one. Read it immediately after the call whose failure it reports: any foreign call in between, including a call `std.os` or another stdlib wrapper makes internally, is free to overwrite it, so an `os_errno()` read after such a call has gone stale and reports someone else's failure instead. The wrapper carried the bare name `errno` through 1.5.x; 1.6.0 renames it to `os_errno` so the wrapper's own symbol never collides with the C `errno` it reads when a dusk module is emitted for a target whose libc declares `errno` as a symbol of its own.

#### Exporting to C

Added in 1.4.3. Everything above carries C into dusk. This carries dusk out: an `export "C"` function is a dusk function a C caller reaches directly, by its own bare symbol, with no callback pointer handed across first. It is the reverse of a callback, and the two round out the boundary in both directions.

```text
export "C" func mylib_add(a: int64, b: int64) -> int64 {
    return a + b
}
```

The `"C"` after `export` is a calling convention, the same string a `foreign` block carries, and `"C"` is the only one supported. A plain `export` still means only that a name is visible to other dusk files; adding the `"C"` marks the function a C ABI entry point besides, and only that stronger form imposes the rules that follow. Only a function can carry it: a struct, an enum, or an interface after `export "C"` is rejected, and an `async func` cannot carry it at all, since an async function is a state machine with no plain C signature to export.

An exported function's signature must be C legal in the same sense the boundary already means: every parameter and the return is a scalar (an integer of any width, `float32`, `float64`, `bool`, `char`, or `rune`), a `*raw T`, or a `*void`, and the return may also be `void`. A struct by value on an export is deferred within this line and rejected by name; the classification machinery that crosses a struct on the import side does not yet run on the define side, and a `@csource` adapter covers the shape meanwhile. A string, a slice, a managed `*T`, a closure, an interface value, a collected value, a future, and an error never cross, the boundary's standing rule extended verbatim to the export position.

Three name rules keep an export from colliding with the machinery around it. The function may not be generic, since C has no monomorphization and a generic has no single symbol to point at. It may not be named `main`, which the program entry point owns, or `__main_argc_argv`, which a wasm build's entry point owns, `an exported C function cannot be named '__main_argc_argv', the C entry point of a wasm build`. It may not begin with `cool_`, the prefix the runtime reserves for its own shims. Beyond these the name is emitted exactly as written: privatization, which renames a file's private top level names so a bare call cannot reach another file's helper, skips it, and monomorphization roots its worklist at it, so an export reached from no dusk call at all still survives to the emitted module. The one collision the compiler cannot see is a symbol the host itself links under the same name; that one is the exporter's to avoid, the same as any C project sharing a link namespace.

##### Building a library

`dusk build --lib <file>` compiles a module to a linkable C library instead of an executable. The module may omit `main` entirely; monomorphization roots every `export "C"` function, so the exports and everything they reach compile even with no `main` to call them. The build writes two files beside each other in `target/dusk-out`:

- `lib<stem>.a`, a static archive bundling the module's own object and every dusk runtime object, so the archive is self contained: a host links it and needs nothing of dusk's besides. It is built with `llvm-ar` in its deterministic mode, so the same source yields the same archive bytes. The module object and every `@csource` object merge into one object whose only global symbols are the exports; a private dusk helper, a lifted lambda, and a `@csource`'s own functions are all made local, so none can interpose a host's like named symbol at the static link, and a host cannot call a `@csource` function directly, since a `@csource` is the library's implementation, not its interface.
- `<stem>.h`, a generated C header: `#include <stdint.h>`, one prototype per export inside an `extern "C"` guard so a C++ host may include it too, and a comment naming the link line. Each prototype's C types come from the same lowering the emitted symbol does, `int64_t` for an `int64`, `uint32_t` for a `uint32`, `uint8_t` for a `char`, `int32_t` for a `rune`, `double` for a `float64`, `void*` for a `*raw T` or a `*void`, so the header can never drift from the archive. The unsigned spelling matters even though the LLVM type is the same `i<w>` under either signedness: the header is what a C caller compiles against, and an `int<w>_t` there would make the C side read a large unsigned value as negative.

A host compiles against the two together, for example `clang host.c -I target/dusk-out -L target/dusk-out -l<stem> -pthread -lm`. Any toolchain that statically links a C archive reaches the same symbols: C, C++ through the header's `extern "C"` guard, Zig, and Rust among them. A loader that opens a shared object at run time, Python's `ctypes` and Ruby's `Fiddle` among them, needs a position independent `.so` this line does not emit yet: the archive's objects are not position independent and the runtime's thread local storage takes the local exec model a shared object cannot, so a `.so` build waits for a later release. An `@link` a library file names is not folded into the archive, since it is an external dependency the host resolves; the header's link line names it so the host adds it. A `@csource` file is compiled into the archive, since it is the module's own C. A C call by a name only a standard library function takes, `run` or `quote` from `std.os`, is not a call of the program's own dusk function, so the build leaves it undefined in the archive and the host's link resolves it, to whatever the host defines under that name or to a link error when nothing does; the standard library function is never what it reaches.

Every exported function runs `cool_lib_init` as its first act, an idempotent hook the runtime guards with `pthread_once`, so it runs exactly once no matter which entry point a host calls first or from how many threads. It has nothing to do today, since the runtime's own load time setup already fires through a constructor, and it exists so a future initialization need never changes the exported ABI.

Library mode meets the collector and the event loop by the same doctrine a spawned thread does, stated plainly rather than enforced by a new check. A library has no dusk `main`, so the collector's anchor, which the emitted `main` records, is never set; an exported function that mints a `collector<T>` or forces a collection therefore aborts by name, `fatal: the collector runs on the main thread only`, the same fault a spawned thread hits, so keep an export over plain values and raw pointers. The event loop and the async surface run on whichever host thread calls an exported function that drives them, one such thread at a time; a host that calls exported functions from several threads at once is in the memory model's documented race territory, no different from dusk's own threads sharing data.

### Sum Types (Enums)

Tagged unions are a first class, paradigm agnostic data type, like structs. A value is exactly one of several named variants, each optionally carrying payload data. Sum types back the standard library monads (Maybe, Either, Result) and pattern matching, and writing the compiler itself for a future bootstrap needs them.

```text
enum Shape {
    Circle(radius: float64),
    Rect(w: float64, h: float64),
    Empty,
}
```

Values are inspected with `match`, which must be exhaustive.

```text
func area(s: Shape) -> float64 {
    match s {
        Circle(r)  => return 3.14159 * r * r,
        Rect(w, h) => return w * h,
        Empty      => return 0.0,
    }
}
```

- Variants can be empty (`Empty`) or carry named fields.
- `match` is exhaustive. A missing variant is a compile error, `non exhaustive match, missing variant 'None'`. The rule holds over a scrutinee whose type the surface pass cannot name as well: a constructor call, a binding a constructor initialized, and a place read all infer their type later, so the enum is recovered from the scrutinee expression itself, through the enum a binding was initialized from, through a qualified constructor written where it is matched, and through a field, index, or dereference chain whose declared type names one. The enum the scrutinee resolves to judges the arms themselves as well as their coverage: an arm naming a variant that enum does not declare is `'Opt' has no variant 'Circle'`, and a pattern binding the wrong number of payload names is `variant pattern 'Some' binds 2 of 1 payload field(s)`, each read off the resolved enum's own variant slot rather than a table of every variant name in the program. A payload carrying variant named alone is a constructor rather than a value of its enum, so `match Opt.Some { ... }` is `'Opt.Some' takes 1 argument(s), so naming it alone is not a value; call it with its payload`. A scrutinee that resolves to no enum at all is left unjudged, since there is no variant set to compare the arms against.
- `match` is defined over enum values only. A scalar or struct scrutinee is a compile error.
- Generic sum types are written `Maybe<T>`. They are monomorphized at compile time.
- Layout is a tag (the smallest integer that fits the variant count) plus storage for the largest variant's payload.

The comma after an arm is optional whenever the arm ends in a closing brace, in a `match` written as a statement and in one used as a value alike. The brace ends the arm the way the comma would, so `Circle(r) => { ... }` may run straight into the arm below it, and the same holds where the brace is the tail of a `match`, an `if`, a lambda, or a `do` the arm evaluates rather than the arm's own block. An arm that ends any other way still takes the comma, since nothing else marks where a one line arm stops, and a miss names the rule, `expected ',' after a match arm; an arm that ends in a block may omit it`.

A variant is constructed through the enum qualified form, `Shape.Circle(2.0)`. A `match` pattern reads the other way: an arm names the variant bare, `Circle(r)`, not qualified, since the scrutinee's own type already fixes which enum the arm belongs to. So construction is qualified and a pattern is bare, and the two never share a spelling. The bare form in construction position, `Circle(2.0)`, is not a constructor and is rejected, `use the qualified form 'Shape.Circle' to construct an enum value; the unqualified variant name is not a constructor`, naming the fix rather than resolving the variant by its global name and risking a collision with a like named function or a stale local of the same name still in scope. A constructor's argument count and each payload's type are checked against the variant's declaration: `Shape.Circle()` with no argument, and `Shape.Rect(1.0, true)` against a `float64` second field, are each rejected at the constructor site rather than left to surface later as an unrelated mismatch once the value is read back. A literal payload must fit the field's declared width the same way an annotation's right hand side must: a constructor handing an `int8` field a literal too large for eight bits is rejected at the constructor, `literal <n> does not fit in 8 bits`, the identical bounds rule `x: int8 = 300` faces. A constructor or a pattern that names a variant the enum does not declare is rejected the same way, `'<Enum>' has no variant '<name>'`, at both the qualified constructor `Shape.Oval(1.0)` and the bare pattern `Oval(r)`, rather than passing check and dying later in codegen on a variant that never resolves. Since 1.13.3 a constructor call of a non generic enum carries that enum's own type on the surface pass, where it inferred unknown before, so every question asked of the value it makes is answered where the constructor is written: `x: int64 = Opt.Some(1)` is `'x' has a type annotation that does not match its value`, a `return Opt.Some(1)` from a func returning `int64` is `return type does not match the function's return type`, an `o = Tag.Hi(1)` over a `mut o := Opt.Some(3)` is `assignment type mismatch`, a constructor of the wrong enum at a call is `argument 1 has the wrong type`, `println(Opt.Some(7))` is `cannot print the enum 'Opt'; match on it and print its parts`, and `Opt.Some(1) == Opt.Some(1)` is `cannot compare 'Opt'; compare its parts instead`. A payload free constructor answers with the call form beside it, so `Opt.None` and `Opt.Some(1)` agree about what they are. A generic enum's constructor stays a hole on the surface, since the named type erases its parameters there, and its instance is typed on the ground pass monomorphization drives.

An enum's own name is reserved at every binding position. A `let` or annotated binding, a destructure binder, a parameter, a lambda parameter, either binder of a `for`, a `match` arm's payload binder or catch all binder, and an `await` binder each refuse it, `'Opt' is an enum name; a binding cannot take it, because a field read through it names that enum's constructor, so rename this binding`. The reason is the constructor spelling: `A.Some` is read as a constructor off the base identifier's own spelling, with no scope consulted, so a binding named `Opt` made `Opt.Some` inside its scope lower to a zeroed constructor of the enum rather than the field read it looked like, and the program printed a value nobody wrote. The same shape through a parameter passed the checker with a payload of the wrong type, since the body read the declared enum's constructor whatever the caller handed in. Reserving the name leaves one answer for both. Only the enum's own name is taken, and the reservation is deliberately narrow: a variant name binds freely, since no lowering keys on a variant alone, a struct field may be spelled like a variant and `s.Some` stays the field read it looks like, and a payload free arm naming a variant of the scrutinee's own enum names that variant rather than binding anything, so it stays legal even where another enum in the program carries the same spelling. The variant reading and the binder reading are told apart by the scrutinee's enum, so where that enum cannot be named on the surface, inside a generic body over a type parameter, over the result of a generic call, or over a binding of either, the question waits for the ground pass monomorphization drives, where every type is concrete: an `A => ...` arm inside a generic body stays the variant it names even when the program also declares an `enum A`, and only a genuine catch all binder spelled with an enum's name is refused.

A generic enum's empty variant, `Opt.None` on `enum Opt<T> { Some(v: T), None }`, carries no payload to read its type parameter from, so something around it has to pin `T` instead. The surrounding expected type does the pinning: a struct literal field, a payload of a non generic enum's constructor, a call argument at a non generic parameter, an assignment's declared type, a field store, and an array element each thread their own grounded type down as the constructor's expected, instantiating `T` there rather than falling back to any default, so `H { m: Maybe.None, tail: 5 }` and `E.A(Maybe.None, 7)` build with `m` declared `Maybe<int64>`. A `Opt.None` sitting nowhere an expected type reaches it, an unannotated `:=` binding among them, is rejected by name, `cannot infer the type parameter 'T' for 'Opt'; add an annotation that pins it`, instead of silently defaulting the parameter to `int64` and later dying inside `clang` on a width it never actually had.

---

## Expressions and Operators

Added in 0.4.2. Every operator sits on one precedence ladder, fourteen levels from loosest to tightest, each level left associative unless noted. Parentheses group as usual, and only the comparison level rejects chaining outright: `1 < 2 < 3` is a compile error, not a silently wrong bool.

| Level (loosest to tightest) | Operators                                 | Notes                                     |
| --------------------------- | ----------------------------------------- | ----------------------------------------- |
| 1. Conditional              | `? :`                                     | right associative, loosest, see below     |
| 2. Range                    | `..` `..=`                                | only legal inside a slice index           |
| 3. Pipe                     | `\|>`                                     | a parse time rewrite to a call, see below |
| 4. Or                       | `\|\|`                                    |                                           |
| 5. And                      | `&&`                                      |                                           |
| 6. Comparison               | `== != < <= > >=`                         | not chainable                             |
| 7. Bitwise or               | `\|`                                      |                                           |
| 8. Bitwise xor              | `^`                                       |                                           |
| 9. Bitwise and              | `&`                                       |                                           |
| 10. Shift                   | `<< >>`                                   |                                           |
| 11. Additive                | `+ -`                                     |                                           |
| 12. Multiplicative          | `* / %`                                   |                                           |
| 13. Exponent                | `**`                                      | right associative                         |
| 14. Unary, then postfix     | prefix `- ! ~ * ++ --`, then call, index, field, postfix `++ --` | tightest, unary binds tighter than `**`   |

Shifts sit between `&` and `+`, and the bitwise trio nests `|` loosest, `^` in the middle, `&` tightest, so `4 | 2 ^ 3 & 1` groups as `4 | (2 ^ (3 & 1))` and `1 + 2 << 3` groups as `(1 + 2) << 3`. `**` binds tighter than the multiplicatives and right associates, so `2 ** 3 ** 2` is `2 ** (3 ** 2)`, while unary minus binds tighter than `**` at the call site, so `-2 ** 2` is `(-2) ** 2`, which is `4`.

Unary minus takes a signed integer or a float. An unsigned operand is rejected at check, `cannot negate uint32; an unsigned value has no negation, cast to a signed width first`, since the negation would wrap to the top of the range rather than go below zero; see [Unsigned widths](#unsigned-widths). Every binary operator that takes two integers requires them to agree on width and on signedness, and the diagnostic names which rule broke; see [Type Inference](#type-inference) for the two tails and the literal adaptation that goes with them.

The two postfix operators name a legal base set, and a base outside it is refused at check rather than lowered. A field access takes a struct, a struct read through a dereference written `(*p).f`, `self`, an enum's qualified variant such as `Color.Red`, a method call, a value whose type is still a bare type parameter, a string's, an array's, or a slice's `.len`, and an error's `.message`; every other base is rejected, `cannot access a field of int64; a field access takes a struct, a string, an array, or a slice '.len', or an error '.message'`, and a string answers any other name on its own terms, `string has no field 'size'; a string has one field, len`. An index or a range slice takes an array, a slice, a string, or a pointer to one of those, and any other base is rejected the same way, `cannot index int64; an index or a range slice takes an array, a slice, a string, or a pointer`. Both refusals cover a read and an assignment target alike, since the left side of an assignment is inferred through the same rule, and a value whose type is still a hole inside a generic body is left to the ground pass that runs once monomorphization makes it concrete.

### Logical operators

Added in 1.2.0. `&&` and `||` both take a `bool` on each side; a non `bool` operand rejects, `logical operators need bool operands`, on whichever side has one. Both short circuit: `&&` evaluates its right operand only when the left is `true`, and `||` only when the left is `false`, so a guard like `i < n && a[i] == x` never reaches the array read once the length check has already failed, and a right side with a side effect, a call that prints or a call that faults, does not run when the left side has already settled the answer.

```text
i: int64 = 5
n: int64 = 3
if i < n && a[i] == x { ... }   // a[i] never evaluates; i < n is false
```

Before 1.2.0 both operands evaluated unconditionally, so a right side call always ran. This is a change to evaluation order, not to typing: both sides still type check regardless of which one runs at a given call, so a non `bool` operand behind a condition that would skip it is still a compile error.

### Comparison

`== != < <= > >=` compare two operands of the same type. An integer, a float, `bool`, `char`, `rune`, and a string all support the family, though a string supports only `==` and `!=`; a `<`, `<=`, `>`, or `>=` between two strings rejects, `strings compare with == and !=; they have no ordering`, since a string has no meaningful order to compare by. A string compares by content, through a runtime byte compare, not by the pointer identity every other value compares by; see [Strings](#strings). An integer comparison follows the operands' signedness: `<`, `<=`, `>`, and `>=` on two unsigned operands read the top bit as magnitude rather than as a sign, so the two halves of a width order the way the values do, while `==` and `!=` are the same instruction under either signedness.

A managed pointer, a raw pointer, an `error`, an array, a slice, a tuple, a struct, an enum, an interface, a future, a collector, and a thread handle have no meaningful `==`. Each rejects at check instead:

```text
p == q   // pointers do not compare; compare the values they point to
xs == ys // cannot compare an array; compare its parts instead (also a slice, tuple, struct, enum, interface, future, collector, thread)
e == f   // an error does not compare; test it with exists()
```

Compare a pointer by dereferencing both sides, an aggregate by comparing its parts, and an `error` with `exists()`. A generic type parameter stays permissive on the surface pass, since its concrete shape is not yet known, and is checked again once monomorphization makes it ground: a generic function comparing a type parameter that turns out to be one of the rejected kinds is caught on the ground pass rather than accepted forever.

A float comparison follows IEEE 754: `==`, `<`, `<=`, `>`, and `>=` are ordered, so any comparison against NaN, on either side, answers `false`. `!=` is the one unordered operator: `x != y` is the negation of `x == y` at every input, so `NaN != x` answers `true` for every `x`, NaN included, the same fact `is_nan` in `std.math` is built on, `!(x == x)`, true only when `x` is NaN. A comparison between two ordinary, non NaN floats reads the same under either convention.

### Bitwise operators

`&`, `|`, and `^` are binary and `~` is unary, all on integer operands only, two's complement throughout. `~0` is `-1`, `-1 & 255` masks down to the low byte, and each width truncates the way ordinary arithmetic does, so an `int8` operand keeps the mask honest at eight bits.

`<<` and `>>` shift by an integer amount. `<<` is a plain logical shift under either signedness. `>>` follows the operand's type: on a signed integer it is an arithmetic shift, sign extending the top bit, and on an unsigned integer it is a logical shift that brings a zero down, so `2147483648u32 >> 1u32` is `1073741824` where the same bits read as an `int32` shift to `-1073741824`. A constant shift amount outside `[0, width)` is a compile error, a negative constant included. A dynamic amount is checked at the shift itself and a miss aborts with the named fault `fatal: shift amount out of range`, at the file and line of the shift itself since 1.2.0, never a silently masked or poison result. See [Runtime Faults](#runtime-faults).

### Assignment targets

The left side of an assignment, plain or compound, must name storage the write can land in: a binding, a field chain, a scalar index, or a dereference. Anything else is rejected at check, `the left side of an assignment must be a place: a name, a field, an index, or a dereference`. A range index in particular is not a place: `xs[0..2]` mints an rvalue slice, so `xs[0..2] = [7, 8]` rejects; write the elements through scalar indexes instead. A scalar index is a place when its base is one, or when its base is a slice or a pointer, whose elements live in storage the index writes through to. An index into an array or a struct a call returned, or into an array literal, writes into a copy that is gone after the statement, so `three()[1] = 5`, `mkh().arr[0] = 1`, `mkh().arr[1] += 2`, and `[1, 2, 3][0] = 100` are refused, `the left side of an assignment must be a place, and this index writes into a temporary copy that is gone after the statement; bind the value to a 'mut' name and assign through it`. A string is immutable wherever it comes from, so `name()[0] = 'D'` is `a string is immutable; build a new one with a StringBuilder`, the sentence a string binding already gives.

### Compound assignment

`+= -= *= /= %= &= |= ^= <<= >>=` rewrite a place through a load, the operator, and a single store. The place, including any index expression, is evaluated exactly once: `xs[pick()] += 5` calls `pick()` once even though it names the index. A compound assignment on an immutable binding is rejected, the same rule the plain `=` form follows, and mixing widths on the right is the same error the binary operator gives.

### Increment and decrement

Since 1.13.3 `++` and `--` are expressions, in a prefix and in a postfix form, and legal anywhere an expression is: `arr[idx++]`, `arr[++idx]`, `f(i++)`, `return ++n`, an array element, a struct literal field, and a bare `x++` on a line of its own. Postfix yields the value the place held before the step and prefix yields the value it holds after, so `arr[idx++]` indexes at the old index and then bumps the binding while `arr[++idx]` bumps first and indexes at the new one. Before 1.13.3 both were statement only and postfix only, so every program written against the older rule keeps its meaning exactly.

The operand is a place, a name, a field chain, an index, or a dereference chain, the same storage the left side of an assignment must name, since the operator writes the stepped value back. Anything else is refused naming the operator that asked, `'++' needs a place to write back to: a name, a field, an index, or a dereference`, so `(a + b)++` has nothing to step, and an index into an array a call returned or an array literal is refused with the temporary named, `'++' needs a place to write back to, and this index writes into a temporary copy that is gone after the statement; bind the value to a 'mut' name and step it there`. The place's binding must be `mut`, the rule compound assignment carries, judged by the check the assignment forms run, so an immutable target earns the message it always has, `cannot assign to immutable 'x'` on the binding itself and `cannot assign through immutable 'x'; declare it 'mut'` through a dereference or a field of one.

The operand's type is an integer of any width, signed or unsigned. The step wraps at that width exactly the way `+ 1` and `- 1` already wrap, so an `int8` at 127 steps to -128, a `uint8` at 255 steps to 0, and `--` on an unsigned zero wraps to the top of the width rather than going below it, where a subtraction would have to go. Every other type is refused with the operator, the type, and the verb in one line, `'++' takes an integer place; float64 cannot be incremented`, and `--` says `decremented` in the same slot. A float has no unit step its width agrees on, a `char` and a `rune` are text, a `bool` carries no arithmetic, and a pointer is refused as `'++' takes an integer place; a managed pointer cannot be incremented`, since dusk has no pointer arithmetic and a generation check has nothing to say about an address a step invented.

The place is evaluated exactly once, the rule compound assignment already states: `xs[pick()]++` calls `pick()` once, and the index it returns is the one the read and the store share. Evaluation inside a single expression runs left to right, so an expression that steps the same place twice has an answer written down here rather than an undefined one: with `i` at 1, `i++ + i++` is `1 + 2`, so the expression is `3` and `i` is `3` after it. dusk leaves no evaluation order undefined, so the rule is a rule and not a warning against writing the shape.

The statement forms keep their meaning. `x++` and `x--` on a line of their own step the place and discard the value, and the unused value is not an error there, since a statement position is where a step is most often written for its effect alone. The statement form still folds to a compound assignment at parse time, and the fold records which operator wrote it, so the judgment is the operator's own in both positions: `f++` on a `float64` binding is `'++' takes an integer place; float64 cannot be incremented` written as a statement exactly as `arr[f++]` is written inside an expression, the same place check, the same integer rule, and the same messages either way.

### Exponent

`**` is right associative. An integer base and exponent lower to `cool_pow_i64`, repeated squaring in `uint64_t` so the wraparound matches the plain `mul` codegen already emits; `0 ** 0` is `1`, the same convention Rust's `pow` uses. A negative integer exponent is meaningless for an integer result. A constant negative exponent is rejected at check, `'**' on integers needs a nonnegative exponent`, before any code is emitted; a dynamic exponent that turns out negative at runtime keeps the named fault `fatal: negative exponent in integer '**'` rather than returning a wrong value. An unsigned base and exponent are the same repeated squaring and wrap at their own width the way the other unsigned arithmetic does, so `2u64 ** 3u64` is `8` and `65536u32 ** 2u32` is `0`, the exact power `4294967296` wrapped away at 32 bits. An unsigned exponent is never negative, so the runtime fault cannot arise on an unsigned pair however large the exponent runs: `1u64 ** e` for an `e` at the top of `uint64` is `1`, ordinary work rather than a trap. A float base or exponent lowers to the LLVM `pow` intrinsic at the operand's width.

### Pipe

`x |> f(a)` rewrites at parse time to `f(x, a)`, prepending the left side as the call's first argument; `x |> f` with a bare name becomes `f(x)`. It is left associative and the loosest operator, so `1 + 2 |> double` pipes the whole sum, not just the `2`. The rewrite adds no capability, only a call spelling, so it is ungated by paradigm; a piped functional builtin still faces the ordinary paradigm gate on the call it rewrites to. The right side must be a function name or a call; anything else is a compile error naming the rule.

### Inclusive range

`a..=b` in a slice index is `a..b+1`: the endpoint moves before the ordinary `lo <= hi <= base.len` bounds check runs, so `xs[2..=1]` is the empty slice rather than a trap, and `xs[0..=n-1]` covers the whole backing. The form belongs to the slice index and nowhere else: a counted `for` head takes the half open range only, described in [The counted loop](#the-counted-loop).

### The if expression

Added in 1.13.3. `if c { a } else { b }` is an expression as well as a statement, so a selection sits wherever a value goes: `x: int64 = if n > 0 { n } else { 0 - n }`, a call argument, an array element, a struct literal field, a `return`.

Each branch's value is its block's tail, the rule a `match` arm already follows. The last statement of a branch block, when it is a value, is what that branch yields, and a tail that is itself a bare `match` or a bare `if` value-izes into the selection around it, so a nested selection is the branch's value with no name bound to carry it. This nests to any depth, and the type agreement and the ownership verdict below penetrate every level. The rule runs both directions: a `match` arm's body that ends in an `if` carrying an `else` value-izes into the match exactly as a tail `match` does, its branches supplying what the arm hands up. An `if` with no `else` is a statement wherever it is written, there included, so an arm ending in one yields no value and answers to the match expression's own rule that every arm yields or diverges.

An `else` is required in the expression form, `an if used as a value needs an else branch`. A one armed `if` has nothing to yield when its condition is false, and a result slot no branch wrote is exactly the hole the match expression closed at 1.10.1. An `else if` chain is legal and carries no new rule, since a chain is an `else` branch whose whole body is one nested `if`; the chain's final `else` is the one that closes it, at whatever depth it sits.

Every branch yields a value or diverges. A branch whose block ends in a statement that stores nothing, a one armed `if` or a `while` among them, and that does not `return`, `break`, or `continue` out of the selection is rejected, `an if used as a value needs every branch to yield a value or diverge`, the same rule and the same reason a match expression's arms answer to. A branch cannot yield a lambda literal either, `a branch of an if expression cannot yield a lambda; bind the function to a name outside the if`, since the result slot has no shape for a closure value, the refusal a match arm already carries.

The branches agree on type under the match arm rules. Width and signedness agree, a bare literal adapts to the branch beside it the way it adapts to any other operand, and a branch whose value disagrees in width, in signedness, or in kind, a pointer beside an integer for one, is rejected, `the branches of an if expression must agree on type`. A branch that is a bare literal is ranged against the type the branches settled on, the rule any literal faces at a binding: with `a: int8 = 5` in scope, `y := if c { a } else { 300 }` is refused, `literal 300 does not fit in 8 bits`, rather than truncated into a result slot the other branch sized. The unsigned form of the message names the type instead of a bit count, `literal 300 does not fit in uint8`, the same pair [Type Inference](#type-inference) already describes. That agreed type is the expression's own type, so an `if` bound or passed against an annotation is width and type checked like any value, and an `if` used as another selection's branch value carries its type into the outer agreement.

Ownership is judged across the branches with one voice, exactly as a `match` expression judges its arms. The result is an owner only when every branch yields an owner, an `alloc`, a `move` of a binder, a branch local fresh owner, or an owning call among them, and a borrow only when every branch yields a borrow; branches that disagree are rejected at the odd branch, `the branches of an if expression must agree on ownership of its result`. A borrowed result is refused a `free`, `cannot free a borrowed pointer; only its owner frees it`, and refused a `return`, `cannot return a borrowed if result; move the payload or return an owning call`, since a returned borrow would launder into the caller's owner. An inferred bind records the verdict the branches agreed on, so `x := if c { vec_get(v, 0) } else { vec_get(v, 1) }` followed by `free(x)` is refused with no annotation written anywhere.

Escape joins the branches too. The value's frame view is the join of what the branches yield, so a branch that yields a view of the current frame makes the whole expression one, and storing it into a place that outlives the frame is refused exactly where that branch's value alone would be refused.

The statement `if` is unchanged. A one armed `if`, an `if` whose branches only act, and an `else if` chain in statement position each mean what they always have, and a branch that yields nothing is a question only in the expression form.

### The conditional operator

Added in 1.13.3. `c ? a : b` is that same selection with single expression branches: `c` is a `bool`, `a` is the value when it is true and `b` when it is false. It is the loosest operator on the ladder, looser than `||` and `&&` and tighter than assignment, so `x = c ? 1 : 2` assigns the whole selection and `a || b ? x : y` reads as `(a || b) ? x : y`. It is right associative, one of the two levels where the ladder's left association does not hold: `a ? b : c ? d : e` is `a ? b : (c ? d : e)`, so a chain reads as a sequence of tests taken in order with the last `:` carrying the fallback. Both branches are required, and a `?` whose first branch is not followed by a `:` is refused at the `?` itself, `a conditional needs a ':' and a second branch, as in c ? a : b`.

The parser builds the node the `if` expression builds, so the two spellings are one construct the whole way down. The branches agree on type by the same rule, the ownership verdict unifies across the two branches the same way, the escape of the value is the same join, and neither spelling accepts a shape the other refuses. `c ? a : b` is `if c { a } else { b }` with the braces taken off, and the `else` is written into the operator, so the missing `else` question cannot arise in this form.

The `:` does not collide with the two other colons the grammar spells. An annotation colon follows an identifier at a binding position, and a struct literal's field colon follows a field name inside the literal's braces; the conditional's `:` is read only after a `?` the parser is already inside, with the true branch already parsed, so no reading of a colon is ever in doubt. `x: int64 = c ? a : b` binds an annotated `int64` to a selection, and `P{ f: c ? a : b }` fills one field with one.

### Nesting and Chain Limits

A program's expression tree is bounded, and the bound is one budget of 500 units the parser spends. A nested block, a nested type, and a nested expression each cost a unit while the parser is inside them, and so does every link of a chain the grammar folds in a loop: a binary operator, a `|>` pipe, a postfix field, call, or index link, and a step of a `do` block, which desugars into one nested bind apiece. A chain reads flat and nests in the tree all the same, and resolve, the type pass, monomorphization, and code generation all descend that tree recursively, so the charge is what keeps a legal program from running a later pass off its stack. The practical ceiling is near 496 links at a statement position, which is far above written code; the longest chain in the compiler's own source is ten terms.

The refusal names the shape that spent the budget: `expression chain is too long; split it across bindings` for a folded operator chain, `field and call chain is too long; bind an intermediate value` for a postfix chain, `do block has too many steps; move some of them into a helper function` for a `do` block, and `expression nesting is too deep; simplify the expression`, `block nesting is too deep; simplify the function`, or `type nesting is too deep; simplify the type` for ordinary nesting. Each fix in the message is the real one: an intermediate binding costs nothing at runtime and lowers the tree. The guard reports once per file and the parse ends there, since a refused subtree consumes no tokens and every diagnostic after it would be an artifact of the refusal rather than a second problem in the source.

### Operators dusk does not have

A few operators common elsewhere are deliberately absent. Optional chaining `?.` and null coalescing `??` have no place in a language with no null: a managed pointer is single owner and every dereference is checked, and a missing value is `Maybe.None` or an `error`, which a `match` reads. The ternary `?:` sat on this list until 1.13.3, refused on the grounds that `if` already covers selection; it is spelled now, and it is that same `if`, one node under two spellings rather than a second selection with rules of its own. Spread `...` has no varargs to spread into. A concatenation operator, `<>` or a reused `++`, is also absent: `StringBuilder` owns string building explicitly, and a slice concatenation needs an allocator, which an operator has nowhere to name.

---

## Memory Management

### Philosophy

Manual memory management is the default. There is no ambient garbage collector, and no allocator backed by one: choosing an allocator never opts a program into collection. A collected heap sits beside the generational one instead, reached only through the `collector<T>` wrapper type, so a value is collected because a program wrote `collector<T>(e)` on it, never because of which allocator happens to be in scope. See the collected heap section below.

### Stack Allocation

Normal variable declaration results in stack allocation. No explicit action is needed.

```text
x: int32 = 5    // stack allocated
```

### The Allocator Interface

An allocator is any type that implements the built in `Allocator` interface.

```text
interface Allocator {
    alloc(size: int64, align: int64) -> *void
    free(p: *void) -> void
}
```

The standard library ships four allocators that implement this interface. A heap allocator, the default, backed by libc. An arena allocator that frees everything at once. A fixed buffer allocator with no heap, for embedded or scratch use. A debug allocator that reports leaks and catches a double free. Users can write their own allocator by implementing the interface.

### `alloc` and `free` Are Sugar Over the In Scope Allocator

`alloc` and `free` are builtins, but they are not a fixed implementation. They lower to a call on the allocator that is in scope. Choosing the allocator type chooses the implementation that `alloc` resolves to. The default is the heap allocator.

A function that allocates must have an allocator in scope. You mark a parameter with `using` to designate it as the ambient allocator for that function body. Call sites stay clean. You write `alloc(...)`, not `allocator.alloc(...)`.

```text
func work(using allocator: Allocator) -> void {
    p: *Point = alloc(Point { x: 1.0, y: 2.0 })   // uses the passed allocator
    defer free(p)
}
```

This keeps allocation explicit at the boundary, since the signature shows the function needs an allocator, while keeping the body readable. Users never redefine `alloc`. They implement the `Allocator` interface and pass it in. No other builtin or function is overridable, and there is no function overloading.

The ambient allocator's name is reserved for the whole function body. A binding that shadows a `using` parameter's name, in the body or in any nested block, is refused, `cannot shadow the allocator parameter '<name>'; alloc and free in this function resolve through it, so rename this binding`, since `alloc` and `free` resolve through that name and a rebinding would redirect them to an unrelated value, a fault when the shadow is not an allocator and a silently wrong arena when it is. The reject fires whatever the shadow's type, since the danger is the name, not the type it takes.

A method takes a `using` allocator exactly as a free function does, so bare `alloc` and `free` in a method body resolve through the method's `using` parameter. An `async func` takes a `using` allocator too. The async substrate re-materializes every parameter into a heap task frame a poll function reads across suspensions, and the ambient allocator lands there like any other parameter, so bare `alloc` inside an async body resolves the allocator by name through the frame and the passed arena backs the allocation rather than the default heap. The allocator survives a suspension: an `alloc` before an `await` and one after both draw from the same arena, since the poll re-enters at the await label and re-reads the allocator from its frame slot rather than losing it across the resume edge. A lambda body carries no ambient allocator of its own, so a binding of the reserved name inside a lambda is legal, and an `alloc` written in a lambda draws from the default heap; for the same reason a lambda cannot take a `using` parameter, `a lambda cannot take a using parameter; a lambda body has no ambient allocator, so allocate in the enclosing function or use the default heap`.

`free` must run under the allocator that produced the pointer. A `using` scope routes `free` to the scope's allocator, so freeing a default heap block inside one hands it to the wrong allocator, the same caller matches rule C allocators follow.

Dispatch is static when the allocator's concrete type is known at that point, which is the common case and is zero cost. It falls back to a vtable call only when the allocator type is erased behind the interface.

The allocation size is inferred from the declared type on the left hand side. The programmer does not pass a byte size, which prevents size and type mismatch bugs.

```text
x: *int64 = alloc(100)     // 8 bytes, initialized to 100
y: *char  = alloc('c')     // 1 byte, initialized to 'c'
z: *int64 = alloc()        // 8 bytes, uninitialized
```

The uninitialized form requires the pointer annotation, since the annotation is what sizes the block. A bare `x := alloc()` is a compile error.

### Ownership, Borrows, and Freeing a Tree

`free` follows ownership, and ownership follows the binding that received the allocation. A parameter borrows: the callee may read and write through it, but `free` on a parameter is refused with `cannot free a borrowed pointer; only its owner frees it`, and `move` on one is refused the same way, so a callee can never end a lifetime its caller still holds. A value read out of a container borrows too: `vec_get` hands back the stored pointer as a view of the container's backing, so freeing or moving that result is refused. The refusal is one model across every spelling. Freeing a container read directly, `free(vec_get(v, 0))`, is rejected with `cannot free a call result that may alias its arguments; vec_take or map_take removes an element as its owner`, the `move` form with the matching `cannot move a call result that may alias its arguments; vec_take or map_take removes an element as its owner`, and the method spelling `free(box.get(0))` rejects the same way, since a method's element read aliases its receiver exactly as a bare call aliases its argument. Binding the read to a name first and freeing the name is refused as a borrow all the same. `free` also validates the ground type of its operand: a `free` of a value that is not a heap pointer at all, an `int64` reached through a generic instantiation among them, is a type error, `free takes a heap pointer, not <ty>`, caught at check rather than handed to the allocator to fail inside `clang`. `move` is exempt, being an identity on a plain value.

A tuple literal member that names an owner hands the binder a borrow. `a, b := (owner, 1)` reads `owner` and leaves the ownership where it was, so `a` is a view of an allocation the source name still owns and still frees, and `free(a)` is refused, `cannot free a borrowed pointer; only its owner frees it`. The single binding refuses the same launder one step earlier, `b: *Box = owner` giving ``cannot copy an owning pointer; bind a `ref` alias or `move` it``, so the two spellings reach one model rather than leaving the tuple a way around it. This is the struct embed's rule spelled for a tuple: packing a live pointer into an aggregate is a read, not a transfer. `move(owner)` in the member position is the transfer, so `a, b := (move(owner), 1)` hands the binder the ownership and retires the old name, and a member that allocates directly, `fresh, k := (alloc(Box { n: 1 }), 5)`, is the binder's own the way any other `alloc` binding is. The record follows the value through a name and through nesting: `t := (keep, 1)` then `v, m := t` binds `v` as a borrow, and a launder through `((p, 1), 2)` survives the inner destructure at any depth. Before 1.13.2 only a member that already named a borrow was recorded, so a member naming an owner handed the binder the owner default and left one allocation with two names each claiming the right to free it, a double free the runtime aborts on rather than a diagnostic at the launder.

Inside a generic body a value whose type is a bare type parameter borrows. Once monomorphization instantiates the parameter with a managed pointer the caller owns, freeing or moving that value inside the callee would end a lifetime the caller still holds, so the surface pass treats a type parameter type as a borrow and refuses `free` and `move` on it with the same messages a concrete borrow gives, `cannot free a borrowed pointer; only its owner frees it` and `cannot move a borrowed pointer; only its owner can be moved`. The rule reaches every position a borrowed name can be introduced or carried: a `func f<T>(p: T)` parameter, a lambda parameter typed `T`, a plain binding or a rebind of such a value, a member destructured out of a tuple that a type parameter value was laundered through, the capture of a task lambda spawned over one, and the left side of a reassignment that would drop a value the binder owns at instantiation. A tuple binding records the borrow of its type parameter member, so a value laundered in through `pair := (x, 1)` and back out through `y, n := pair` is still a borrow at `y` and a `free(y)` is refused; a rebind of the tuple, `q := pair`, carries the borrow across the extra name. The reject is the concrete twin's exactly: the same `free` inside `func f(p: *Box)` already rejects, and the generic form now matches rather than admitting a double free the ground instantiation would only discover at runtime.

The tightening is one-sided on purpose, and the asymmetry is stated plainly. A bare type parameter binder is treated as a borrow for the restrictive obligations above, but it is never promoted to an owner, since marking a `T` binder an owner would false-reject a legal scalar copy at a non pointer instantiation, `dup(5)` and `n: int64 = take_id(41)` among them, where the value is an `int64` that copies freely and owns nothing. So a generic body may still copy and return a type parameter value as a borrow the caller keeps and frees once, and an `owning func take_id<T>(x: T) -> T` is an owner at a managed instantiation and inert at a scalar one. The durable close of the whole family is a ground ownership pass that judges each obligation on the substituted type after monomorphization; until it lands the borrow-side pessimism ships and the owner-side stays conservative.

A `string` borrows on the same terms, and only borrows, since 1.17.3. A string parameter is the caller's text: the callee reads it, `free` on it is refused with `cannot free a borrowed string; only its owner frees it`, and `move` on it with `cannot move a borrowed string; only its owner can be moved`. The record reaches every place a borrowed string comes from: a copy `t := s` of a borrowed string, a `ref` binding, a string a `spawn` or `submit` lambda captures, which the spawning frame still holds and frees after the join, and the result of a call the checker can see into. A call hands back a borrow when its summary says the string was read out of an argument, `field_of(r)` returning `(*r).name`, `headers_get` returning a value its list still holds, `sb_cstr` and `request_text` returning a view of a buffer, or when the result is an argument that is itself a borrow, `pass(s)` over a borrowed `s`. A string read out of a container stays a borrow after the container lets go of it, since the record follows the read and not the slot: `prev: string = vec_get(out, i)` or the unannotated `prev := vec_get(out, i)`, followed by `vec_set(out, i, merged)`, or a read of the last element followed by `vec_pop(out)`, leaves `prev` a borrow and `free(prev)` refused, and `vec_take(v, i)` is how a string leaves a vector as the caller's own. The summary follows the value through what carries it on the way out: an enum or generic struct a callee constructs around the read, `Envelope { value: vec_get(names, 0) }` unwrapped by a caller, a tuple it returns, a payload extracted from a stored enum, `unwrap_or(map_get(entries, "user"), "")` over a map of strings, and a method call the checker resolves statically, through a chain of methods, `(*record).name_of()` where `name_of` returns `self.inner_name()`. The chain holds when a receiver is itself a call result or a conditional the checker can type, so `n := r.me().nm()`, `n := vec_get(records, 0).nm()`, and `n := (isFirst ? r : q).nm()` each borrow from their receivers and `free(n)` is refused, with the pointer sentence while the binding's surface type is still open and the string sentence under `n: string`, and a direct `free(r.me().nm())` gets the call result sentence. Extracting a payload from an enum held by value keeps what the enum carried and adds nothing, so `x := unwrap_or(find(true), substring("d", 0, 1))` over a `find` that returns `Maybe.Some(substring(...))` frees as it did in 1.17.2, and so does the same over a `Maybe<*Box>` holding a fresh allocation, while an enum constructor lends what its payload borrows, so `unwrap_or(Maybe.Some(vec_get(names, 0)), "")` is a borrow. A generic passthrough lends what it is handed, `x := id(s)` over a borrowed `s`, nested, `id(vec_get(v, 0))`, and through a copy of the inferred alias, `t := q` after `q := pick("x", s)`. An argument passed by value lends its strings too: a struct, an enum, a tuple, an array, or a slice place holding strings, a slice formed from an array place among them, so `name_of(r)` returning `r.name` hands back a borrow of `r`'s field and `free` of it is refused, while `name_of(fresh_record())` over a fresh call result lends nothing and frees as before. An inferred binding whose result the checker can recover as a string gets the string sentence; one whose surface type is still open gets the pointer sentence the unannotated container read below gives. Every string a destructure binds from one call takes that call's verdict, since a summary does not tell the members of a returned tuple apart. A direct `free(sb_cstr(b))` is refused with the call result sentence, `cannot free a call result that may alias its arguments; vec_take or map_take removes an element as its owner`. A direct `free(str_view(t, 0, 3))` or `free(str_from_raw(p, n))` takes the string sentence instead, since the result of a view builtin is a borrow by definition, and so does a free of a call to a function that may return one, which hands back a borrow through every wrapper; see [The string builtins](#the-string-builtins). An `owning func` hands its result over, unless it may return a view, and a string with no record, a `substring`, a `+`, an f-string, a `vec_take`, or a passthrough of the caller's own fresh text, frees exactly as it did before. The record reads the concrete type of each argument before it lends, so a scalar read out of a vector or a map, and a scalar passed through a generic function, carries no borrow and moves freely, a direct `move(vec_get(numbers, 0))` over a vector of `int64` included. The exception is a scalar's alone: `move(vec_get(records, 0))` of a struct is refused with the call result sentence, and `vec_take` still hands the record over as its owner. The type the record recovers for a result reads each name where it is written: the nearest binding of the name, so a binding that shadows an outer one of another type, a parameter included, is judged as its own type; a free function's own signature, never a method that shares its name; and a generic struct's field with the struct's type arguments substituted, so `vec_get(w.items, 0)` over a `Wrap<string>` is a string. That recovered type serves the borrow verdict and the choice of sentence alone and never becomes the binding's inferred type.

A branching value carries the borrow of any of its branches. An `if` used as a value, a ternary, or a `match` used as a value with a branch that yields a borrowed string yields a borrow, so `v: string = if c { sb_cstr(b) } else { substring(s, 0, 1) }` followed by `free(v)` is refused with the string sentence, and so are a `move` of `v`, the same over the unannotated `v := ...`, and a `free` or `move` of the branching expression written in place, `free(c ? sb_cstr(b) : sb_cstr(b))`. Each branch is judged where it ends, with its own bindings live, so a tail that names a binding the branch made, `if c { t := sb_cstr(b); t } else { ... }`, and a branching expression nested as a tail carry their borrow out, while a result whose every branch yields fresh text is the frame's own and frees. A tail whose surface type is still open, a method or an interface method's result, a container read, a generic call's result, or a payload binder of a generic enum, is judged by what it reads from, the way a single binding of it is: `v: string = if c { r.nm() } else { substring("x", 0, 1) }` over a `nm` that returns `self.name`, or `if c { unwrap_or(map_get(mp, "k"), "") } else { ... }`, is a borrow, and a refusal of the join says `pointer` unless a borrowing branch is known to be a string. A payload binder follows its scrutinee. Over a named value or another place, `match tk { Word(x) => ... }`, the binder borrows what `tk` still holds, so a `match` used as a value that yields it, or an arm that assigns it to a `mut` string, makes a borrow and its free is refused, a concrete enum and a `Maybe<string>` alike. Over the result of a call to a function or a method, `match parse_it(2) { Good(s) => ... }`, nothing else holds the payload, so the binder carries no borrow and the text frees, inside the arm or after a `match` that yields it, unless the call lends what it returns, as `wrap(b)` building `Tok.Word(sb_cstr(b))` does. A call through a local function value or a parameter keeps its binders borrowed, since a lambda's summary does not see what it captures and a parameter has no summary at all. The string verdict stays apart from the ownership verdict of a managed pointer result, so binding a branching value with a borrowed string branch beside a literal one, `if c { if d { sb_cstr(b) } else { "q" } } else { "r" }`, raises no ownership disagreement. A call through a local bound once to a lambda literal, by one immutable binding its function never binds again under that name, reads the literal's own summary, as a local bound to a named function reads that function's: `view_of := lambda (s: *StringBuilder) -> string { return sb_cstr(s) }` makes `u := view_of(b)` a borrow of `b`'s buffer and `free(u)` refused, and a lambda that returns its parameter lends what it is handed. A lambda whose every `return` is an owning call, `vec_take`, `map_take`, or an `owning func`, hands back an owner, so `pop := lambda (w: *Vector<string>) -> string { return vec_take(w, vec_len(w) - 1) }` makes `free(pop(v))` legal, and a single return that lends makes the result a borrow.

The rule is one sided on purpose, the type parameter asymmetry applied to a second type. No string is ever recorded an owner, since that would refuse every copy `t := s`, and a program passes text around by copying it. So the checker never says a string must be freed, and a few borrows still pass it: a call through a function value the checker cannot tie to one lambda literal or one named function, a parameter, a field, an element, a `mut` binding, or a name bound more than once in its function, which has no summary to read; a string a lambda reads out of a field of a struct value it captures, as out of any struct value's field, while a lambda that returns a captured borrow, a parameter or a view, returns a borrow in the function that binds it; a parameter of a lambda literal, which is not recorded a borrow for a string or for a managed pointer, though `cptr` of a string one, or of a binding made from one, is refused; a borrowed string stored into a field, an array element, or a container element and freed from there, `xs: string[2] = [sb_cstr(b), "x"]` followed by `free(xs[0])`, or a `vec_push(v, sb_cstr(b))` taken back with `vec_take(v, 0)` and freed, since the record follows a binding and not a slot; and a string field read straight out of a struct, which is how the `_free` functions release their parts. Text read out of an error carries no record either: an error is the pointer to its message, so `m: string = e.toString()`, written in the frame or inside a helper, and a helper's `return e.message` over an error it takes as a parameter, hand back the very string the error was built around, so `free(m)` is accepted, and when the program also frees that string's owner the second free is left to the runtime, `fatal: double free` while the block is still parked, as in 1.17.2. An interface method called on a receiver the checker types as the interface answers with the join of its implementations: `n: string = k.label()` over a `k: Labeled` whose implementation returns `self.name` borrows, and `free(n)` is refused, and so does the same call through an interface field, while an interface whose every implementation returns fresh text, `substring(self.name, 0, n)`, hands the caller an owned string it frees. The join is not applied everywhere an interface method is reached, and these interface receivers still answer with no borrow: an unannotated copy of an interface binding, `k := k1` followed by `n: string = k.label()` and `free(n)`; a conditional with an interface value in an arm, `(isFirst ? k1 : k2).label()`, or the `if` form with single expression arms, `(if c { k1 } else { k2 }).label()`; an interface array element, `xs[0].label()`; and a lambda parameter of interface type, `lambda (k: Labeled) -> void { n: string = k.label(); free(n) }`. A wrapper does not carry the join to its caller either: `func k(s: Shelf) -> string { return s.first() }`, over an implementation that returns `vec_get(self.items, 0)`, hands back a result `free(k(s))` accepts and the vector still holds, though `free(s.first())` written directly is refused with the call result sentence. A method call whose receiver the checker cannot type still answers with no borrow, a receiver that is a closure call's result, `get().nm()`, a conditional with an arm of more than one statement, `(if c { x := r; x } else { r }).nm()`, or a `match` expression, `(match o { Some(x) => x, None => r }).nm()`; the frame view rule refuses the slice form of all three, and only the string verdict stays open. Two argument shapes lend nothing yet. A struct, tuple, or array literal built at the call around a borrowed string, `name_of(Rec { name: s })` or `first([s, s])` over a string parameter `s`, hands back a result `free` accepts, though an enum constructor in the same position lends. A string destructured out of a tuple read from a container, `b, m := vec_get(pairs, 0)`, or out of a binding of that read, is no borrow, so freeing it releases text the vector still holds, and the same holds for a binding of any call's tuple result, `pair := reduce(xs, cut)` followed by `v, e := pair`, though `v, e := reduce(xs, cut)` written directly takes the call's verdict. A call written as a tuple literal member hands its binder the call's own verdict, destructured where the literal is written, so `a, b := (r.nm(), 1)` followed by `free(a)` is refused, or through a binding of the tuple, `pair := (sb_cstr(b), 2)` and then `c, m := pair` and `free(c)`; a member whose surface type is still open, a method's result among them, takes the pointer sentence, as a single binding of it does. The member records belong to the binding that made them, so a later binding of the name, in the same function or another, starts with none. A reassignment moves the record one way only. A `mut` string assigned a borrow, `t = vec_get(names, 0)` or `t = sb_cstr(b)` over a `mut t: string = "lit"`, is a borrow from that assignment to the end of its scope, so a `free(t)` before the assignment is accepted and one after it refused, and `mut t := s` over a borrowed `s` stays a borrow after `t = substring(t, 0, 1)`, so its free is refused and the fresh text wants its own name. An assignment inside an `if` statement, a `while` or `for` body, or a `match` arm demotes the binding past the end of that statement too, since the path through it may have run: `if c { t = sb_cstr(b) }` followed by `free(t)` is refused, so is an `if` whose other branch assigns fresh text, and so is a loop, though it may run its body no times. A branch that ends in `return` never reaches the code after it, so the borrow it assigned stays inside, while a branch that ends in `break` or `continue` reaches the code after the loop and carries it. A loop is walked until no binding takes a new borrow, so a view handed from name to name across iterations, `v = w`, `w = y`, `y = sb_cstr(b)`, reaches `v` on the third walk and `free(v)` after the loop is refused. A `mut` binding whose surface type is still open, `mut v := if c { ... } else { ... }` or `mut v := vec_take(vs, 0)`, is demoted the same way, with the pointer sentence. The demotion is the whole record, not a path: once a `mut` string is assigned a borrow on any path, every later free of it is refused, a free behind a flag that records which path ran included, `if isOwned { free(reply) }`, so owned text and borrowed text that share a name want two bindings. An assignment that hands a borrow to a binding a `defer` of the function frees or moves is refused where it is written, `'v' is freed by a defer when the function returns, so it cannot take a borrowed string; bind the borrow to a name of its own`, since the defer runs when the function returns and would free whatever the binding holds by then. A `char[]` slice of a string is no borrow of the string either: `cs: char[] = s[0..3]` over a heap `s`, followed by `free(s)` and `return cs`, is accepted, and a caller that reads `cs` reads whatever allocation takes the block next, `XYZ` after a `substring("XYZWV", 0, 5)` of the same size, as in 1.17.2.

A string borrow that passes the check is not always caught at run time, because a string carries no generation. A managed pointer's stale use faults by name through the generational check wherever the block went, but a string is a bare address, and the runtime can only judge the block it lands on. A free of a literal aborts with `fatal: free of a string literal or other constant at path:line; it was never allocated`, and a second free of a heap string whose block is still parked aborts with `fatal: double free at path:line`. Once another allocation in the same size class has taken the block between the two frees, the second free releases the new tenant's memory without a word, and a read through the stale string reads the new tenant's bytes. `b := get(a)` through a closure, `free(b)`, then `c := substring("world", 0, 5)` and `free(a)`, leaves `c` naming a block the next `substring` of that size takes, and `c` prints that string's text. This is a silent corruption, and it is why the residuals above are named rather than called safe: each one is a program the checker accepts and the runtime may not catch. A carried string length or generation would close it, and that is a change to the string's representation, not to this rule.

Owning removal is the sanctioned way out. `vec_take(v, i)` removes the element at index `i` and returns it to the caller as an owned value, and `map_take(m, k)` removes the entry for `k` and returns its value the same way. The returned value is the identical fat pointer the container held, reading the same block header at the same generation, so a taken managed pointer is now the caller's to `free`. Removal preserves order: `vec_take` shifts every survivor after `i` down one slot with a plain copy loop, so the surviving elements keep their sequence. Taking the last index shifts nothing, so `while vec_len(v) > 0 { x := vec_take(v, vec_len(v) - 1) }` drains a vector in `O(1)` per step, and this is the idiom the language teaches, since a forward walk over a vector being taken from skips the successor that shifted into the vacated slot. `vec_take` bounds checks exactly as `vec_get`, a negative index and one at or past the length both aborting with `fatal: vector index out of bounds`; `map_take` of a key the map does not hold aborts with `fatal: map_take of a missing key`, so probe with `map_has` first when a key may be absent.

`map_take` reclaims nothing. It removes the entry from the table and forgets it from the insertion order, and it hands back the stored value, but it frees no bytes, not the value's block and not the key's. A string key's heap bytes belong to whoever else holds the string, the copy `map_keys` returns or the caller's own binding, so removal and reclamation stay separate acts and the caller frees the value and the key on its own terms.

A hand written deep free of a linked tree is written with a worklist and owning takes, not with recursion. The recursive spelling stays inexpressible by design: a parameter borrows, so a node reached through a recursive call arrives as a borrow and cannot be freed there. The worklist idiom pushes the root into a `*Vector<*Json>`, then repeatedly takes a node off the back as an owner, matches it to free its payloads, pushes each managed child onto the list through another take, and frees the node last. `examples/jsonfree.dusk` is the whole shape: it parses a json document, emits it, and frees every node, string payload, object key, and backing buffer through this one loop.

Take asserts ownership rather than proving it. Pushing a borrowed pointer into a container and taking it back out forges an owner with no provenance, and the deep free deliberately does this to its own root, which is a borrow the caller handed in. The static single owner discipline does not flow through a container, which is an escape hatch the checker cannot see across, so `vec_take` and `map_take` mint an owner on the caller's word. This is stated plainly because it is the honest boundary: every misuse of it, a node taken from two containers and freed twice, a payload freed under two matches, a borrow laundered through a take and freed while its real owner still lives, faults named at runtime through the generational check, `fatal: use of a freed or stale pointer at path:line`, rather than corrupting silently. The forged owner is a checked capability backed by the generation, not a proof the checker verified.

The tree free contract is heap strings only. `free` of a string that is a literal rather than a heap allocation is a misuse the runtime names rather than a corruption it absorbs: the pointer lands inside the program image, the free path recognizes it, and the process aborts with `fatal: free of a string literal or other constant at path:line; it was never allocated`. A deep free is therefore safe only over a tree whose every string is heap allocated, which every `json_parse` result is, and a hand built tree carrying a literal string payload faults at that payload's `free`. The contract names the requirement rather than checking it at compile time.

The standard library ships this deep free as `std.json`'s `json_free(root)`, the worklist walk moved verbatim, the first standard library code to call the owning takes. It consumes `root`, freeing every node, string payload, object key, and backing buffer, so no pointer into the tree is valid afterward and a later dereference of any freed block faults named through the generational check. It requires a fully heap allocated tree, which every `json_parse` result is, and a hand built tree carrying a literal string payload faults by name at that payload's `free`, the same heap strings only contract above. A subtree reachable from two parents double frees, and the second free faults named rather than corrupting silently.

### Borrowing With a `ref` Binding

A binding normally takes its ownership from what initialized it, so a name bound from `alloc` owns the allocation and a name bound from another owner would copy it, which is refused. `ref` is the opt out: `ref alias: *Box = owner` and `ref alias := owner` both declare that the new name is a borrow of what the initializer already owns, so the alias reads and writes through the pointer while the original name stays the single owner that frees it.

```text
owner: *Box = alloc(Box { n: 1 })
ref alias: *Box = owner
println((*alias).n)
free(owner)
```

The word is the sanctioned answer to the copy of an owner reject. Writing `b: *Box = owner` is refused, ``cannot copy an owning pointer; bind a `ref` alias or `move` it``, and the message names the two legal outcomes: `ref b := owner` keeps one owner and adds a view, `b := move(owner)` transfers the ownership and retires the old name. A `ref` binding carries the obligations of any other borrow, so `free(alias)` is refused with `cannot free a borrowed pointer; only its owner frees it` and `move(alias)` with `cannot move a borrowed pointer; only its owner can be moved`. Chaining is transitive: `ref c := alias` is a borrow of a borrow, and no name in the chain but the original may free.

`ref` is a contextual word, not a reserved keyword. It introduces a borrowing binding only when the very next token is an identifier that begins one, so `ref` remains an ordinary name everywhere else and `ref: int64 = 5` declares a variable called `ref`. It does not stack with `mut`: `mut ref x := p` is a parse error, since a borrowing alias is a second view of one value rather than a slot to reassign, and a second view is written as a second `ref` binding.

One limit is named rather than hidden. Over a value with no ownership to track, a scalar among them, the marker is inert: `ref n := 7` is accepted and records nothing, since a scalar copies freely and owns nothing to borrow from.

A destructuring binding takes the word with the meaning the single binding gives it. `ref a, b := pair` declares every name it binds a borrow of what the value already owns, so the source stays the single owner that frees, `free(a)` is refused with `cannot free a borrowed pointer; only its owner frees it`, and `move(a)` with `cannot move a borrowed pointer; only its owner can be moved`. The borrow follows the member paths down, so a binder that holds a nested tuple hands it to the names a second destructure takes out of that binder: after `ref inner, tag := ((owner, 1), 2)`, the `view, count := inner` that follows binds `view` as a borrow and refuses its free. A binder with no ownership to track stays inert exactly as `ref n := 7` does, so the scalar member of `ref view, tag := (owner, 1)` copies as it always did and only the managed binder records a borrow. Before 1.13.2 the word was accepted grammatically here and recorded nothing for either name, so a binder that inherited a member's owner record could free a pointer the source still owned and the launder reached the generational check at the later use rather than a diagnostic; it is a check error now.

A collected value refuses the word outright, `a collected value is not borrowed with ref; copy it directly`, since a `collector<T>` has no owner to borrow from and no explicit release to protect. See [The Collected Heap and `collector<T>`](#the-collected-heap-and-collectort).

### Declaring an Owning Func

`owning func` generalizes the take blessing into a declared marker any top level func can carry. A func head marked `owning` declares that its call result is the caller's own value, so the caller may `free` it or `move` it exactly as it may a `vec_take` result, and the checker blesses every call to the func the way it blesses the standard takes, exempting the result from the container alias condemnation. `owning` is a context sensitive modifier in the func head, positioned like `async`: `owning func take_slot(pool: *Vector<*int64>, i: int64) -> *int64`, and after `export` when both appear, `export owning func ...`. A lone `owning` not followed by `func` is a parse error, `expected 'func' after 'owning'`.

The marker is a top level func's alone, and it is scoped to a return the runtime can backstop. It is mutually exclusive with `async`, stacking the two a parse error, since after `async` the parser already requires `func`. `export "C" owning` is rejected at the head, `an owning func cannot be an exported C function`, since an exported C function has a C calling convention and no dusk ownership. A method cannot be owning, `a method cannot be owning; owning marks a top level func`, rejected in the impl parser, since the blessing keys on a bare identifier callee and a method call could never bless anyway. A `foreign` function never admits the word: a foreign return is a C value with no generation to check. `main` cannot be owning, `main cannot be owning; nothing calls main to take its result`, which also pins the newline trap, a stray `owning` on its own line would otherwise attach silently to the next func head.

An owning func hands over the one value it owns, so its return shape is checked at the declaration. A `void` return is rejected, `an owning func returns the one value it hands over; it cannot return void`, and a tuple return is rejected, `an owning func returns the one value it hands over; it returns one value, not a tuple`, since a tuple would leave the ownership of each element undeclared. This means a fallible owning take, one returning `(*T, error)`, cannot be spelled under the one value rule; a take that may fail probes its input first instead. A `*raw T` return is rejected too, `an owning func returns a managed value; a raw pointer carries no generation to check`, since the marker's whole guarantee is a value the generation check can judge and a raw pointer carries none. A bare generic return is legal, the `vec_take` shape, `owning func take_id<T>(x: T) -> T`: at a managed pointer instantiation the result classifies as an owner, and at a non pointer instantiation the marker is inert, since only a managed pointer result is ever an owner, so an `int64` result copies freely and never false rejects as an owning pointer.

The body owes nothing statically. `owning` is a declared contract exactly as the take mint is: the checker trusts the marker and verifies no provenance, so a func that marks itself owning and returns a borrow, a `vec_get` still living inside its container, is a lie the checker accepts. The generation backstop carries the lie to a named fault at the misuse site rather than a silent corruption: the caller frees the borrowed element, and the later read of the still live slot faults, `fatal: use of a freed or stale pointer at path:line`, exactly as a doubled take does. The honest boundary is the take's, stated once more and scoped to a managed return: the marker is a checked capability backed by the generation, not a proof the body was verified.

The standard library's `vec_take` and `map_take` carry the `owning` marker themselves, so they bless through the one declared mechanism every owning func uses. The name and shape table that once recognized the two takes by name is gone, and the blessing is the declared marker alone: a call owns its result because the func head said so, not because the callee's name matched a list.

Match payload ownership tracks the subject. A `match` over a value whose binder is a managed pointer classifies that binder by how the subject was reached: under a deref of an owned pointer, `match *t` where `t` owns its allocation, a managed payload binder is an owner and may be freed or moved; under a borrowed subject, every binder borrows and freeing one is refused with `cannot free a borrowed pointer; only its owner frees it`. The raw binder and its annotated rebind agree with one voice now, so no spelling frees a payload binder under a borrowed subject or refuses one under an owned subject. A payload binder is also typed from the subject's enum, so `vec_len(items)` on a `*Vector<*Json>` payload infers its type parameter with no rebinding, and a binder whose declared type is an owner correctly demands `move` or direct use rather than a silent copy. A variant pattern that binds the wrong number of payload fields is a check error, `variant pattern '<V>' binds <got> of <want> payload field(s)`.

A `match` used as an expression carries ownership the same way, judged across its arms with one voice. The result takes the type of the value its arms yield, a managed pointer result laid out as the fat pointer every carrier uses, so `x: *int64 = match *t { Leaf(q) => move(q), Empty => alloc(0) }` builds and extracts the owned payload where both spellings once died in codegen. The arms must agree on that type: every value yielding arm is checked, and an arm whose value disagrees in width or kind, an `int32` beside an `int64` or a pointer beside an integer, is rejected, `the arms of a match expression must agree on type`, so the single result slot codegen sizes from the first arm is one every arm fits and no value is silently truncated to it. That agreed type is the match's own type, so a match bound or passed against an annotation is width and type checked like any value, and a match used as another match's arm value carries its type into the outer agreement. A literal arm is ranged against that agreed type the same way, so an arm yielding `300` beside an arm yielding an `int8` is refused, `literal 300 does not fit in 8 bits`; before 1.13.3 an inferred bind of such a match stored the literal into the arm slot truncated and the program printed the low bits, 44 for the 300 the source wrote in full. An arm body may end in a bare `match`, which value-izes into the enclosing match: the last statement of a braced arm body, when it is a `match`, becomes the arm's yielded value, so the inner match's arms supply what the outer arm hands up and no name is bound to carry it. Since 1.13.3 an arm body may end in an `if` the same way: a tail `if` carrying an `else` is an expression and value-izes into the enclosing match exactly as a tail `match` does, its branches supplying what the arm hands up, while an `if` with no `else` stays the statement it is everywhere, so an arm ending in one yields nothing and is refused by the rule below. This nests to any depth, and the type agreement and the ownership verdict penetrate every level, the inner match's agreed type carried into the outer agreement and the inner match's ownership judgment read as the arm's own rather than assumed. Every arm must yield a value this way or diverge: an arm whose block ends in a statement that stores nothing, an `if` with no `else` or a `while`, and does not `return`, `break`, or `continue` out of the match is rejected, `every arm of a match expression must yield a value or return`, which closes a hole where such an arm left the single result slot uninitialized and the outer bind read whatever the slot happened to hold. The arms must agree on the ownership of the result too: the result is an owner only when every arm yields an owner, a `move` of a payload binder, an `alloc`, an arm local fresh owner, or an owning call among them, and a borrow only when every arm yields a borrow. An arm that yields a bare owner binder without moving it is the copy of an owner and is rejected, ``cannot copy an owning pointer; bind a `ref` alias or `move` it``, the same message the statement position gives; an arm that hands out a fresh owner it allocated inside the arm is a move out, not a copy, and keeps its owner. Arms that disagree, an owning arm beside a borrowing one, are rejected at the odd arm, `the arms of a match expression must agree on ownership of its result`. A `match` over a borrowed subject yields a borrow through every spelling, so extracting a payload from it and freeing the result is refused as a borrowed free, and returning that result is refused the same way, `cannot return a borrowed match result; move the payload or return an owning call`, since a returned borrow would launder into the caller's owner. This verdict is recorded even when the bind carries no annotation: an `x := match *t { ... }` whose arms borrow records the borrow under `x` exactly as an annotated managed bind does, so a later `free(x)` is refused, `cannot free a borrowed pointer; only its owner frees it`, where without the recorded verdict the inferred binding's surface wildcard would hide the managed result and the borrow would launder into a free of a pointer the subject still owns. An arm cannot yield a lambda literal, `a match arm cannot yield a lambda; bind the function to a name outside the match`, since the arm's fat result slot has no shape for a closure value.

Some gaps remain, and they are named rather than hidden. An unannotated bind of a container read, `q := vec_get(v, 0)`, is a borrow even though a bare generic return is not substituted on the surface pass where ownership runs: since 1.17.3 a single binding whose type is still open records a borrow when its callee reads the result back out of an argument, so `free(q)` is refused with `cannot free a borrowed pointer; only its owner frees it`. The sentence names a pointer when the borrow check cannot recover the result's type. A result recovered as a string gets the borrowed string sentence, while a recovered scalar carries no borrow record, and this recovery is used only for the borrow verdict and does not change the binding's inferred type. A container read through an opaque callee, a lambda value or a function parameter, passes the check the same way, since the checker cannot see across the call to know the result aliases an argument; an interface method called directly is not opaque here, and answers with the join of its implementations, so `free(s.first())` over a `Shelf` whose implementation returns `vec_get(self.items, 0)` is refused with the call result sentence. A wrapper over that call does not carry the join to its caller: `func k(s: Shelf) -> *Box { return s.first() }` followed by `free(k(s))`, or by `b: *Box = k(s)` and `free(b)`, passes the check, and the next read through the element the vector still holds faults by name, `fatal: use of a freed or stale pointer at path:line`. The name and shape blessing of a user function named `vec_take` or `map_take` is gone: blessing is the declared `owning` marker alone, so a user func of either name that is not marked `owning` no longer owns its result, and a direct free of a container read inside such a call is rejected exactly as any other unmarked func's is. A program that leaned on the old by name recognition of its own `vec_take` marks the func `owning` to restore it; the flip is raise-only, never a silent loosening. A user `owning func` named after a builtin, `move` for one, is accepted and contributes a blessing but is unreachable, the builtin winning dispatch, a pre-existing reserved name class the checker admits and nothing can call. Freeing the result of a wrapper that returns a fresh box directly is rejected conservatively, where binding it to a name and freeing the name is accepted. Since 1.17.3 an unannotated bind of a generic passthrough over a borrowed pointer, `q := id(p)` where `p` is a parameter, is a borrow the same way, and `free(q)` is refused with the pointer sentence. For a managed pointer every one of these gaps is a leak or a named runtime fault, never a silent corruption, since the generation check stands behind every dereference and every free.

That backstop does not reach everything the checker accepts, and the rest is named here so no one reads the sentence above as covering it. A string carries no generation, so a string borrow that passes the check, a free inside a lambda literal of the lambda's own string parameter and the string form of the `Shelf` wrapper above among them, a `str_view` or `str_from_raw` view read after the string or buffer it views is freed, moved, or reassigned, and a `char[]` slice of a string read after the string's free, may release or read another string's block without a fault, as the borrowed string rule above states. A frame view carries no generation either, so every frame view escape the lifetime rules name as open leaves a view that reads a dead frame without a fault, a slice field returned or stored through a place rooted at a call result, `vec_get(v, 0).rows`, a direct assignment into memory only an opaque call keeps, and a view returned through a member whose type is an interface, a generic parameter, or an unannotated container read among them; see [Escaping Value Lifetimes](#escaping-value-lifetimes). A managed pointer converted to `*void` crosses the spawn capture rule unjudged, and a frame view the spawning frame assigns through it directly while the thread runs dangles the same way; see [What crosses a spawn](#what-crosses-a-spawn).

For a tree that would rather not track ownership at all, the collected heap still applies: a `collector<T>` owns its cells and reclaims unreachable ones without any `free`, which is exactly the shape a parser result or a long lived graph wants. Data that lives for the whole process can simply never free, which leaks nothing the process end does not reclaim.

### Dereferencing

Heap allocated values are dereferenced explicitly with the `*` prefix operator. Implicit dereferencing is not allowed.

```text
x: *int64 = alloc(100)
y: int64 = 10 + *x         // dereference x to get 100
```

### Scope Cleanup with `defer`

Use `defer` to run cleanup when the enclosing function scope exits, in reverse order of registration, including on an early return.

```text
p: *int64 = alloc(100)
defer free(p)              // runs at scope exit, even on early return
y: int64 = *p + 1
```

`defer` makes deallocation deterministic and visible without any ownership tracking.

A `defer` sits at the top level of its function. Registration is lexical and every return replays the list, so a `defer` inside a conditional or a loop cannot be honored and is a compile error. Dynamic registration is planned.

A `defer` reads the names in its deferred expression when it runs, at a function return. A name the deferred expression binds within itself, a `match` arm binder inside the deferred expression among them, resolves normally in that expression's own scopes; a name that reaches outward to the enclosing function resolves in the function frame the `defer` was registered in, not in whatever nested block is open at the return site. Because registration is confined to the top level of the function body, that frame is exactly the environment the `defer` was written against. A `defer println(x)` registered while `x` is the outer binding prints the outer value even when a nested block has shadowed `x` and returns from inside that shadow, so the block prints its own binding and the deferred read prints the frame's.

### Arena Allocation

An arena frees all of its allocations at once. Per object `free` is a no op. Arenas are the ergonomic answer to threading an allocator through code, and they fit a compiler's allocation pattern well.

```text
@import std.memory.arena

func build(using a: Arena) -> Tree {
    // every alloc here comes from the arena
    // nothing needs individual free; the arena is reset or dropped as a whole
}
```

### Debug Allocator

In debug builds the standard allocator tracks live allocations and detects three faults.

- Leaks. Heap not freed by program or scope end.
- Double free. Freeing an already freed pointer.
- Use after free. Freed memory is overwritten with a poison pattern so a stale read is visibly wrong rather than plausibly valid.

The leak and double free counters are read with `debug_leaks()` and `debug_double_frees()`. These are diagnostics, not language guarantees, and the poison pattern only makes a stale read conspicuous; it does not trap. The sound use after free and double free guarantee is the generational heap's, the default allocator, whose generation check faults at the dereference itself, not the debug allocator's poison.

The allocator tracks every block it hands out, with no cap. A freed block is poisoned and kept, never returned to the C allocator, so its address is never handed out again and its table entry is never removed; the table is keyed by address and grows as it fills, so a free is one lookup however many blocks are live. Through 1.17.3 the table held 4096 blocks and stopped tracking past them, so the free of any later block counted as a double free and its leak was never counted. A table that cannot grow is `fatal: out of memory`, never a silent stop.

The generational heap keeps its own gauges, read through `std.memory.heap`: `heap_live_blocks()` and `heap_live_bytes()` count the blocks allocated and not yet freed and the bytes their tenants asked for, a string's terminator included, and `heap_held_bytes()` is the capacity of every block the heap has taken from the C allocator, live or parked for reuse, which never shrinks and is what resident memory follows. Under `--sanitize=address` a freed block goes back to the C allocator, so there the held bytes drop with every free. The counters cover every allocation of the generational heap, `alloc`, `alloc_bytes`, string `+`, f-strings, `substring`, the standard containers, `read_file`, `env`, and the runtime's own records of a future or a spawned thread, which are live until awaited or joined. They do not cover a `using` allocator's blocks, the collected heap, task frames, closure environments, or channel rings. `heap_report()` prints the live totals to stderr, recomputed from the heap and checked against the counters, with a drift line if the two disagree; a `--heap-sites` build groups them by where each block was allocated, see [Heap Sites](#heap-sites).

### Safety

0.1.0 does no ownership tracking, so freeing is manual. `defer` and arenas keep cleanup deterministic, and the debug allocator catches mistakes in tests. Generational references for sound use after free and double free detection arrive in 0.2.0. A generation token rides inside each reference and is checked at dereference, so it survives copies.

A freed block is not handed back to the operating system. It is parked on the free list of its size class and reused by the next allocation in that class, whatever exact size that allocation asks for. Up to 1016 bytes a class spans sixteen sizes, and its blocks hold exactly what the C allocator would hand a request of that size anyway; past 1016 bytes each doubling splits into eight classes, so a block is never more than an eighth larger than the request it serves. The memory a program retains is therefore bounded by the most it ever held live in each class, not by how many distinct sizes it asked for over its life: a loop that allocates and frees one block of every size from 1 to 65520 bytes ends up holding one block per class it touched, under a megabyte. A block's generation never resets across reuse, so a stale pointer still faults at its next dereference whatever size the block was reused at.

### Runtime Faults

Six runtime checks abort the process by name rather than corrupting memory or returning a wrong value: an out of bounds array, slice, or string index; a null pointer dereference; a stale or freed pointer dereference, the generational check; a dynamic shift amount outside its operand's width; a call through an empty function value; and a method call on an empty interface value. Since 1.2.0 each one names the source location of the statement that raised it.

| Check                         | Message                                                |
| ------------------------------ | ------------------------------------------------------ |
| Bounds                        | `fatal: index out of bounds at path:line`              |
| Null dereference               | `fatal: dereference of a null pointer at path:line`     |
| Generational (use after free)  | `fatal: use of a freed or stale pointer at path:line`   |
| Shift                          | `fatal: shift amount out of range at path:line`         |
| Empty function value           | `fatal: call of an empty function value at path:line`        |
| Empty interface value          | `fatal: method call on an empty interface value at path:line` |

```text
fatal: index out of bounds at examples/x.dusk:7
```

A string index is a bounds check like an array or slice index since 1.17.3. The bound is the length the string carries, with the index at the length itself reading `0`, and the zero string's bound is `0`. The list above named a string index among the checked forms before then, and nothing checked it. An index through a `*raw char` carries no length and is not checked. [Strings](#strings) gives the rule.

A function value or an interface value the language builds always holds something to call: a lambda, a named function, or a struct boxed with its dispatch table. One that holds nothing reaches a program only through the raw layer, a `*raw` view of memory dusk never wrote, zeroed C memory or a block a C function hands back, read as a struct whose field is a function value or an interface. Since 2.0.0 a call through such a function value tests the code pointer first and aborts `fatal: call of an empty function value at path:line` instead of jumping to address zero, and a method call on such an interface value tests the dispatch table pointer before reading it and aborts `fatal: method call on an empty interface value at path:line`. The check sits on every call through a function value and every dynamic method call, wherever it is written: in an async body, on a spawned thread, inside a `map`, `filter`, `fold`, `reduce`, or `foreach` callback call, and through a `using` allocator of interface type, whose `alloc` is a method call like any other. A call made inside a standard library function, `vec_map` over an empty function value, names that function's line under the library's own path. A direct call of a named function, a method call the checker resolves statically, and a call of a lambda literal carry no check, since each names its target. A thread body, a pool task, or an event loop task handed to the runtime with no function aborts `fatal: call of an empty function value` with no location, since the call would happen in C.

Codegen interns one `"path:line"` constant per fault site at compile time, computed from the merged source's own line table, and passes it to the runtime function that raises the fault. The location names the statement that raised it, the same one however deep the expression underneath it that actually triggers the check, and holds the same way inside an async body, a lambda, or a nested loop as it does at a function's top level. Every other named fault, the async and task family included, still aborts with a bare message and no location.

A `free` of a string literal is refused at check since 2.0.0, `cannot free a string literal; a literal was never allocated`, and so is a `free` of an immutable binding a literal initialized, `cannot free 's', which holds a string literal; a literal was never allocated`. An initializer counts when it is a literal on every path: a literal, or an `if` or `match` expression whose every branch ends in one. The rule follows the binding the name resolves to, so an inner binding of the same name to a heap string is freed as usual, and it holds inside a `using` scope and under `defer`. A `mut` binding, a destructured binder, a field, and a helper that may return a literal are not judged at check, since the value they hold at the free is known only at run time, and freeing a literal through one of them is the run time fault `fatal: free of a string literal or other constant at path:line; it was never allocated`.

A `free` of a pointer dusk never allocated is undefined and goes unnamed. A C `malloc` result that crossed back into dusk as a `*raw T` carries none of the header the heap writes in front of a payload, and the runtime has no way to tell such an address from one of its own, so freeing one reads a size and a generation out of whatever bytes sit before it. Memory that came from the other side of the foreign boundary is released by the side that allocated it.

A second `free` of one block is caught in the allocator too, and aborts `fatal: double free at path:line`. The allocator knows the block and not the line that gave it up, so since 2.0.0 codegen hands every `free` of the default heap the location of the statement that makes it, the same `path:line` a dereference check carries, and the fault names the second free. The location is the free's own, so a double free made inside a standard library function, `vec_free` over a vector freed twice, names that function's line under the library's own path. A `free` that a `using` allocator's own method handles carries none, and its allocator reports what it reports. Through 1.17.3 the fault carried no location. A managed pointer rarely reaches it: the generational check catches that case earlier and more precisely, `fatal: use of a freed or stale pointer at path:line`, because the pointer's generation no longer matches the block's. The allocator's own guard is what covers the layer beneath, a raw or untracked block with no generation to compare. Since 1.15.1 it covers every parked block, the freed state being a bit in the block's own header, where the older guard remembered a fixed window of parked blocks and let a second free of anything past that window through without a word. A `--sanitize=address` build really frees, so there AddressSanitizer reports a stale dereference and a second free first, as a `heap-use-after-free` with the stacks of the allocation and the free, see [Sanitizer Builds](#sanitizer-builds).

One more misuse is caught inside the allocator rather than at a codegen emitted check, and since 2.0.0 it carries the location of the `free` the same way the double free does. A string literal, and every other constant the compiler parks in the program image, carries none of the allocation header the generational heap puts in front of a payload, so `free` on one used to read a size and bump a generation in read only memory and die by signal with nothing named. Since 1.14.1 the runtime tests the pointer against the loaded image, `[__executable_start, _end)`, before it touches the block, and a hit aborts with `fatal: free of a string literal or other constant at path:line; it was never allocated`. Neither the heap nor an mmap region ever falls inside that range, so a real allocation never trips it. The bounds are linker defined symbols, so the check is an ELF platform check: on a target that does not define them, wasm and Mach-O today, it compiles out and a free of a constant keeps its older undefined behavior. The range named is the executable's own, so a constant sitting in the read only data of a shared library the program loaded falls outside it and freeing one still dies by signal.

### Escaping Value Lifetimes

Added in 0.2.3, completed in 0.4.2, made interprocedural in 0.5.0. Two shapes of value hold a view into the returning frame rather than owning what they view, and returning either lets that view dangle the moment the frame is reclaimed. A slice into a frame local fixed array, an array literal or a range slice of one, dangles once its backing array is gone: `a slice into a local array escapes its frame; put the backing on the heap`. A closure that captures a frame local keeps that local alive only as long as its environment does, and returning the closure returns an environment about to be reclaimed: `a closure that captures a local escapes its frame; it cannot be returned`. A closure with no captures is a plain function pointer and returns fine, and a slice backed by a heap allocation or a slice parameter, whose backing the caller already owns, returns fine too. A range over an array that is no place views a copy in the current frame, so it is a slice into a local array for this rule. The base may be a call of a function, `three()[0..3]`, of a method, a generic, or an interface method, `h.row()[0..3]`, `ident(three())[0..3]`, `r.row()[0..3]`, a call through a function value or a field holding one, `g()[0..3]` or `fh.f()[0..3]`, a container read, `vec_get(v, 0)[0..3]`, a ternary, an `if`, or a `match` expression whose arms are arrays, or an array field of any of these or of a struct literal, `mkh().rows[1][0..3]`. A method called through a receiver the checker cannot type before monomorphization, a local bound from an interface method, a ternary with a call arm, or a match binder, is read off every declaration of the method's name, and a field read off such a base off every struct field of the name, so the base is an array only when some declaration could make it one; a generic struct's field reads the type arguments its instance carries, so `mkpair(s).a[0..3]` over a `Pair<string, int64>` views the string. A base nothing types, a generic call's result over a binder with no written type, a method some declaration of whose name returns an array or a type parameter, or a branch whose tail reads a name the branch declares, is refused where its range is returned or kept, `this slice's base has no type the checker can read here, so it may be a temporary array the slice outlives; bind the base to a name with a written type and slice that`, and a store through such a base is judged once monomorphization types it. Returning it, directly, through a binding, or through a call that passes it back, is refused with the same sentence. Keeping one in a container or a field is refused where it is stored, `a container or a field cannot keep a slice of a temporary array, a copy that is gone after the statement; bind the array to a name and slice that`, and a store written directly in a loop body, `for i in 0..3 { vec_push(v, mk(i)[0..3]) }`, where each pass overwrites the copy, is `a container or a field cannot keep a slice of a temporary array, a copy each pass of the loop overwrites; bind the array to a name outside the loop and slice that, or copy the elements to the heap`. The loop sentence covers that direct form only: a view of an array bound inside the loop body and stored outside the loop, `s := mk(i)[0..3]; vec_push(v, s)`, aliases the one slot the body local takes, and is not refused yet. Using the view before the statement ends, as an argument, a `.len`, an index, or a loop, is legal, and so is handing it to a callee that only copies its elements out, `add_all(v, three()[0..3])` pushing each into a vector or `tally(acc, three()[0..3])` summing them into a struct, in a loop too, since nothing keeps the view. The destination is read at the level it is written, so `put_at(ss[0..3], i, mk(i)[0..3])` over a slice of slices keeps the view and is refused. A callee whose summary marks the slice as kept, a store of it or a call that hands it to code the summary cannot see, refuses it at the call even where that code only reads the elements; bind the array to a name and slice that.

The check is flow sensitive and driven by the declared return shape, not only the returned expression's own syntax, so it follows a value through a binding, an alias, or a match before it reaches the return, and it sees through every carrier a fat value can ride in: a bare return, a tuple returned by literal or by name, a struct or enum returned by literal or by name, a fixed array of a reference shaped element, and any of those nested inside a generic field, at any nesting depth. `return xs[0..3]` from a `T[3]` local is caught directly; so is `return (row, 1)` when `row` is that same slice, `return Wrapper { items: row }`, `return [row, row]`, and a generic struct field that resolves to the same slice type once monomorphized. A managed pointer escape is not part of this check: dusk has no address of operator, every pointer is heap allocated, and the runtime generation check already catches a stale one at the dereference that follows. A frame view stored through a `*raw T` itself is not part of it either, whether the frame writes it directly, `(*pr).rows = local[0..4]`, or hands the raw pointer to a callee that does, `keepr(pr, local[0..4])`: the raw pointer layer is the same FFI boundary honor system a foreign pointer rides on, outside the escape walk by design, so keeping a view backed while a `*raw T` holds it is the caller's responsibility. Only the store whose own path is the raw pointer is exempt. A `*raw T` carried inside a managed pointer or a by value aggregate hides nothing, and the store rules below judge that destination like any other.

The 0.4.2 check above is intraprocedural: it walks one function body and stops at a call boundary, so a view laundered out through a call it cannot see into used to dangle uncaught. `func passthrough(s: int64[]) -> int64[] { return s }`, called on a slice into a frame local array and returned again by its caller, handed back a dangling view with no diagnostic. Since 0.5.0 escape enforcement is interprocedural, driven by a summary computed for every function and lambda literal: which parameters a return value may alias, which pointer parameters' pointees the return value may expose, which parameter's view may be stored into a place another parameter reaches, and which parameters are handed to `chan_send` or `chan_try_send`, directly or through a helper that itself does the same. A method's summary treats its by pointer `self` as the first parameter, so a method that stashes a frame view through `self` or sends `self` into a channel is caught the same way a plain function is. Since 1.17.3 a method call is a call like any other in the summaries that contain it: methods and functions converge in one fixpoint, a method call the checker resolves statically applies the method's summary with the receiver as argument 1 and the written arguments numbered from 2, and the return check counts the receiver, so `record.rows_of()` over a `Record` holding a slice of a local array, returned from the frame that owns the array, is refused, `this call may return a view of argument 1, which views the current frame`, directly or through a wrapper function that makes the call. A method call is checked with its receiver as argument 1 wherever the method comes from. A receiver keeps its type through a chain of method calls, `record.copy().rows_of()`, a generic call, `pick(record, other).rows_of()`, a container read, `vec_get(records, 0).rows_of()`, a conditional, `(isFirst ? record : other).rows_of()`, and a member destructured out of a tuple, so each of these applies the method's own summary. An unannotated binding keeps the receiver type the checker recovers from its initializer, a container read, `first := vec_get(items, 0)`, a method's result, a generic helper's, `b := pick(a, a)`, or an unwrapped map read, `it := unwrap_or(map_get(entries, key), fallback)`, and keeps it through an `if` expression, a ternary, a `match` expression whose arms agree, a tuple literal member bound by destructuring, and a generic wrapper's instantiated result, so a later `first.total()` applies `total`'s own summary rather than the opaque refusal, and a binding that shadows it inside a block holds its own recovered type only there. The recovered type serves the escape walk alone and never becomes the binding's inferred type. A read only method and the built in `ignore()` discard are never opaque merely because their receiver's surface type is still open, while a method or a function typed field the program declares under the name `ignore` keeps its own behavior, so a declared `ignore` that stores a frame view through its receiver is refused. A call through a value of interface type, a binding boxed straight from a struct, `viewer: Viewer = record`, a parameter, or a struct field declared with the interface and read off a parameter, `b.v.view()` inside a helper that takes `b: Box`, applies the join of every implementation of that method in the program, so `viewer.view()` over an interface boxing a `Record` that holds a slice of a local array, returned from the frame that owns the array, is refused, and so is the same call made inside a helper that takes the interface, or a struct holding it, as a parameter, at the helper's caller. In the frame that owns the backing, an interface value read out of a member of a local aggregate does not carry the view to the join, a gap named below with its neighbors. The receiver's stores count the same way: `stasher.stash(holder)` through an interface whose implementation writes `self.rows` into `*holder` is refused, `argument 1's view is stored into argument 2 and may outlive this frame`, and so is `record.me().stash(holder)` through a chain.

A store into a destination the caller cannot tie to a binding it tracks is refused at the call rather than followed. When a call's summary, a method's or a plain function's, stores a frame view into a receiver produced by a call, a method chain, a container read, a generic helper, or a conditional, or into a value of interface type, the call is refused, `this call may store a view of the current frame beyond it; put the backing on the heap`, or `this call may store a closure that captures the current frame beyond it; put the captured backing on the heap` for a frame capturing closure. So over a `Sink` whose methods write their slice argument into `(*self.holder).rows`, `make_sink(holder).keep2(local[0..4])`, `vec_get(sinks, 0).keep2(local[0..4])`, `keeper.keep(local[0..4])` through an interface boxing the `Sink`, and `via(keeper, local[0..4])` through a helper that takes the interface are each refused. The rule holds one or more calls down, since a helper's summary keeps such a store rather than dropping it. A store inside the helper whose destination has no binding of its own, a call result, a method chain, a conditional, or a container read, flows to whatever parameters or captures the destination value came from, so `viah(h, local[0..4])`, where `viah(q: *Holder, xs: int64[])` runs `make_sink(q).keep2(xs)`, is refused at the call, `argument 2's view is stored into argument 1 and may outlive this frame`. When the destination's origin is unknown the summary records the source as sent, and the caller gets the conservative channel sentence. A store through a local the helper binds itself, whatever the local's value already carries, reads the helper's own frame relation, described below, to learn where the local leads, and since the relation ignores statement order, a link made after the store counts as one made before it. A local the relation ties to a parameter records a flow into that parameter, so a helper that points a fresh sink at its `h` through a `ref` alias, a `for` binder, a passthrough call, or a closure it makes before the relink and calls under another name, through `run0(g)`, a ternary pick, or a rebinding, or registers the store with `defer` before the relink, and then stores its slice argument through the sink, is refused at the caller's call with the flow sentence, and so is a helper that attaches a fresh node to the caller's list and then stores into the node, or stores into the node first, from a callback handed to `foreach` among others, and attaches it afterwards. A parameter of function type counts like a pointer, since a call through it is opaque and may keep what it is handed, so a helper that stores its slice argument through a fresh sink and calls its callback `k(inner)` on the sink's holder is refused at the caller's call, `this call may store a view of the current frame beyond it; put the backing on the heap`, whatever the callback does with the holder, a callback that only reads it included. A parameter typed by a bare type parameter that the relation ties to the store's destination takes the flow there, as a pointer parameter does, whatever the helper does with it afterwards. The one exception is a parameter the helper itself stores whole into a slot of a raw pointer in the same class, `grown[(*b).len] = x` or `(*m).vals[i] = v`. It is in the class as an element the buffer keeps, and since a generic body cannot index or dereference a value of a bare type parameter, a store into a sibling slot never writes through it, so `vec_push` and `map_put` record no flow into their element. A parameter the class holds any other way, handed the buffer by a call or a method, takes the flow at a store into a slot unless the helper also stores it whole into a slot of the class, and so does every parameter at a call's store into a slot, `keepp(slots[0], xs)`, since the callee writes through what the slot holds. A parameter the helper both stores whole into a slot, `slots[0] = q`, and hands the buffer some other way, `tie(q, p)`, is read as an element the buffer keeps, so a frame view stored into the buffer's slot goes unjudged and the caller's sink views a dead frame, an open shape 1.17.2 accepts as well. The exception reads the helper's own statements, not a lambda's body, so a parameter only a lambda stores into a slot, and every parameter of a lambda's own walk, takes the flow. A `keepvia<S>(q: S, xs: int64[])` that stores `xs` through a fresh sink and then reaches `q.point(inner)` by any route, directly, through a lambda local `g := lambda (w: S) -> void { w.point(inner) }` and `g(q)`, through a member of a struct literal or of a call's result, `mk2(q, q, true).item`, or through a helper one call down, `unbox(q, q)`, is refused at the call, and so is a generic helper that stashes a frame view next to such a parameter in a struct that holds both. A value of the type parameter that the helper only stores into a cell the store never reaches stays outside the destination's class and records no flow, and a generic helper that hands a heap holder to a callback that only reads it, `run1(lambda (w: *Holder) -> void { println((*w).rows[0]) }, h)`, builds. A `for` binder, a `match` binder, or an inner `let` spelled like a parameter is its own binding inside its block, and so is an inline lambda's parameter inside the lambda's body, so a store through one of them reads the relation as a store through a local, never as a store through the parameter it shadows. A store through a place that crosses a call handing back its argument, `(*(*id(s)).h).rows = xs`, is a store through that argument's binding. A lambda's own summary reads the ties its body and the lambdas inside it make, leaving out the lambda's environment, which ties every parameter, capture, and result of the lambda together for a caller holding it as a value: a lambda local tied to one of the lambda's parameters records a flow into that parameter, one tied to a binding the lambda captures records the capture flow, and a tie the enclosing function makes between bindings the lambda captures is the enclosing function's to judge, through its own walk of the same body. In the relation, a lambda parameter spelled like a binding of a frame around the lambda still shares that binding's node, as every declaration of one name in enclosing frames does, so the lambda's own summary reads that node as its parameter as well. A local tied to a send or an opaque call records the send. A local the helper's result reaches through any return but a bare return of that local makes the result read the stored value, and so does a bare return of a name the helper declares more than once, a binder or a shadow, since the declarations share one node and the return may name another of them, so a caller returning `build(local[0..4])`, where `build` attaches a fresh node to the list it returns and then stores its argument into the node, `make(local[0..4])`, where `make` stores its argument through its sink's holder and returns `(*s).h`, or a helper that stores through a `for` binder spelled like the `ref` alias it returns, is refused at the return, `this returns a pointer to an object that stores a view of the current frame`. A deferred statement is walked again at the end of its body, where it runs. A local the helper returns bare and nothing else, `mk(xs)` storing `xs` into a fresh sink it returns, records only that the result reads `xs`, so a caller that keeps `mk(local[0..4])` in its own frame builds, and a local the relation ties to nothing outside the helper records nothing. Wrapping the store in another function, a method, or a lambda keeps it. The summary reads a vector's growth as the vector copying its own elements, so a helper that pushes into a vector a context struct holds beside the caller's slice, `vec_push((*lx).out, (*lx).src[(*lx).pos] * 2)`, records a store of the context into itself, and the relation ties the vector to the slice through the struct literal: a `tokenize(xs)` that builds `p: *Lexer = alloc(Lexer { src: xs, pos: 0, out: o })`, calls `step(p)`, and returns `o` reads as returning `xs`, so a caller returning `tokenize(buf[0..4])` over a frame array is refused, `this returns a pointer to an object that stores a view of the current frame`, though only integers reach the vector. The refusal is wider than the program: passing the vector to the helper apart from the context, `step(p, o)`, pushing in the loop that drives the context, or keeping the helper to the context's scalar fields, `bump(p)`, builds, while a helper that copies the slice itself into an output the context holds, `(*(*lx).out).rows = (*lx).src`, is refused, since there the output does hold the caller's slice. A view a struct literal puts into memory a local points at is read back through that local: a helper that returns `(*c).rows` after `c: *Holder = alloc(Holder { rows: xs })` returns its argument `xs`, so a caller returning `pass(local[0..4])` is refused, `this call may return a view of argument 1, which views the current frame`, and a view of the frame read back the same way and copied into a parameter's holder, `(*h).rows = (*s).rows`, is refused with the direct store sentence. A member read straight out of a struct literal or a fresh allocation, `Holder { rows: xs }.rows` or `(*alloc(Holder { rows: xs })).rows`, reads what the literal holds the same way, so a helper returning either returns its argument, though a dereference of any other call result, `(*idh(c)).rows` over a passthrough `idh`, is not followed. A member whose type can hold no view, directly or behind a pointer, reads nothing back, so reading the output vector of integers out of the context, `(*p).out`, carries no view of the slice beside it, and a `tokenize` that pushes in its own loop and returns `(*p).out` builds. A member read through a dereference carries the pointer it is read through, so each `std.bufio` read, `bufreader_read_byte`, `bufreader_read`, and `bufreader_read_line`, whose refill hands the reader's source `(*b).r` to calls the summary cannot see into, a foreign read for a descriptor and a copy into a raw buffer for a string, records its reader as sent, and a reader read out of a struct carries the struct. A context `ctx: *Ctx = alloc(Ctx { br: b, rows: local[0..4] })` handed to a helper that runs `bufreader_read_byte((*ctx).br)` is refused at the call with the channel sentence, and so is the same read written in the frame that owns the array, though nothing leaves the frame. The refusal is wider than the program: handing the context literal straight to a parameter that takes it by value, passing the reader apart from the slice, `step(b, local[0..4])`, keeping only the reader and scalars in the context and handing the slice beside it, reading through the reader's own binding, `bufreader_read_byte(b)`, or putting the rows on the heap builds. A member of a generic struct typed by the struct's own type parameter is a value of that parameter whatever the parameter is spelled like, so a method called on it, `w.item.rows_of()` over `struct W<T> { item: T }` beside a declared `struct T`, is a call the summary cannot see into, never the declared type's method. In the frame that owns the backing the same call returned is still accepted, one of the open shapes named below. A generic function's own type parameter is read the same way, whatever it is spelled like, a builtin type such as `string`, `Future`, or `int64`, or a struct or interface the module declares. A parameter typed by one is a destination a store may reach, as a pointer parameter is; a method called on a value of one, `q.keep(xs)` inside `put<Q>(q: Q, xs: int64[])` beside a `struct Q`, is a call the summary cannot see into; and in a result built over one, `*Vector<Quiet>` from `vecq<Quiet>(q: Quiet)`, each position that names one has no type the caller can name, so a method called on an element read out of it is a call the summary cannot see into as well. The members around those positions keep their types: the `Stats` beside the `T` in `scan<T>(xs: T[]) -> (T, Stats)` is the caller's `Stats` and its `total()` the method `Stats` declares, and the `depth` of the `*Node<T>` that `mknode<T>(x: T)` returns is an integer, while the member at the `T` position still carries whatever view the argument handed in.

A call that stores a frame view through a pointer, a pointer receiver or a pointer written as an argument, or through a struct, tuple, or array that reaches one, follows the pointer to learn what it names. The store is accepted when the destination is memory the current frame owns. The checker decides that from one relation over the whole function. Every initializer, assignment, `ref` binding, destructure, `for` and match binder, deferred statement, and lambda body ties together the names a pointer may travel between, and every call ties its arguments and its result the way the callee's own relation says it may, so statement order, branches, and loops never matter. A place with no root binding of its own, one written through a passthrough call's result, `same(s)`, or through a container read, ties the stored value to every name the place mentions. The destination is frame owned when its class holds no parameter or borrow of one, no binding a lambda captures from an enclosing frame, no value the function returns, and nothing an opaque call may keep. Declarations of one name share a node when they sit in one frame or one frame encloses the other, so a name declared twice or shadowed in an inner scope is frame owned only when no declaration of it reaches past the frame, and a sink declared in each of two sibling blocks, or in a loop body and the block after it, is frame owned when both are. A lambda local spelled like a name of the frame around it shares that name's node, and the enclosing declaration sits outside the lambda's frame, so a view of the lambda's frame stored through the lambda local is refused whatever the enclosing name holds, and renaming the local makes it the lambda's own. A closure's store is judged from the closure's own frame, where every name of the enclosing function is a capture, so a closure that stores a view of the enclosing frame into memory that frame allocated, `g := lambda () -> void { s.keep2(v) }` over a sink `s` and a slice `v` of an array both declared in the enclosing function, is refused, `this call may store a view of the current frame beyond it; put the backing on the heap`, and so is the same store in a callback handed to `foreach`, though nothing outlives the enclosing frame. Both refusals are wider than the program: the same store written in the enclosing function, and a closure that stores a view of its own frame into a sink it allocates itself, are accepted. So `p.set(local[0..4])`, `(*p).set(local[0..4])`, and `setf(p, local[0..4])` over a `p: *Buf` the same frame allocates and frees are accepted, and so are a struct literal handed by value around such a pointer, a by value `Sink` a constructor returns, a pointer a lambda hands back from the frame's own locals, and a by value buffer whose `*raw T` storage the frame allocated itself. Every local in the destination's class keeps the store's escape flag, so returning `p` or sending it afterwards is still refused, `this returns a pointer to an object that stores a view of the current frame`. A destination that reaches a parameter is refused at the call. A pointer written as an argument gets the borrow sentence: `kv(s, local[0..4])` over `s: *Sink = alloc(Sink { h: h })`, with `h` a parameter and `kv` storing through `s`, is refused, `a frame view is stored through a pointer that borrows argument 1 and may outlive this frame`, and so is a local pointer that reaches the parameter through a struct field, a container read, an unwrapped `Maybe`, or a struct literal that embeds the parameter's vector. The method form, `s.keep2(local[0..4])` over the same `s`, gets the store sentence above, and so do the by value struct forms, `keep_value(Sink { holder: holder }, local[0..4])`, where `holder` is the caller's pointer parameter and `keep_value` writes its slice into `(*sink.holder).rows`, the same call over a binding of the `Sink`, and `sink.keep2(local[0..4])` on that binding. Each would leave the caller's holder viewing a dead frame. Only a parameter the checker links to the destination itself keeps the borrow sentence. Any other destination is refused with the store sentence too: one the relation ties to a parameter, a capture, a returned value, or an opaque call, whatever order the statements run in. That covers a sink relinked to the caller's holder on one branch only, `if flag { relink(s, h) }` before `s.keep(local[0..4])`, a relink that follows the store inside a loop, a deferred store that runs after a relink, a relink through a passthrough call or a `for` binder, a store inside a lambda whose own local was relinked to a capture, a relinked root that an inner scope shadows, a sink attached to the value the function returns, and a by value buffer whose `*raw T` storage came from a parameter. A vector whose header a helper copies from a parameter's vector, field by field or as a by value return, is a borrow of that parameter and gets the borrow sentence. A direct assignment through such a destination, `(*(*s).h).rows = local[0..4]` after `relink(same(s), h)`, is recorded in the function's escape summary and refused, `a view of the current frame is stored into a place reachable through parameter 1, which outlives it; put the backing on the heap`. A direct assignment of a frame view raises the escape flag of every local in its destination's class, as an accepted call store does, so whatever binding the function returns that memory through is refused at the return. In a function that allocates two sinks `s` and `t`, ties them on one branch, `if c { (*t).h = (*s).h }`, writes `(*(*s).h).rows = local[0..4]`, and returns `t`, the return is refused, `this returns a pointer to an object that stores a view of the current frame`. The same store with a `t` the relation never ties to `s` returns `t` legally. A destination of interface type and one built from a value the checker cannot resolve, `alloc(Sink { h: pick(h, h) })`, get the store sentence as well. A by value receiver that reaches no pointer, `b.set(local[0..4])` over a local `Buf`, writes the frame's own copy and stays legal, and heap backed views stay legal through every one of these forms. A refused store raises the escape flag of every local in the destination's class and records where the view went in on the destination's root, so a later return, send, or spawn capture of any of them is reported as well. A store edge into an argument that holds no place a view could land in writes nowhere the caller holds and is not followed: a literal, an f-string, an increment, the result of a unary or binary operator other than a dereference, or a binding whose type is an integer, a float, a `bool`, a `char`, a `rune`, or a `string`, so `mk(7, local[0..4])`, `mk(n + 1, local[0..4])`, and `lookup(n, local[0..4])` over `n: int64` build over a generic helper that keeps its first argument beside the slice in memory of its own. A binding typed by a type parameter is no such argument, whatever the type parameter is spelled like, and neither is a call's result or a conditional written as the argument, `mk(vec_len(v), local[0..4])`, `mk(sizeof(int64), local[0..4])`, or `mk(n > 0 ? 1 : 2, local[0..4])`, each refused, `this call may store a view of the current frame beyond it; put the backing on the heap`, though the value is an integer; binding the value to a local first, `k := vec_len(v)`, builds.

A closure counts as the bindings it captures. A lambda handed to a call, or bound and then handed, ties the destination to whatever those bindings reach, and a call through a function value returns whatever the value's captures reach, so after `redirect(s, lambda () -> *Holder { return h })`, where `redirect` stores `f()` into `(*s).h`, the local `s` reaches the parameter `h`, and a later store of a frame view through `s` is refused with the borrow sentence. The value's declared result type filters that: a result that holds no reference, a number, a bool, a character, a string, an error, or a struct, enum, or tuple built of those alone with its type arguments included, such as `Maybe<int64>` or `Result<int64, error>`, returns nothing the captures reach, so `apply(lambda (x: int64) -> int64 { return x + k }, 2)` stored into a parameter's vector builds. The filter reads the declared result of a function value the call names, a binding or an array element, and not of a struct field: a call through a function typed field keeps what the lambda in the field captures, whatever result the field's type declares, so over `cfg := Cfg { f: lambda (x: int64) -> int64 { return x + k } }`, `vec_push(out, cfg.f(4))`, `vec_push(out, (cfg.f)(4))`, `vec_push(out, (*cfg).f(4))` over an allocated `cfg`, and an unannotated `r := cfg.f(4)` pushed afterwards are each refused, `argument 2's view is stored into argument 1 and may outlive this frame`, `(*acc).total = cfg.f(4)` through a parameter `acc` is refused with the direct store sentence, and handing `cfg` to a helper that pushes `cfg.f(4)`, or the field itself to `vec_map(v, cfg.f)`, is refused with the channel sentence and the flow sentence, though only an integer leaves the frame. The refusal is wider than the program: annotating the binding, `r: int64 = cfg.f(4)`, binding the field first, `g := cfg.f` and then `g(4)`, calling through an array element, `fs[0](4)`, or returning the call from a function declared `-> int64` builds. A generic helper that calls a parameter whose result names one of its own type parameters, `maybe_map`, `vec_fold`, or the `bind` a `do` block desugars to, is read at each call by what it is handed: when every such callback declares a result that holds no reference, or captures nothing, the call returns only what its arguments reach, and otherwise it returns what the callbacks capture as well. The steps a `do` block desugars to declare no result type, so a `do` block whose steps capture a binding of the frame keeps the captures until a declared type filters them: `r := do Maybe { x <- half(a); x + k }` stored into a parameter's vector, or its payload stored, `vec_push(out, unwrap_or(r, 0))` or `vec_push(out, v)` in the `Some(v)` arm of a `match` over `r`, is refused with the flow sentence, while `r: Maybe<int64> = do Maybe { ... }`, and the block returned from a function declared `-> Maybe<int64>`, build. A result typed by a pointer, a slice, a fixed array, a function, an interface, or a type parameter the call cannot pin keeps the captures, so `make(lambda () -> *Node { return alloc(Node { v: k }) })` still reaches `k`'s frame, and a return or an annotated binding whose own declared type holds no reference carries no frame view whatever its value was computed from. Two lambdas that declare parameters of one name stay apart, and a function value bound once and reassigned only at the top of the function body, never read as a value, captured, or deferred, is called through the closure it holds at that point, so a call after reassigning it to a lambda that only reads its argument is checked against that lambda alone. A callee that allocates fresh memory and stores it into two of its arguments ties them in its own relation, so `share(s, o)`, pointing both at one fresh `Holder`, ties the caller's `s` to the parameter `o`, and a frame view stored through `s` afterwards is refused at that store.

The relation errs toward refusal: each approximation it makes ties or marks more than the program can, so it may refuse a legal store, and a store it is asked about is accepted only when the relation finds the destination frame owned. It ignores statement order and blocks, so a relink after the store, on a branch never taken, or through a declaration of the same name in another block counts. A range's bounds and a slice's bounds are operands like any other, so a call written in one counts: `for i in relink_at(s, h)..1` before `s.keep(local[0..4])` is refused. A helper's store into an element of a slice, `rows[0] = xs`, consults the relation as a store through a pointer does, so a slice that takes the caller's rows on one branch is refused at the call. A struct the frame allocates around a parameter's pointer is tied to that parameter, so a frame view a helper stores into another of its fields, `setnote(c, local[0..4])` over `c: *PSlot = alloc(PSlot { item: h, note: heap_rows() })`, is refused, `a frame view is stored through a pointer that borrows argument 1 and may outlive this frame`, though `c` dies with the frame; a struct that holds no parameter pointer takes the same store and builds. A call's result or a conditional written as an argument is a destination whatever its type, since the check reads no type off either, so `mk(vec_len(v), local[0..4])` is refused where `k := vec_len(v)` and `mk(k, local[0..4])` build. A name a local declares somewhere in the function and the module also declares as a function is read both ways wherever it appears, as the local's value and as the function, so a call to the function from outside the local's block applies the function's summary, and a call through a bare name the module declares as a function applies that function even when an enum declares a variant of the same name. A generic parameter is taken to carry a reference whatever it is named, a struct's name or a built in type's, `string` among them, included, and a value of one has no type the relation can name, so `x.point(h)` inside `tie<Quiet>(x: Quiet, h: *Holder)` applies every method named `point`, not only the one a struct `Quiet` declares. A function's call to itself returns everything the function returns, so a sink pointed at `walk(h, n - 1)` inside `walk`, which returns `h`, is tied to the caller's holder. A function that returns another call's result, where that result reaches past the frame, returns memory past its own frame too: over `recv2(ch)`, which returns `recv1(ch)`, which returns what it took off a channel, `x.keep(local[0..4])` with `x := recv2(ch)` is refused. Calling an async function makes a task that keeps every argument until it runs, so each argument reaches outside the frame and the task holds them all: a sink handed to `first_row(s)` and given a view of a frame array afterwards is refused. The built in error methods `exists`, `toString`, and `ignore` tie nothing, and `check` ties its handler to the error and to nothing else, so checking the error a call returns beside a pointer leaves the pointer's class as it was. A helper's escape summary reads them the same way: an error carries no view of a frame, so `exists`, `toString`, and `ignore` record nothing, and a helper that tests the error a call returns beside a view of its parameter, `rest, e := skip_zeros(xs)` and `e.exists()`, keeps nothing for its caller. The handler handed to `check` is an argument of a call the summary cannot see into, so a view the handler captures is taken as kept, and the error itself, which a tuple destructure binds beside its sibling, is left out. A method of one of those four names called on a receiver the summary cannot type is read as the error's own only when no impl in the module declares a method of that name and no struct a field of it. A `None` is no value and ties nothing, and a payload free arm pattern spelled like a variant binds the scrutinee only when the function reads that name as a value somewhere. A call through a function value ties every argument to everything the value's lambdas capture, and a capturing lambda handed to a helper that stores the lambda's result counts as storing the lambda, so the `redirect` call itself can be refused. Functions that call each other are summarized together: each pass starts every call back into the cycle from the narrowest summary or the one the last pass computed, and the passes repeat until every summary a call back read equals the one the pass computed for it, so the cycle's summaries are the least ones its bodies allow. A cycle still moving after 24 passes reads the widest summary at every call back, every argument reaching outside and the result holding them all. So over `fa(b: *Buf, xs: int64[], n: int64)`, which stores `xs` into `(*b).rows` when `n` is zero and otherwise calls `fb`, which calls `fa` again, `fa(b, local[0..4], 3)` over a `b` the frame allocates and frees is accepted, as the same helper written as one function always was, and a pair that relinks a sink to the caller's holder is refused at the caller's later store, `this call may store a view of the current frame beyond it; put the backing on the heap`.

The relation answers for the stores it is asked about: a call store, a bound lambda's capture store at its call, a callback's capture store at the higher order builtin it is handed to, a direct store the escape summary records through a parameter or a capture, and a direct store into memory the function returns. Every local declared before a direct assignment that shares its destination carries the view to its own return, send, or spawn capture, and a `match` payload binder bound later out of one of them carries it to a send or a spawn capture, a payload typed by the enum's own type parameter included, whatever the scrutinee's type. When the function hands the destination's class out through anything but a local declared before the assignment, a closure's result, a `match` or `for` binder bound after the assignment, a name declared more than once in the function, such as an arm binder spelled like an outer local, a call's result, or a field of another value, the assignment itself is refused, `this assignment stores a view of the current frame into memory the function returns; put the backing on the heap`, and the return gives no second refusal. So `(*(*s).h).rows = local[0..4]` before `return get()`, where `get := lambda () -> *Holder { return (*s).h }`, is refused at the assignment, and so is the same store before a `match` that returns the holder out of a `Maybe` built earlier, whatever the arm's binder is named, or before `return fut` over the future of an async call handed `s`. Whether a direct assignment's destination reaches past the frame through an opaque call is not put to the relation, nor is a destination rooted at a call result unless the escape summary ties it to a parameter, so two direct stores stay open past 1.17.3, each named in its own paragraph below: a direct assignment into memory only an opaque call keeps, and a store into a place rooted at a call result. The raw pointer layer sits outside the relation by design.

A callback handed to `map`, `filter`, `foreach`, `reduce`, or `fold`, written inline or bound to a local first, is judged at the builtin's call by the stores its body makes through bindings it captures. The callback's element parameter takes the view an element of the collection carries, judged as a `for` binder over the collection is, and a fold's accumulator takes the seed's view as well. A callback that stores an element through a binding it captures, a parameter or a binding the relation ties past the frame, is refused, `this call stores a view of the current frame into a place that outlives it; put the backing on the heap`, and a callback that stores it into a binding the frame owns raises that binding's flag for its own egress check, so `foreach(views[0..1], lambda (ys: int64[]) -> void { t.keep(ys) })` is refused over a sink `t` built around a parameter's holder and builds over a sink the frame allocates and keeps, until the view is returned out of it. An element whose type can hold no view hands nothing over, and an element of a binding's collection whose type the checker cannot see, a type parameter's, is judged as an indexed read of the collection is, so a generic helper that pushes the elements of an array built from its own parameters into a parameter's vector builds. An element of a frame array whose type the checker sees is judged as a `for` binder over the array is, so a callback storing one through a captured parameter is refused even when the array holds only heap rows, a caller's pointers, or struct literals, and so is the same store through a sink built around a parameter's holder written as a `for` loop over the array or through an index; building the collection on the heap, or taking it as a parameter, builds. A closure the frame built is a view of the frame, but a call through one whose declared result holds no reference returns nothing it captures, so a callback over a frame array of closures, or a bound lambda called directly on one of them, that pushes what the closure returns into a parameter's vector, `foreach(steps[0..2], lambda (f: (int64) -> int64) -> void { vec_push(out, f(3)) })`, builds, as the same push written as a `for` loop over the array does. A store the callback's own body already reports is reported once, at the store. A view the callback captures from the enclosing frame, rather than receives as an element, is judged from the callback's own frame as any closure's store is, so storing it into a sink the enclosing frame allocated is still refused, as above. Nine shapes stay open past 1.17.3, and 1.17.2 accepts each of them. A callback's sinks, a send inside it or the element handed to another function value, are not judged at the builtin. A bound callback handed to a builtin one call down records no flow into the helper's summary. A callback reached through an alias, a ternary, a field, an array element, or a function typed parameter is not judged. A store a call makes into the callback's own parameter, a fold accumulator or a pair element, `keepp(acc, ys)` or `acc.keep(ys)` inside a `fold` callback, is not judged, while a direct assignment through one, `(*acc).rows = ys`, is refused at the store. An unannotated `map` result drops its elements' views, and `filter` over pointer elements drops the view on the summary side. A read back through a dereference of a call result other than a fresh allocation is not followed. A field read through a binder in an arm of a `match` expression, and a copy of the whole pointee, `*y`, drop the binder's view. A member read straight off a struct literal or a fresh allocation in the frame that owns the backing, returned, `return Holder { rows: local[0..4] }.rows`, directly or through a binding of it, `ys := Holder { rows: local[0..4] }.rows` and then `return ys`, or handed to a call, `keepp(h, Holder { rows: local[0..4] }.rows)`, and a member read by value off a conditional or a `match` that yields such a literal, is not judged as the view it is. A member read straight off the literal or the allocation and assigned into a parameter's holder, `(*h).rows = Holder { rows: local[0..4] }.rows`, directly or through a binding of it, is refused with the direct store sentence. A sink a helper's summary records, a parameter the helper may send across a channel or hand to a call the summary cannot see into, is judged at the call only when the argument is rooted at a binding, so a frame view written inline as the argument, inside a struct literal, `give(Rows { rows: local[0..4] }, h)`, or an array literal, `gives([111, 222, 333, 444], h)`, as a call's result, a conditional, or a dereference, `(*p)`, is not judged, where the same view bound first, `r: Rows = Rows { rows: local[0..4] }` and then `give(r, h)`, is refused with the channel sentence.

A method call the checker still cannot resolve is opaque the way a closure value is, and its receiver is one more argument of that opaque call, which may return, store, or send it, so a frame view in the receiver is refused with the opaque call sentences, `this call may store a view of the current frame beyond it; put the backing on the heap` and, in return position, `this call may return a view of argument 1, which views the current frame`. Reading through an interface inside the frame that owns the backing stays legal: `v.view()[1]` and `holder.viewer.view()[2]` over a local view read as before. A container read wrapped in an enum keeps the view it carries, so returning `map_get(entries, "user")`, or a helper's `Maybe.Some(vec_get(values, 0))`, over a container holding a slice of a local array is refused the same way. A pointer projected out of a parameter keeps the parameter as its origin, so `ref alias := (*outer).inner` followed by `(*alias).rows = local[0..4]` is refused, `a view of the current frame is stored into a place reachable through parameter 1, which outlives it; put the backing on the heap`, as the same store spelled through `outer` itself always was. A callee the summary cannot see through, a closure value, a function parameter, or a lambda bound to a struct field, is opaque, and an opaque call defaults to rejecting a polluted argument, a managed pointer whose pointee a store has already touched, a bare frame slice, or a frame capturing closure, rather than accepting one it cannot prove clean. The summary resolves every name by lexical scope. A `let`, a `for` loop variable, or a match payload binder that shadows an enclosing binding, a parameter included, holds its own type and value only inside its block, so a return after the block sees the binding it shadowed: `for value in counts { ... }` followed by `return value.rows` reads the parameter `value`, and returning a view the parameter carries is refused at the caller. A call through a name that a local, a parameter, or a capture binds reaches that binding and never a module function or builtin of the same name, and a straight `step := helper` resolves to `helper` only when no parameter, lambda parameter, module function, or builtin shares the name `step`; otherwise the call is opaque, so a function parameter named `step` called after an inner `step := helper` block is the opaque parameter it is. Enforcement runs on the surface pass; the ground, types only pass monomorphization drives never repeats it.

Escape flags now travel with an alias, not only with the binding a view was first assigned to. Every binding introduction site, a `let`, a tuple or struct destructure, a match payload binder, a `for` loop variable, and a plain assignment, links the new name into the alias group of every managed pointer, or pointer reaching value, its initializer touches; storing a frame view through any member of the group raises the whole group, so `st := Store{c: c}`, `p := st.c`, and a loop variable bound the same way all keep a later escape of `c` linked back to `st` or `p`. The link only forms for a type that can reach a managed pointer, a bare pointer, an aggregate with one buried inside, or a generic field erased to the unknown type; a slice or a scalar member links nothing, so a clean sibling field or a scalar read through the same binding is never falsely tainted. A `match` payload typed by its enum's own type parameter, the `T` of `Maybe<T>`, links whatever the scrutinee's type. When the scrutinee's type is written or recovered from its initializer the binder takes the payload's type from it, so over `m: Maybe<*Holder> = Maybe.Some(s)`, with `s` holding a slice of a local array, `Some(y) => { return y }` is refused, `this returns a pointer to an object that stores a view of the current frame`, and the binder keeps the recovered type for method selection, so a method called on it applies its own summary. A field read through such a binder in an arm of a `match` statement takes its type from the recovered payload type, so `Some(y) => { return (*y).rows }` over the same option is refused, `a slice into a local array escapes its frame; put the backing on the heap`, and so is `(*h).rows = (*y).rows` copying it into a parameter's holder. When neither the scrutinee's written type nor its initializer names the payload's type, the binder carries the scrutinee's view and aliases it, as a binder of an enum the checker cannot resolve does, and a field read through it carries the view too. So over `m := Maybe.Some((*s).h)`, an option built inline as the scrutinee, a `for` binder over a slice of options, a catch all arm that binds the option and matches it again, a tuple destructure, or a field of a generic struct literal bound with no annotation, `Some(y) => { chan_send(ch, y) }` after a frame view is stored into the holder, `Some(y) => { return y }` over an option wrapping such a holder, and `Some(y) => { return y.item }` over one wrapping a cell around it, are refused, while a scalar field read through the binder, `(*y).n`, carries nothing. A field read through a binder in an arm of a `match` expression, and a copy of the whole pointee, `*y`, are not judged this way and drop the view, one of the open shapes the callback paragraph above lists.

A lambda's own frame is a frame like any other. Since 1.17.3 a store inside a lambda body of a view of the lambda's frame into memory a captured binding reaches is refused: `a view of the lambda's frame is stored into a place reachable through the captured 's'`. The views are the ones a function's frame has, a slice of an array the lambda declares and a closure the lambda builds, and a closure built inside a lambda counts even when it captures only enclosing names, since its environment is laid out on the frame that evaluates the literal. The captured binding reaches memory that outlives the lambda the way a caller's object outlives a callee's, so `(*s).handler = lambda (x: int64) -> int64 { return x + k }` over a lambda local `k`, and `(*c).rows = local[0..4]` over a lambda local array, each left a view the enclosing function read after the lambda returned. A store a call makes on the lambda's behalf counts the same way: `set_handler(s, lambda (x: int64) -> int64 { return x + k })`, where `set_handler` writes its function argument into `(*s).handler`, and `store_rows(s, inner[0..4])` over a lambda local array, where `store_rows` writes its slice through `s`, are each refused with the sentence naming `s`. Only a place reached through a dereference or an index counts: a field of a captured struct value is the lambda's own copy and dies with it, so a store there is legal. The rule follows a capture through what the lambda makes of it: a local alias, `ref alias := cell`, a member destructured out of a captured tuple, a pointer projected out of a captured struct, `ref alias := (*outer).inner`, and the result of a call the checker can see into, `ref alias := vec_get(cells, 0)`, each reach the captured binding's memory, and a store of a frame view through any of them is refused with the sentence naming the captured binding itself, `cell`, `holders`, `outer`, or `cells`, not the alias. Heap backed data stored through the same aliases stays legal. When the captured binding is a parameter of the enclosing function, the store is reported once, with the parameter sentence. The `esc` dump shows the site as `store lo:hi capture s`.

Two residuals stay open past 0.5.0. A frame view stored directly through a `*raw T` parameter, or by a callee handed the raw pointer, is still outside the escape walk, the same honor system boundary the FFI layer has always carried: the raw pointer layer speaks no generation and the escape summary makes no attempt to trace a view once a raw pointer holds it, so keeping the backing alive while a `*raw T` names it is the caller's responsibility. Since 1.17.3 a raw pointer carried inside a managed pointer or a by value aggregate is judged by the call store rule above like any other destination: `b.put(local[0..4])` over a by value `RBuf { data: store, n: 0 }` built from a `*raw int64[]` parameter `store` is refused with the store sentence, and the same buffer over storage the frame allocated itself, `alloc_bytes(64)`, is frame owned and accepted. A local raw pointer the relation ties to a parameter is a local like any other, so `q[0] = Rows { rows: local[0..4] }` after `q: *raw Rows = p` over a raw parameter `p` is refused, `a view of the current frame is stored into a place reachable through parameter 1, which outlives it; put the backing on the heap`, while the same store written through `p` itself, or made by a callee handed `p`, stays the caller's responsibility. And an alias buried inside an aggregate a call returns is not yet surfaced: `wrap(c)` returning `Store{c: c}` forms no edge from the binding that receives the struct back to the pointer argument `c` itself, so a store through the returned struct's field and a separate, later use of `c` on its own can read clean when the two in fact name the same escaped view. Closing it needs the summary to expose a per field alias inside a returned aggregate, not only a whole parameter relation, and is left to later work. A nested enum variant's payload carries the same latent gap, not yet alias linked to the binding that built it, though this stays safe today since a locally constructed enum copies its payload into the enum's own storage rather than aliasing the argument; the two gaps close together the day enum payloads alias instead of copy.

The relation the call store rule reads also reaches the neighbors of the lambda rule above. A slice of a captured fixed array, `(*o).rows = arr[0..4]` where `arr` is an `int64[4]` of the enclosing function, is refused with the lambda frame sentence, since a capture is copied by value into the lambda's frame and the slice views the copy rather than the enclosing function's array. A lambda's own parameter is a parameter like a function's, whoever calls the lambda: a store of a view of the lambda's frame into memory the parameter reaches is recorded in the lambda's escape summary and refused at the store, `a view of the current frame is stored into a place reachable through parameter 1, which outlives it; put the backing on the heap`, so `run(lambda (p: *Holder) -> void { local: int64[4] = [1, 2, 3, 4]; (*p).rows = local[0..4] })`, where `run` allocates the holder it hands the lambda, and a lambda a function returns, `return lambda (target: *Holder) -> void { local: int64[4] = [111, 222, 333, 444]; (*target).rows = local[0..4] }`, are each refused. When the relation also ties the parameter to the enclosing function, `lambda (p: *Srv) -> void { k: int64 = 41; (*p).handler = lambda (x: int64) -> int64 { return x + k } }` bound to a name and called, `f(s)`, bound and handed to a call, or written in place as an argument beside the pointer the callee hands it, `apply(o, lambda (p: *Holder) -> void { ... })`, the store is reported once, with the lambda frame sentence. The verdict is right and the sentence is loose: it names the binding the relation reached, `the captured 's'` for the argument `f(s)` passes or `the captured 'g'` for a lambda bound to `g` and handed on, so a pointer that came in as an argument reads as a capture. A lambda that stores through a parameter of the lambda around it is checked from the frame the call is written in, so `put(local[0..4])` inside `lambda (target: *Holder) -> void { ... put := lambda (xs: int64[]) -> void { (*target).rows = xs } ... }` is refused, `this call stores a view of the current frame into a place that outlives it; put the backing on the heap`.

A direct assignment into memory only an opaque call keeps is outside the walk past 1.17.3. In a function that allocates `s: *Sink` and the `Holder` it points at, hands `s` to `chan_send(ch, s)` over a channel parameter, and then writes `(*(*s).h).rows = local[0..4]`, the assignment is accepted, and whoever receives `s` reads a dead frame without a fault, as in 1.17.2. An async call is the same shape, since the task it makes keeps every argument until it runs: after `chan_send(fs, reader(s))` hands the future of an async `reader` over a channel parameter, the same assignment is accepted, while returning that future instead makes the store one into memory the function returns, which is refused, as above. The call forms of the same store, `keep(s, local[0..4])` and its method twin, are refused with the store sentence in both, since the relation counts the channel and the task as keeping `s`; the direct assignment has no sentence of its own yet.

A place rooted at a call result is outside the walk past 1.17.3. Over a vector a helper builds around a record holding a slice of a local array, `v := build(local[0..4])`, `return vec_get(v, 0).rows` is accepted, and so are `return mkr(local[0..4]).rows` and `(*h).rows = vec_get(v, 0).rows` through a parameter `h`, while the same read through a binding is refused for the plain call, `r := mkr(local[0..4])` and then `return r.rows`, and for the store, `r := vec_get(v, 0)` and then `(*h).rows = r.rows`. A vector the frame fills itself, `vec_push(v, R { rows: local[0..4] })`, is refused at the push once the function reads the vector into its return or into a parameter, `this call may store a view of the current frame beyond it; put the backing on the heap`, since the relation ties the vector to that destination. A store into such a place written directly in the frame that owns the backing is refused when the escape summary ties the call's result to a parameter: `(*make_sink(h).h).rows = local[0..4]`, `(*pick(h, h)).rows = local[0..4]`, and `(*vec_get(v, 0)).rows = local[0..4]` over a vector holding `h` each give `a view of the current frame is stored into a place reachable through parameter 1, which outlives it; put the backing on the heap`, as the same store spelled through `h` itself always did. It stays outside the walk when the call's result reaches past the frame some other way: `(*f()).rows = local[0..4]` through a closure that returns `h`, `(*b.get()).rows = local[0..4]` through a method of a by value `Box` holding `h`, and `(*pick((*s).h, (*s).h)).rows = local[0..4]` over a sink `s` whose holder the function returns, or that it hands to `chan_send`, are each accepted, though the same store written inside a helper is refused, at the helper's call for the closure, the method, and the sent sink, with the channel sentence, and at the caller's return for the returned holder, with `this returns a pointer to an object that stores a view of the current frame`. Each accepted form hands the caller a view that reads a dead frame without a fault.

A frame view returned through a member whose type is an interface, a generic parameter, or an unannotated container read is outside the walk past 1.17.3, in the frame that owns the backing. An interface value read out of a member of a local aggregate never reaches the join: a struct field, `b: Box = Box { v: r, r: r }` and then `return b.v.view()`, the same through a heap box, `return (*b).v.view()`, an array element, `return xs[0].view()` over a `Viewer[2]` built from `r`, and a member destructured out of a tuple, `q, n := p` over a `(Viewer, int64)` and then `return q.view()`, are each accepted, and so is the member rebound first, annotated or not, `k: Viewer = b.v` or `k := xs[1]` and then `return k.view()`, while `k: Viewer = r` bound straight from the record is refused. A method call on a field whose declared type is a generic parameter, `return w.item.rows_of()` over a `W<R>` holding a slice of a local array, is accepted the same way. So is a field read off an unannotated binding of a container read, `r := vec_get(v, 0)` over the vector `build(local[0..4])` returns and then `return r.rows`, or `ys := r.rows` and `return ys`, where the annotated binding `r: R = vec_get(v, 0)` and the whole record, `return r`, are refused. The same member handed to a helper, `boxview(b)` returning `b.v.view()`, is refused at the call, since the helper's summary reads its parameter whole. Each accepted form hands the caller a view that reads a dead frame without a fault.

A closure that returns a view of a captured parameter carries the parameter to the call through it, since a call through a function value returns whatever the value's captures reach. `func get(xs: int64[]) -> int64[] { f := lambda () -> int64[] { return xs }; return f() }`, called on a slice of a local array and returned again by its caller, is refused at that caller, `this call may return a view of argument 1, which views the current frame`, as `return xs` written in `get` is, and a closure that captures a slice of its own frame's local array and returns it is refused at the lambda's return. Through 1.17.2 the closure formed no edge from its result to the parameter, and the caller read a dead frame without a fault.

An interface value is a fat pointer, a data pointer paired with a vtable pointer, and boxing a concrete struct into one works correctly when the interface value sits inside a struct field, an enum variant's payload, or an array element: the struct literal, the enum constructor, and the array literal each box the concrete value into the field, payload, or element's fat pointer as they build it, so a later method call dispatches through the stored interface exactly as it would through a bare interface binding. Boxing a struct to an interface does not work at every position, though. Returning an interface value by value is rejected outright, since the boxed payload would sit in a frame slot that dangles the moment the function returns: `returning an interface value is not supported; return the concrete type or a pointer to it`. The reject reads the declared return type and refuses an interface value embedded at any depth, not only a bare one: an interface member of a returned tuple, a struct field or an embedded field that resolves to one, an enum variant payload, an array element, and the pointee of a returned pointer are each caught, since every one hands back a fat interface value whose data pointer still names the returning frame's boxed concrete value. A function returning `(Shape, int64)` or `*Shape` from a frame local dangles exactly as a bare `-> Shape` does and is refused with the same `returning an interface value is not supported; return the concrete type or a pointer to it`. This closes a hole a related repair opened: once a tuple carrying an interface member could be built rather than dying in `clang`, an interface returned inside one read a dead frame slot at runtime, so the return walk now sees the carrier and rejects it at check. An interface value inside a tuple passed as an argument, distinct from a return, is rejected where it is written rather than accepted and miscompiled: `an interface value inside a tuple is not supported; return or pass the concrete type, or box it outside the tuple`.

A slice of a concrete struct type and a slice of an interface type share the same two word shape at the machine level, `{ ptr, len }`, which makes reinterpreting one as the other compile clean and read every element as a boxed interface at runtime, silently corrupting memory. Passing, assigning, or storing an existing slice value where a slice of an interface is expected is rejected as this covariance: `cannot pass a slice of '<concrete>' as a slice of interface '<iface>'; a slice of concrete values cannot be reinterpreted as a slice of interfaces`. An array literal of concrete structs coerced to a slice of an interface is exempt, since it boxes each element as it coerces rather than reinterpreting an existing buffer, and a slice of an interface passed where a slice of that same interface is expected is exempt for the same reason: it is not a reinterpretation at all.

### The Collected Heap and `collector<T>`

dusk ships a second managed heap beside the generational one: a conservative, mark and sweep collected heap, opted into per value through the `collector<T>` wrapper type and its minting expression, `collector<T>(e)`. Nothing lands on the collected heap by default; a value is collected only because a program wrote `collector<T>(e)` naming it, so the ambient allocator, `alloc`, and the generational heap's dereference checking are unaffected by a program that never mentions `collector`.

A collected block carries the same sixteen byte header a generational block carries, an eight byte size word followed by an eight byte generation word ahead of the payload, so the generational dereference check that faults on a stale generation reads a collected block's header exactly as it reads a generational one's. The two heaps differ only in how a block is retired: an explicit `free` retires a generational block by bumping its generation and parking it, while a collected block is retired only by a collection, which scans the roots, marks what a root can still reach, and bumps the generation of everything left unmarked.

`collector<T>` mints one of three kinds of collected value, chosen by the element type `T`.

- **Plain.** `T` a scalar, a managed `*T`, a string, or a struct built only of those. The block holds the value the way a managed `*T`'s block holds its pointee, and `*c` or a field read on `c` derefs through it exactly as an ordinary managed pointer would, the same generation check firing on every dereference.
- **Closure.** `collector<F>(lambda ...)`, `F` a function type. The lambda's environment is built on the collected heap instead of the frame or the generational heap a plain closure would use, so the closure keeps working after the frame that wrote it has returned.
- **Slice.** `collector<U[]>(e)`. The backing is deep copied onto the collected heap, one level, so a slice into a frame local array becomes a legal source: the copy severs the view from the frame that built it. This kind is legal only when `U` is immortal safe (below); a slice of slices, a slice of closures, or a slice of interfaces is rejected, since the one level copy immortalizes the outer buffer and nothing an element of it points at in turn.

**Minting is escape neutral.** A collected value is not a frame view: its block sits on a heap that outlives every frame, so a `collector<T>` value returns cleanly, bare or embedded in a tuple, struct, or array, exactly like any other clean value. The mint itself, though, is an outliving sink the same escape check already runs on a `return`: an argument to `collector<T>(e)` that carries a frame view, a closure over a frame local or a managed pointer whose pointee a store has already tainted, is rejected at the mint, since collecting it would copy that view onto a heap the view's own backing does not outlive. The one exception is a slice source: `collector<U[]>(e)` deep copies the backing onto the collected heap, so a slice into a frame local array is a legal argument there, the copy severing the view from the frame that built it, exactly as the slice kind above describes. The closure kind carries the matching capture rule: every capture in a `collector<F>(lambda ...)` must itself be immortal safe, a scalar, a managed pointer, a string, a nested `collector<..>`, or an aggregate of those, and a managed pointer capture whose pointee already stores a frame view is rejected even though the pointer itself is immortal safe, since the view it points at is not.

**No `free`, no `move`, no `ref`.** A collected value is never freed, moved, or borrowed with `ref`; all three are compile errors, `a collected value is not freed; the collector reclaims it` among them. Passing or storing a collected value copies it by value, the same rule an ordinary managed pointer or scalar follows: there is no ownership to transfer, because there is no explicit release to hand off. Reclamation happens only when a collection finds no root reaching the block.

**Thread confinement.** The collector is single mutator: it runs only on the one thread it anchors to the first time a collected block is minted or a collection is forced, in practice the thread that runs `main`, since the collector's root scan walks that thread's stack and no other. A collected value is only sound to hold on that same thread, and the checker enforces the confinement at compile time rather than leaving it to an off thread runtime abort. Rejected outright: a `Channel<collector<T>>`, since a same thread channel's ring buffer sits outside every root the collector scans; a `spawn` or `submit` capture of a collector value, since a worker thread's private environment is the same kind of unrooted store; boxing a collector value into an interface, since the boxed payload would need to travel wherever the interface value travels; and a managed pointer whose pointee reaches a collector value across any of those same crossings. Allowed: a `Future<collector<T>>` and an async func that returns a collector value, since a future completes on the loop thread and `async_run` is that same anchor thread's own bridge into the loop; and a same thread container, `Vector<collector<T>>` among them, since the container's backing buffer is itself a generational block the collector's registry already scans as a root.

The confinement checks a value that is directly a `collector<T>`, not a struct that merely carries one as a field. Boxing a struct with a collected field into an interface is allowed: an interface value is itself barred from crossing a `spawn`, a `submit`, or a channel, so the collected field behind it can never reach another thread, and confinement holds transitively without a separate check on the field. The direct case, boxing a bare `collector<T>` value into an interface, stays rejected, `a collected value cannot be boxed into an interface; it stays on the main thread`. That reject is a deferred boxing path rather than a confinement rule: a bare collected payload has no stable home in an interface's fat pointer yet, and lifting the limit is later work, not a hole in the thread rule.

**`collector` is a contextual reserved word.** `collector<` starting a type or an expression position is read as the start of a `collector<T>` type or a `collector<T>(e)` mint. A named binding called `collector` compared against something else, `collector < n`, still parses as an identifier: the parser looks far enough ahead to tell the two shapes apart before it commits to either reading, so naming a variable `collector` stays legal everywhere outside that one ambiguous shape.

**Widening is one way.** A `collector<F>` value passes anywhere a plain `F` is expected, and a `collector<U[]>` value passes anywhere a plain `U[]` is expected, since a collected value's representation is exactly the value it wraps and no conversion runs. The reverse direction does not hold: a plain `F` or `U[]` never becomes a `collector<F>` or `collector<U[]>` implicitly, and a bare lambda literal handed where a `collector<F>` parameter is expected is only accepted at a direct top level call, where the compiler rewrites it into the equivalent mint; at a method argument or through an indirect call the same bare lambda is rejected, with the explicit `collector<F>(lambda ...)` form named as the fix. Only the explicit mint runs the escape and capture checks that make a wrapped value immortal safe.

**Cost and collection.** A mint is one allocation on the collected heap. Collection is amortized: it runs automatically once the byte debt since the last collection crosses a threshold that doubles with the live set, at whichever mint trips it, and a program can force one directly through `gc_collect`. The scan is conservative: every word on the anchor thread's stack between a collection point and the thread's high water mark, every collected reference reachable through the generational heap's own live registry, and every root region the async substrate registers for a task frame or a closure environment, is read as a possible pointer and, where it lands inside a live collected block, keeps that block and everything it in turn reaches. A conservative scan only over retains: a stray word that merely looks like a pointer keeps a block alive one collection longer than it needed to, never the reverse. This is mark and sweep, not moving: a collected block never relocates, so a raw address into one stays valid across a collection for as long as the block itself stays live. A precise, moving collector is not this one. The scan does not depend on the optimization level the program was built at. It brackets the anchor thread's real stack base, recorded when the collector anchors rather than inferred from the frame layout an unoptimized build happens to produce, and it spills the callee saved registers into the scanned region before it walks, so a pointer a register allocator kept in a register instead of a stack home is still read as a root. A `dusk build --release` therefore collects exactly as a plain build does.

`std.memory.collector` wraps the collector's control and gauges: `gc_collect` forces a collection now, and `gc_live_blocks`, `gc_live_bytes`, and `gc_collections` read its counters. It does not offer a `Collector` type implementing `Allocator`. The `Allocator` interface hands back an untyped `*void`, which would erase the `collector<T>` tracking the checker relies on to keep a collected reference confined to its anchor thread, so a collected block routed through the allocator seam could cross a channel or a spawn boundary as a bare pointer with no diagnostic and be swept while a worker thread still held it. Closing that hole needs the checker to track whether a value is collected through the allocator seam itself, and is left for later work; the typed `collector<T>` mint stays the one checked surface for collected memory. A function parameter declared with an undeclared type name is itself rejected at check, `unknown type '<name>'; no type of that name is declared or imported`, so a phantom `Collector` parameter written to probe for a collector allocator type is a compile error rather than a silently accepted unknown.

### The `main` Function

`main` is a special function with a flexible signature. All parameters are optional.

```text
func main() -> int32 { ... }
func main(argc: int32, argv: string[]) -> int32 { ... }
func main(argc: int32, argv: string[], using allocator: Allocator) -> int32 { ... }
```

`main` returns an `int32` exit code. `0` means success. An `int64` result, an older spelling, rides the same register and exits with its low bits. Any other result is refused at check, `main returns its exit code as an int32, or void to exit 0; it cannot return a tuple`, since the C entry reads one integer register as the status: a string or an error would hand it the low bits of a data pointer, and a result past two words, `(string, error)`, is passed through a hidden pointer the C entry would take for `argc`. These rules are the entry point's: a method named `main` is an ordinary method. Since 2.0.0 `main` may return `void`, nullary or with `(argc: int32, argv: string[])`, and the program then exits 0, at the end of the body or at a bare `return`: the body is emitted as an internal function, `main.d`, and the C entry calls it and returns 0. Through 1.17.3 a nullary void main exited with whatever its last call left in the return register, and the argc/argv form and every wasm build of a void main failed. Since 2.0.0 the strings `argv` holds are copied once at startup into static blocks, each with its length, so an argument prints, compares, indexes, and slices as any string does, and a `free` of one aborts `fatal: free of a string literal or other constant at path:line`, as a free of a literal does. If `main` declares a `using allocator` parameter, the program runs with that allocator as the ambient allocator. With no allocator parameter the default heap allocator is used.

The allocator form is planned. The compiler rejects it until the entry wrapper that constructs the ambient allocator lands, so a program never reads a garbage register where the allocator should be.

---

## Functions

### Declaration Syntax

Functions are declared with the `func` keyword.

```text
func name(param: Type, ...) -> ReturnType {
    // body
}
```

### Pass By Value, Always

All function parameters are passed by value. There are no reference types.

```text
func foo(x: int64) -> void {
    // x is a copy
}
```

When a pointer is passed, the pointer itself (the address value) is copied, not the heap data it points to. The callee can dereference the copy to read the heap value. The original allocation is still owned by the caller.

```text
func foo(p: *int64) -> void {
    y: int64 = *p + 1   // reads the heap value through the copied pointer
}

func main() -> int32 {
    x: *int64 = alloc(100)
    defer free(x)
    foo(x)              // passes a copy of the pointer, caller still owns the allocation
    return 0
}
```

For large heap allocated data, the caller passes a pointer to avoid copying.

### No Overloading

Two functions cannot share a name with different signatures. Generic functions are a different feature and are allowed.

```text
func id<T>(x: T) -> T { return x }   // one generic function, monomorphized per use
```

A generic instantiates over concrete types only. An interface cannot be a generic type argument: `Box<Speaker>` is rejected with `an interface cannot be a generic type argument; generics are monomorphized over concrete types`, since monomorphization stamps one copy per ground type and an interface names a set of types, not one. A generic that should range over an interface's implementors takes the interface as a plain parameter or field type instead, where the value carries its vtable. The reject reads the type argument as written: a bare interface name is refused, and an interface behind a constructor is a carrier of interface values and stays legal, so `Box<Speaker[]>`, `Box<Speaker[2]>`, and `Box<*Speaker>` are each accepted, at any nesting depth and through a generic field of another generic, since every element there is already the two word fat value dispatch expects. The ordinary conversion rules still apply inside the carrier: a slice of concrete structs handed to a `Box<Speaker[]>` is refused exactly as the non generic field case is, `cannot pass a slice of 'Dog' as a slice of interface 'Speaker'; a slice of concrete values cannot be reinterpreted as a slice of interfaces`, since one word of payload cannot be read as a two word fat value.

A type parameter in scope names that parameter wherever the body spells it, a value position included: `sizeof(K)` inside a body generic over `K` reads the type parameter, never a variant some enum elsewhere in the program happens to spell `K`, since the parameters a signature declares are consulted before any variant table. The reading matters most across an import boundary, where the other way round an importer's own enum would decide how library source it never wrote reads its own type names.

An argument is checked against its parameter's type by every spelling it can take, a named local, a literal, a call result, and a struct field access alike. A field of a concrete struct resolves to its declared type and checks there: `str_eq(n.name, "x")` where `name` is an `int64` field is rejected `argument N has the wrong type` at the call, not left untyped to surface later as an IR type error in `clang`. A field whose base is generic or otherwise unresolved stays permissive.

A builtin call name is reserved. A function cannot be declared with the name of a builtin the checker and code generator resolve first, `move`, `alloc`, `free`, `sizeof`, `hash`, the print family, and the functional builtins among them, since the builtin wins the call and the declared body would be silently dead code, a call to it reaching the builtin rather than the function. A top level declaration of such a name is refused, `'<name>' is a builtin; a function cannot take its name`, and so is a function a `foreign` block declares under one, `'<name>' is a builtin; a foreign function cannot take its name`, since a call of the name would lower as the builtin and never reach C. A builtin is also not a value: it lowers only where it is called, so its bare name bound, `f := str_view`, handed to a higher order builtin, `map(xs, str_ptr)`, or passed as an argument is refused, `'str_view' is a builtin, not a value; wrap its call in a lambda`, and a lambda that calls it is the value. A binding of such a name is refused only where it could actually capture a call: a function typed binding anywhere, a parameter or lambda parameter whose annotated type is a function or a bare type parameter, each with `'<name>' is a builtin; a binding cannot take its name`. A binding whose type provably is not a function, a `filter: string` local or a `map: int64` parameter, stays legal, and a call of the name while it is in scope is refused, `'filter' is a local here and hides the builtin; rename the local`, since the call would reach the builtin while every check at the call read the local. A parameter reject points at the function head, the nearest span a parameter name carries. The rule is one coherent reservation across the whole builtin call table, closing a class where a user `move` was silently dead, a user `println` silently swallowed its own output, and an owning `alloc` split at `clang`; it is raise-only, refusing a declaration that never had a working meaning. This is stricter than the primitive type name reservation the numeric casts carry, `int32` and its siblings, which collide only with a function declaration and stay legal as a variable or a field name.


A function's name is held the same way. A call reaches a local only when the local holds a function value, so a call of a name whose local in scope holds anything else, `mid: int64` beside a `func mid`, is refused, `'mid' is a local here and hides the function; rename the local`. Code generation calls the function past such a local, so the borrow check, which reads the local, would judge another call than the one made. A call of a local that holds no function and names nothing else is refused, `'count' is a local, not a function`, where it passed check with no type. A local whose type is still open stays the callee when a function takes its name, since a function value read out of a match, a method, or a call shadows the function too, and is refused when a builtin takes it, `'str_view' is a local here and hides the builtin; rename the local`, since a builtin's name cannot hold a function value. The ground pass knows its type, so there one that holds no function value is refused under a function's name as well, a parameter typed by a type parameter among them: `func apply<T>(head: T, s: string)` that calls `head(s)` is refused once `apply(5, t)` grounds `T`. A lambda bound once to a local under a function's name is that local's callee and is judged by its literal, as any lambda bound once is, and a named function bound once to a local is judged by its summary under any spelling, its own name, `cut := cut`, or another function's. A local is the callee only while its block is open, so past the block a call reaches the function of its name, in what a wrapper hands back as at the call itself. `examples/local_hides_callee_fail.dusk`, `local_hides_callee_ground_fail.dusk`, `str_view_bound_same_name_fail.dusk`, and `str_view_block_shadow_fail.dusk` pin each case, and `examples/str_view_block_shadow.dusk` runs the legal forms.

### Reserved Function Names

A dusk function's symbol carries the `.d` suffix, see [Exports](#exports), so its name never meets a C symbol, and what is left to reserve is the few names where a program would mean two things by one name. Each is refused at check, in any file, generic or async or not:

| Name | Message |
| ---- | ------- |
| a builtin call name | `'<name>' is a builtin; a function cannot take its name` |
| a function declared in any `foreign` block of the program | `'log' is declared foreign in std.math; a function cannot take a foreign function's name` |
| an `export "C"` function named for a C function the compiler declares, `strlen` | `'strlen' is a C function the compiler calls itself; an export "C" function cannot take its name` |

A foreign name is reserved because dusk has no overloading and a call by the name would mean both the dusk function and the C one the foreign block binds. The message names where the foreign declaration is, `this file`, the path of another file of the program, or the standard library module. An `export "C"` function keeps its C name, so one named for a C function every module declares, `strlen`, would be the program's and the C library's at once. An `export "C"` function with the `cool_` prefix or named `main` keeps the export rule's own sentence, see [Exports](#exports). A plain function may take a `cool_` name, `strlen`, `memcpy`, `dusk__main`, or `__main_argc_argv`, and is the dusk function under every one of them.

A foreign declaration names a C symbol itself, so six declarations are refused, each pointing at the declaration:

| Declaration | Message |
| ---- | ------- |
| a foreign function under a builtin call name, `cptr`, `cstr`, or `hash` | `'cptr' is a builtin; a foreign function cannot take its name` |
| a foreign `main` | `'main' is the program's C entry point; a foreign function cannot take its name` |
| a foreign `__main_argc_argv` | `'__main_argc_argv' is the C entry point of a wasm build; a foreign function cannot take its name` |
| a runtime function the compiler declares, under another prototype | `foreign 'cool_gen_alloc' differs from the compiler's own declaration of it, which takes an int64 and returns a raw pointer; declare it the same way or take another name` |
| a future entry whose error slot is one word, `cool_future_complete`, `cool_future_try`, `cool_future_wait`, `cool_future_await_ms`, or `cool_future_take`, under any prototype | `foreign 'cool_future_wait' takes a one word error slot and an error is two words; declare cool_future_wait_w and pass sizeof(error) as its last argument` |
| a name another foreign declaration gives another prototype | `foreign 'getpid' differs from its declaration in this file; every foreign declaration of a name must say the same, and the result is int32 here and int64 there` |

The runtime keeps the five one word future entries so IR an earlier compiler emitted still links, but each reads and writes eight bytes of error where an error is sixteen, so no source can call one correctly and the width tagged form, which takes `sizeof(error)` as its last argument, is the one to declare. A declaration that restates a runtime function or another foreign declaration exactly is the same declaration twice and is accepted; the standard library restates the collector's counters that way. A declaration is held to a runtime function's prototype as the C side sees it, every integer by its width and a `string`, an `error`, a `*void`, a `*raw T`, and a function type each a pointer. Two foreign declarations of one name are compared by the dusk types they spell, every parameter, a variadic tail, and the result, since every call of the name binds to one symbol: an `int32` against a `uint32`, which lower alike, would read one file's results by the other's sign, so the pair is refused, as is a struct by value against a scalar and a variadic tail against none. Through 1.17.3 each of these passed check and either failed in `clang` or built with one file's calls read by the other's types. The message ends with the first type that differs, a parameter's, the variadic tail, or the result's, as each file wrote it, `parameter 2 is *raw char here and *void there`. A pair with a standard library declaration in it is refused at the program's own declaration, the one its author can change, once however many modules declare the name, and the message adds that the module's declaration is in scope, `std.fs declares it already, so this declaration can go`; a program that imports the module calls the C function through that declaration without restating it. Two files that each declare a private struct or enum of one name and layout hold two types, so two declarations over them differ, and the message says so, `the result is DivT in both, but a private struct or enum of one name in two files is two types; export it from one file and import it into the other`.

The foreign rule reaches across the whole program, the standard library's declarations included, so importing a module reserves the C names it declares for the program's top level functions. These are the 36 the standard library declares: `abort` (std.vector, std.map, std.flags, std.memory.allocator, std.memory.arena, std.net.addr), `memcpy` (std.io, std.bufio), `open`, `close`, `read`, `write`, `lseek`, `mkdir`, `rmdir`, `unlink`, `rename` (std.fs), `system`, `strerror` (std.os), `getrandom` (std.rand), and from std.math `sqrt`, `cbrt`, `hypot`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `exp`, `log`, `log2`, `log10`, `floor`, `ceil`, `round`, `trunc`, `fabs`, `fmod`, `fmin`, and `fmax`. A program that imports none of those modules may define any of these names.

A method, a lambda, and a monomorphized copy carry the suffix too and meet no C symbol. An imported file's private function is renamed by the loader with the file's suffix, and its calls with it, so a foreign name never meets it and an imported file may keep a private `abort` beside `std.vector`.

### Anonymous Functions (Lambdas)

A lambda is an anonymous function declared with the `lambda` keyword.

```text
double := lambda (n: int64) -> int64 { return n * 2 }
```

Lambdas are first class values and are the argument form for functional builtins.

```text
doubled := map(nums, lambda (n: int64) -> int64 { return n * 2 })
```

Capture rule. A lambda can read variables from outer scopes, captured by immutable copy. It cannot mutate them. The copy is taken when the lambda is created. There is no capture by reference, which matches the absence of an address of operator and pass by value everywhere.

```text
factor := 3
triple := lambda (n: int64) -> int64 { return n * factor }   // reads factor by copy
```

The copy is one per lambda site, not one per execution, and inside a loop that distinction is visible. A synchronous lambda's environment is a single piece of storage belonging to the place the lambda is written, so a lambda created inside a loop body writes its captures into that same storage on every iteration. A lambda called during the iteration that created it reads that iteration's values, which is what a body normally wants. A closure stored somewhere that outlives the loop, into a vector, a field, or a channel, reads the captures of the last iteration that ran, since every iteration wrote over the one environment; a program that needs one closure per iteration cannot express it through capture alone and passes the value as an argument instead. This is the rule for every loop the language has, a `while`, a `for` over an array, a slice, a string, or a container, and a counted `for` alike, and it is a property of the lambda environment rather than of any loop form. A lambda written inside an `async func` is the exception: its environment is built fresh each time the lambda is created, so closures made across the iterations of a loop there keep their own captures.

A lambda literal cannot be called where it is written. The immediately invoked form, `lambda (x: int64) -> int64 { return x + 1 }(5)`, and its parenthesized twin, `(lambda (x: int64) -> int64 { ... })(5)`, are both refused, `a lambda literal cannot be called where it is written; bind it to a name and call the name`, since the checker lowers a lambda through the name it is bound to and a literal in call position has no name to bind it against. Bind it first, `f := lambda (x: int64) -> int64 { return x + 1 }; r := f(5)`, and call the name. This is the reason an ambient allocator or a scoped binding cannot be threaded through such a call directly either; the enclosing function does the allocation or the binding stands on its own.

---

## Object Oriented Concepts

Available when `@paradigm oop` is declared. Both an `interface` declaration and an `impl` block require the directive: a file that declares either without `@paradigm oop` is rejected during paradigm gating, the same way a functional builtin is rejected without `@paradigm functional`. Structs are the one exception here, ungated and available in every paradigm, since a struct is plain data rather than an OOP construct.

### Interfaces

The only OOP construct is the interface. There are no classes and no inheritance.

```text
interface DisplayName {
    getName() -> string;
    setName(name: string) -> void;
}
```

A few rules govern interfaces.

- An interface defines a contract of method signatures.
- A struct satisfies an interface by an explicit `impl` declaration.
- There is no inheritance. One interface cannot extend another.
- Composition is the only way to combine behaviors.

```text
impl DisplayName for Person {
    func getName() -> string { return self.name }
    func setName(name: string) -> void { self.name = name }
}
```

An impl method has exactly the parameter types and return type its interface method declares, compared after generic instances are made concrete; the receiver is not part of the comparison. A method with only the same name and parameter count does not satisfy the interface, since a call through the interface passes its arguments and reads its result by the interface's signature. A mismatch is refused at the impl, `method 'n' of impl Num for Record returns string but the interface declares int64` for a return and `parameter 1 of method 'n' in impl Num for Record has type string but the interface declares int64` for a parameter. A `string` and a `*raw char` are two types here though they share one pointer, so `method 'name' of impl RawName for Record returns string but the interface declares *raw char` is refused too, and dispatch through an interface cannot hide a string index from its bounds check by declaring a different return; see [Strings](#strings). Before 1.17.3 an impl was checked by name and parameter count alone.

One shape around an impl still checks clean and fails in `clang`: a struct whose own `impl` and an interface `impl` both define a method of one name, `impl R { func nm() -> string { ... } }` beside `impl Raw for R { func nm() -> *raw char { ... } }`, lowers both to one symbol and stops the build at `invalid redefinition of function 'R.nm'`. Give the two methods different names.

`self` inside a method names the receiver's value, of the concrete struct type the impl names, not a pointer to it, even though the receiver is passed by pointer underneath and `self.field` writes back through it by design. A whole value use of `self` where a pointer is required, `return self` against a `*T` return, `self` handed into a `*T` parameter at a direct call or a method call, or an explicit `*self`, is a value where a pointer is required and is rejected at the source rather than surfacing as a stray backend type error; returning `self` where the return type is the plain struct stays legal, since that is exactly the value `self` names. `impl` targets a struct receiver only. Codegen dispatches a method call on a struct, so an enum named as an impl's receiver type is rejected outright rather than compiling into a call that never fires and a `match self` inside it that silently falls to the wrong arm.

A method signature may name a generic instance. `boxed() -> Box<int64>` and `take(b: Box<int64>) -> int64` are both legal in an interface declaration, and monomorphization grounds the declaration in place, so the vtable thunk, the slot that receives a dispatched call, and every impl body agree on one mangled type. Before 1.13.2 the declaration kept its type as written while the impls were ground to the mangled form, so a program with such a signature checked clean and then died in `clang` on the type disagreement.

An interface declaration takes no type parameters of its own. `interface Speaker<T>` is rejected, `the generic interface 'Speaker' is not supported yet; spell its methods over concrete types, since an interface value erases the type it holds and cannot be monomorphized`. An interface value is a data pointer paired with a vtable pointer and erases the concrete type behind them, so no dispatch site can pin `T`, and every impl shares one vtable slot whose signature has to be a single concrete type. The declaration was previously parsed and treated as though its parameter were `int64`, building a thunk that disagreed with any impl spelling another type. Spell the method over the concrete types instead, or take the varying part as a type parameter of a generic function that holds the interface value.

An enum value cannot stand where an interface is expected. Handing one to an interface parameter, binding one to an interface annotation, and returning one as an interface are each rejected, `cannot use the enum 'Opt' as interface 'Sized'; only a struct can implement an interface, so wrap the enum in one`, which names the fix. An interface value is a data pointer paired with a vtable pointer, only a struct can carry the `impl` that fills the vtable, and an enum named as an impl's receiver is refused where it is written, so an enum reaching an interface slot has nothing to dispatch through. Before 1.13.3 the pairing went unjudged, since the interface erases to a wildcard every ordinary comparison agrees with, and the value reached code generation where the dispatched call had no vtable to read.

### Structs

Structs are plain data containers available across all paradigms, not gated by `@paradigm oop`. Methods can be associated with structs through `impl`. Structs use interfaces for polymorphism.

```text
struct Point {
    x: float64,
    y: float64,
}
```

Every type name a struct field or an enum payload writes must be declared or imported, at any depth of the written type, and a declaration's own type parameters count as declared inside it. A field that names nothing is refused at its declaration whether or not a value of the struct is ever built, `struct Holder { pr: Box<int64> }` with no `Box` giving `unknown type 'Box' in the field 'pr' of 'Holder'; no type of that name is declared or imported`, and a payload the same way, `unknown type 'Blob' in the payload 'b' of 'Sig.On'; no type of that name is declared or imported`. A struct declares each field name once; a literal, a read, and a store all name a field by its name, so a second field of one name could never be reached and is refused at the declaration, `struct 'Dup' declares field 'a' twice; give each field its own name`. `Future` is a struct `std.async.future` declares, so it is a known name only in a module that imports it, through `std.async.future` or a module that imports it in turn; without that import `f: Future<int64>` is an unknown type like any other.

A field read answers with the field's declared type wherever the base names a non generic struct, through a dereference too, so `(*p).x` is the `float64` the declaration spells. A field the struct does not declare is refused, `'S' has no field 'nofield'`, the message a struct literal naming an unknown field already gave and now the read's as well, rather than left a hole that surfaces later; a field holding a generic container carries its type parameter with it, so `vec_len(self.items)` inside an `impl` infers the element type from the field alone with no rebinding; and a field is a place of its declared type at every operator that writes one, so `p.f++` on a `float64` field is refused exactly as any other float place is. A field is read through a pointer with an explicit dereference: `p.n` where `p` is a `*S` is refused, `a field read through a pointer needs an explicit dereference; write (*p).field`, the read's half of the rule the store form already carried, and `(*p).n` is the spelling that lowers.

A non generic struct may hold a generic instance by value, `struct Mid { m: Maybe<int64>, pr: Pair<int32> }`, and a non generic enum's variant may carry one as a payload, `Full(x: Mid, canary: int64)`; the field and the payload take the instance's own layout, so `sizeof`, a struct literal, a match, a method returning the field, and every place that stores the struct, an enum, a tuple, an array, a closure's environment, a vector, a task frame, or a channel, hold it whole. A self referential field, `next: Maybe<*Node>`, is the same rule. A type that holds itself by value has no finite size, directly, `struct S { s: S }` or `enum E { A(e: E), B }`, or through a generic instance that lays its argument out inline, `struct S { m: Maybe<S> }` or `enum E { A(p: Pair<E>), B }`. Such a cycle is refused once, at the first declaration in it, naming the member it runs through, `'S' contains itself by value through 'm', so it has no finite size; hold it behind a pointer`. The layout graph is walked once and its cycles found together, so a chain of any length checks in time linear in its declarations. A `zero()` of such a type adds no sentence of its own, since the type has no value to judge. A pointer, a raw pointer, a slice, and a function value stop the cycle, since each is a fixed size whatever it points at. An instance named only in a field, with no annotation, call, or literal anywhere else, is still brought into the module.

### No Inheritance

There is no inheritance of any kind, not for structs and not for interfaces. Code reuse happens through composition only.

---

## Functional Concepts

Available when `@paradigm functional` is declared.

### Core Builtins

| Function | Description                                        |
| -------- | -------------------------------------------------- |
| map      | applies a function to each element of a collection |
| filter   | filters a collection by a predicate                |
| reduce   | reduces a collection to a single value             |
| fold     | fold left over a collection                        |
| foreach  | iterates over a collection for side effects        |

Each walks an array or a slice, its first argument. A string, a container pointer, a scalar, or any other value is refused where it is written, `map takes an array or a slice, not string; s[0..str_len(s)] is a string's bytes as a char[]` for a string and `foreach takes an array or a slice, not *Vector` for a container, where through 1.17.3 it passed check and failed the build with `unsupported collection value` naming no line. A range of a string is a `char[]`, so `map(s[0..str_len(s)], f)` walks its bytes.

`fold` is a left fold only, `fold(xs, init, lambda (acc, x) -> ...)`, threading the accumulator from the initial value forward through the collection; there is no right folding form. Each builtin's argument count is checked: `fold` takes exactly three arguments and `map`, `filter`, `reduce`, and `foreach` take two, so a stray extra argument is rejected, `fold takes 3 argument(s)`, rather than silently ignored.

These take lambdas, which capture outer variables by immutable copy (see Lambdas).

### Monads

The `monad` keyword declares a special interface type that enforces monadic structure. The compiler verifies that the required operations are present. Do notation is available when `@paradigm functional` is declared. The `monad` keyword belongs to the functional paradigm.

A monad block must define both a `unit` operation that wraps a value and a `bind` operation that chains computations. A block missing either is rejected at parse, `a monad block must define both 'bind' and 'unit'`. The type parameters live on those two functions, not on the block header, so the header names the monad bare, `monad Maybe`, and `bind` and `unit` carry their own generics.

```text
monad Maybe {
    export func unit<T>(x: T) -> Maybe<T> {
        return Maybe.Some(x)
    }
    export func bind<T, U>(m: Maybe<T>, f: (T) -> Maybe<U>) -> Maybe<U> {
        match m {
            Some(a) => return f(a),
            None    => return Maybe.None,
        }
    }
}
```

The standard library ships these monads through import.

| Monad        | Description                                             |
| ------------ | --------------------------------------------------------- |
| Maybe<T>     | an optional value                                        |
| Either<L, R> | one of two possible types                                |
| IO<T>        | wraps a side effecting computation, lazy over its thunk  |
| Result<T, E> | success or a typed failure                               |
| List<T>      | the list monad (planned, not yet in the tree)            |

This program builds a `Maybe` and prints the value it carries.

```text
@paradigm functional

@import std.functional.maybe
@import std.io

func main() -> int32 {
    m: Maybe<int32> = Maybe.Some(54)
    result := unwrap_or(m, 0)
    std.io.println(result)
    return 0
}
```

A `Maybe` is constructed through the qualified `Maybe.Some` and `Maybe.None` forms, the same as any other enum, and read back with `match` or a helper like `unwrap_or`. A method call on an enum value, `m.unwrap()`, is rejected, `'unwrap' is not defined; methods on the enum 'Maybe' are not supported, match on it instead`, since only struct receivers dispatch a method; the monad's `bind` and `unit` are plain functions the `do` desugar calls, not methods on the value.

Do notation requires `@paradigm functional`. A `do Name { ... }` block names the monad it desugars against, so several monads coexist in one file; a bare `do { ... }` desugars against the plain top level names `bind` and `unit` instead of a namespaced pair, a shape none of the shipped monads export, so name the monad in practice. A do block is a sequence of `name <- expr` binds followed by one final expression, evaluated top to bottom, with no `return` inside it.

```text
result: Maybe<int32> = do Maybe {
    x <- maybe_divide(10, 2)
    y <- maybe_divide(x, 0)
    z <- maybe_add(y, 1)
    z
}
```

Added in 0.4.3, `do` desugars against a generic `bind` and `unit`, not only a pair already ground to concrete types. Before this release a `do` block only worked when its target monad's `bind` had no type parameters of its own; now `Maybe`, a hand rolled monad shaped like `Either`, and any user `monad Name { ... }` block generic over its element type all compose through `do` the same way.

```text
struct Box<T> {
    v: T,
}

monad Box {
    export func bind<A, B>(m: Box<A>, f: (A) -> Box<B>) -> Box<B> {
        return f(m.v)
    }
    export func unit<A>(x: A) -> Box<A> {
        return Box { v: x }
    }
}

func main() -> int32 {
    r := do Box {
        a <- Box { v: 3 }
        b <- Box { v: 4 }
        c <- Box { v: 5 }
        a * b + c
    }
    println(r.v)   // 19
    return 0
}
```

The desugar emits a chain of generic bind continuations over an open type hole, one bind for the value between each pair of steps, and monomorphization resolves and instantiates the `bind` and `unit` pair fresh at each `do` site rather than once for the whole program: an argument pass reading the types actually bound, an expected type or annotation pass, a lambda body pass, and first binding wins once one of those pins a concrete type. A `do` over a type with no `monad Name { ... }` block is rejected at the names its desugar calls, `undefined name '<Name>.bind'` and `undefined name '<Name>.unit'`, and a `bind` whose signature drops the continuation parameter is rejected as an arity mismatch on the desugared call, such as `expected 1 argument(s), found 2`.

Because the continuation the desugar builds carries an open type hole until monomorphization closes it, a second, types only pass re-runs the real type checker over the whole module once every type in it is concrete, recovering the width and type checks the open hole would otherwise let the continuation's body skip. Before this pass landed, an int32 and int64 mix inside a generic `do` continuation's body silently truncated instead of being rejected; it is now caught exactly as the same expression is in plain code, `arithmetic mixes int32 and int64; match the widths`, and a `do` block's inferred element type clashing with an explicit annotation on its binding is caught the same way, `return type does not match the function's return type`. The fix is general, not a special case for `do`: the same recheck also catches a width mismatch hiding inside an ordinary generic function body.

`std.functional.io` ships `IO<T>` as a `monad IO { ... }` block over `struct IO<T> { run: collector<() -> T> }`, composing through the generic `do` above like any other monad. Added in 0.5.3, `IO<T>` is a true lazy monad: `bind` and `unit` never run anything, they build a new collected thunk that captures the source and the continuation, so a whole `do IO { ... }` chain is a suspended computation sitting on the collected heap the moment it is built. `run(io: IO<A>) -> A` is the one effect boundary; it forces the thunk on the calling thread and returns the value the chain produces. Nothing about `IO<T>` touches the event loop or the thread pool: building a chain performs no effect, and `run` needs no `loop_init` or `pool_start` beforehand, unlike the earlier eager form this replaces.

```text
@paradigm functional

@import std.functional.io

func main() -> int32 {
    r := run(do IO {
        a <- io_pure(10)
        b <- io_pure(20)
        a + b
    })
    println(r)   // 30
    return 0
}
```

Because the thunk and every step it captures live on the collected heap, a chain outlives the frame that built it and survives a collection forced between build and force; the escape check treats the mint the same as any other collected value, so a chain built from steps that only capture immortal safe data (a scalar, a managed pointer, a string, a nested collector) is accepted, while a step that would capture a frame local slice or an uncollected closure is rejected at the mint, naming the capture. `IO<T>` inherits collector confinement: a value of it cannot cross a `spawn` or `submit` capture, a channel, or an interface box, since the suspended environment behind its thunk is only ever rooted on the anchor thread. The shipped `IO` helpers yield `IO<bool>` rather than `IO<void>`, `io_print` and `io_println` among them, because `void` carries no value for `bind` to thread through a chain. Hand constructing an `IO<void>` is not banned at the language level, since `IO<T>` is an ordinary generic struct; `run` merely forces its thunk and yields nothing. The helpers pick `bool` so an effect still returns a value a `do IO { ... }` chain can carry.

**Migration note.** Before 0.5.3, `run` minted a future and offloaded the carried value to a pool worker, so a program using it had to bring the loop and the pool up first and tear them down after the last `run`. That contract is gone: `run` now forces its thunk directly on the calling thread, and a program that still calls `loop_init` or `pool_start` around an `IO` chain for no other reason no longer needs to.

`std.functional.result` ships `Result<T, E>` as `enum Result<T, E> { Ok(v: T), Err(e: E) }`, with a `monad Result { ... }` block fixed to `E = string`, the common case, since a generic `E` cannot flow through `do` inference. `do Result { ... }` threads `Ok` values and short circuits on the first `Err`, and `result_from(v: T, e: error) -> Result<T, string>` bridges the `(value, error)` pair a fallible call returns into a `Result`, folding an existing error into `Err(e.toString())` and an absent one into `Ok(v)`.

```text
@paradigm functional

@import std.functional.result

func main() -> int32 {
    r := do Result {
        a <- Result.Ok(1)
        b <- Result.Ok(20)
        a + b
    }
    match r {
        Ok(v) => println("ok {}", v),
        Err(e) => println("err {}", e),
    }
    return 0
}
```

---

## Error Handling

### The `error` Builtin Type

`error` is a built in type. It is not imported from any library.

`error` carries a human readable message. It is the message's data pointer and its byte count, two machine words, so `sizeof(error)` is `16`, `sizeof((int64, error))` is `24`, `sizeof((string, error))` is `32`, and a struct, tuple, enum payload, array element, frame slot, closure environment, channel element, or future value holding an error sets aside sixteen bytes for it. The empty, non error value is a null pointer with a count of 0, which is also what `zero()` gives. An error keeps the length of the string it was made with, so `message`, `toString`, printing, and an f-string hold exactly the message's bytes, a NUL inside them included, and nothing is measured when the message is read. An error made with any message exists, an empty one included: one made from the zero string, `error { message: zero() }` or a `cstr` of a null pointer, holds the static empty text, so `exists()` is true for it as for `error { message: "" }`, and only `error {}` and the zero error are empty. `exists()` reads the pointer alone. An error never crosses to C by value, as a foreign parameter or result, an `export "C"` parameter or result, a field of a struct passed by value, or a variadic argument. A raw pointer to an error, or to an array or a slice of errors, is refused there as a raw pointer to a string is, a variadic argument included, since each element is two words C has no type for; `cbuf(e.message)` hands C the message's bytes. A `*raw error` handed to C through a `*void` parameter, or converted from another raw pointer inside dusk and handed to C, is past what the checker sees.

- `message: string`. A human readable description, read with `toString`.

An error literal, `error { message: m }`, names its message once and no other field, and `m` is a string: a `*raw char` is refused, `an error's message is a string, not a raw pointer; cstr(p) reads a C string into one`, as is any other type, `an error's message is a string, not int64`, and `zero()` there is the zero string. A generic function's message is judged at each instance, so `error { message: x }` over a type parameter builds where the instance's `x` is a string and is refused where it is not.

A numeric code and a source location are not part of the current representation. They may return in a later release.

It has four methods.

- `exists() -> bool`. True if this is a real error, not an empty error.
- `toString() -> string`. Formats the error as a string.
- `check(handler: (error) -> void) -> void`. If the error exists, it calls `handler` with the error. If the error does not exist, it does nothing.
- `ignore() -> void`. Explicitly acknowledges and discards the error.

### Fallible Functions

Any function that can fail returns a tuple of `(T, error)`. There is no exception system and no panic. Errors are always values.

```text
func pop_back() -> (int32, error)
```

### Handling Errors

Errors are values, so ordinary code handles them. Two shapes are common.

First, control flow that propagates an error upward. A lambda cannot return from its caller, so this shape uses `exists`.

```text
y, e := x.pop_back()
if e.exists() {
    std.io.printerr(e)
    return 1
}
```

Second, side effecting handling that logs and continues, using `check`.

```text
y, e := x.pop_back()
e.check(lambda (err: error) -> void {
    std.io.printerr(err)
})
```

### Every Error Must Be Handled

The tuple return is destructured at the call site. Both values must be bound to named variables. Binding the whole pair to one name, `r := x.pop_back()`, is rejected, `a fallible result must be destructured; bind the value and the error`, naming `v, e := f()` as the fix, so the error can never hide unread inside an aggregate. This is one case of the general tuple destructuring form, `a, b := (x, y)`, and a binder's own type annotation there, when given, is checked against the tuple member it binds the same way an ordinary `let` annotation is: `a: char[2], b: int64 := ("hi", 1)` is `'a' has a type annotation that does not match its value` rather than a mismatch that reaches codegen and stores the member as the wrong type. The error binding must be used. Using an error means one of three things.

- inspecting it with `exists()` (usually followed by control flow),
- handling it with `check(...)`,
- or explicitly discarding it with `ignore()`.

```text
y, e := x.pop_back()
e.ignore()   // explicit, visible, greppable suppression
```

Unlike Go, there is no `_` suppression. `ignore()` replaces it. The difference is that `ignore()` is a visible, searchable acknowledgement in the source, while `_` hides the decision. An unhandled error binding is a compile error.

Added in 0.5.3, a fourth way to use a bound error is to hand it to a parameter declared `error`.

```text
func sink(err: error) -> void {
    err.ignore()
}

y, e := x.pop_back()
sink(e)   // discharges e; sink's own err is now its obligation
```

Handing `e` straight to `sink`'s `err` parameter discharges the caller's obligation the same way a bare `return e` or a call to `check` or `ignore` does; a value handed to a plain, non `error` parameter does not discharge anything, `take(v)` next to an unread `e` is still rejected. The obligation does not stop at the caller: an `error` parameter carries the same must handle rule a let bound error does, so `func swallow(err: error) -> void { }`, a callee that receives an error and drops it with an empty body, is rejected, `the error 'err' is never handled`, the same message an unread let binding gets. A callee discharges its own `error` parameter by inspecting it with `exists()`, resolving it with `check(...)`, discarding it with `ignore()`, returning it, or handing it off again to another `error` parameter, the identical menu a let bound error has. The obligation is narrowed to a direct hand-off: reading the error into a fresh value first, or passing it through a generic passthrough call, does not count, so `sink(fst(e, e2))` still leaves both `e` and `e2` unhandled even though `sink` itself is clean. The net effect is a chain with no silent end: an error can move from a `:=` binding to a parameter to another parameter, but it cannot vanish into a body that never looks at it.

---

## Threads and the Memory Model

Added in 0.3.0. A thread is an OS thread. `spawn` starts one and `join` waits for it, both always available builtins like `alloc` and `read_file`, gated behind no paradigm.

```text
t, e := spawn(lambda () -> void {
    println("worker")
})
if e.exists() {
    printerr(e)
    return 1
}
je := join(t)
je.ignore()
```

`spawn(f: () -> void) -> (thread, error)` takes a lambda literal written at the call site, of type `() -> void`. The error fires when the operating system refuses the thread, and the must handle rule makes the caller face it. A closure variable cannot be spawned, since only the literal site knows the environment layout the runtime copies; wrap the call in a literal instead.

`join(t: thread) -> error` blocks until the body returns. `thread` is an opaque builtin type like `error`. The handle is a record in the generational heap and `join` retires it, so a second `join` of the same handle faults through the same check a use after free hits. Join what you spawn: a thread still running when `main` returns dies mid work.

### What crosses a spawn

A spawned lambda captures outer variables by immutable copy, like every lambda, and the copies live in a private heap block the runtime frees when the body returns. A thread therefore never reads another thread's stack and never mutates another thread's locals.

Scalars, strings, fixed arrays, structs, enums, tuples, raw pointers to plain data, and handle structs such as `AtomicInt` cross freely as captures. Capturing a slice, a closure, or an interface value is a compile error, wherever it sits, including buried in a struct or enum field, since each may view the spawning frame. A captured managed `*T` or `string` becomes a borrow inside the thread: the thread reads through it, and freeing or moving the binding there is a compile error, since the spawning frame still holds the value and frees it after the join. The ownership pass tracks direct bindings only, so a pointer laundered through an aggregate falls to the runtime generation backstop, the division of labor the ownership rules already document.

A captured pointer is judged by what its target can hold, not by what it holds when the lambda is written. Since 1.17.3 a `spawn` or `submit` lambda cannot capture a managed `*T` or a `*raw T` whose target reaches a slice, a closure, or an interface value, through struct fields, enum payloads, tuples, fixed arrays, further pointers, collector elements, or generic arguments: `spawn cannot capture 's'; it points at a value that holds a slice, closure, or interface value, which may come to view a thread's frame, so share plain data or send it through a channel`, and the same sentence opens with `submit` for a pool task. The field may hold a named function or a heap backed slice today, but either thread can store a view of its own frame into it after the capture is judged, and the other thread then reads that view once the frame is gone. A struct of scalars, strings, and pointers to more of the same crosses as before, and so do a `*Vector<string>`, a channel handle, and a `Mutex`. A channel handle keeps its element transfer rule, the one [Channels](#channels) describes, whether it is captured directly or reached through a pointer, so a captured `Channel<*Job>` or `*Channel<*Job>` crosses when `Job` holds a heap backed slice, the ordinary shape of a work queue, while capturing that `*Job` directly is refused. The exemption is the channel's alone and does not let a typed `Future` cross, which stays confined to the event loop thread. A generic argument is judged once monomorphization makes it concrete, so a `*Vector<(int64) -> int64>` capture is refused there. A program that shares a callback across threads passes the function by name, the shape `std.net.http.server` takes for its handler.

A `*void` has no target type for the rule to read, so it crosses unjudged. A managed pointer converted to one, `ref v: *void = s` over an `s: *Srv` whose `Srv` holds a function field, is captured as an opaque word, and a thread that converts it back, `ref p: *Srv = v`, reaches the same fields a direct capture of `s` is refused for. A store of the thread's frame the lambda makes through the converted pointer, written in its body or through a helper it hands the pointer to, is the lambda rule's to refuse, and a callee that takes the `*void` and converts it is refused at its own store as any parameter is. What still crosses is a view the spawning frame writes into the pointer directly once the thread is running: a `launch` that allocates `s`, converts it, spawns a thread reading `(*p).rows` through the converted `p`, then writes `(*s).rows = local[0..4]` and returns the thread for its caller to join is accepted, and the thread reads a dead frame without a fault. The same store through a call, `setrows(s, local[0..4])`, is refused with the store sentence, and the same assignment made before the spawn makes the capture itself refused, `spawn cannot capture 'v': it holds a view of the spawning frame, which the task outlives; move the backing to the heap or send it through a channel`. The accepted form is the direct assignment into memory an opaque call keeps that [Escaping Value Lifetimes](#escaping-value-lifetimes) names. This is the raw pointer layer's honor system, the same boundary [Escaping Value Lifetimes](#escaping-value-lifetimes) states for a frame view stored through a `*raw T`: the layer speaks no generation and carries no type the checker can follow, so what a `*void` reaches across a spawn is the program's responsibility.

### Channels

Added in 0.3.1. A channel is a bounded, thread safe queue in `std.concurrent.channel`, an ordinary generic struct over runtime shims, not a compiler type. `Channel<T>` holds at most the capacity given at construction, always at least one.

```text
@import std.concurrent.channel

jobs: Channel<int64> = chan_new(8)
e := chan_send(jobs, 42)
e.ignore()
v, re := chan_recv(jobs)
re.ignore()
println(v)
chan_close(jobs)
chan_free(jobs)
```

`chan_new<T>(cap: int64) -> Channel<T>` sizes the element from the binding annotation, the same rule `alloc` uses, so a bare `jobs := chan_new(8)` cannot pin `T` and is a compile error. A capacity below one or exhausted memory is fatal rather than an error, the allocator's contract.

`chan_send(c, x) -> error` copies the value in and blocks while the channel is full. Its error exists when the channel is closed, whether it was closed before the call or while the sender waited. `chan_recv(c) -> (T, error)` copies the oldest value out and blocks while the channel is empty. Its error exists only once the channel is closed and drained, so a loop breaking on `e.exists()` consumes everything that was sent. The value beside that error is the zero pattern for `T` and means nothing. When `T` is a managed pointer that zero is null, and dereferencing it faults by name as a null dereference. `chan_close(c)` is idempotent, wakes every blocked sender and receiver, and discards nothing already buffered.

A channel element must be safe to carry to another thread, the same rule spawn captures follow: an element type containing a slice, a closure, or an interface value, wherever it sits, is a compile error at the instantiation, since each may view the sending frame and the ring would deliver a dangling view. Send heap owned data instead. The pointer rule a spawn capture follows does not reach an element. A `Channel<*Cell>` whose `Cell` holds a heap backed slice is the ordinary way to hand a worker a buffer, so a sender that stores a view of its own frame through a pointer it already sent is not refused, and the receiver reads a dead frame. The same holds for a future's element. Keep what a sent pointer reaches on the heap.

The handle is one word and copies freely, including into a spawned lambda's captures, and every copy names the same channel. It is deliberately exempt from the single owner rule because it is not a managed pointer: a channel is a sharing point, and aliasing it is its purpose.

Ownership crosses a thread boundary by moving a managed pointer through a channel. `chan_send(c, move(p))` kills the sender's name at compile time through the ordinary argument position move, and the receiver's `q, e := chan_recv(c)` binds a fresh owner through the ordinary call returns ownership rule. Sending without `move` leaves the sender holding a live name, so the sender and receiver then share the record with no order between them. The generation check backstops a free racing a use, best effort as the memory model section says.

A moved send that the channel refuses loses the record. When `chan_send(c, move(p))` returns the closed error, the value never entered the ring, the sender's name is already dead, and no name anywhere reaches the allocation again, so it leaks. The same applies to managed pointers still buffered when `chan_free` runs, since the ring holds raw bytes and frees none of them. Neither is corruption, and neither happens in the sanctioned protocol where senders finish before the close, but a design that closes under active movers pays in leaked records, not faults.

Added in 0.3.3, three operations refuse instead of parking. `chan_try_send(c, x) -> error` reports "channel is full" without waiting for room, `chan_try_recv(c) -> (T, error)` reports "channel is empty" without waiting for a value, and `chan_recv_timeout(c, ms) -> (T, error)` parks at most `ms` milliseconds against a monotonic clock and reports "receive timed out", so a wall clock step cannot stretch or shrink the wait. Each still reports the closed message its blocking twin uses, and the value beside any of these errors is the zero pattern for `T`. A tick loop parks on `chan_recv_timeout`, does a round of work, and loops back in, which is the event loop shape the async release builds on.

Added in 0.4.3, `chan_recv_async(c: Channel<T>) -> Future<T>` makes a receive awaitable on the event loop instead of blocking the caller. A blocking `chan_recv` on the loop thread stalls every task, so this is the sanctioned answer: it mints a future and hands the blocking receive to a detached helper thread, which completes the future off the loop thread when a value arrives or the channel closes and drains, the closed case completing with the `receive on a closed, drained channel` error its blocking twin uses. The loop awaits that future like any other, and the helper raises the live thread gauge before it starts and drops it strictly after the completion, so the deadlock detector keeps the awaiter parked while the receive is outstanding rather than declaring the loop idle. Because the helper is detached and cannot be joined, the drain discipline is close and settle, not the blocking channel's close then join: closing the channel releases the helper with the closed error, and the completion settles before the channel is freed. The future element obeys the same ban as `future_new` and `future_wrap`, so a slice, closure, or interface element is rejected where the future is minted.

Shutdown follows one order: close the channel, join every thread that touches it, then `chan_free` it. Freeing a channel while a thread is blocked inside a send or receive is fatal with a named message, caught best effort. Using a channel after `chan_free` is undefined, the raw layer's honor system, since the one word handle carries no generation.

### Mutexes and Condition Variables

Added in 0.3.2. `std.concurrent.sync` carries `Mutex` and `Condvar`, ordinary structs over runtime shims like the channel. The blessed shape for shared mutable state is a `*raw` buffer guarded by one mutex: lock, touch the buffer, unlock.

```text
@import std.concurrent.sync

m := mutex_new()
counter: *raw int64 = alloc_bytes(8)
counter[0] = 0
lock(m)
counter[0] = counter[0] + 1
unlock(m)
mutex_free(m)
free(counter)
```

`lock(m)` blocks until the mutex is free and `unlock(m)` releases it. An unlock happens before the lock that next acquires the same mutex, which is the ordering that makes the guarded memory safe to touch. Inside a function body the idiom is `lock(m)` followed by `defer unlock(m)`, so every return path releases. The handle is one word and copies freely, including into a spawned lambda's captures, and every copy names the same lock.

The mutex is the error checking kind, so relocking a mutex the thread already holds and unlocking a mutex the thread does not hold, both undefined in the default pthread flavor, fault by name. The runtime adds the rest: a trylock probe makes freeing a held mutex fatal, an operation on a mutex already freed faults as an invalid mutex rather than a misleading holder message, and a waiter count makes freeing a condition variable a thread waits on fatal instead of the silent forever hang the bare destroy gives.

`cond_wait(cv, m)` releases the mutex, sleeps until `cond_signal(cv)` wakes one waiter or `cond_broadcast(cv)` wakes all, and reacquires the mutex before returning. The caller must hold the mutex, every concurrent wait on one condition variable must name the same mutex, and wakeups can be spurious, so a wait always sits in a loop that rechecks its predicate under the lock.

```text
lock(m)
while buf[5] == 0 {
    cond_wait(notempty, m)
}
// consume under the lock, then
unlock(m)
```

Free a condition variable only after every waiter has left it. Freeing one a thread still waits on is fatal by name. A condition variable wait has no timeout, so a predicate nothing ever makes true is a deadlock. A channel receive is the wait that can time out, through `chan_recv_timeout`.

### The Thread Pool

Added in 0.3.3. The pool is a process singleton of OS threads that runs fire and forget tasks, the substrate the async release schedules onto. `submit` is an always available builtin like `spawn` and shares its whole argument rule: one lambda literal of type `() -> void`, captures copied to a private heap block, the same slice, closure, and interface capture ban, and a captured managed pointer borrowed, not owned. It returns only an error, because the pool owns the task and results flow through a channel.

```text
@import std.concurrent.channel
@import std.concurrent.pool

pe := pool_start(ncpu())
pe.ignore()
done: Channel<int64> = chan_new(8)
se := submit(lambda () -> void {
    we := chan_send(done, 42)
    we.ignore()
})
se.ignore()
v, re := chan_recv(done)
re.ignore()
println(v)
pool_shutdown()
chan_free(done)
```

`pool_start(workers) -> error` in `std.concurrent.pool` starts the singleton with a fixed worker count, `ncpu() -> int64` being the natural count. The error exists when the count is below one, the pool is already running, it was already shut down, or the operating system refuses a worker thread. A refused start leaves the pool startable again, but a successful start is the only one the process gets, and after a shutdown the pool stays down. A `submit` never blocks the submitter, whatever the queue holds, and its error exists only when the pool is not running, in which case the task body never runs. `pool_shutdown()` stops new submissions, runs everything already queued to completion, joins the workers, and is idempotent. When two threads race into it, the loser waits for the winner, so every caller returns holding the drain guarantee. A task still running at shutdown finishes normally, and a submission it makes after the flag flips is refused like any other, but a pool task calling `pool_shutdown` itself is fatal by name, since the worker would otherwise join itself or wait forever on its own completion.

Submission order is queue order, but tasks run on many workers at once, so nothing about completion order is promised. Queuing a task happens before its body runs, and everything a body did is visible to whoever receives its completion through a channel, the ordering the channel edge already provides. Shut the pool down before `main` returns for the same reason threads are joined: a worker mid task when the process exits dies mid write.

### Futures and the Event Loop

Added in 0.4.0, the first phase of the async line. A `Future<T>` from `std.async.future` is a one shot completion slot: minted pending, completed exactly once from any thread, and consumed exactly once by the thread that owns the event loop. The loop is a process singleton like the pool, started by `loop_init() -> error` in `std.async.loop` on the thread that will consume futures, and freed by `loop_free()` after the last completer has finished. Unlike the pool, a freed loop may be initialized again, on any thread, which then becomes the owner; futures from the earlier loop stay consumable, but their pending timers are gone. Everything except completion is a loop touch and faults by name off the owner thread.

```text
@import std.concurrent.pool
@import std.async.future
@import std.async.loop

le := loop_init()
le.ignore()
pe := pool_start(2)
pe.ignore()
f: Future<int64> = future_new()
se := submit(lambda () -> void {
    n, ne := compute()
    ne.ignore()
    ce := complete(f, n, ne)
    ce.ignore()
})
se.ignore()
v, e := await(f)
e.ignore()
println(v)
pool_shutdown()
loop_free()
```

`future_new() -> Future<T>` mints a pending future, the element type pinned by the binding annotation like `chan_new` and `alloc`. The channel element ban applies at the minting site: an element type containing a slice, a closure, or an interface value is rejected at compile time, since a view of the completing thread's frame would dangle in the awaiter. The handle is a plain pair of words and copies freely; every copy names the same future, which is how a pool lambda captures it. `complete(f, v, e) -> error` stores the value and the error together from any thread and wakes the loop, so an offloaded body hands its own failure through unchanged and the awaiter reads exactly the pair the completer supplied. The second completion is refused with `future already completed` and its value is dropped, whether the loser arrives before or after the awaiter consumes the future, so racing completers never need to outrun the awaiter. Passing an error into `complete` does not discharge it; the completer still inspects or ignores its own binding.

Consuming reads the pair and retires the record in the generational heap, so a future is awaited once the way a thread is joined once, and the second consume faults with `use of a dead future`. `await(f) -> (T, error)` parks until completion. `await_timeout(f, ms) -> (T, error)` parks at most ms milliseconds against the monotonic clock and comes back with `await timed out`, the zero value, and the future still live, the recoverable escape hatch. `try_poll(f) -> (T, error)` never parks, reporting `future is pending` while unresolved and consuming the future once it is ready. `future_free(f)` releases a future that will never be consumed; do not free one a completer may still touch, the channel free discipline.

`sleep_async(ms) -> Future<int64>` in `std.async.time` mints a future the loop's timer heap completes with 0 at its deadline. Timers fire while any await or poll runs, deadlines measure on the monotonic clock, and two timers sharing a deadline complete in creation order, so awaiting a long timer lets shorter ones fire in passing.

An await that provably cannot finish is a deadlock, not a hang. When no timer is pending, no spawned thread is alive, and no pool task is in flight, nothing in the process can complete the future, and the wait aborts with `the event loop is idle but work is still pending`. The gauges drop only after their bodies finish, and every drop wakes the loop, so the gate never fires against a completion still in flight; a live thread parked forever still parks the await, since the loop cannot prove it will never complete. The fault family, each named: consuming a dead future, touching the loop off its owner thread, touching it before `loop_init`, and the idle deadlock.

Two honest leaks, stated like the channel's refused moved send: a future never consumed leaks its record, and a pending timer still queued at `loop_free` leaks its record. Both are rule breaking shutdowns paid in leaked records, never corruption. The costs are not hidden either: a future is one generational record, a completion and a consume each stage the element and the error through scratch allocations exactly as a channel operation does, and an await is a park on the loop's monitor, not a spin.

### The Reactor and Readiness Futures

Added in 0.4.1, the second phase of the async line. The reactor is one C thread that turns file descriptor readiness into one shot readiness futures on the event loop, behind `std.async.io`. It runs no user code and touches no user memory: it trades only in file descriptors, its own watch records, and the future and loop entry points every other completer already shares. Zero compiler changes; the release is a runtime file, a standard library module, and the one link line that pulls the file in.

```text
@import std.async.io
@import std.async.future
@import std.async.loop

le := loop_init()
le.ignore()
se := reactor_start()
se.ignore()
p, pe := pipe_new()
pe.ignore()
w := readable(p.r)
m, me := await(w)
me.ignore()
println(m)
reactor_stop()
loop_free()
```

`reactor_start() -> error` starts the thread. Its error fires on a double start, an operating system refusal setting up the epoll and event descriptors, or a start landing while a concurrent stop is still in flight, each `the reactor could not start`, the `loop_init` shape. `reactor_stop() -> void` flips the reactor to stopped, signals the thread, which finishes delivering everything already ready before it exits, then joins; a stop racing a concurrent stop waits for the winner to finish instead of returning early. A stopped reactor restarts clean, a fresh epoll descriptor and event descriptor on each start, mirroring the loop it serves; it has no hard dependency on the loop at start time. The sanctioned order is `loop_init`, then `reactor_start`, every watch armed and fired, `reactor_stop`, then `loop_free`.

The reactor's kernel wait sits behind a small poller seam of six functions, create, arm, disarm, wait, wake, and destroy, so the thread above it, the watch registry, the armed gauge, and the fire path that completes a future stay one portable core with no platform split. Two backends satisfy the seam: epoll on Linux, and kqueue on the BSDs and macOS. The epoll backend is the one this project builds and runs; the kqueue backend targets BSD and macOS, compiles to nothing on Linux where its platform guard is false, and its behavior below is read from its own source rather than from a run this project has had no BSD or macOS machine to perform.

One divergence between the two backends is intentional and named rather than smoothed over. Closing a file descriptor while its watch is still armed is already a misuse no sanctioned program commits, but if the operating system reuses that same descriptor number before the stale watch's event is ever handled, the two backends disagree on what the reused number's fresh arm sees. epoll drops its own registration the instant the descriptor closes, so the reused number arms clean, silently overwriting the stale entry with no fault. kqueue's arm can never fail on a duplicate registration the way epoll's does, so the kqueue backend reproduces the ordinary second watch fault by checking its own registry before arming, and that check cannot tell a reused descriptor's first watch from a genuine second one on a still open descriptor: where epoll overwrites and moves on, kqueue faults, `the file descriptor already has an armed watch`. Both backends refuse a watch on a regular file alike, `a regular file cannot report readiness`, epoll for free from `EPOLL_CTL_ADD`'s own `EPERM`, kqueue from an `fstat` its arm performs up front, since kqueue would otherwise accept the registration and report the file permanently ready, a silent divergence the check exists to close.

`readable(fd: int64) -> Future<int64>` and `writable(fd: int64) -> Future<int64>` in `std.async.io` arm a one shot watch on a file descriptor and return a future that completes with the readiness mask: 1 for readable, 2 for writable, 4 for hangup, 8 for error, ORed together into one `int64`. The watch fires exactly once by construction, and the reactor drops it the moment it fires. Only one armed watch is allowed per file descriptor at a time; arming a second watch on an fd that already carries one is a fault, not an error, since the signature carries no error channel. `future_free` on a readiness future does not disarm the watch: a freed future's watch stays armed until it later fires, at which point the completion lands on a dead record and is discarded like any other losing completer.

An armed watch is a possible completer, so arming one raises a gauge into the deadlock gate the same way a live thread or an in flight pool task already does: while any watch is armed, an otherwise idle await keeps parking instead of aborting, and the count drops only after the completion it produced is visible under the loop's lock, so the idle fatal never fires against a completion still in flight.

The non blocking byte surface sits beside the watches. `pipe_new() -> (Pipe, error)` makes a close on exec, blocking by default pipe with `r` and `w` fields, refusing with `the pipe could not be created`, or with `too many open files` when the descriptor table is exhausted; call `fd_nonblock(fd: int64) -> error` on an end before arming a watch on it, refusing with `the file descriptor could not be set non-blocking`. `read_nb(fd, buf, cap) -> (int64, error)` and `write_nb(fd, buf, n) -> (int64, error)` move bytes through a caller staged buffer, the channel element idiom, and never block: each refuses with `would block` when the operating system has nothing to give or take, the one canonical recoverable string in both directions, or with `the read failed` and `the write failed` on a harder refusal. A `read_nb` returning a count of zero with no error is end of stream, every writer closed. Writing to a pipe whose read end is fully closed, or to a socket shut down for writing, would ordinarily deliver `SIGPIPE` and kill the process; the runtime ignores `SIGPIPE` process wide before `main` ever runs and before any other thread is spawned, so that write instead returns `broken pipe`, a value the caller inspects like any other error, and no sanctioned program dies from writing into a closed pipe. A socket reset by its peer is a distinct case, `ECONNRESET` rather than `EPIPE`, and surfaces as the plain `the write failed`, not `broken pipe`. `fd_close(fd: int64) -> error` closes a descriptor, refusing with `the file descriptor could not be closed`.

Three hardening guarantees hold across this whole non blocking surface and the TCP surface built on top of it, not only the pipe path above. The `SIGPIPE` suppression just described is process wide, not pipe specific, so a socket shut down for writing behaves the same way a closed pipe does; nothing in the runtime installs or restores the signal handler anywhere else. Every blocking system call the reactor and its shims make, the poller's own wait, a `read`, a `write`, an `accept`, retries in place on `EINTR` rather than surfacing a spurious signal interruption as a failure the caller must handle. A file descriptor mint, a pipe, a socket, or an accepted connection, that finds the process or the system out of descriptors, `EMFILE` or `ENFILE`, surfaces as the named `too many open files` error rather than a crash or a silent retry; the mint that hits it is atomic, so it opens nothing and leaks nothing, and the reactor, the loop, and every future already armed keep working once the caller has handled the error.

The fault family, each named: arming a watch while the reactor is not running or after it has stopped, `the reactor is not running`; a second watch on an fd that already has one, `the file descriptor already has an armed watch`; a watch armed on a closed or nonexistent descriptor, `a readiness watch was armed on an invalid file descriptor`; a watch armed on a regular file, which epoll cannot poll, `a regular file cannot report readiness`; stopping the reactor while a watch is still armed, `the reactor stopped while a watch is still armed`, since the alternative is either a parked awaiter stranded forever or a dropped gauge lying to the deadlock gate later; the reactor's own wait failing for a reason other than a signal interruption, `the reactor could not wait for readiness`; the eventfd write that signals a stop persistently failing, `the reactor could not be signalled to stop`; and watch record exhaustion, `out of memory`, the same message every allocation failure already uses.

Bytes written to a pipe before the readiness event that reports it are visible to the read that follows the `await`: the kernel's own pipe ordering composes with the complete happens before consume edge the memory model already gives every future, so the two together order the whole path from write to read.

### `async func`, `await`, and `async_run`

Added in 0.4.2, the third phase of the async line and its keyword layer, on top of the futures and the event loop 0.4.0 and 0.4.1 built. Where those releases completed futures by hand, `async func` compiles a function to a single poll function over a heap allocated task frame. Calling it writes its arguments into a fresh frame, mints the task's result `Future<T>`, and runs nothing until the loop cranks it. `await` is the statement level suspension inside an async body, and `async_run` is the only bridge from synchronous code into the loop.

```text
async func amain() -> int32 {
    println("in")
    return 7
}

func main() -> int32 {
    le := loop_init()
    le.ignore()
    rc := async_run(amain())
    loop_free()
    println(rc)
    return 0
}
```

Calling `amain()` mints a task and a future and does no work. `async_run` cranks the event loop until that future completes, then yields its value; it is the sync to async bridge, `main`'s job, and illegal anywhere else a task frame already exists.

#### The signature rules

An async func's task frame and future are laid out at one declared shape, so it takes no type parameters: `an async func cannot take type parameters`. A method cannot be async, `a method cannot be async`, since a method call cannot suspend across the receiver's borrow. `main` cannot be async, `main cannot be async; call an async func with async_run instead`, since it is the C entry point the runtime calls directly, with no task frame around it yet.

A parameter or return type may not be a future, since a future belongs to the event loop thread and the caller should await it instead: `an async func cannot take '<name>': a future belongs to the event loop thread; await it in the caller instead`, and symmetrically for a return, `an async func cannot return a future; a future belongs to the event loop thread, so await it in the caller instead`. A parameter or return may not be a slice, a closure, or an interface value either, since the task frame outlives the call that made it and any of the three may view the caller's stack: `an async func cannot take '<name>': a slice, closure, or interface value may view the caller's frame, which the task outlives`, and for a return, `an async func cannot return a slice, closure, or interface value; the value would outlive the task frame it views`. Both walks see through a struct or tuple parameter or return type, so a future or a view buried in a field is still caught.

An async func's name is only a callable; it cannot be stored or passed as a plain value: `'<name>' is async; call it with await or start it with async_run`. A bare call that mints a future and drops it before it is ever awaited or released is rejected for the same reason a leak is rejected everywhere else in the language: `the future from '<name>' is never awaited; bind it so it can be awaited or released`. A future that is bound then follows the ordinary unused variable rule beyond that.

#### `await`, in exactly four statement positions

`await` is not an operator. It never appears mid expression: `'await' cannot appear mid-expression; give the awaited value a name, as in v, e := await f`. It is legal in exactly four statement shapes, and nowhere else, each a keystone that keeps every value live across a suspension named and stored in the frame rather than sitting in an SSA register a resume cannot see.

```text
v := await f          // single bind: the value; the completer's error is discarded
v, e := await f        // destructure: the value and the completer's pending error
await f                 // void discard, legal only when f's element is void
return await f          // propagation: forwards the awaited tuple whole
```

The void discard form is rejected when the awaited element is not void: `'await f' discards a value; bind it, as in v, e := await f`. When the awaited future's element is itself a tuple, such as the `(int64, error)` a fallible async func returns, a matching arity destructure binds each member directly instead of the value plus error pair, and a mismatched name count is rejected: `await destructures this future into {n} values, but {m} names are bound`. The error word of a two bind await is a pending error like any other and falls under the ordinary must handle rule: left unhandled it is `the error '<name>' is never handled; inspect it with exists, handle it with check, or discard it with ignore`.

`await` only suspends inside an async func body, and only directly inside it, never inside a lambda literal created there: a lambda has no task frame of its own to suspend. Outside an async context a leading `await` not written as the plain call `await(f)` is rejected, `'await' is only legal inside an async func`. Inside a lambda created within an async body the reject names the lambda directly, `a lambda cannot await; only the enclosing async func can suspend`, since only the enclosing async func has a task frame to suspend and the lambda has none of its own. Under `defer`, which runs at completion and can never suspend, a leading `await` is rejected the same way: `'await' cannot appear under defer; a defer runs at completion and cannot suspend`. `await` composes with every statement shape a value can sit in: inside a `while`, an `if`, a `for` over a named fixed array, and a `match` arm reading its payload after the await, each survives the resume because the loop counter, the array's data pointer, length, and index, and the match payload are all frame slots, reloaded on the resume edge rather than kept in a register the suspension bypassed.

Ordinary rules keep applying underneath the keyword: `move(p)` into an awaited call still kills the mover's name at compile time, so touching `p` after `v := await consume(move(p))` is `use of a moved pointer` exactly as it would be with no await in the way.

#### `async_run`

`async_run(g(args))` takes a direct call of an async func, written at the call site, never a stored future: a future does not carry which async func minted it, so `async_run takes a direct call of an async func, written at the call site` is rejected even when the stored future genuinely came from one. It cannot be called from inside an async func, since the enclosing task frame can simply await the call instead: `async_run cannot be called inside an async func; await the call instead`. Calling it from a synchronous helper the loop invokes while already cranking, an async body reaching a sync function that itself calls `async_run`, is not a compile error, since the checker cannot see through an arbitrary call graph, but the loop refuses the re-entry by name at runtime, `fatal: async_run re-entered the event loop`.

#### The frame and the state machine

Below sema, an async func lowers to `define void @async.<name>.poll(ptr %frame)` plus an `@async.<name>.framesize` constant the call site reads. The frame is a heap block: a fixed 48 byte C task header the runtime owns, immediately followed by the dusk visible frame the poll addresses, state word first, then the pending future's data pointer and generation the last await wrote, then the result region, then every parameter in declaration order, then every local that must survive an await in emission order, each aligned to its own requirement and the whole frame rounded up to 16 bytes.

The poll's entry block GEPs every one of those slots once, so every frame pointer is born in the entry block and dominates every resume edge, then loads the state word and switches on it: state 0 enters at the body's start, and each await site registers its own state and its own resume label. An await stores the state that names its resume label, records the pending future's data pointer and generation, suspends by returning from the poll, and the loop's crank later calls the poll again at that state. A resume reloads whatever it needs from its frame slots rather than trusting an SSA value, since nothing survives a suspension except what a frame slot holds; a return, including the implicit one at the end of a function that falls off the end, replays every registered `defer` in reverse order exactly once, then completes the task with its result bytes and retires it. A state the switch does not recognize is impossible by construction and traps rather than guessing: `fatal: a task resumed in an invalid state`.

Both of the compiler's alloca funnels for a local that must persist route to a frame slot when they are lowering an async body. A closure created inside an async body is the one exception: its environment is not a frame slot, since a closure can outlive a single poll turn and a multi capture environment is wider than a slot reserves for scalar use; it allocates from a per task environment arena instead, one block per closure execution, freed in one pass when the task completes. The same per execution allocation covers a slice backed by an array literal and an interface value boxed inside the frame, so a loop that builds a fresh closure, slice, or boxed interface on each iteration and stores it for later keeps every iteration's value distinct rather than aliasing the last one through a reused slot.

#### Determinism

The whole async substrate runs on one loop thread with a FIFO ready queue: a task that becomes runnable, because its await found the future already complete or a completer enqueued it, joins the tail of that queue, and the crank runs one task to its next suspension or return before picking up the next. An await always costs exactly one scheduler turn, even against an already complete future, and never resumes inline, so two tasks each printing a line before yielding interleave in exact, reproducible program order: two `worker` tasks each printing a label and a counter around `await tick()` produce `a0 b0 a1 b1 a2 b2`, not a race. Anything that crosses the pool, a spawned thread, or the reactor funnels back through one future completion and one enqueue, so the loop thread's own ordering is never in question; only the moment a pool worker or a spawned thread finishes work is externally timed.

#### Run to completion, no cancellation

A task runs to completion once started; there is no mechanism to cancel one mid flight. This is what makes the `defer` replay at true completion sound: a suspension is never a premature exit, so a resource acquired before an await and deferred for release is guaranteed to see that release, in reverse registration order, exactly once, whenever the task actually returns, never at a suspension partway through.

#### Errors as values, monadic bind

There is no rejection channel. A completer hands its value and its error through together, and the awaited tuple destructures through the same must handle machinery every other fallible result uses; `return await f` propagates the pair whole. `await` is monadic bind performed by the compiler: it sequences a suspending computation, threads its result into the frame that continues, and forwards its error alongside the value rather than short circuiting through an exception.

#### The fault family

Every abort under the async keyword layer and the substrate beneath it is named and pinned by a golden.

| Message                                                   | Fires when                                                                                                   |
| --------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------ |
| `fatal: use of a dead future`                             | a future or task result is awaited, polled, or freed a second time                                           |
| `fatal: two tasks await one future`                       | a second task parks on a future that already carries a waiter                                                |
| `fatal: the event loop is not running`                    | a loop touch, an await, a completion, or a task start, runs before `loop_init` or after the owning loop is freed |
| `fatal: async_run re-entered the event loop`              | `async_run` is called while the loop is already cranking                                                     |
| `fatal: the event loop is idle but work is still pending` | an await parks with no timer, no live thread, no in flight pool task, and no armed watch left to complete it |
| `fatal: a task resumed in an invalid state`               | a poll's entry switch sees a state its own emission never produced                                           |
| `fatal: a task resumed on a pending future`               | a resumed poll tries to take a future still in flight, an internal invariant, not a user reachable path      |
| `fatal: out of memory`                                    | a task, its frame, or a closure environment block cannot be allocated                                        |

#### The cost table

An async call is one frame allocation, the task header plus the dusk visible frame in a single block, and one future record in the generational heap; nothing runs until the loop schedules it. An await is one enqueue, when its future is already complete, or one waiter registration followed by one enqueue from whichever completion reaches it, and one scheduler turn either way; it never resumes inline. A leaf future, the kind `future_new` or a timer mints, is one generational record. Nothing here differs from the cost 0.4.0 already names for a hand rolled future; the keyword layer changes how the frame is built, not what completing one costs.

#### The completer doctrine

A future belongs to the event loop thread. A completer running on another thread, a pool worker or a spawned thread, never captures the typed `Future<T>` handle: capturing one is rejected wherever it would cross, a spawned lambda's captures and a submitted lambda's captures alike, since a heap copied environment would carry the typed handle off the thread that owns it. Instead the completer carries the future's two raw words, its handle and its generation, lifted out before the spawn or the submit, and completes through `complete_raw`, the completer surface built for exactly this crossing. `complete` and `complete_raw` are otherwise identical: exactly one completion wins and a late loser is refused and dropped, whether it arrives before or after the awaiter consumes the future.

#### The pumping rule

Inside an async body the only way to wait on a future is `await`. Calling the loop's blocking `await`, `await_timeout`, or `try_poll` primitives directly inside an async func is a compile error, `'<name>' pumps the event loop and cannot be called inside an async func; use the await statement`, since pumping one by hand would park the one thread the whole loop cranks on, and every other task, timer, and completion behind it, on a wait the keyword layer already has a name for. The reject is direct only: a sync helper that pumps, reached through an arbitrary call graph the checker cannot see into, is left to the runtime, where a pumped await that stalls the only crank thread does not hang silently but converts the stuck task into the same named idle fatal an ordinary deadlocked await produces, since from the loop's own gauges the thread is simply gone.

#### Migration from 0.4.0 and 0.4.1

The six async examples 0.4.0 and 0.4.1 built by hand around a completer lambda now complete through `complete_raw` instead of a raw runtime call, with their goldens unchanged; `complete_raw` is the same completer surface a task's own pool offload uses. The stdlib `await` function, the one `std.async.future` already exported, keeps working for sync code that awaits a future outside any async body: the keyword is context sensitive and only absorbs the name `await` as a suspension inside an async func body, so `await(f)` stays a plain call everywhere else.

### TCP networking

Added in 0.4.3. `std.async.net` puts TCP over the reactor's readiness futures. A socket is an ordinary file descriptor the reactor already knows how to watch, so the networking surface is a thin standard library layer over the non blocking socket calls and the `readable` and `writable` watches, with no new event machinery and no compiler change.

`tcp_listen`, `tcp_local_port`, and `tcp_close` are synchronous. `tcp_accept`, `tcp_connect`, `tcp_read`, and `tcp_write` are async funcs: each tries its non blocking socket call, and when the call would block it awaits `readable` or `writable` on the descriptor and retries, so a server that accepts many connections and a client that connects both suspend and resume as tasks under `async_run`, never pumping the loop from inside a task. `tcp_connect` finishes the non blocking connect handshake by awaiting writability and then reading the socket error, so a connection refused after the handshake began surfaces as a clean error rather than a descriptor that fails on first use. `tcp_write` sends every byte, looping over writability and the non blocking write until the whole buffer is gone, so a short write never silently drops the tail. The seven `tcp_` functions take literal IPv4 dotted quads and do no name resolution; the `Addr` forms and the lookup that came after them are described below. A listener bound to port 0 is assigned an ephemeral port the caller reads back with `tcp_local_port`.

Awaiting a networking future is subject to the same rule as any other await: it is legal only inside an `async func`, and awaiting `tcp_accept` or `tcp_connect` from a synchronous function is rejected, `'await' is only legal inside an async func`.

```text
@import std.async.net

async func serve(lfd: int64) -> int64 {
    cfd, ae := await tcp_accept(lfd)
    ae.ignore()
    buf: *raw char = alloc_bytes(64)
    n, re := await tcp_read(cfd, buf, 64)
    re.ignore()
    w, we := await tcp_write(cfd, buf, n)
    we.ignore()
    free(buf)
    ce := tcp_close(cfd)
    ce.ignore()
    return w
}
```

### Blocking sockets, addresses, and name lookup

Added in 1.17.1. `std.net` is the blocking socket layer beside the event loop's: TCP over IPv4 and IPv6 and unix domain stream sockets, with `std.net.udp` for datagram sockets over IPv4 and IPv6. Every call in both modules blocks the calling thread, so a program on the event loop uses `std.async.net` instead, and the checker does not distinguish the two; a blocking call inside an `async func` stalls every task on the loop. No compiler change underlies the modules. They are standard library code over a family of socket shims in the C runtime.

One value type addresses all of it. `Addr`, defined by `std.net.addr` and brought in by an import of `std.net`, `std.net.udp`, or `std.async.net`, is an enum of three variants, `Ip4(ip: int64, port: int64)`, `Ip6(hi: uint64, lo: uint64, port: int64)`, and `Unix(path: string)`. `ip` is the 32 bit address as one host order integer, and `hi` and `lo` are the 128 bit address as two big endian halves. An `Addr` is a plain value that never owns heap memory: it crosses a `spawn` and a channel, sits in a `Vector<Addr>`, and enters and leaves an `async func` as any other value does. `Unix` borrows the path string it was built from, which has to outlive the address; the one function that returns heap memory is `addr_string`, whose result the caller frees. An address that comes back from `net_accept`, `net_local_addr`, or `net_peer_addr` over a unix socket is `Addr.Unix("")`, the unnamed address. `addr_ip4`, `addr_ip6`, and the loopback constructors fault with a `fatal: net:` line on an octet outside `0..255` or a port outside `0..65535`, since a literal address is a programmer's constant; `addr_parse` reads only a literal IPv4 or IPv6 address, never a host name, and reports a bad literal or a bad port as an error value.

A socket is an `int64` descriptor, whether it comes from `net_dial`, `net_listen`, `net_accept`, `udp_bind`, or the async forms. `net_listen` binds and listens, with `SO_REUSEADDR` on an IP socket and `IPV6_V6ONLY` on an IPv6 socket, and never unlinks a unix socket file, so a path that exists fails with `Address already in use` and the caller removes it. A connected socket is a stream through `fd_writer` and `fd_reader` from `std.io`, and `net_shutdown_write` is the half close that lets a peer's `read_to_end` return while this side keeps reading. Whoever opened a descriptor closes it once, through any of `net_close`, `fd_close`, `writer_close`, or `reader_close`, which are the same `close(2)`. A datagram longer than the buffer `udp_recv_from` receives into is truncated silently. The unix family is not available for datagram sockets, and `udp_bind` refuses a unix address.

`std.async.net` keeps its seven `tcp_` functions and gains `net_dial_async`, `net_accept_async`, `udp_send_async`, `udp_recv_async`, and `resolve_async`, all taking and returning `Addr`. `net_accept_async` over a listener from `net_listen` requires `fd_nonblock(lfd)` first, since the accept on a blocking descriptor blocks inside the call.

Name lookup is `getaddrinfo`. `resolve(host, port)` runs it on the calling thread with no flags and returns up to 16 addresses in the OS's order as a heap vector the caller frees, `vec_free` then `free`. `resolve_async(host, port)` runs it on a helper thread the runtime owns and returns the first address, and an `await` of it is never declared idle: the helper counts as live work until it has completed the future, so a task whose only pending work is a lookup suspends and resumes under `async_run` rather than ending in the idle fatal. A failed lookup is an error value whose text is the platform resolver's, which a program tests with `exists` and does not match against.

### An HTTP/1.1 client and server over the blocking sockets

Added in 1.17.2. `std.net.http` and the modules under it are an HTTP/1.1 client and a small server in pure dusk, over `std.net` for the descriptors and `std.io` and `std.bufio` for the stream, with `std.url` parsing the address a request names. No compiler change underlies them and no runtime shim was added. Every call blocks the calling thread, bounded by the socket's read and write timeouts, and the checker does not distinguish a blocking call from a call that may run on the event loop, so none of them belongs inside an `async func`.

A message is a value that owns everything inside it. A `Request` and a `Response` hold their method or reason, a path and a query for a request, the header list, and the body as a heap `*raw char` with a separate `body_len`, never a `string`, since a string ends at its first NUL and a binary body would be cut there with no sign. The header section is an ordered `*Vector<Header>` of owned name and value pairs, a repeated name kept in order and a lookup case folded byte by byte, so `Set-Cookie` and `Via` survive and no hash is spent on a dozen fields. A `_free` function releases the parts of a value and the block is the caller's to `free` after, and a value a call returns beside an error is real, a response or a connection the caller releases on the error path exactly as on the other. A header value from a lookup and a text view of a body are borrows that last until the header is removed, the body replaced, or the message freed. The checker records both as borrows, so `free(v)` after `v, ok := headers_get(h, name)` and `free(request_text(r))` are refused at check, the first with `cannot free a borrowed string; only its owner frees it` and the second with the call result sentence.

The wire is RFC 9110 and RFC 9112 and reads from a `*BufReader` and writes to a `Writer`, never a descriptor, so a parser runs over a socket and over a string alike. Every failure is a value from a closed set of sentences, each beginning `http: `, and a limit is an error rather than a truncation: a line has a cap, a header section has a byte budget and a field count, a body has a ceiling, a chunk size line is capped at 256 bytes and a trailer line at 8192. Framing refuses rather than resolves. A message carrying both `Content-Length` and `Transfer-Encoding` is an error, a transfer coding list other than the single element `chunked` is an error, and every length must be one to eighteen ASCII digits and all of them equal, so a shape that two parties could read as different messages is never read as either. A body is read to the length it announced, to the end of its chunks, or to the close, and a `HEAD` response, a 1xx, a 204, and a 304 carry none. A bare LF line ending is accepted in a head and a bare CR is not, while a chunk size line and a trailer line must end in CR LF, so a chunked body has one framing for every reader. Obsolete line folding is refused, and a control byte written into a head by a program is replaced with a space so a copied value cannot end a line early. A request target in absolute form is reduced to its path and query with the authority dropped, a choice of this layer rather than a rule of the RFC, since `Host` names the origin; the asterisk form is accepted on `OPTIONS` alone, and a `#` in a target is refused.

The client dials an `http` URL through `resolve` and `net_dial`, tries each address in order, and refuses `https` and every other scheme before it makes a lookup, since TLS is not shipped. `http_dial` returns a `Conn` that owns a buffered reader and a host string and holds the socket, `conn_send` writes a request and reads one response on it, and `conn_close` is the one place the socket is closed, so a dial pairs with one `conn_close` and one `free` whatever happened. The client writes the fields that frame the request, `Host` when the request has none, `Content-Length` or `Transfer-Encoding` from the body and its `chunked` flag, and a connection is marked closed after any response, request, or error that leaves its framing unknown, an HTTP/1.0 response carrying `Transfer-Encoding` among them. Before it writes, the client refuses a request it could not send as one message, a method that is not a token, a target byte outside visible ASCII, a header name that is not a token, and the method `CONNECT`, leaving the connection as it was, and refuses to send at all when bytes the server sent past the last response wait in the buffer, marking the connection closed. `conn_close` sets the descriptor to `-1`, and a second `conn_close` on one `Conn` is the runtime's stale pointer fault. `http_get`, `http_post`, and `http_send` are the one shot forms and send `Connection: close`. A `3xx` is returned as it is and never followed, since following needs a hop cap, a rule for the method a `303` rewrites, and a rule for the fields that must not cross to another origin, which are the program's to decide. A body has no streaming form: a message holds its whole body in memory, and the ceiling is 8388608 bytes on the client and 1048576 on the server by default. The timeouts bound each read, not the whole exchange, and start only once the dial has connected, so neither the lookup nor the connect has a timeout and no total deadline exists; a program that wants one runs the call on a thread and waits with `chan_recv_timeout`.

The server is sequential. `http_serve` accepts a connection, serves every request on it, and only then accepts the next, until an accept failure says the listener is stopped or gone, `Invalid argument`, `Bad file descriptor`, or a descriptor that is no stream socket; any other accept failure, a descriptor shortage among them, is waited out for 50 milliseconds and the accept tried again. One connection carries at most `max_requests` requests, 1000 by default, after which the stream ends cleanly. Parallelism is composed outside the call in two shapes: N threads each in `http_serve` over one listener, or a thread per connection that is the program's own accept loop spawning `http_serve_conn`. A handler has the type `(*Request, C) -> *Response`, is a parameter of every serve function and never a field of `Server`, and is a named top level function or a lambda with no captures. State reaches it through the typed context `C`, the same value on every call, and a stateless handler is passed `0`. The rule exists because a closure value cannot cross a `spawn`: a handler stored in a struct or captured would hand a program a closure environment that dangles across a thread, while a named function written inside the spawned lambda is a plain reference, so the capture rule stays in force at the one place a program would reach for it. The server borrows the request it hands the handler for the length of the call and frees it afterwards, and the response the handler returns belongs to the server from the return on. It adds `Content-Length` or chunked framing, `Connection`, and a `Date` field in IMF fixdate unless `send_date` is false or the handler set one, and it ignores at most one empty line before a request line. A handler response whose status is below 200 or above 999 is never sent; a 500 with `Connection: close` goes in its place and the stream ends.

A request that fails is refused by the server and the connection closed, with a status from the wire error: 400 for a malformed message, a request with two framings, a missing `Host` on a 1.1 request, a second `Host` on any, or a `Host` value that is not host or host:port, 408 for a request that stalls after its first byte, 413 for a body past the ceiling, 414 for a request line past its cap, 431 for a header section past its byte budget or field count, 501 for a transfer coding other than `chunked`, and 505 for a version other than 1.0 and 1.1. Nothing past the byte that failed is parsed, so a second request hidden behind a bad frame never reaches the handler, and a body refused for its size is refused before a byte of it is read, so a client still writing a large upload may see its own write fail rather than read the 413. A connection that closes or goes quiet before the first byte of a request is no failure. The stop is the `std.net` recipe: `net_shutdown_read` on the listener from another thread makes the pending accept fail with `Invalid argument`, `http_serve` returns it, and the program then joins the thread and closes the listener.

The transport has one seam on each side. The client builds the `Reader` and `Writer` of a `Conn` in one constructor, `conn_open_plain`, and closes in `conn_close` alone, and the server turns an accepted descriptor into a stream in `http_serve_conn` alone and passes it to `http_serve_stream`, which runs the request loop over any `Reader` and `Writer`, so a test serves a request from a string and a later TLS stream wraps the descriptor in exactly those two places and leaves the wire untouched.

### The memory model

dusk does not detect data races. When two threads touch the same memory, at least one writes, and no sanctioned path orders the accesses, the program has a data race and its behavior is undefined, exactly as in the C the runtime compiles down to. The sanctioned paths provide the ordering they name: capture at `spawn` copies values into the thread's private environment, the sequentially consistent atomics in `std.concurrent.atomic` order the accesses they mediate, a `chan_recv` happens after the `chan_send` that delivered the value, a `complete` happens before the `await`, timed await, or poll that consumes the future it completed, an `unlock` happens before the next `lock` of the same mutex, and `join` orders everything the thread did before everything the joiner does after. Sharing built by hand out of `*raw T` buffers is on the raw layer's honor system across threads, exactly as it is within one, unless a mutex guards every touch.

The generational heap is thread safe, so `alloc` and `free` from any thread are defined, and the dereference check stays armed on every thread. In a program whose frees and uses are ordered by a sanctioned path, the check keeps its guarantee: a use after free, a double free, or a double `join` faults deterministically instead of corrupting memory. In a program that races, the check degrades to a best effort backstop. Checking and using are two steps, so a dereference racing the free of the same allocation can pass the check and then touch retired memory, and a fat pointer overwritten while another thread reads its sixteen bytes can tear into a mismatched pair. Freed blocks stay parked in the runtime's free list rather than returning to the operating system, which bounds the blast radius, but none of this makes a race defined. Code confined to the event loop's thread gets the stronger story for free: one thread orders every free against every use, so the check there is the deterministic single threaded guarantee, never the degraded mode.

---

## Imports and Standard Library

See [Source Files](#source-files-directives-imports-exports) for import syntax and [Packages](#packages) for an import through a dependency's alias. Imports are separate from paradigm directives. Importing a module does not grant any paradigm.

### Standard Library Modules, Shipped and Planned

| Module                 | Description                                                     |
| ---------------------- | --------------------------------------------------------------- |
| std.io                 | Writer and Reader over stdout, stderr, stdin, descriptors, builders, strings, and sets of writers; the console helpers |
| std.bufio              | buffered line, byte, and read access over any std.io Reader     |
| std.fmt                | verb formatter over an Arg enum: format, writef, errorf, and the shortest round trip float printer |
| std.logging            | level gated logging to stderr, Debug through Error               |
| std.memory.allocator   | the Allocator interface and the two allocators implementing it  |
| std.memory.arena       | arena allocator                                                 |
| std.memory.collector   | control and gauges for the collected heap behind `collector<T>` |
| std.memory.heap        | live block, live byte, and held byte gauges for the generational heap, and a report to stderr |
| std.functional.maybe   | Maybe<T> monad                                                  |
| std.functional.either  | Either<L, R> monad                                              |
| std.functional.result  | Result<T, E> monad                                              |
| std.functional.io      | IO<T> monad                                                     |
| std.vector             | dynamic array                                                   |
| std.map                | hash map                                                        |
| std.set                | a set over the generic map                                      |
| std.string             | string manipulation utilities                                   |
| std.flags              | register then parse command line flag parser                    |
| std.json               | JSON parse, emit, and deep free                                 |
| std.time               | civil and unix time, ISO 8601 format and parse, IMF fixdate format, weekday |
| std.unicode            | UTF-8 decode, encode, and validation over the byte view string  |
| std.math               | libm's scalar functions over float64, pi, e, is_nan, is_inf     |
| std.rand               | xoshiro256** pseudorandom generator, seeded through splitmix64  |
| std.os                 | the process environment, the command shell, and the errno read  |
| std.process            | runs a shell command as a child and reads its output back       |
| std.fs                 | files, directories, and paths over the libc calls               |
| std.net.addr           | the Addr value: an IPv4, IPv6, or unix domain socket address    |
| std.net                | blocking TCP and unix stream sockets, half close, options, and the name lookup |
| std.net.udp            | blocking datagram sockets over IPv4 and IPv6                    |
| std.url                | URL parse, percent encode and decode, the Host and target text  |
| std.net.http           | the Request and Response types, the ordered header list, and status text |
| std.net.http.wire      | the HTTP/1.1 parsers, the framing rule, the chunked coding, and the head writers over any stream |
| std.net.http.wirebody  | the byte half of the wire: the capped line read, the three body readers, and the chunked and whole message writers, imported by std.net.http.wire |
| std.net.http.client    | an HTTP/1.1 client over blocking sockets: one connection, one shot get and post |
| std.net.http.server    | a sequential HTTP/1.1 accept loop with a typed context and a named handler |
| std.concurrent.atomic  | sequentially consistent int64 atomics                           |
| std.concurrent.channel | bounded thread safe queue between threads                       |
| std.concurrent.pool    | the global thread pool behind the submit builtin                |
| std.concurrent.sync    | mutex and condition variable                                    |
| std.concurrent.thread  | sleep_ms beside the spawn and join builtins                     |
| std.async.future       | one shot futures: mint, complete, await, poll                   |
| std.async.loop         | the event loop's lifecycle                                      |
| std.async.time         | timers as futures the loop completes                            |
| std.async.io           | the readiness reactor, pipes, and non blocking read/write       |
| std.async.net          | TCP over the readiness reactor, non blocking connect and accept, the Addr forms, and resolve_async |

### Command Line Parsing with `std.flags`

`std.flags` parses a command line as a register then parse builder. A program builds a `Flags` on the heap with `flags_new(prog, about)`, registers each flag up front with `flag_bool`, `flag_str`, or `flag_int`, then hands the whole `argv` to `flags_parse(f, argv, start)`, which fills the registered values and collects the leftover positional words in order. There are no short flags and no grouping: a flag is always its long name matched as `--` followed by the registered name, which is stored without the dashes. Values read back through `flag_get_bool`, `flag_get_str`, and `flag_get_int`, whether a flag appeared through `flag_seen`, and the positionals through `flags_pos_len` and `flags_pos_at`.

The grammar reads `argv` from `start`, the index that skips the program name. A lone `--` ends flag parsing, so every token after it is positional even when it begins with a dash. A `--name=value` binds inline and a `--name value` binds the following token; a bool flag takes no value, so `--name` alone sets it true and `--name=x` is an error. Any token that does not begin with `--`, a single dash word or a negative number included, is a positional and keeps its order. A repeated flag is last wins, and `flag_seen` stays true across the repeat.

Bad input on the command line is an error value the caller must handle, not a fault. `flags_parse` returns an `error` naming the first bad token, `unknown flag '--frob'`, `flag '--timeout' needs a value`, `flag '--timeout' needs an integer, got 'abc'`, or `flag '--verbose' takes no value`, and the caller prints the message beside `flags_usage` and exits itself; the library never prints and never exits on a user's typo. A misuse of the library itself is a fault that aborts with a `fatal: flags:` prefix and no source location, the same contract `vec_get`'s bounds fault follows: a duplicate registration, `fatal: flags: flag '--verbose' already registered`; a getter on an unregistered name or the wrong kind, `fatal: flags: no int flag named '--verbose'`; and a positional index out of range, `fatal: flags: positional index out of bounds`.

`flags_usage(f)` returns a fresh heap string the caller owns, the usage line, the about line, then one line per flag in registration order with a `<str>` or `<int>` marker and the flag's default. It is a pure function of the registered flags, so its output is deterministic and a golden pins it byte for byte. `Flags` stores only borrows, the caller's own literals and the `argv` strings, both of process lifetime, so `flags_free` releases the two vectors alone and the caller frees the `Flags` allocation itself.

### Sets with `std.set`

`std.set` is `Set<T>`, an unordered set generic over its element type, a thin wrap over `std.map` keyed by the element with a `bool` value that is always true. The wrap is a real type rather than an alias, so a `*Set<string>` parameter cannot take a map by mistake, and it seals the value channel: membership is exactly key presence, and there is no way to hold an element that is present but false. `set_new`, `set_add`, `set_has`, `set_remove`, `set_len`, and `set_items` are the surface; `set_add` and `set_remove` return whether the call changed the set, and `set_items` returns the members in first insertion order as a fresh vector the caller owns, the `map_keys` contract verbatim.

The element contract is the map key contract verbatim: an element is any hashable type compared with `==`, and a string element is borrowed and must outlive the set. `set_free` releases the backing map's buffers and the map allocation only; the elements themselves are never freed, and the caller frees the `Set`.

### Mapping and Filtering a Vector

`std.vector` carries `vec_map(v, f)` and `vec_filter(v, p)`, both returning a fresh heap vector the caller owns while leaving the source untouched, the closure called exactly once per element in index order. `vec_map` applies `f` to each element and collects the results, whose type the compiler infers from the closure; `vec_filter` copies through the elements for which `p` answers true. Each takes a lambda or a named function, exactly as `vec_sort` does, and neither is gated by a paradigm, since a standard library generic never touches the bare `map` and `filter` builtins the functional paradigm gates. `vec_map` keeps what its closure returns, and a closure whose declared result holds no reference returns nothing it captures, so `vec_map(v, lambda (x: int64) -> int64 { return x + k })` over a local `k` or a parameter vector builds, as does one returning a string. A closure whose declared result can hold a reference and that captures a binding of the calling frame, `vec_map(v, lambda (x: int64) -> *Node { return alloc(Node { v: x + k }) })`, is refused, `this call may store a closure that captures the current frame beyond it; put the captured backing on the heap`, or `argument 2's view is stored into argument 1 and may outlive this frame` when `v` is a parameter, a refusal wider than the program, since the summary cannot tell a fresh block from a captured one; a lambda that captures nothing, a named function, or the loop written out, `for x in v { vec_push(out, alloc(Node { v: x + k })) }`, builds, and `vec_filter`, `vec_fold`, and `vec_sort` take a capturing lambda as before. `vec_sort` already takes its comparator as a closure, so there is no separate `vec_sort_by`.

`vec_filter` copies element values, so when `T` is a managed pointer type the returned vector holds the same pointers as the source and both vectors alias the pointed to objects; freeing an element reachable through both is a double free the ownership checker does not catch across `vec_filter`, and the runtime generational free check is the backstop that faults the stale read. `vec_map`'s results belong to whatever the closure returned: an allocating closure hands the caller owners, drained with `vec_take` before the outer vector is freed, while plain values and borrowed pointers need only the outer `vec_free` and `free`.

`vec_fold(v, init, f)` reduces the vector to a single value, folding `f` left to right over the elements from `init`, the accumulator its first argument and the current element its second, each call's result the next accumulator and the final one returned. An empty vector returns `init` with `f` uncalled, and the source is neither mutated nor freed. The accumulator type is independent of the element type, so a `Vector<T>` folds into a value of another type, a running sum, a joined string, or a built structure.

### Weekday and ISO 8601 Parsing in `std.time`

`weekday(c)` returns the day of week for a `Civil` value, 0 for Sunday through 6 for Saturday, the `tm_wday` convention. It shares `days_from_civil` with `unix_from_civil` and performs no validation of its own, so an out of range month or day field rolls forward through the same arithmetic; `1970-01-01` counts zero days and returns 4, Thursday, and a date before the epoch resolves correctly through the flooring modulo.

`parse_iso8601(s)` returns `(Civil, error)` and is the strict inverse of `format_iso8601`. It reads exactly `[-]Y{4,}-MM-DDTHH:MM:SSZ`, at least four ASCII digits of year with an optional leading `-`, two digits for every other field, an uppercase `T` and `Z`, and nothing after the `Z`. It accepts no fractional seconds, no timezone offset, and no lowercase spelling, since those are shapes `format_iso8601` never emits. As an input boundary it validates: the month is 1 to 12, the day is checked by round tripping through `civil_from_days(days_from_civil(y, m, d))` so a leap day is exact with no month length table, the hour is 0 to 23, and the minute and second are 0 to 59, so a literal leap second `:60` is rejected. A structural mismatch returns `iso8601: malformed timestamp` and an out of range field returns `iso8601: field out of range`. The law the roundtrip golden pins is `parse_iso8601(format_iso8601(c)) == c` for every representable `Civil`, negative and wider than four digit years included.

Added in 1.17.2, `format_imf_fixdate(c)` renders the IMF fixdate an HTTP `Date` field carries, `Sun, 06 Nov 1994 08:49:37 GMT`: the three letter day name from `weekday`, the two digit day, the three letter month name, the year padded to four digits, the time as `HH:MM:SS`, and the literal `GMT`, since every `Civil` is UTC. The value is normalized through `unix_from_civil` and `civil_from_unix` first, so the day name, the date, and the time always name one instant, and the result is a fresh heap string the caller frees. The format is defined for the years 0 through 9999; an instant outside them renders a year the IMF fixdate grammar has no place for.

---

## Builtins

Builtins are always available regardless of paradigm directives unless noted.

### Always Available

| Builtin       | Signature                                        | Description                                                       |
| ------------- | ------------------------------------------------ | ----------------------------------------------------------------- |
| alloc         | alloc(value?) -> \*T                             | heap allocate through the in scope allocator                      |
| free          | free(p: \*T) -> void                             | deallocate through the in scope allocator                         |
| print         | print(...) -> void                               | print to stdout, handles all primitive types                      |
| println       | println(...) -> void                             | print to stdout with a newline                                    |
| printerr      | printerr(...) -> void                            | println to stderr                                                 |
| sizeof        | sizeof(T) or sizeof(v) -> int64                  | size in bytes of a type, or of a value's type, at compile time    |
| zero          | zero() -> T                                      | the all zero value of the type its context declares               |
| hash          | hash(v) -> int64                                 | a deterministic 64-bit hash of a hashable scalar or string        |
| int8          | int8(v) -> int8                                  | numeric cast to int8                                              |
| int16         | int16(v) -> int16                                | numeric cast to int16                                             |
| int32         | int32(v) -> int32                                | numeric cast to int32                                             |
| int64         | int64(v) -> int64                                | numeric cast to int64                                             |
| uint8         | uint8(v) -> uint8                                | numeric cast to uint8                                             |
| uint16        | uint16(v) -> uint16                              | numeric cast to uint16                                            |
| uint32        | uint32(v) -> uint32                              | numeric cast to uint32                                            |
| uint64        | uint64(v) -> uint64                              | numeric cast to uint64                                            |
| char          | char(v) -> char                                  | numeric cast to char                                              |
| rune          | rune(v) -> rune                                  | numeric cast to rune                                              |
| float32       | float32(v) -> float32                            | numeric cast to float32                                           |
| float64       | float64(v) -> float64                            | numeric cast to float64                                           |
| spawn         | spawn(f: () -> void) -> (thread, error)          | start an OS thread running a lambda literal                       |
| join          | join(t: thread) -> error                         | wait for a thread; retires the handle                             |
| submit        | submit(f: () -> void) -> error                   | queue a lambda literal on the global thread pool                  |
| async_run     | async_run(g(args)) -> T                          | crank the event loop until a direct async call's future completes |
| cptr          | cptr(s: string) -> \*raw char                    | an owned or static string's own bytes as a C string, no copy      |
| str_ptr       | str_ptr(s: string) -> \*raw char                 | the address of a string's first byte                              |
| str_view      | str_view(s, lo: int64, hi: int64) -> string      | a borrowed view of bytes `lo` up to `hi`, clamped                 |
| str_from_raw  | str_from_raw(p: \*raw char, n: int64) -> string  | a borrowed view of `n` raw bytes                                  |
| str_copy_from | str_copy_from(p: \*raw char, n: int64) -> string | a fresh string copied from `n` raw bytes                          |
| str_adopt     | str_adopt(p: \*raw char, n: int64) -> string     | an owned string over a buffer `alloc_bytes(n + 1)` made           |

`alloc` and `free` resolve to the in scope allocator. See [Memory Management](#memory-management). The six string builtins are described in [The string builtins](#the-string-builtins).

The builtins that read an argument as one shape check it at the call. `read_file(path)`, `write_file(path, contents)`, and `parse_float(s)` take strings; `cstr(p)` takes a NUL terminated `*raw char`, or the `*raw uint8` or `*raw int8` a C byte buffer is often declared as, and hands a string back unchanged, while a `*void` or a raw pointer to a wider element is refused; `alloc_bytes(n)` and `debug_alloc(n)` take an integer byte count; `debug_free(p)` takes a pointer; `ptr_add(p, n)` takes a raw pointer and an integer byte offset; `cptr(s)` and `str_ptr(s)` take a string and `str_view(s, lo, hi)` a string and two integer byte offsets; `str_from_raw(p, n)` and `str_copy_from(p, n)` take a `*raw char` or a `*raw uint8` and an integer byte count; and `str_adopt(p, n)` takes a `*raw char` and an integer byte count. A value of another type is refused at the argument, `argument 1 to 'read_file' has the wrong type; it takes a string, not an integer literal`, an interface value by the interface it was declared with, `not 'Named'`, and a raw byte buffer handed where a string is wanted is told the conversion, `argument 1 to 'read_file' has the wrong type; it takes a string, so wrap a NUL terminated *raw char in cstr(p)`, the sentence naming the buffer's own type. A call passing the wrong number of arguments is refused at the callee, `read_file takes 1 argument(s), but 0 were given`. An open type, a generic body's parameter, is judged once mono grounds it, and so is a raw pointer whose pointee is still a type parameter, a `Vector<char>`'s `(*v).data` or a generic struct's `*raw T` field, so `cstr` over the field of a `Buf<char>` reads the buffer and over the same field of a `Buf<int32>` is refused, `not *raw int32`. Through 1.17.3 none of these was checked: a `*raw char` reached `read_file`, `write_file`, and `parse_float` and built, as did a managed `*char[N]` handed to `parse_float`, `cstr` took any raw pointer and `debug_free` a string, and most other mismatches passed check and failed in `clang`.

Since 2.0.0 the string builtins move bytes by a string's length. `read_file(path)` hands back every byte of the file, a NUL among them, and `write_file(path, contents)` writes exactly the bytes the length of `contents` covers. A path is copied into a NUL terminated buffer before C sees it, and a path holding a NUL byte, which C would read as a shorter path naming another file, is refused before anything is opened, with the error `path holds a NUL byte`. `parse_float(s)` parses exactly the bytes of `s`, so a NUL inside it fails as unparsable, `cannot parse float`. `read_line()` and `read_all()` keep every byte they read but the line's newline.

`sizeof` measures a type or a value and answers its size in bytes as an `int64`. Every type a program can write is measurable: each integer width, `float32` and `float64`, `bool`, `char`, `rune`, `string`, `error`, a `thread` handle, a managed `*T` and a raw `*raw T`, a slice, a sized array, a tuple, a generic instance with its type arguments, a function type, an interface, a struct, and an enum. A tuple type is measured where it is written, so `sizeof((int64, int32))` is `16` and `sizeof((int8, int8))` is `2`; through 1.17.3 an inline tuple type was refused. The argument reads as a type when its spelling can only be one, a pointer or raw pointer, a slice or array suffix, a function arrow, or a generic argument list, and as a value otherwise. A name followed by `<` opens a generic argument list only when the token after the list's closing `>` can follow a type, a `)`, a `,`, a `[`, a `]`, or another `>`, so `sizeof((a < b, c > d))` is the size of a tuple of two comparisons, `2`. A bare name reads in one order: a type parameter of the enclosing generic first, then a local binding, then a type name, so `sizeof(P)` over a local `P: int8` is `1` whatever struct shares the name, and inside `func measure<T>` a local named `T` does not hide the type parameter. A tuple of names, `sizeof((a, b))`, is a tuple type only when every member names a type, and otherwise the size of the tuple value. A value is measured by its type, so `sizeof(x)`, `sizeof(*p)`, `sizeof(xs[0])`, `sizeof([1i32, 2i32])`, and `sizeof(a < 3)` are each the size of what they would evaluate to. The operand is never evaluated: `sizeof(side(1))` calls nothing, `sizeof(a++)` leaves `a` as it was, and a call that would fault, `sizeof(boom(xs[0..2]))`, is only measured. A comparison is a `bool` wherever it sits, so `sizeof([a < b, c > d])` is `2`. Inside a generic body every instance measures its own ground type, and a generic instance spelled only inside `sizeof`, `sizeof(Pair<int8>)`, is built for the measurement.

`void` has no size, written as a type or reached as the value of a call: `sizeof(void)` and `sizeof(println("x"))` are both refused, `sizeof(void) has no size`. A type that is neither declared nor imported is refused at any depth of the spelling, `sizeof(*raw Missing)` giving `unknown type 'Missing'; no type of that name is declared or imported`, and a generic type takes exactly the type arguments it declares, `'Maybe' takes 1 type argument, but 2 were given`, `'Maybe' takes 1 type argument, but none were given`, and `'P' takes no type arguments, but 1 was given`. `sizeof` takes one argument, `sizeof takes one type or value, as in sizeof(int64) or sizeof(x)`.

`zero()` is the all zero value of the type its context declares. It takes no arguments, `zero(5)` giving `zero() takes no arguments; its type comes from where it stands`, and it stands only where a declared type receives it directly:

- the initializer of an annotated binding, `x: T = zero()` or `mut x: T = zero()`, and the member a destructuring binding hands an annotated binder, `n: int64, s: string = (zero(), zero())`;
- the right side of an assignment to a binding, a field, or an element, `x = zero()`, `(*p).f = zero()`, `xs[i] = zero()`;
- the operand of a `return` in a function or a lambda;
- a struct literal field value;
- an argument of a call, a method call, a call through a function value, or a foreign call;
- a payload of a constructor of an enum that declares no type parameters;
- a member of a tuple literal standing in any of those against a tuple type.

Anywhere else it is refused, `zero() needs a type from its context; write it where a declared type receives it, as in 'x: T = zero()'`: an inferred binding `x := zero()`, a print argument, an operand of an operator, an `if` branch, and a match arm among them. An argument whose parameter is typed by a type parameter of the callee gets its own sentence, since the callee's instance is inferred from the arguments themselves, `vec_push(v, zero())` giving `zero() cannot take its type from a type parameter of 'vec_push'; bind it to an annotated local first`, and so does a field a generic struct types by its own parameter, `Box { v: zero(), n: 0 }`, and a payload a generic enum types by its parameter, `Maybe.Some(zero())`. A field or payload whose declared type names none of the parameters takes `zero()` as usual. `zero` is a reserved builtin name, so `func zero` is refused, `'zero' is a builtin; a function cannot take its name`, while a local that is not a function may take the name and a `zero()` call beside it is still the builtin.

The zero of a type is every byte of it zero. That is `0` at every integer width, `0.0`, `false`, the NUL `char` and `rune`, the empty string, an `error` holding nothing, so `exists()` on it is `false`, a null managed or raw pointer, an empty slice, and a struct, a tuple, or an array whose every member is its own zero. An enum's zero is its first declared variant. The zero string prints as nothing, equals `""`, concatenates as an empty string, hashes as `""` does, so a map finds it under the empty key, runs a `for` loop over it for no pass, slices to an empty range, parses as no number in `parse_float`, and writes an empty file as `write_file`'s data, and as a path it names no file, so that write is an error value, and a standard library helper that walks it, `str_len` among them, reads it as empty, since its index `0` reads `0`. A managed pointer's zero is null, so its first dereference faults, `fatal: dereference of a null pointer at path:line`. A pointer binding a `zero()` initializes owns that null, so freeing it is legal and does nothing. An `error` binding a `zero()` initializes still has to be handled like any other.

A zero is refused when it would be a live looking value at any depth, something a program could call, dispatch through, join, await, or match as though it held a payload:

- a function type, `zero() of a function type would be an empty function value, with nothing to call`, and a collected function value with it;
- an interface, `zero() of interface 'Shape' would be an empty interface value, with no methods to call`;
- an enum whose first variant carries a payload, `zero() of 'Maybe<int64>' would be Some(0); write Maybe.None` when the enum has a variant with no payload, naming the first such variant, and otherwise `zero() of 'E' would be its first variant 'A' with a zero payload; construct the variant you mean`;
- a thread handle, `zero() of a thread handle would join no thread`;
- a future, `zero() of 'Future<int64>' would await no task`;
- `void`, `zero() has no value of type void`.

The judgment walks every field of a struct, every member of a tuple, and the element of an array, and a refusal inside one names the member path from the value: `zero() of 'Holder' would set 'cb' to an empty function value, with nothing to call; build the value with a literal instead`, a nested field reading `inner.cb`, an array element `xs[0]`, and a tuple member its index, `1.1` for the second member of the second member. A pointer, a raw pointer, and a slice stop the walk, since a null pointer or an empty slice holds nothing to look at, so a struct of pointers to function values has a zero. A `zero()` whose declared type is a type parameter is judged for each instance of its generic: `func gen<T>() -> T { return zero() }` builds at `int64` and at a struct of numbers, and is refused at `Maybe<int64>`, the refusal pointing at the `zero()` inside `gen` and naming the instance's type. A body expanded at several refused instances reports the first, and fixing it fixes the rest. The walk reads 64 members deep and no further, so a type nested deeper than that is refused rather than handed out unjudged, `zero() of a type nested more than 64 members deep cannot be judged; build the value with a literal instead`. A type that holds itself by value stops the walk without a sentence, since the by value rule refuses it at its declaration.

The zero of a standard library handle struct, a `Channel<T>` or a `Mutex`, is a struct of null raw pointers rather than a working handle, and a library call on one is undefined; build a handle with its constructor.

`async func` and `await` are keywords, not builtins, added in 0.4.2 and gated behind no paradigm, the same as `spawn` and `submit`. `async func` marks a function's task frame and state machine transform; `await` suspends inside one, in exactly the four statement positions [the async chapter](#threads-and-the-memory-model) names. `async_run` is a builtin like `alloc`, callable from any file regardless of paradigm, but only outside an async body; see the async chapter for its rules and the whole keyword layer.

### Numeric Casts

Added in 1.2.0 as integer width casts, widened in 1.5.0 to the whole numeric set and in 1.13.0 to the unsigned widths. `int8(v)`, `int16(v)`, `int32(v)`, `int64(v)`, `uint8(v)`, `uint16(v)`, `uint32(v)`, `uint64(v)`, `char(v)`, `rune(v)`, `float32(v)`, and `float64(v)` convert a scalar value explicitly to the named type. The source may be any integer family value, an `int` or a `uint` of any width, a `char`, a `rune`, or a `bool`, or a `float32` or `float64`. The conversion follows the operand and target kinds:

- integer to integer: two's complement truncation going down, extension going up by the **source** type's signedness, so a signed source sign extends and an unsigned source, a `char`, or a `bool` extends by magnitude. A cast between two integers of the same width moves no bits at all and is a reinterpretation, so `uint8(-1)` is `255` and `int8(255u8)` is `-1`.
- integer to float: the integer's value as a float, exactly when it fits the significand, an unsigned source, a `char`, and a `bool` read as a magnitude. A `uint64` past the significand's reach rounds, so `float64(18446744073709551615u64)` prints `1.84467e+19`.
- float to integer: truncation toward zero, so `3.9` casts to `3` and `-2.9` to `-2`. A magnitude beyond the target integer's range saturates to its nearest bound rather than wrapping or leaving the result undefined, and a NaN casts to zero, so a misused cast stays deterministic instead of undefined the way C's own conversion is. The bounds are the target's own: a signed width saturates into `[-2^(w-1), 2^(w-1)-1]` and an unsigned width into `[0, 2^w - 1]`, so a negative float to any unsigned width lands on `0`.
- float to float: `float32` widens to `float64` exactly, `float64` narrows to `float32` with rounding.

```text
int32(300)                // 300, fits
int8(300)                 // 44, truncated: 300 mod 256 read as signed
uint8(300)                // 44, the same truncation read as unsigned
uint8(-1)                 // 255, a same width reinterpretation
uint64(int8(-1))          // 18446744073709551615, a signed source sign extends
uint64(uint8(-1))         // 255, an unsigned source zero extends
char(101)                 // 'e'
int64(x)                  // widens an int8 x, sign extending if x is negative
float64(7)                // 7.0
int64(3.9)                // 3, truncated toward zero
uint8(-5.0)               // 0, saturated to the bottom of the unsigned range
uint16(70000.0)           // 65535, saturated to the top
uint64(n)                 // 0, when n is a NaN valued float
rune(65)                  // the rune U+0041, the codepoint 65
float32(2.5)              // the double 2.5 as a single
```

A pointer, a string, a struct, or any other non scalar keeps its reject, `a numeric cast takes an integer, char, rune, or float value; <type> does not cast`. Each cast takes exactly one argument; any other count is `<name>(v) takes exactly one value`. A cast is an unchecked numeric conversion: `rune(v)` in particular accepts any 32 bit value, including a negative or a value above U+10FFFF that no Unicode scalar carries, the same way an assignment already could; nothing validates the result as a scalar, and a consumer that needs one checks it itself. The unsigned casts are the deliberate wrap the negative literal rule points at: where `x: uint8 = -1` is refused, `x: uint8 = uint8(-1)` says the wrap out loud and gives `255`.

The twelve names are reserved as builtin call forms: a function cannot be declared with one of them, `'int32' is a primitive type name; a function cannot take it` and `'uint32' is a primitive type name; a function cannot take it`, since a call to the name would otherwise be ambiguous between the cast and the function. A variable, a struct field, or any other binding may still use one of the names; only a function declaration collides.

### Hash

Added in 1.5.1. `hash(v)` returns a deterministic 64-bit hash of a hashable value, the key hash a generic hash map builds on. The operand must be hashable: an integer of any width, signed or unsigned, a `char`, a `rune`, or a `string`. A float is refused, since a NaN is never equal to itself and would break the coherence between a hash and the equality a map compares keys by; a struct, a pointer, a slice, and every other non scalar is refused too, `cannot hash <type>; a map key is an integer, char, rune, or string`. In a generic function `hash(k)` over a type parameter passes the surface pass and a non hashable instantiation is rejected once its ground type is known, the same two pass shape a comparison over a generic type takes.

A `string` hashes by its content, not its pointer, so two strings with the same bytes hash equal however they were built, matching the way `==` compares strings by content. An integer, char, or rune hashes to its own value widened, so equal values hash equal. The widening follows the operand's own signedness, a signed width sign extending and an unsigned width zero extending, so `hash(4294967295u32)` and `hash(int32 -1)` differ even though the two carry the same bits. That is the coherent answer rather than a collision: the two values are not equal, since they do not even compare across signedness, so a hash that agreed on them would break the guarantee a map leans on. A `uint64` is therefore a legal map key, `Map<uint64, V>` hashing and comparing by magnitude across the whole width. The exact hash value is unspecified and may change between releases; a program depends only on the guarantee that equal values hash equal and that the hash is stable within one run. `hash` reserves its name from a function declaration the same way the cast builtins do.

### Functional Builtins (require `@paradigm functional`)

| Builtin | Description                        |
| ------- | ---------------------------------- |
| map     | applies a function to each element |
| filter  | filters a collection by predicate  |
| reduce  | reduces a collection to one value  |
| fold    | fold left or right                 |
| foreach | iterates for side effects          |

### Procedural Builtins (require `@paradigm procedural`)

| Builtin or Keyword | Description                       |
| ------------------ | ---------------------------------- |
| for                | for loop                           |
| while              | while loop                         |
| do while           | do while loop                      |
| mut                | declares a mutable variable        |
| break              | jumps past the innermost loop      |
| continue           | jumps to the innermost loop's next iteration |

`for x in xs` takes an array, a slice, or a string. Over a string it iterates the bytes as `char`, front to back, every byte the string's length covers, a NUL among them, with the length read once at loop entry. A source with no element type is rejected at check, `cannot iterate <type>; a for loop takes an array, a slice, a string, a *Vector, or a *Map`, rather than being accepted and failing to link. A `for` whose head reads a range counts rather than iterating a value at all; see [The counted loop](#the-counted-loop).

Added in 1.11.0, a `for` also iterates the two standard containers when the iterand is a pointer to one. `for x in v` over a `*Vector<T>` binds each element in index order, and `for k in m` over a `*Map<K, V>` binds each key in insertion order, the map's documented order. The pointer is required: iterating a container by value is rejected, `iterate the container through a pointer, as in v: *Vector<T>`, because the loop re-reads the container's length and each element every iteration through the fat pointer. The classification does not yet see through a method call: a `*Vector` a method returns, `for s in r.items()`, or an unannotated binding of that call, is refused, `cannot iterate a managed pointer; a for loop takes an array, a slice, a string, a *Vector, or a *Map`, a sentence that lists the very kind it refuses, while an annotated binding, `its: *Vector<string> = r.items()`, iterates as a function's result does. A container loop is not a builtin. The checker classifies the iterand on its type and the loop lowers, before monomorphization, into the exact index loop a program would write by hand against `vec_len` and `vec_get`, or `map_len` and the positional key accessor, so container layout stays in the standard library and codegen never learns it. Because the length re-reads every iteration, growing the container inside the body is visited by a later iteration and shrinking it terminates early; freeing the container inside the body does not read a stale snapshot but faults at the next iteration's generation check.

The map pair form `for k, v in m` binds a key and its value together and is map only; two binders over any other iterand is rejected, `two loop names bind a map's key and value; this iterand has only elements`. The binder of a container loop is a borrow the container still owns, the same as the result of `vec_get` or `map_key_at`: mutating through a managed element is legal, but freeing or moving the binder is rejected, `cannot free a borrowed pointer; only its owner frees it`. To free an element, drain it with `vec_take` or `map_take`, which hand over the owner; `vec_take` inside a forward loop shifts the survivors down, so the loop's next index skips the shifted successor, the drain from the back idiom `while vec_len(v) > 0 { vec_take(v, vec_len(v) - 1) }` avoids it.

`break` and `continue`, added in 1.2.0, are reserved keywords rather than plain identifiers, gated to `@paradigm procedural` the same as the loop forms themselves. Each binds to the innermost enclosing loop, a `while` or a `for`: `break` exits it immediately, and `continue` skips the rest of the current body and jumps straight to the next iteration. In a `for` loop, `continue` jumps to the loop's own index increment rather than back to the top of the body, so the index still advances on a skipped iteration instead of the loop stalling on the same element. A lambda body is its own function boundary and lends neither statement a target, even when the lambda executes from inside an enclosing loop: a `break` or `continue` written inside a lambda's own body is checked against that lambda's nesting, not the loop the lambda happens to run under. Used outside any loop, each is a compile error naming the rule: `break is only legal inside a loop`, `continue is only legal inside a loop`.

```text
mut i: int64 = 0
while true {
    if i == 3 { break }
    i = i + 1
}

for x in xs {
    if x < 0 { continue }   // skip, but the loop's own index still advances
    if x > 100 { break }
    sum = sum + x
}
```

#### The counted loop

Added in 1.16.0, a `for` also counts. `for i in lo..hi { ... }` runs its body with the binder at `lo`, then `lo + 1`, and on up to but not including `hi`, which is what the half open range `lo..hi` already means everywhere else in the language: the bounds of a counted loop and the bounds of the range slice `xs[lo..hi]` are read the same way, so `for i in 0..xs.len` walks exactly the indices `xs[0..xs.len]` views. A `hi` at or below `lo` runs the body zero times rather than faulting or wrapping around.

```text
for i in 0..5 { println(i) }            // 0 1 2 3 4
for i in 0..0 { println(i) }            // no iterations at all
for i in 10..0 by -2 { println(i) }     // 10 8 6 4 2
```

`by` names the step. `for i in lo..hi by step` moves the binder by `step` where the plain form moves it by one, and `step` is written as an integer literal, never zero. A positive step counts up and the loop runs while the binder is below `hi`; a negative step counts down and the loop runs while the binder is above `hi`, so a descending loop is written with `lo` above `hi` and `for i in 0..10 by -1` runs the body zero times instead of forever. The step is a literal rather than an expression because its sign decides which comparison the loop is built around, a question the compiler answers once rather than the program answering it every iteration. A step that is not one is refused, `the step after 'by' must be an integer literal, as in for i in 0..n by 2`, and a zero step is refused with it, `a step of 0 never advances the loop; use a nonzero step`, since a loop stepping by nothing either never reaches `hi` or never runs at all and neither is a thing a program means to write.

`by` is a contextual word, not a reserved one. It is read as a keyword only where a `for` head has just finished reading a range, and everywhere else in the language it is an ordinary identifier, so a binding, a parameter, a struct field, and a function each named `by` keep their spelling and no program written before this release loses a name to the new form. Written in a `for` head after anything but a range it is refused rather than read as a name, `'by' steps a counted range; write for i in lo..hi by 2`, since a step has nothing to say to a container, an array, a slice, or a string.

A counted head is classified by its syntax, not by a type. A `for` whose iterand is a range is a counted loop from the moment the parser reads the `..`, so the type based classification that sorts an array from a slice from a container never sees a range and the `cannot iterate <type>` message keeps the list it has. One consequence is worth naming: the two binder form belongs to a map and nothing else, so `for i, j in 0..n` is refused, `two loop names bind a map's key and value; a range yields one integer`.

Both bounds are evaluated once, at loop entry, left before right. A call in a bound runs one time however many iterations follow it, and assigning to a name a bound read does not move a trip count the loop has already fixed.

A bound is `int64`, and only `int64`. A bound of a type that is not an integer at all is refused naming the type it found, `a range bound must be an integer, not float64`, and a range written as a bound of another range, `for i in 0..(1..2)`, answers the same way, `a range bound must be an integer, not a range`. An integer of another width or another signedness is refused too, `a range bound must be int64, not uint32; cast the bound, as in int64(n)`, and the cast in the message is the whole fix. A `char` and a `rune` stand in for an integer in plenty of other positions and are refused here with that same cast message naming the type, `a range bound must be int64, not char; cast the bound, as in int64(n)`, whether the bound is written as one directly, `for i in 0..'A'`, or arrives as one through a generic call the head cannot see into. The head and the binding the rewrite produces are judged by the one rule, so the backstop that catches a bound on the ground pass names the bound with this message rather than reporting a type disagreement against a synthesized name a program never wrote. This is deliberately stricter than the range of a slice index, which accepts what it can widen: a counted loop is rewritten into source the program did not write, so a conversion the compiler inserted there would be invisible at the head that asked for it, and a cast across the signed and unsigned families saturates, which would quietly turn a bound into a different number than the one spelled. A bare literal bound adapts to `int64` the way a literal adapts at any other binding position, so `for i in 0..10` needs no suffix and no cast. Inside a generic body a bound whose type is still a bare type parameter is refused rather than waiting for monomorphization, `a range bound must be int64; a value of type parameter T is not known to be one`, since the rewrite runs before the type is ground.

The binder is a fresh immutable `int64` each iteration, the discipline every other `for` binder carries. Assigning to it is refused by the ordinary immutability rule, `cannot assign to immutable 'i'`, so the loop's own step is the only thing that moves it and a body that wants a different number computes one into a binding of its own. The binder takes no type annotation and is always `int64`. A lambda written in the body captures the binder by the rule [Anonymous Functions (Lambdas)](#anonymous-functions-lambdas) states, one environment per lambda site, so a lambda called inside its own iteration reads that iteration's count while a closure stored past the loop reads the last iteration's, exactly as in every other loop the language has.

`break` and `continue` mean here what they mean in every other loop. The step runs before the body, so `continue`, which jumps to the loop's condition, lands on a count that has already advanced and a loop that skips terminates instead of spinning on the same number, and `break` leaves immediately.

A counted loop is not a builtin and code generation never learns it. The checker classifies the loop on its head, and the same pass that rewrites a container loop before monomorphization rewrites this one into the `while` a program would otherwise write by hand: a hidden counter `__ri$N` initialized to `lo`, a hidden bound `__rhi$N` holding the once evaluated `hi`, both annotated `int64` so the ground pass that runs after monomorphization has a declared type to check them against rather than a hole to infer, a comparison of the counter against the bound in the direction the step's sign chose, then the binder bound off the counter, the step, and the body, all of it spanned to the `for` header. The rewrite first appears in the `mono` dump, and the `parse` and `desugar` dumps carry the loop exactly as it was written.

The counter is an `int64` and wraps at the edge of that width like any other `int64` arithmetic in dusk, with no guard of its own. A loop whose bound and step carry the count past the maximum wraps to the minimum and keeps going, which is exactly what the hand written `while` it replaces did; the rewrite adds no check the program would not have had.

There is no inclusive counted loop. `..=` is a slice index form, described in [Inclusive range](#inclusive-range), and a `for` head takes the half open range only: `for i in 0..=n` is refused with the rewrite spelled out, `a counted loop takes a half open range; write lo..hi + 1 instead of lo..=hi`. One spelling of a range in a loop head is worth more than a second one that differs from it by a single character and by one last iteration.

### Display Interface

Any type that implements the `Display` interface can be passed to `print` and `println`.

```text
interface Display {
    toString() -> string;
}
```

An integer prints in decimal by its own signedness: a signed width prints signed decimal and an unsigned width prints unsigned decimal, so a `uint64` at the top of its range prints `18446744073709551615` rather than `-1`. `print`, `println`, `printerr`, a `{}` format hole, and an interpolation hole all share the one rendering, so `println("{}", v)` and `f"{v}"` write the same bytes for the same unsigned value the way they already do for a signed one. `std.fmt`'s `%v` verb reproduces this same rendering byte for byte, so `format("%v", [arg_float(x)])` and `f"{x}"` never disagree over the same value.

Passing a struct with no `Display` impl to a print builtin is a compile error, as is printing an enum, a tuple, or a pointer. Print never emits silence for a value it cannot render. A slice is not printable, with one exception: a `char[]`, like a `char[N]` and a `char` themselves, prints its bytes as text rather than being rejected; see [Strings](#strings) for the rule and the exact bytes each of the three writes.
