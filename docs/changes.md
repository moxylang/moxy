# Changes

## Unreleased

### Scripts

- MoxyScript: a `.mxys` file runs as a script. Its top-level statements and variables are the body of an implicit `int main(string[] args)`, run in order; functions, types and includes stay declarations, and a `#!/usr/bin/env moxy` first line is allowed. `moxy file.mxys args`, `moxy run file.mxys args` or the file itself (through `#!`, with or without the extension) runs it. The program is cached by content in `~/.cache/moxy/scripts` (the 32 most recently used within 64 MB: `MOXY_SCRIPT_KEEP`, `MOXY_SCRIPT_CACHE_MB`), so a second run starts it without compiling, and it is built with tcc when one is installed. Scripts include `.mxy` files and std, can be test files, and are taken by `moxy check`, `fmt`, `lint`, `fix` and `doc`, the language server and the editor configurations. A script that has statements and also defines `main` is error E0239.
- `moxy clean --cache` lists and removes the script cache.
- A script's function returning `string?`, as in `string? first(string[] xs) { ... }`, is a function. It was read as a statement and failed with E0224.
- A top-level statement that starts with a keyword and then calls a function, such as `for x in items() { ... }`, `return f();`, `match f() { ... }` or `defer f();`, is a statement. It was read as the head of a function declaration and failed with E0230.
- A top-level call that ends its line without `;` and takes a bare name, such as `print(n)`, followed by another call, no longer makes that name a type for the rest of the script. The pair was read as a C declaration wrapped in a macro (`MACRO(T) f(...)`), and the next line failed with E0224.
- A function that names one of the script's top-level variables, which are locals of its implicit `main`, is error E0335, with a hint to pass the value in or declare the variable `static`. It reached the C compiler as an undeclared identifier.

### Compiler

- On Windows, `moxy emit` to standard output writes `\n` line endings, as `-o` always did, instead of `\r\n`. Generated C and the runtime headers are now the same bytes on every host.
- A parameter written `T *name` at the end of a function pointer typedef's parameter list, as in `typedef void (*f)(void *p, const char *loc);`, no longer makes `name` a type for the rest of the file. A later variable with that name passed as an argument was read as a type.
- A struct definition that ends its line no longer takes a `?` or `[]` from the next line, which crashed the compiler (found by the fuzzer). `struct S { ... }? x` and `struct S { ... }[] xs` at top level now define `S`.
- An enum with no variants, Moxy or C, is error E0650 instead of an empty C enum the C compiler rejects (found by the fuzz oracle).
- A local declared twice in one block, or with a parameter's name in the function's outer block, is E0303 instead of a C redefinition. Declarations in different `#if` branches may share a name.
- A local declared in both branches of an `#ifdef`/`#else` is released once: each declaration added a release of the one C variable, a double free. Its last use no longer moves it, since the other branch doesn't, and a managed local declared with different types in the branches is E0303.
- Programs the C compiler used to reject now get a Moxy error or valid C (found by the fuzz oracle). `print`, `assert`, `panic` or `cancelled` without a call is E0458; a type passed to a Moxy function (`f(int)`, `f(P)`) is E0406.
- A C array indexed by something that isn't an integer is E0428, as a list already was; `void` on either side of a binary operator (`print(1) > print(2)`) is E0417.
- A function declared inside a struct (`struct S { double area(); }`) is E0332; a function's name used as a type is E0333; a Moxy name between a function's type and its name (`int print twice()`, which is kept for C only when it can be a macro) is E0334.
- A function returned or stored where an integer is expected (`return twice;`) is E0403.
- A field, method or call on a `<stdint.h>` integer such as `u64` or `i8` is E0523, E0513 or E0509, where it was passed to C as an unknown type.
- A designator path through a field that isn't a struct (`.y.x` with `int y`) is E0523; a struct literal filling an array field of unknown length (`float v[];`) is E0459.
- `&` on what a Moxy function returns is E0416, and `*` on a `void *` is E0415.
- Two parameters of one name are E0303; an array sized by a floating point number is E0323.
- A builtin call before a block (`string(x) { ... }`) is a call and then a block, as a Moxy function's is; it was read as a C loop macro and written with no `;`.
- `extern` on a local declaration is kept, so two of them name the same global instead of being a C redefinition.
- A prototype of `main` with no definition is left out of the C; it declared a second `main`.
- String and char literals escape C trigraphs: `"??="` printed `#`, and now prints `??=`.
- `string.find` checks its argument: an interpolated string there crashed the compiler, and a value that isn't a string reached C (found by the fuzz oracle). It is E0403 now.
- An array designator's index must be an integer (E0428), a type given to `print` is E0406, and `main` between a function's type and its name is E0334.
- A function or global defined with the name of a C library function the runtime's headers declare (`int read(int fd) { ... }`, `int index = 0;`) is E0336, which names the header; it reached C as a conflicting declaration, or, with matching types, replaced the C library's function in the runtime's own calls. The names are those glibc and macOS both declare in `<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<strings.h>`, `<unistd.h>`, `<signal.h>` and `<sys/resource.h>`; prototypes and `extern` declarations are left to C (found by the fuzz oracle).
- More programs the fuzz oracle found passing invalid C get a Moxy error: `await` with nothing after it is E0437; a cast of a `void` call (`(int)reset()`) is E0430; `??`, `!` and `?.` on a `<stdint.h>` integer are E0449, E0448 and E0450, and a string stored in one is E0403; arithmetic on a pointer to a function is E0417; a `for ... in` loop's variable declared again directly in its body is E0303; a `<stdint.h>` type name used as a value (`uint64_t + 1`) is E0406; a function type returning a function or an array, as in `typedef int pick(int)(int);`, is E0329; `main(int argc, T argv)` with `T` other than `char **` is E0314.
- The rerun of the fuzz oracle found more, each now a Moxy error: a pointer plus a pointer or plus a floating point number is E0417; a cast of a struct value or of an enum with payloads to a number or pointer is E0430; an enum with payloads as a condition, `assert(Shape::Dot)` included, is E0405; a C enum naming an enumerator twice is E0303; a local variable's name as a declaration's type (`k g;`) is E0333; a `typedef enum Look Look;` after a Moxy `enum Look`, which replaced the enum, is E0303; an integer other than the literal `0` stored in a pointer, and a function stored in a pointer to a function of another signature, are E0403 where Moxy sees both types.
- A function defined in two `#if` branches, `static` in one, gets a prototype with each branch's own storage; the other branch's made C reject the `static` definition.
- `using ns;` inside a function body is error E0240. `using` is a declaration of the file or a namespace; in a body it was read as a variable of a type named `using` and reached the C compiler as an undeclared identifier.
- `moxy emit` and `moxy build` take their options after the file as well as before it: `moxy emit f.mxy --explain-ownership` was silently ignored. An argument after the file that isn't an option is an error instead of being dropped.
- `string(x)` of a C value Moxy can't see the type of, such as `string(getenv("X"))`, gives a null string for a null `char *`, as `string(p)` on a `char *` variable and assigning the pointer already did. It gave `"(null)"`.
- The 0.4 migration warnings are errors, as 0.4 announced: a non-optional `ref struct` that may be null is E0910 (was W0204) or E0911 (was W0205), reaching through a `weak T` field without a check is E0530 (was W0207, which compiled the read as `!`), and a bare variant of an enum without payloads is E0651 (was W0209). Each keeps its fix as a help line, and the language server's quick fixes (make it optional, unwrap with `!`, name the variant) still apply. The W codes are retired; `moxy explain` points from each to its error. See Upgrading below.
- `?` in a global's initializer on a C call whose type Moxy can't see (`int y = find(1)?;`) is error E0644, as it was for any other operand; the compiler crashed there before.
- `moxy emit --runtime` wrote two bytes before a buffer for a `for (; cond; step)` loop with no initializer. On Windows that corrupted the heap and failed `make verify` now and then; CI's sanitizer job now runs the self-compile and the runtime headers under ASan and UBSan too.

### Tools

- The package index is [github.com/moxylang/packages](https://github.com/moxylang/packages), the default for `moxy search` and `moxy add <name>` (it was `github.com/moxylang/index`, which never existed). Entries are YAML, `packages/<name>.yaml`, read with libyaml, which goose already links; the JSON entries and the compiler's JSON reader are gone. Each version lists its `version`, `tag`, the full `commit` the tag pointed at, an optional `moxy` minimum and `yanked`; each entry lists the GitHub `owners` who may change it. See [docs/guide/packages.md](guide/packages.md).
- `moxy add name@version` (`0.2.0`, `v0.2.0` or the exact tag), as well as `--version`. Before it writes `moxy.yaml`, `moxy add` checks with `git ls-remote` that the tag still points at the commit the index lists, and refuses a moved or missing tag. Without a version it takes the newest one that isn't yanked and that this compiler is new enough for; a yanked version is refused. An entry whose repository or tag could reach goose's shell commands unquoted is refused, whatever index it came from.
- `moxy publish` builds and tests the tagged commit in a temporary clone (`--no-build` skips it), requires a public https `origin`, `--owner` for a new package, and a `MAJOR.MINOR.PATCH` version, and takes `--moxy` for the oldest compiler a version supports. Package names are now 2 to 40 lowercase letters and digits (no `-` or `_`), and a few are reserved. `moxy publish --check <file|dir>...` validates entries offline, as the index's CI does. `moxy search` on an index with no packages says so instead of failing.
- Building moxy needs libyaml's header from goose (`-Ilibs/goose/libs/libyaml/include`, added to the Makefile).

- In a project with dependencies, `moxy test`, and `moxy build`, `moxy run` and scripts on a single file, include the dependencies' C `sources` and include paths, as the project build does. They used only the project's own, so a test that included a dependency with C sources (such as Moxy UI's `ui.mxy`) failed to link, and a single file that included one failed to find it.
- A dependency's `cflags` and `ldflags` apply to the projects that depend on it, with relative `-I`, `-L` and `-F` paths and library files rebased onto the dependency's directory. A project used to repeat them, with paths into the dependency written by hand.
- `prepare` under `build:` is a shell command run in the project's directory, with `MOXY` set to the running compiler, before the project or a project that depends on it builds, tests or builds a single file. It builds native libraries a package links, such as Moxy UI's Rust and scene archives, so `moxy add moxyui` followed by `moxy build` works with nothing built by hand. A failing `prepare` stops the build.
- `moxy check` on a file in a project sees the project's `src/`, its include directories and its dependencies, as the build does. It found only files next to the one checked.
- The fuzz oracle writes its cases under the real temporary path, so on macOS an invalid C error at a program line is classed `line` instead of `generated`.
- `--gate-stress` is listed in `moxy --help` and the README, and works for `moxy test` in a project as well as on files.

### Runtime

- The runtime is moving to Moxy. A runtime header with a `runtime/X.mxy` beside it is generated from it by `moxy emit --runtime`, which writes the source as a piece of the runtime: no program frame, `#line` or checks, every function `static` through the runtime's macros, `_Thread_local` as the runtime's `MXY_TLS`. The headers stay committed, so building from the seed needs no Moxy; `make runtime` regenerates them and `make verify` fails when one is stale. A ported header compiles to the same symbols, macros and machine code as the C it replaces, under every configuration. Ported: 23 of 28 headers, `core`, `str`, `list`, `slice`, `map`, `leak`, `obj`, `fn`, `dyn`, `arena`, `gate`, `cycle`, `pool`, `loop`, `future`, `chan`, `lock`, `catch`, `actor`, `par`, `io`, `process` and `fault` (about 6,000 of 7,000 lines). They stay identical but for one new macro (`MXY_EXTENT` in `str.h`) and the Windows fault filter's name (`mxy_on_exception`). `arith`, `fmt`, `win`, `thread` and `fiber` stay C (docs/book/architecture.md says why).
- `p->f(x)` through a pointer to a C struct calls its function pointer field instead of failing with "has no method". A one-element `{0}` initializer of a C or named type is kept as written.
- The panic for a plain `ref struct` crossing threads inside a closure or `dyn` value says so: `... crossed into another thread (passed to future http_serve) inside a closure or dyn value, such as a lambda that captured it; declare it ...`. The compiler stops every crossing it can see; this one is a handler or other closure that captured the object, such as a route given to `HttpServer.get`.

### Tooling

- `moxylsp`, the language server, ships with the compiler. Every release archive has it beside `moxy` (linux-amd64, linux-amd64-static, linux-arm64, darwin-amd64 and darwin-arm64), and the Debian, Fedora and Arch packages, `install.sh`, the Homebrew formula and `make install` install it. `make lsp` builds it from a checkout. The editor support that was in `tools/editors` (VS Code, Neovim, Zed) moved to its own repository, [moxylang/editors](https://github.com/moxylang/editors), which adds Helix, Emacs and Sublime Text and attaches the VS Code extension to its releases.
- The language server is a Moxy program. `tools/moxylsp` was Moxy handlers over about 2,200 lines of C; the JSON, the source scanner and name lookup, the compiler runs, diagnostics, formatting, inlay hints and quick fixes are now Moxy too, on std/json, std/process and std/fs, and the compiler is started without a shell. `make -C tools/moxylsp` builds it with `moxy build --release`. Its responses are byte for byte those of the C version over a replay of about 100,000 messages from std, examples, src and tests. A `\uXXXX` escape in a request now reads as its character, where the C version put `?`. The test is a script, `tools/moxylsp/tests/lsp.mxys` (`make -C tools/moxylsp test`, no bun needed), and CI runs it.
- `moxy fmt` keeps C-style code as it is. A line that continues a statement stays where it was written relative to the statement's first line (one indent in if it was not further in), so aligned arguments and chained `?:` keep their shape; a braceless `if`, `while`, `for` or `else` body on the next line is indented under it instead of dedented, and an `else` lines up with its `if`. Case labels stay at the switch's level or one indent in, as written, and so do the statements under a label. A literal keeps the spacing inside its braces (`{0}` and `{ 0 }` both stay; `{.x = 1}` becomes `{ .x = 1 }`), aligned trailing comments, table columns after a `,` and aligned `?` keep their gap, and `int (*f)(int)`, `in + 1` with a variable named `in` and `if (x) (*p)->y = 1` are no longer respaced, nor is the `:` of a conditional whose `?` is on the line above. `struct S { ... }? x` and `struct S { ... }[] xs` are spaced as type suffixes. The body of a block lambda passed to a call is one indent in from the call's line, not two. The compiler's `src/` formats to itself and CI's formatting check now covers it.
- `moxy test` puts a time limit on every test: `--timeout s`, or `MOXY_TEST_TIMEOUT`, default 60 seconds (180 with `--sanitize`), 0 for none. A test past it is killed with its whole process group and reported as `FAILED (timed out after 60s)`, and the run goes on; a hung test used to hang the run. Each test runs in its own process group with stdin from the null device, what it leaves running is killed when it exits, and a SIGINT, SIGTERM or SIGHUP to `moxy test` kills the running test first, where it used to leave it orphaned. Windows uses a job object.
- `MOXY_TEST_LOGS=dir` keeps each failed test's stdout and stderr as files. The matrix (`scripts/matrix.mxys`) sets it, raises the limit to 180 seconds in sanitizer cells, and CI uploads its logs when a job fails or is cancelled, the Windows job's included.
- Soak runs (`make soak`) judge memory by the footprint on macOS instead of resident memory, which also counts pages malloc has freed and marked reusable: an std/http server holding a steady 8 MB showed resident memory climbing about 5 MB an hour to a ceiling, and failed. Resident memory is still recorded (`rss` beside the new `mem` column) and printed. On Linux both are VmRSS.
- The bench runner, budget check and soak runner are MoxyScripts: `moxy bench/run.mxys`, `moxy bench/budget.mxys` and `moxy bench/soak.mxys` (also `make bench`, `make budget`, `make soak`) replace `bun bench/*.ts`, with the same flags, tables, `results.json`, `baseline.json`, `budget.json` and soak CSV columns. On macOS the soak and the budget read memory, threads and descriptors from the kernel directly (`proc_pid_rusage`, `proc_pidinfo`) instead of running `ps` and `lsof`, and a soak keeps each workload's output in `build/soak/<name>.log`. `bench/soak/sample.sh`, for Linux machines without Bun, is gone: nothing needs Bun. "C emitted for hello world" now counts bytes; the old count was UTF-16 code units, 2 fewer for the one em dash in a runtime comment. The fuzz oracle and reducer are `moxy tools/fuzz/oracle.mxys` and `moxy tools/fuzz/reduce.mxys`; the oracle's `--jobs` cases run as async calls on one thread.
- The rest of the repository's tooling is MoxyScript. `moxy scripts/matrix.mxys` replaces `sh scripts/matrix.sh`, with the same flags, environment, cells, `summary.md`, logs and exit status; its cells run as async calls on one thread, and `MATRIX_TIMEOUT` still stops a suite that hangs. `make runtime` and `make verify` run `scripts/runtime.mxys`; `moxy scripts/rtsame.mxys` replaces `rtsame.sh`. The language server's smoke test (`tools/moxylsp/tests/smoke.mxys`), the lldb formatter test (`tools/debug/test/run.mxys`), the adoption example's check (`examples/adoption/check.mxys`) and the cJSON port's scripts (`examples/cjson/count.mxys`, `check.mxys`, `unchanged.mxys`, `differ/run.mxys` and `bench/run.mxys`, which had stopped working when `bench/lib` moved to Moxy) are scripts too, and none of them needs bun. With a relative `MOXY`, the adoption check and `unchanged` used to fail a step after changing directory; they make it absolute. What stays in another language, and why: docs/book/architecture.md, What isn't Moxy.
- `bench/run.mxys --page`, which writes the published benchmark page, refuses to start when the one-minute load average is over 1.0 (`--max-load`), so a release's page comes from a quiet machine. docs/release.md is the release checklist.
- The moxy.codes generator is a MoxyScript (`site/build.mxys`, run by `make site`) with its own markdown renderer, which follows the rules of marked, its old dependency, closely enough that the docs render byte for byte as before. The local server and the link checker (`make site-check`) are scripts too. bun is still used to bundle the browser scripts, and the site no longer has npm dependencies.

### Performance

Measured on an M1 Max under load from other work (load average 6 to 14), release builds, medians or ranges of three to seven runs; the commits carry the details.

- A channel hand-off to a task on the pool no longer wakes every idle worker. Each worker sleeps on its own condition and a woken task wakes only the worker it belongs to; a worker holding parked tasks looks for work briefly before it sleeps. 200,000 round trips on an unbuffered channel took 7.1 s and now take 0.55 to 0.7 s (main and a task) or 0.14 to 0.7 s (two tasks). Two million tiny tasks awaited in order: unchanged at 10 and 4 workers, up to 14% slower with `MOXY_THREADS=2`.
- `readln()` locks standard input once per line instead of once per character: 400,000 lines (14 MB) in 0.05 s instead of 0.30 s (WASI, which has no `flockfile`, reads as Windows does, so the playground builds again).
- Printing a `double` or `float` starts the search for its shortest digits at 15 (6 for `float`) instead of 1, with the same text: three million lines with a double each in 0.95 s instead of 3.4 s.
- A failed index check on a string, list or slice is reported from a cold, out-of-line function, and the check is one unsigned compare, so a scanning loop keeps its length in a register: a lexer-style scan of a 14 MB string with `s[i]` went from 0.32 s to 0.26 s (C: 0.23 s).
- std/process looks a program up on `PATH` itself and starts it by path, instead of letting `posix_spawnp` try a spawn per directory: starting `sh` from a 30-entry `PATH` costs 0.23 ms instead of 1.12 ms, and the fuzz oracle runs 20% more cases a minute (5,700 against 4,800 in 20 s with 4 jobs; the TypeScript oracle it replaced ran 6,000).
- Map keys (strings, and the bytes of struct keys) are hashed eight bytes at a time instead of one: 200,000 lookups and updates of 36-byte keys run in 0.6 to 0.7 s instead of 1.0 to 1.1 s; keys of a few bytes are within 1% of before. Maps keep insertion order, so no output changes.
- Measured and left alone: start-up to `main` and exit is within 0.1 ms of C's hello world (the fault handler costs 0.6 microseconds); the first task starts the pool's threads, about 0.35 ms for 10 workers. Printing integers already matches C (three million lines in 0.33 s, as printf), and `for c in s` reads without checks.

### Standard library

- `std/sha256.mxy` (`sha256`, `sha256_hex`, `sha256_bytes`, `sha256_raw`) and `std/base64.mxy` (`base64_encode`, `base64_encode_bytes`, `base64_decode`).
- `readln()` returns `string?`: `null` at the end of input, which it always returned while declared `string`. A `string? l = readln(); if (l == null) ...` loop now ends; with the old declaration the check was dropped as always false. See Upgrading below.

### Upgrading

Every change since 0.4.0 that can stop a 0.4 program from compiling. A program that compiled without warnings W0204, W0205, W0207 and W0209 in 0.4 is affected only by the first item.

- `string line = readln();` is now error E0447, since `readln()` may return null. Declare it `string? line` and check it (`if (line == null) break;`), or give a default (`readln() ?? ""`).
- A non-optional `ref struct` variable, parameter, field or return value that is left null or given a value that may be null (`Node n;`, `Node n = null;`, a field a struct literal leaves out, `return null;`, `f(null)` for a `Node` parameter, `Node n = w.parent;`) is error E0910, warning W0204 in 0.4. Declare it optional (`Node? n`) and check it where it's used, or give it a real object. The help line, and the language server's "Make it optional" fix, add the `?`.
- A `T?` stored where a non-optional `ref struct` is expected with no declaration to blame (`nodes.push(find(nodes))`) is error E0911, warning W0205 in 0.4. Check it for null first, or unwrap it with `!`.
- Reaching through a `weak T` field without a check (`w.app.stopping`, `w.app.stop()`) is error E0530, warning W0207 in 0.4, where the read compiled as a checked `!`. `w.app!.stopping` keeps that behavior exactly (the language server's "Unwrap with '!'" fix writes it); `w.app?.stopping` gives null instead; or check a local copy, `App? app = w.app; if (app != null) ...`. A null check on the field itself doesn't count, since fields aren't narrowed.
- Naming a variant of an enum without payloads bare (`Low` for `Power::Low`) is error E0651, warning W0209 in 0.4. Qualify it (the help line and the language server's fix give the full name), or make the enum a C enum with a trailing `;` when the constants are meant to be global.

`moxy fix` has no rule for these; the compiler's help lines and the language server's quick fixes do the mechanical part.

Outside the compiler:

- Package index entries are YAML (`packages/<name>.yaml`) instead of JSON. A private index set with `MOXY_INDEX` or `index:` needs its entries converted; `moxy publish --index-dir` writes the new form, and `moxy publish --check` validates it. Names with `-` or `_` can't be published any more.

## 0.4.0

### Upgrading from 0.3

Every change since 0.3.1 that can stop a 0.3 program from compiling, or make it behave differently, and what to do about it. Warnings marked "an error from 0.5" are a migration period: fix them now and 0.5 changes nothing for you.

Diagnostics:

- Every diagnostic has a code: `error[E0805]: message` and `warning[W0101]: message`, where 0.3 printed `error: message`. Scripts and tests that match compiler output should match the text after `]: `, or the code itself, which never changes meaning. `moxy explain <code>` describes any of them.

Patterns in `match`:

- `|` separates alternatives. `1 | 2 =>` used to match the value 3 (C's bitwise or); now it matches 1 or 2. Parenthesize to keep the bitwise or: `(A | B) =>`. An alternative that earlier patterns already cover is error E0803.
- A lowercase name that isn't a variant binds the value: `limit =>` used to compare against a variable `limit`, and now matches anything (so the arms after it become unreachable, W0208). Compare with a guard: `x if x == limit =>`. Names that start with an uppercase letter (`Red`, `MAX`) still compare.
- An unreachable arm is warning W0208 and is left out of the program; 0.3 warned only after `_`. Nothing to change unless you want the warning gone.

Optionals and `ref struct`:

- Reading a `weak` field gives `T?`. Reaching through it without a check (`w.app.stopping`, `w.app.stop()`) is warning W0207, an error from 0.5; it compiles to a checked read that panics with its location when the object is gone, where 0.3 crashed. A null check on the field doesn't silence it (fields aren't narrowed: `w.app != null && w.app.stopping` reads the field twice). Fix: `App? app = w.app; if (app != null) ...`, or `w.app?.stopping`, or `w.app!.stopping` to keep the panic.
- A `ref struct` variable, parameter or field that is left null or given a value that may be null (`Node n;`, `f(null)` for a `Node` parameter, `Node n = w.parent;`) is warning W0204 or W0205, an error from 0.5. Fix: declare it optional (`Node? n`) and check it, or pass a real object.

Enums:

- The variants of a Moxy enum (no `=` values and no trailing `;`) are reached through the enum: `Power::Low`. 0.3 also let the variants of an enum without payloads be named bare, as C constants (`Low`); in 0.4 that is warning W0209, an error from 0.5, and still means the variant when exactly one enum has it (with two, the name is left to C and fails there, as it did in 0.3). Fix: qualify the name, or make it a C enum with a trailing `;` (`enum Power { Low, High };`), whose constants are global.

Threads, futures and locks:

- A plain `ref struct` can't cross threads (E1021): passed to or returned from a `Future` function, sent on a channel, captured by `spawn` or a parallel loop. 0.3 allowed it. Fix: declare it `shared ref struct`, and write its fields inside `lock (x) { ... }`.
- A field of a `shared ref struct` that holds a counted value (string, list, map, closure, object, or a struct holding one) is read only inside `lock` on the variable it is reached through (E1022, E1023). Fix: `lock (x) { ... }` around the read; scalars and `atomic` fields need no lock.
- Dropping the last handle to a `Future` cancels it. A future started for its effect and never awaited used to run to its end; now it is cancelled when its handle goes away (W0201 when the call is a statement). Fix: keep the handle and `await` it, or run the work with `spawn { ... }`.
- A method that returns `Future<T>` called on a `ref struct` gives the `Future<T>`; 0.3 typed the call as the bare `T`. Fix: `await obj.method()`.

Names:

- Functions and globals named `mxy_*` are error E0304; that prefix belongs to the runtime. 0.3 dropped such globals without a word. Rename them.
- A name that a `using` brings in and that is also declared where the `using` is, or brought in by a second `using`, is error E0331 in code after the `using`, listing the candidates. 0.3 silently took the global one: with `std/fmt.mxy` included (directly or through `std/time.mxy`) and `using ui;`, `Align::Center` meant fmt's `Align`, and storing it into a `ui::Align` changed its value. Fix: name the one you mean with its namespace (`ui::Align::Center`). `std/fmt.mxy`'s `Align` stays global in 0.4, since `Align::Right` is its documented spelling.
- C code that reaches into the runtime's object header (`((mxy_obj *)p)->...`) breaks: the header is 16 bytes with different fields. It was never API; use `Drop` for cleanup.

Run-time behavior:

- Debug builds panic (exit 101, with a location) on signed integer overflow and integer division by zero; release builds keep C behavior. Use `wrapping_*`, `saturating_*` or `checked_*` where overflow is intended.
- A null or invalid memory access exits with code 101 and `panic: null or invalid memory access` instead of dying on a signal (SIGSEGV, shown as 139 by most shells); a stack overflow prints `panic: stack overflow`.
- Debug builds print a report of `ref struct` objects still alive at exit, and `moxy test` fails a test that leaks. Break the cycle with a `weak` field, or set `MOXY_LEAKS=0`.
- Floats print in shortest round-trip form without an exponent below 1e16: `10.0` where 0.3 printed `1e+01`.
- Integer literals above `INT_MAX` without a suffix are `long long`, so they keep their value where `long` is 32 bits.
- A failed `assert` prints the asserted expression and, for a comparison, both values; `assert(cond, msg)` prints the expression too, with the message on a `message:` line after it, where 0.3 printed the message in its place. Update `.stderr` expectations that matched the old text.
- A test that exits with status 77 fails; 0.3 reported it as left out by `#if`.

### Language

- Generics: structs, `ref struct`s, Moxy enums and functions take type parameters (`struct Pair<A, B>`, `enum Option<T>`, `T first<T>(T[] xs)`).
- Type arguments can be written (`Pair<int, string>{...}`, `first<long>(xs)`, `Option<int>::None`, `id<int>` as a function value) or inferred from arguments, struct field values, enum payloads and the expected type. When arguments disagree on a number type, the wider one wins.
- Each set of type arguments compiles to its own readable C struct, enum or function (`Pair__int__string`, `first__long`), made once per program.
- A generic body is checked once, where it is written. An unbounded type parameter supports copying, passing, storing, printing and interpolation. Bounds such as `<T: Ord>` are parsed and recorded; they are checked once interfaces exist.
- Fixed-width integer names `i8` … `u64`, `isize`, `usize`, `f32`, `f64`, as contextual aliases: C code using them as names keeps compiling.
- Debug builds panic with a location on signed integer overflow and integer division by zero; release builds keep C behavior. `wrapping_*` and `saturating_*` methods on every integer type.
- Lists and maps of `<stdint.h>` integer types print, compare, hash and sort.

- Methods: `impl T { ... }` on structs, `ref struct`s, enums, generic instances, built-in types and C types, with `static` methods and `Self`; each compiles to a plain C function (`Point_len(&p)`).
- Interfaces with default bodies and type parameters; generic impls with bounds (`impl<T: Eq> Pair<T, T>`). Generic bounds are checked at every instantiation.
- Standard interfaces `Eq`, `Ord`, `Hash`, `Format`, `Into<U>` and `Drop`, wired into `==`, `<`, `sort()`, map keys, `print`, interpolation and release. Structs and enums get `Eq`, `Hash` and `Format` structurally. `Drop` is only allowed on `ref struct`.
- `dyn Iface`: explicit dynamic dispatch through a reference-counted box and a static vtable.
- Compile-time reflection: `static for f in T.fields`, `T.variants`, `static if`, `v.[f]`, unrolled per type with nothing at run time.
- Integer literals above `INT_MAX` without a suffix are `long long` (so they keep their value where `long` is 32 bits).
- A failed `assert` prints the asserted expression and, for a comparison, both sides' values: `assertion failed: x + 1 == 4 (left: 3, right: 4)`. `assert(cond, msg)` adds a message line.
- Floats print in shortest round-trip form without an exponent below 1e16 (`10.0`, not `1e+01`).

- Slices: `T[..]` views of lists, C arrays and other slices (`xs[1..4]`, `xs[..]`), with copy-on-write writes through the view, `for`-in, and `len`, `to_list`, `contains`, `index_of` and in-place `sort`. String slices are strings.
- Globals named `mxy_*` are a compile error (the prefix belongs to the runtime); before, they were silently dropped.

- Optionals: `T?` for any type, flow-sensitive narrowing (`if (x != null)`, early returns, `&&`), `Some`/`None` in `match`, `?.`, `??` and `!` (which panics with a location). Reading a `weak` field gives `T?`; reaching through one declared without `?` (`w.app.x`), which 0.3 allowed, is warning W0207 until 0.5 and panics with a location when the object is gone.
- A non-optional `ref struct` that may be null is a warning with a fix-it; it becomes an error in 0.5.
- `Result<T, E>` with typed errors; `Result<T>` means `Result<T, string>`. Postfix `?` returns an `Err` (or `null`) early, converting the error through `Into` or `Format`, and runs `defer`s like `return`.
- `checked_add`, `checked_sub` and `checked_mul` return `T?`. A built-in `Num` interface allows arithmetic on type parameters (`<T: Num>`).
- Names starting with `mxy_` are reserved for the runtime: defining a function or global with one is a compile error.

- Richer `match` patterns. Guards (`n if n > 0 =>`, seeing the pattern's bindings), alternatives (`1 | 2 =>`, `Circle(x) | Square(x) =>`, each binding the same names at the same types), nested patterns in payloads (`Some(Ok(v))`, `Shape::Rect(0, h)`), and struct patterns on structs and `ref struct`s (`Point{ .x = 0, .y = y }`, unlisted fields match anything). Structs can be matched.
- Exhaustiveness looks through nested patterns and names what is missing (`missing Some(Err(_))`); a guarded arm never counts as covering its pattern. An unreachable arm (after `_`, a repeated variant, or anything earlier arms cover) is warning W0208 and is left out of the generated code; an alternative earlier patterns cover is error E0803.
- **Behavior change:** in a pattern, `|` separates alternatives; `1 | 2 =>` used to match the value 3. Parenthesize for C's bitwise or: `(A | B) =>`. A lowercase name that isn't a variant now binds the value (`x if x > 0 =>`) instead of comparing against a variable of that name.

- `None` and `Some(v)` are values where an optional is expected (`p = None;`, `return Some(x);`, `x == None`), as they are patterns in `match`. Before, `None` passed the checker and reached the C compiler undeclared.
- A bare variant of an enum without payloads (`Low` for `Power::Low`), which 0.3 compiled as a C constant, is warning W0209 and still means the variant; it becomes an error in 0.5.
- A `defer` body keeps the null-check narrowing in effect where the `defer` is written, for variables nothing after it in the block assigns; it used to drop all narrowing. When a later assignment is the reason a variable isn't narrowed there, the error says so.
- `m.get_or(k, null)` where a `V?` is expected gives a `V?`, one lookup that is null when `k` is missing. It used to check the `null` against the map's non-optional `V` and warn (W0205).
- `(void)x` discards a value of any type, as in C. It rejected optionals and managed values (E0430).
- A Moxy enum followed by a declaration that starts with a name (`namespace`, `ref struct`, `impl`, a function returning a struct) is no longer read as a C enum with a declarator, which made `Color::Blue` an unknown name.

### Concurrency

- `async` functions: `async T name(params) { ... }` (also `async void`, methods on `ref struct`s, `static` methods, and lambdas `async (x) => ...`). A call runs on the calling thread at once, until it first waits, then returns a `Future<T>`; the thread switches between its async calls only where they wait. Plain `ref struct`s, slices and any other value may be passed, captured and returned, with no `shared` or `lock`. `await` in `main` runs the thread's async calls until it has its value; a pool task's async calls stay on its worker. An async call's `Future` can't cross threads (a compile error where the type shows it, a runtime panic otherwise). Without fibers (`-DMXY_NO_FIBERS`, other targets) an async call runs to its end inside the call. `async` is contextual: C code using it as a name still compiles.
- `all(fs)`, `race(fs)` (the others are cancelled) and `f.timeout(ms)` (a `Future<T?>`, null and `f` cancelled when it runs late), over async calls and pool futures alike.
- `await f()?` now means `(await f())?`, and `await f()!` means `(await f())!`; before, `?` and `!` applied to the Future and failed to compile.
- A host run loop (a GUI's) can drive async calls: `mxy_async_run()`, a pollable `mxy_async_fd()` and a `mxy_async_notify(fn, arg)` callback.
- `sleep_ms` and `time_sleep` park an async call, a pool task, or `main` once it has made an async call, instead of blocking the thread; a cancelled one returns early.
- `Future` methods: a method that returns `Future<T>` (or is `async`) called on a `ref struct` now gives the `Future`; before, its call was typed as the bare `T`. On a value type it is an error.
- Timed waits on fibers are kept in a doubly linked list placed from the latest deadline instead of a list walked from the earliest: 10,000 async calls each sleeping 50 ms finish in 91 ms instead of 615 ms (Apple M1 Max).
- A pool task cancelled before it started can be awaited (it gives the zero value) instead of waiting forever; only `race` and `timeout`, which cancel Futures that other handles still hold, could reach that.
- Task stacks are given back after a burst. A thread keeps at most 16 spare contexts with stacks and unmaps the rest as they come free; before, every stack a burst of waiting tasks made stayed mapped and resident for the life of the program (10,000 async calls each sleeping 20 ms left 167 MB resident; now 8 MB). The contexts themselves are kept, without stacks, for reuse, since their parkers may still be woken.
- Under ThreadSanitizer, fiber switches are announced (`__tsan_switch_to_fiber`), so programs that use futures can be checked with `-fsanitize=thread`.
- Actors: `actor Name { fields; methods }`, a reference type whose fields only its own methods touch, one message at a time, on the pool. From outside, a `void` method call returns at once (a cast) and any other returns a `Future<T>` (a call); messages from one sender arrive in order; inside its methods `self.f` and `self.m()` are direct. Reading a field from outside is a compile error. Arguments, results and literal values follow the crossing rules; actor references cross freely. An idle actor is its object only (about 74 bytes with one field); messages are one allocation and one compare-and-swap. A message that waits keeps its actor busy (no reentrancy); actors awaiting each other in a cycle panic with every await's place instead of hanging. Messages are never cancelled. `actor` is contextual.
- Crash isolation: a panic inside an actor message, a `spawn` block or a parallel loop's chunk is caught at that boundary. A failed call's `await` raises the panic in the awaiter with both places; `f.result()` gives a `Future<Result<T>>` with it as `Err`; a failed cast is printed and the actor goes on. What the unwound frames held leaks (the debug leak report notes it); gates opened inside are closed; a panic while holding a lock stays fatal. `all`, `race` and `timeout` pass failures on.
- `parallel for i in a..b { ... }`, `xs.par_map(f)` and `spawn { ... }` on the pool. A parallel body reads what it captures (crossing rules) and writes results only as `out[i] = ...` into a list from before the loop, by its loop variable. Loops under about 50 µs run on the calling thread alone. A panic in a body stops the loop and is raised in the caller with the loop's place; cancellation stops it between chunks. `parallel` and `spawn` are contextual.

- Reference counts are plain (non-atomic) until a value crosses threads through a future, a channel or a lock; only then is it marked shared and counted atomically. A plain `ref struct` can't cross threads; declare it `shared ref struct`.
- Waiting tasks park on fibers instead of blocking a pool worker. `std/net` and `std/http` sockets wait on the pool's event loop (kqueue, epoll; WSAPoll on Windows).
- Futures run on a work-stealing pool sized to the CPU count (`MOXY_THREADS` overrides) instead of one OS thread each.
- `chan<T>` (buffered or unbuffered) with `send`, `recv` (returns `T?`), `close` and `for v in c`; `select` with send, receive, `timeout(ms)` and `default` arms.
- Dropping the last handle to a `Future` cancels it; `cancelled()`, `await`, channel operations and `select` observe it. **Behavior change:** a future that is never awaited no longer keeps running after its handle goes away.
- **Breaking:** a field of a `shared ref struct` that holds a counted value (string, list, map, closure, object, or a value holding one) is read only inside `lock` on the variable it is reached through; before, such a read raced with a writer that freed the old value. Value methods on its struct fields need the lock too. Scalars may still be read without it.
- `atomic` fields in a `shared ref struct` (`atomic long hits;`): integers, `bool` and C pointers read and written without a lock, each access one `__atomic` builtin.
- `print` and `string()` of a `shared ref struct` take its lock.
- Inside `lock (x)`, a field read through `x` is lent to calls without a retain unless the callee may write it.
- Fixed: a timed wait (`sleep_ms`, a `select` timeout, `f.timeout(ms)`) on a fiber could run a millisecond long, so of two async calls sleeping equally long the first could wake second. Fibers now park until the deadline itself.
- Fixed: a parallel `for` called its body through a function type that differed from the body's own (`int64_t` against `long long`, distinct types on 64-bit Linux), which is undefined behaviour; clang's UBSan stopped every parallel loop.
- Fixed: a thread that waited on a task or actor and then made its first async call lost its earlier parker (a small leak per thread, reported by LeakSanitizer).

### Standard library

- `std/net` (TCP, UDP, addresses, name lookup) and `std/http` (a small HTTP/1.1 server and client); `examples/webserver` uses them.
- `std/sync`: `Mutex<T>` is the object's own lock, the one `lock (m)` takes, and reentrant; `Atomic<T>`, `Once` and the `std/net` sockets use `atomic` fields. **Behavior change:** `try_lock()` in the task that holds a `Mutex` now succeeds.
- `std/fs`, `std/path` and `std/process` with a typed `IoError`; `std/json` with reflection-derived mapping; `std/sync` (`Mutex<T>`, `RwLock<T>`, `Atomic<T>`, `Once`, `WaitGroup`); `Set`, `Deque`, `Heap` and `OrderedMap`.
- `std/hash` (wyhash, SipHash-1-3, FNV-1a, a `Hasher`), `std/rand` (seedable PRNG, unbiased ranges, shuffle, choice, OS entropy), `std/fmt` (fixed and precision formatting, separators, hex/bin/oct, padding), and a fuller `std/time` (`Duration`, `Instant`, dates and times, ISO 8601, unix timestamps).
- Fixed: `fs::read_text` leaked the whole file on every call: the runtime's string was copied and the original never released.
- Fixed on Windows: `UdpSocket::recv` and `recv_from` failed with `WSAEMSGSIZE` on a datagram longer than the buffer; they return its start, as on POSIX. `std/fs` errors for a path through a file are `NotDir`, as on POSIX, where Windows said `NotFound`.

### Memory and runtime

- `gate { ... }`: every value made while the block runs, by it or by the functions it calls, comes from an arena freed in one step at the closing brace and on every `return`, `break`, `continue` and `?` out of it. A value that leaves (returned, stored into a variable, global, object, list or map from outside, sent on a channel, passed to a future) is copied out deep at that point, into wherever it goes. A `ref struct` made inside a gate can't leave it: a compile error where the compiler sees it, a panic naming both places where a callee does it. Programs without gates are unchanged. See [Gates](book/memory.md#gates).
- `moxy emit --explain-gates` prints each gate decision; `moxy lint` lists copy-outs with their size class; `moxy test --gate-stress` (or `MOXY_GATE_STRESS=1`) makes every function body a gate to shake out missed escapes. Debug builds make a closed gate's memory inaccessible, so a pointer that escaped panics with the gate's location when read.
- Gated binary-trees runs in about a third of the time of the same program without the gate; `bench/` has gated binarytrees and jsonroundtrip against C versions with a bump arena.
- `T f(...) in gate` declares that a function allocates into its caller's gate and returns without a copy (what any function called in a gate does); the compiler checks its body as if it were in that gate, rejects a `return` from inside a gate of its own, and rejects `in gate` on async and Future functions.
- `std/arena.mxy`: `Arena`, a gate's memory held in a variable. `gate (a) { ... }` allocates from it with the usual copy-outs; the memory stays until `a.reset()`, `a.free()` or the last reference goes. Entering it twice at once, `reset()`/`free()` inside one of its blocks, and use after `free()` panic.
- Gates with `--cycles`: a gate's objects are never roots of the thread's collections; a gate collects its own possible roots as it closes, so `Drop`s of cycles made in it run. Gates with `async`: an async body never allocates in its caller's gate, its arguments (and an async lambda's captures) are copied out, and a `ref struct` from inside a gate passed to an async call is a compile error. `await` inside a gate resumes in the gate.
- A store into a global no longer turns a gate dirty when it retains a value from the heap, so gated jsonroundtrip's rounds keep putting drops off. Outside every gate, a program with gates allocates straight through `malloc` again, which takes back part of the 15 to 20% its non-gated code paid (now 10 to 18%).
- A shared type's `Drop` (such as `Arena`'s) no longer stops every gate in the program from putting drops off.
- `moxy run` through tcc works again: the runtime fills in the `__atomic` builtins tcc lacks (`__atomic_exchange_n`, `__atomic_add_fetch`, `__atomic_sub_fetch`); since the atomic-fields work every program had fallen back to `cc`.
- Ownership inference: a variable's last use moves instead of retaining, dead retain/release pairs are removed, a released value's memory is reused by a same-sized allocation, and arguments are lent across calls when the callee doesn't write them.
- Integers in interpolation and `string()` are formatted without `printf`, into a stack buffer; `a + b + c` and `join` allocate once; `for w in s.split(sep)` doesn't build the list; `m[k] = m.get_or(k, d) + x` looks the key up once. wordcount went from 2.9x C to 1.2x, jsonroundtrip from 1.7x to 1.2x.
- Fixed: `xs[i] = f()` stored into freed memory when `f()` grew `xs`.
- Fixed: arm64 Linux crashed switching fibers (gcc ignores `naked` there).
- Fixed: a `ref struct` literal with a C array field generated invalid C.
- Fixed: a program with a `const string` global crashed at exit in debug builds: the release of globals before the leak report cleared it, in read-only memory.
- Fixed: lists, maps and slices of C enums (`enum Mode { A, B };`, `Mode[]`) generated invalid C: the per-element helpers were named from `enum Mode`.
- Fixed: the debug leak report sometimes counted objects a finishing task was about to release.
- List, slice and map operations are generated per element type, with direct element copy, release, equality and hashing (n-body went from 3.9x C to about 1.4x).
- The compiler warns about `ref struct` types that can form a strong reference cycle, naming the path and suggesting `weak`; `strong` on a field silences it.
- Debug builds report `ref struct` objects still alive at exit, grouped by allocation site (`MOXY_LEAKS=0` turns it off).
- `unowned` fields: a back-pointer with no weak-count bookkeeping; debug builds panic if it's read after its object is gone.
- Opt-in cycle collector: `--cycles` on `moxy build`, `run`, `test` and `emit` (or `cycles: true` under `build:` in `moxy.yaml`) frees `ref struct` objects that only hold each other, through fields, lists, maps, optionals, enums, closures and `dyn` values, by synchronous trial deletion. Every `Drop` in a garbage cycle runs before any of its fields are released; weak references into it read as null. Objects shared with other threads are never collected. `std/cycles.mxy` has `cycles::collect()` and `cycles::enabled()`. Without the flag programs compile to the same code as before; with it binary-trees runs 16% slower, and a million two-node cycles peak at 3.9 MB instead of leaking 63 MB.
- Dropping very deep structures no longer crashes: a million-node `ref struct` linked list, or deeply nested lists, maps and closures, is freed without growing the stack.
- Null and invalid memory accesses are reported like a panic with exit code 101 (`panic: null or invalid memory access`), with `at file.mxy:line:col` in debug builds. Stack overflows print `panic: stack overflow`.
- Reading through a `weak` field whose object is gone panics with its location instead of crashing.
- `s = s + x` and `s += x` append in place when the string isn't shared: 100,000 single-character appends take about 1 ms instead of 225 ms.
- `ref struct` objects use a 16-byte header instead of 40 (binary-trees peak memory: 35.5 MB to 18.7 MB).
- Fixed: `-DMXY_DEBUG=1` on an optimized build kept the leak report and the other debug checks but dropped the integer overflow and division checks; they now follow `MXY_DEBUG` too.
- Fixed on Windows: the runtime included `<io.h>` and `<process.h>` in every program, so a function of the program's own named `open`, `read`, `write` or `close` didn't compile. It declares the three C runtime functions it calls instead.

### Tooling

- Every diagnostic has a stable code, printed as `error[E0805]: ...` or `warning[W0101]: ...`, grouped by phase and never reused. `moxy explain <code>` prints its entry from docs/errors.md (what it means, a program that gets it, the fix); `moxy explain --list` lists them all. Every code has a docs entry whose examples are compiled by `make test`, and at least one test; `scripts/diagcheck.mxy` fails the build when a diagnostic is added without a code, a docs entry or a test. The language server reports the code and links to its entry.
- A crash inside the compiler is an internal compiler error (exit 70) naming the location being compiled and asking for a bug report, instead of a `panic:` that pointed into the compiler's own source. Code nested too deeply for the compiler's stack is error E0003 instead of a crash.
- Fixed: `?` in a global's initializer crashed the compiler; it is error E0644. An error found while generating C (gates nested more than 64 deep, E0901) was printed but the build still succeeded.
- A test block that exits with status 77 fails like any other non-zero exit; it used to be reported as left out by `#if`. The runner now asks the test binary which blocks a false `#if` left out (`--moxy-test-left-out`) before running any.
- `moxy test` on a directory treats a file another file in the run includes as a part of it: it is built through its includer instead of on its own, so `moxy test std` passes (the net and http parts don't compile alone) and `make test` runs it without `--filter "(doc)"`.
- Tests in source: `test "name" { ... }` blocks at file scope, run by `moxy test` one process per block (a failed assert, panic, crash or leak fails only that block, reported by name with its message and location), and left out of `build`, `run` and `emit`. `test` stays an ordinary identifier everywhere else.
- Doc examples: ```` ```moxy ```` fences in `///` and `/** */` comments are shown by `moxy doc` and compiled and run by `moxy test`, with optional `// prints:` output checks; ```` ```moxy norun ```` only compiles. The standard library's examples run in CI.
- `moxy test` in a project also covers `src/` files with test blocks or doc examples; `--filter text` picks tests by name. The project test cache covers both.
- Bounded caches: precompiled runtimes (clang only: gcc's are 9 to 11 MB and save 6%) keep the 8 most recently used (`MOXY_PCH_KEEP`), the project test cache drops deleted tests and caps at 256 MB, temporary directories are removed on exit, on signals and when their process is gone. `moxy clean --cache` and `--dry-run`.
- `moxy fmt` handles continuation lines that start with an operator, cast chains on `&x`, `return []` and `for x in [..]`; the whole tree is formatted and CI checks it.
- The debugger formatters show optionals as `Some(v)`/`None`.
- The compiler compiles itself in about 60 ms again, and CI checks the budget.
- docs/benchmarks.md: every benchmark in C, Moxy, Rust and Zig.
- `moxy fix`: previews mechanical modernizations of C in `.mxy` files as a diff (goto cleanup to `defer`, realloc-grown arrays to `T[]`, `strcpy`/`sprintf` buffers to `string`, simple `printf` to `print`), applying them with `--write` only when the program provably behaves the same.
- `--target <triple>` for `build`, `run` and `test`, and `build.target` in moxy.yaml, using `zig cc` when no compiler is configured. Windows support in the runtime (MinGW-w64 and zig cc); `make windows` cross-builds `moxy.exe`. CI builds the compiler on Windows (MSYS2, UCRT64 gcc) and runs the test suite there.
- Faster debug builds: no shell, a cached precompiled runtime header, and tcc for `moxy run` when it's installed.
- `moxy test` supports `.stderr` files listing lines the program's stderr must contain.
- `moxy doc`: HTML or Markdown API docs from `///` and `/** */` comments.
- Incremental project builds: `moxy build`, `run` and `test` skip work when nothing changed.
- `moxy search`, `moxy add <name>` and `moxy publish` against a git package index.
- Language server: go to definition, find references, rename, formatting, inlay type hints for `auto`, and quick fixes for mechanical `help:` suggestions.
- `moxy check --types` prints the inferred type of every `auto` local.
- VS Code extension and Neovim plugin in `tools/editors/`.
- LLDB formatters and GDB pretty-printers in `tools/debug` for strings, lists, maps, `Result`, enums and `ref struct` objects.
- `bench/`: benchmarks with C baselines, `make bench`, and a regression check in CI.
- Resource budgets, checked in CI (`make budget`, `bench/budget.json`): the compiler's peak memory and time compiling itself, stripped release binaries of a hello world and an std/http server, the C a hello world emits, idle memory and threads of both, and the per-user cache after the tests.
- Soak workloads (`make soak`, `bench/soak/`): an std/http server under mixed load, actor traffic with churn and caught panics, and channel pipelines with cancellation and timer bursts, sampled for memory, descriptors, threads and task stacks, failing on growth.
- Browser playground (`make playground`): the compiler built to WebAssembly, showing the generated C and diagnostics as you type.
- Fewer C compiler warnings in generated C under `-Wall -Wextra`: static closure objects and, with `--cycles`, type descriptors give every field; an unused type descriptor is marked unused; `assert` compares against a literal, `sizeof` or a C enum constant as written instead of through an `int` temporary; a lambda parameter, or a method's `self`, that the body ignores is marked `(void)`. `tests/cwarn` checks the C for those cases and a spread of the suite with `-Werror` in CI.
- `scripts/matrix.sh` runs the suite with every C compiler found (gcc, clang, Apple clang, zig cc), at `-O0` and `-O2`, plain and under ASan with LeakSanitizer, UBSan and TSan, and CI runs it on Linux x86_64 and arm64, macOS and Windows. See [CONTRIBUTING.md](../CONTRIBUTING.md#the-compiler-and-sanitizer-matrix).

### Documentation

- [docs/port.md](port.md): cJSON ported to Moxy, with line counts and benchmarks. Compiling cJSON.c unchanged forced four compiler fixes, two of them silent miscompilations of valid C.
- Adopting Moxy in an existing C project (docs/guide/adoption.md), CONTRIBUTING.md, a language change process (docs/proposals/), a stability policy (docs/stability.md), starter tasks (docs/starter.md), and the site generator (site/) for moxy.codes: the docs, a home page whose C is generated by the compiler at build time, benchmarks, changelog, search and the playground.

## 0.3.1

### Compiler

- The compiler is written in Moxy and compiles itself. `make` bootstraps from `bootstrap/moxy.c`, so building from source still needs only a C compiler; `make verify` checks that the result reproduces itself exactly.
- 0.3.0's release binaries failed to build against an outdated goose; goose is now pinned to a version that also builds with gcc 14.

### C compatibility

- A macro that is redefined or `#undef`'d means what it meant where it is used, as in C; before, the last definition applied everywhere. Macros defined once stay visible to the whole program.
- Your macros no longer reach Moxy's runtime, so a name like `#define len 3` is safe.
- A variable or function can share a struct's name: `static struct config config;`, or `struct timer` beside `int timer()`.
- Structs, unions and typedefs defined inside a function belong to that function, so two functions can each define their own `struct item`. Defining a struct inside a function no longer crashes the compiler.
- A struct that is only declared (`struct handle;`) and used through pointers compiles; its name was missing from the generated C.
- `string` and `null` can be used as names (`char *string`, a field called `null`); they keep their Moxy meaning everywhere else.
- `p->field` works when `p` points to a type from a C header, as it does for values of those types.
- C headers next to any `.mxy` file are found, in single-file builds, tests and projects.
- An include never resolves to the including file, so a test can share its module's name (`tests/words.mxy` including `src/words.mxy`).
- `_Noreturn` is kept in the generated C, and assignments used as conditions keep their parentheses, so the generated C compiles without warnings under `-Wall -Wextra`.

### Tooling

- The formatter keeps the spaces in closure types and designated initializers: `fn(int) -> int`, `Point{ .x = 1, .y = 2 }`.

## 0.3.0

A rewrite of the compiler and runtime. Most 0.2 programs compile unchanged; the behavior changes below are deliberate.

### Memory management

- Automatic memory management is always on; `--enable-arc` and `--enable-async` are accepted and ignored. Strings, lists, maps, closures and futures are reference counted and freed when no longer used. See [memory.md](book/memory.md).
- **Lists and maps are values** (copy-on-write). In 0.2 without ARC, `b = a` shared a buffer that could be freed under you; with ARC, `b = a` aliased. Now `b` is an independent copy.
- `string` is a managed, immutable string that is still a `const char *` to C. `==` compares contents, and `+` concatenates.
- New `ref struct` (shared objects) with `weak` fields, and new `defer`.

### Language

- Full C parsing, with no raw passthrough: struct and union definitions, declarators, `switch`, `goto`, compound literals, designated initializers. Typos are reported at the right place.
- A real semantic pass: every expression has a type, and names are scoped per function and block.
- `Result<T>` works as a return type: `return Ok(x)`, `return Err("...")`, and `Result<void>`, plus `unwrap`, `unwrap_or`, `is_ok`, `is_err` and `error()`.
- Lists of structs, structs with string, list and map fields, and methods on fields (`user.tags.push(x)`).
- `for x in <any expression>`, `for i, x in list`, ranges `a..b` and `a..=b`, iteration over strings and C arrays.
- `match`:
  - binds every payload field (`Rect(w, h)`), and `_` skips one;
  - accepts shorthand patterns (`Circle(r)`) and literal patterns (numbers, chars, strings, bools);
  - matches any expression;
  - is checked for exhaustiveness at compile time, naming the missing variants.
- Lambdas capture variables (by value), and closure types are written `fn(A) -> R`. `map`, `filter` and `each` on lists.
- Reassigning collections: `xs = [..]`, `m = {..}`, `s += "..."`, `xs += ys`.
- Map literals `{"k": v}`, `m[k]` indexing and assignment, `get_or`, `remove`, `keys`, `values`.
- String methods: `split`, `trim`, `upper`, `lower`, `replace`, `find`, `slice`, `lines`, `to_int`, `to_float`, `repeat`, `chars`.
- `print` accepts several values. It prints `bool` as `true`/`false`, floats in shortest round-trip form (`3.14`, not `3.140000`), and lists, maps, structs and enums readably.
- String interpolation `"\(expr)"`, `string(x)` formatting, and `auto` type inference.
- `main(string[] args)` and `int main(int argc, char **argv)`.
- `return` anywhere inside `Future<T>` functions, futures of any type, and future handles that can be stored and awaited later.
- `namespace`, nested namespaces, and `using`.

### Modules and C interop

- Each `.mxy` file is included once, so diamond includes and include cycles work.
- Errors report the right file and line after includes, and C compiler errors map back to `.mxy` lines through `#line`.
- `#if`/`#ifdef`/`#else` are honored around declarations and inside functions, so each branch can define the same function.
- String literals passed to C functions stay plain C literals (format checking works).
- Types can be passed to C macros (`va_arg(ap, int)`, `offsetof(T, f)`).

### Safety

- No fixed-size limits in the compiler: programs of any size, any number of declarations, statements, list items, enum variants, parameters, or string length.
- List indexing is bounds-checked, and missing map keys panic with the key, instead of reading garbage.
- A managed local declared directly under a `case` label, or a managed field in a union, is a compile error.

### Tooling

- `moxy` is the only executable: goose is linked in as a library. Build moxy with `make`.
- `moxy test` runs `tests/**/*.mxy` and `*.test.mxy`, with `.out`, `.code` and `.err` expectations and `--sanitize`. The `_test.mxy` naming still works.
- `moxy check`, `moxy emit`, `moxy run -- args`, and `-p member` for workspaces.
- Library projects build `lib<name>.a` plus a C header.
- The token-based formatter is idempotent and keeps `Result<T>` intact; the linter reports unused variables, shadowing and empty blocks.
- CI runs the suite on Linux and macOS, plus a sanitizer job.

### Behavior changes to check when upgrading

| 0.2 | 0.3 |
|---|---|
| `print(true)` printed `1` | prints `true` |
| `print(3.14)` printed `3.140000` | prints `3.14` |
| `m.get(missing)` returned 0 | panics; use `get_or` |
| list aliasing (with `--enable-arc`) | lists are values |
| `string` + pointer arithmetic (`s + 3`) | not allowed on `string`; cast to `const char *` first |
| tests named `*_test.mxy` | still found; `tests/<area>/<name>.mxy` preferred |
