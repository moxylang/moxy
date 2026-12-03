# Moxy

Giving C Super Powers.

Moxy is C with the conveniences you reach for every day: real strings, growable lists, hash maps, tagged enums with `match`, `Result` errors, closures, futures, namespaces, and automatic memory management. It is a superset of C11: ordinary C code works unchanged inside a `.mxy` file, C libraries and headers work as they are, and it builds with the C compiler you already use. A few compiler extensions don't parse; [Working with C](docs/book/reference.md#working-with-c) lists them.

```c
#include "std/io.mxy"

enum Shape {
    Circle(double r),
    Rect(double w, double h)
}

double area(Shape s) {
    match s {
        Shape::Circle(r) => return 3.14159 * r * r,
        Shape::Rect(w, h) => return w * h,
    }
}

void main(string[] args) {
    Shape[] shapes = [Shape::Circle(1.0), Shape::Rect(2.0, 3.0)];
    double total = 0;
    for s in shapes { total += area(s); }
    print("total area: \(total)");

    map[string, int] counts = {};
    for word in "the cat and the hat".split(" ") {
        counts[word] = counts.get_or(word, 0) + 1;
    }
    print(counts);   // {"the": 2, "cat": 1, "and": 1, "hat": 1}

    match read_file("config.txt") {
        Ok(text) => print(text.lines().len, "lines"),
        Err(e) => print("no config:", e),
    }
}
```

No `malloc`, no `free`, no leaks: strings, lists, maps and closures are reference counted and freed the moment the last user is done with them. See [Memory management](docs/book/memory.md).

## Why Moxy

C is fast, portable and everywhere, but daily work in it means hand-rolled dynamic arrays, `printf` format strings, manual tagged unions, and tracking every allocation. Moxy keeps C's types, control flow and mental model, and removes that busywork:

| You write | Instead of |
|---|---|
| `string s = "hi " + name;` | `malloc`, `strcpy`, `strcat`, and remembering to `free` |
| `print(x, y, list)` | `printf` with the right format codes |
| `int[] xs = [1, 2, 3]; xs.push(4);` | a struct with `data`/`len`/`cap` and `realloc` |
| `map[string, int] m = {"a": 1};` | a hash table library |
| `enum Shape { Circle(double r) }` + `match` | a tag enum, a union, and a `switch` |
| `Result<int> parse(string s)` | out-parameters and error codes |
| `(int x) => x + k` | a function plus a context struct |
| `async` / `Future<T>` / `await` | callbacks, event loops, pthread boilerplate |
| `actor Cache { ... }` | a mutex around every shared field |
| `parallel for`, `xs.par_map(f)`, `spawn { }` | a thread pool, work splitting and joins |
| `defer fclose(f);` | `goto cleanup` |

## Install

```sh
# macOS / Linux
curl -fsSL https://github.com/moxylang/moxy/releases/latest/download/install.sh | sh

# Homebrew
brew tap moxylang/moxy https://github.com/moxylang/moxy
brew install moxy

# asdf
asdf plugin add moxy https://github.com/moxylang/moxy.git
asdf install moxy latest
```

Debian, Fedora and Arch packages are attached to each [release](https://github.com/moxylang/moxy/releases).

### From source

You need a C compiler and `make`. The compiler is written in Moxy; `make` bootstraps it from `bootstrap/moxy.c`, the C it generates for itself, so no existing `moxy` is required. [goose](https://github.com/wess/goose), the build and package engine, is a submodule that compiles straight into the `moxy` binary. `moxy` is the only executable you need.

```sh
git clone --recursive https://github.com/moxylang/moxy.git
cd moxy
git submodule update --init libs/goose   # needed if you cloned without --recursive
make            # builds build/moxy
make test       # runs the test suite
make verify     # checks that build/moxy rebuilds itself identically
make bench      # benchmarks against C (see bench/README.md)
make install    # installs moxy and moxylsp to /usr/local/bin (PREFIX=... to change)
make windows    # cross-builds build/windows/moxy.exe with MinGW-w64
```

On Windows, build under [MSYS2](https://www.msys2.org) (UCRT64 or MINGW64 with gcc and make) the same way: `make CC=gcc HOSTCC=gcc`. Until `bootstrap/moxy.c` is regenerated from a Windows-aware compiler, add `SEED=moxy.c` with the `build/moxy.c` of a build on Linux or macOS.

## Quick start

```sh
moxy run hello.mxy              # compile and run one file
moxy build hello.mxy -o hello   # build a binary
moxy build --target x86_64-windows-gnu hello.mxy   # cross-compile with zig cc (hello.exe)
moxy hello.mxy                  # print the generated C
moxy check src                  # type-check without building
```

Projects:

```sh
moxy new app && cd app          # src/main.mxy, tests/, moxy.yaml
moxy run                        # build and run
moxy test                       # tests/, test blocks and doc examples
moxy build --release
moxy install --prefix ~/.local
```

## A tour

### Values and printing

```c
int age = 30;
double height = 1.82;
string name = "moxy";
bool ok = true;
auto tags = ["fast", "small"];      // inferred: string[]

print(name, age, height, ok, tags); // moxy 30 1.82 true ["fast", "small"]
print("\(name) is \(age)");         // interpolation
```

### Strings

```c
string s = "  Hello, World  ".trim();
print(s.len, s.upper(), s.contains("World"), s.find(","));
string[] parts = "a,b,c".split(",");
string joined = parts.join(" | ");
if (s == "Hello, World") { ... }    // compares contents
Result<long> n = "42".to_int();
```

### Lists and maps

```c
int[] xs = [5, 3, 8];
xs.push(1);
xs.sort();
int[] evens = xs.filter((int x) => x % 2 == 0);
string[] labels = xs.map((int x) => "#\(x)");

map[string, int] stock = {"apples": 3};
stock["pears"] = 7;
for item, qty in stock { print(item, qty); }
```

Lists and maps are values: `int[] b = a;` gives `b` its own copy, made lazily the first time either side changes.

### Structs, enums and match

```c
struct Point { int x; int y; }

enum Event {
    Click(Point at),
    Key(char code),
    Quit
}

void handle(Event e) {
    match e {
        Event::Click(p) => print("click at", p.x, p.y),
        Event::Key(c) => print("key", c),
        Event::Quit => print("bye"),
    }
}
```

`match` must cover every variant, or include `_ =>`, or the compiler reports which variant is missing.

### Errors

```c
Result<Config> load(string path) {
    Result<string> text = read_file(path);
    if (text.is_err()) { return Err("cannot load \(path): \(text.error())"); }
    return Ok(parse(text.unwrap()));
}
```

### Closures

```c
fn(int) -> int scaler(int factor) {
    return (int x) => x * factor;
}

fn(int) -> int triple = scaler(3);
print(triple(5));   // 15
```

### Shared objects

```c
ref struct Node {
    string name;
    Node[] children;
    weak Node parent;
}

Node root = Node{ .name = "root" };
Node leaf = Node{ .name = "leaf", .parent = root };
root.children.push(leaf);
```

`ref struct` objects are shared and freed when the last reference goes. `weak` references break cycles; `--cycles` (or `cycles: true` under `build:` in `moxy.yaml`) adds a collector for the cycles you'd rather not break by hand ([docs/book/memory.md](docs/book/memory.md#the-cycle-collector---cycles)).

### Cleanup and concurrency

```c
FILE *f = fopen(path, "r");
defer fclose(f);              // runs however the scope exits

async string fetch(Page p) { ... }   // waits on this thread; shares p freely
string[] pages = await all([fetch(home), fetch(about)]);

actor Counter {                      // state served one message at a time
    long n;
    void add(long k) { self.n += k; } // c.add(1) returns at once
    long get() { return self.n; }     // await c.get()
}

parallel for i in 0..n { out[i] = work(i); }   // every core, results by index
long[] squares = xs.par_map((long x) => x * x);
Future<long> total = spawn { return sum(squares); };
print(await total);
```

A panic inside an actor's message fails that message (its caller's `await` gets it) and the actor keeps serving.

### Modules

```c
#include "geometry.mxy"       // each file is included once
#include "std/io.mxy"         // standard library
#include <sqlite3.h>          // any C header

namespace geo {
    double dist(Point a, Point b) { ... }
}
geo::dist(p, q);
```

## Projects and packages

A project is a directory with a `moxy.yaml`:

```yaml
project:
  name: "app"
  version: "0.1.0"
  type: "bin"                 # or "lib"

build:
  cc: "clang"                 # optional; default cc, or zig cc for a target
  target: "x86_64-linux-musl" # optional; cross-compile (see the reference)
  cflags: "-Wall"
  ldflags: "-lsqlite3"
  prepare: "make native"      # optional; run in this directory before a build
  includes:
    - "src"
  sources:
    - "src/native.c"          # extra native sources (.c, or .m with an Objective-C compiler)

dependencies:
  geom:
    path: "../geom"
  http:
    git: "https://github.com/user/http.mxy"
    version: "v1.2.0"
```

| Command | What it does |
|---|---|
| `moxy add <git-url> [--name n] [--version v]` | fetch a dependency into `packages/`, pinned in `moxy.lock` |
| `moxy add <name>[@version]` | the same, resolving the name through the package index |
| `moxy search [words]` | search the package index by name, description and keywords |
| `moxy publish [--index-dir dir] [--owner login]` | check and build the tagged project and write its index entry (you open the pull request) |
| `moxy remove <name>`, `moxy update` | remove or refresh dependencies |
| `moxy build [--release] [--cycles] [--target t]` | build `src/main.mxy` (bin) or `src/lib.mxy` (lib) |
| `moxy run [--release] [--cycles] [-- args]` | build and run |
| `moxy test [--cycles] [--gate-stress] [--target t] [--filter text] [--timeout s]` | run `tests/`, the test blocks and doc examples in `src/` (only built, not run, for a target this machine can't run) |
| `moxy clean [--cache] [--dry-run]` | remove `build/`; `--cache` also empties `~/.cache/moxy`; `--dry-run` shows what would go and its size |
| `moxy install [--prefix dir]`, `moxy task <name>` | housekeeping |

A dependency's `.mxy` files can be included by name (`#include "lib.mxy"`). A dependency's C `sources`, include paths, `cflags` and `ldflags` go into the projects that depend on it, with relative paths in them (`-Lbuild/lib`, `-Igen`, `vendor/libz.a`) taken from the dependency's directory, so a project doesn't repeat what its dependencies need to link. `prepare` is a shell command for native libraries those flags name, such as a Rust or C archive: before a project builds, each dependency's `prepare` runs in the dependency's directory, then the project's own, with `MOXY` set to the running compiler. It runs on every build, test run and single-file build (once per command), so it should finish quickly when there is nothing to do, as `make` does. `moxy test`, and `moxy build` and `moxy run` on a single file in the project, use all of this as the project build does, and `moxy check` sees the dependencies' `.mxy` files. Libraries build to `build/<mode>/lib<name>.a`, along with a C header (`<name>.h`) so plain C programs can call them too.

**Package index.** [github.com/moxylang/packages](https://github.com/moxylang/packages) is a git repository of YAML entries (`packages/<name>.yaml`), each pointing at a package's own repository and the exact commit of each version's tag; browse it at [packages.moxy.codes](https://packages.moxy.codes). Publishing is a pull request that `moxy publish` prepares: see [docs/guide/packages.md](docs/guide/packages.md). Set another index with `MOXY_INDEX` or `index:` under `build:` in `moxy.yaml`.

**Disk use.** Every cache Moxy keeps is capped: 8 precompiled runtimes (about 2 MB each) in `~/.cache/moxy`, 256 MB of cached test binaries per project, and temporary directories removed even when a command fails or is interrupted. See [Disk use](docs/book/reference.md#disk-use).

**Workspaces.** A root `moxy.yaml` with `workspace: members: [...]` builds every member in dependency order. `moxy build -p member` builds one member.

## Testing

`moxy test` runs every `.mxy` file under `tests/` (and any `*.test.mxy` file) that has a `main`, then test blocks and doc examples:

| Next to `name.mxy` | Meaning |
|---|---|
| nothing | the test passes if it exits 0 (use `assert`) |
| `name.out` | standard output must match exactly |
| `name.code` | expected exit code (for example `101` for a panic) |
| `name.err` | compilation must fail with each listed message |
| `name.warn` | compilation must succeed with each listed warning; an empty file means no warnings at all |
| `name.own` | ownership decisions (`moxy emit --explain-ownership`): each line must be reported, and a line starting with `!` must not |
| `name.stderr` | standard error must contain each listed line (with `name.code`, checks a failed `assert` or a panic) |
| `name.fix` | `moxy fix` must print exactly this diff and these suggestions, and the fixed program must pass the same checks |

Tests can also live next to the code. A `test "name" { ... }` block at file scope runs in `moxy test`, in its own process, and sees the file's `static` functions; `moxy build` and `run` leave it out. A ```` ```moxy ```` fence in a `///` doc comment is an example that `moxy doc` shows and `moxy test` compiles and runs (```` ```moxy norun ```` only compiles it):

```c
/// ```moxy
/// assert(clamp(5, 0, 3) == 3);
/// ```
int clamp(int x, int lo, int hi) { return x < lo ? lo : x > hi ? hi : x; }

test "below the range" {
    assert(clamp(-1, 0, 3) == 0);
}
```

`moxy test --filter text` runs the tests whose name contains `text`. A test that runs past a time limit (`--timeout s`, default 60) is killed with everything it started and fails as timed out. See [Testing](docs/book/reference.md#testing).

`moxy test --sanitize` runs the tests under AddressSanitizer and UndefinedBehaviorSanitizer. On Linux it also runs LeakSanitizer. `moxy test --cycles` builds them with the cycle collector. `moxy test --gate-stress` (or `MOXY_GATE_STRESS=1` for any command) makes every function body a gate, so a value that escapes one without being copied out panics; see [Memory management](docs/book/memory.md).

## Tooling

| Command | |
|---|---|
| `moxy fmt [paths] [--check]` | format source (configure with `moxyfmt.yaml`) |
| `moxy lint [paths]` | unused variables, shadowing, empty blocks |
| `moxy fix [--write] [paths]` | modernize C (goto cleanup, realloc arrays, char buffers, printf); previews a diff, applies with `--write` |
| `moxy check [--types] [paths]` | type-check only; `--types` also prints the inferred type of each `auto` local, for editors |
| `moxy emit file.mxy [-o out.c]` | the generated C |
| `moxy doc [paths] [-o dir] [--format html\|md]` | API docs from `///` comments |
| `moxy explain <code> \| --list` | what an error code means, with an example and the fix |

Errors look like this, and C compiler errors in generated code point back to your `.mxy` lines:

```
error[E0805]: match is not exhaustive; missing Color::Blue
  --> src/main.mxy:4:5
   |
 4 |     match c {
   |     ^^^^^
  = help: add the missing arms or a '_ =>' arm
```

### Editor support

**Language server.** `moxylsp` speaks LSP over stdio and uses the compiler for everything that needs types. It ships with `moxy`: the release archives, the Linux packages, `install.sh`, Homebrew and `make install` all install it beside the compiler. It provides:

- diagnostics (errors and warnings with their codes, notes as related information, and the compiler's `help:` line)
- hover, completion and document symbols
- go to definition, find references and rename (scope-aware for locals, parameters and match bindings; across `#include`d `.mxy` files and open documents)
- format document, using `moxy fmt`
- inlay type hints for `auto` declarations (from `moxy check --types`)
- quick fixes for the mechanical `help:` suggestions: add a missing `;`, close an unclosed `(`/`[`/`{`, fix a misspelled name, wrap a value in `string(...)`

It runs the `moxy` on your `PATH`, or the one `MOXY_PATH` names. To build it from a checkout:

```sh
make lsp                               # tools/moxylsp/moxylsp, built by build/moxy
                                       # (the same as: moxy build --release tools/moxylsp/moxylsp.mxy -o moxylsp)
make -C tools/moxylsp test             # drives the server over stdio with JSON-RPC (tests/lsp.mxys)
```

Its sources: `moxylsp.mxy` reads messages and `lsp.mxy` dispatches them; `scan/` is the lexical model behind navigation (tokens, declarations and their scopes, `#include`d files, name lookup); `nav/` is definition, references, rename and hover; `check.mxy` turns `moxy check` output into diagnostics, and `edit/` is formatting, inlay hints and quick fixes.

**Editors.** [moxylang/editors](https://github.com/moxylang/editors) has the editor side: a VS Code extension (a `.vsix` on each of its releases), a Neovim plugin, a Zed extension, and configuration for Helix, Emacs (eglot), Sublime Text and other TextMate-grammar editors. Each one starts `moxylsp` from your `PATH`. Any other editor can use a C mode for `.mxy` and `.mxys` files and connect its LSP client to `moxylsp` over stdio.

**Debuggers.** Programs are built with `#line` directives, so breakpoints and stepping work in `.mxy` files. `tools/debug` adds formatters that show strings, lists, maps, `Result` values, enums and `ref struct` objects the way `print` would:

```sh
lldb -o 'command script import tools/debug/moxylldb.py' ./prog     # or add the import to ~/.lldbinit
gdb -ex 'source tools/debug/moxygdb.py' ./prog                      # or add it to ~/.gdbinit
```

```
(mxy_list *) shapes = 0x600003 len=2 [Shape::Rect(1, 2), Shape::Dot]
(mxy_map *) m = 0x600005 len=2 {"a": 1, "b": 2}
(mxy_res_int) e = Err("odd")
(Person *) ann = 0x6000a0 Person(strong=2, weak=2) {name: "ann", buddy: null, kids: len=1 [Person@0x6000e0]}
```

See [tools/debug/README.md](tools/debug/README.md).

### Playground

`playground/` is a browser page that compiles Moxy to C as you type. The compiler's source-to-C pipeline (everything but the CLI and goose) is built to `wasm32-wasi` with `zig cc` and run by a small WASI host in the page. It shows the generated C and the compiler's diagnostics; it does not run programs yet, since that would need a C compiler in the browser.

```sh
make playground          # needs zig and bun; writes playground/dist
make playground-test     # the wasm build must emit exactly what build/moxy emits
```

Serve `playground/dist` with any static file server.

## Documentation

| | |
|---|---|
| [Tutorial](docs/tutorial/start.md) | learn Moxy step by step |
| [Adopting Moxy in a C project](docs/guide/adoption.md) | add Moxy to a Make or CMake build, one file at a time |
| [Porting cJSON](docs/port.md) | a real C library moved to Moxy: what compiled unchanged, line counts, removed cleanup code, speed and memory, and where Moxy was worse |
| [Language reference](docs/book/reference.md) | every feature in detail |
| [Memory management](docs/book/memory.md) | the ownership model, and how it compares to Swift, Rust, Go and others |
| [Architecture](docs/book/architecture.md) | how the compiler works |
| [Errors](docs/errors.md) | diagnostics and what they mean |
| [Grammar](docs/grammar.ebnf) | formal syntax |
| [Compiler internals](docs/api/index.md) | source layout for contributors |
| [Changes](docs/changes.md) | what changed between releases |
| [Stability and 1.0](docs/stability.md) | what the compatibility promise will cover |
| [Contributing](CONTRIBUTING.md) | build, test, and send a change; [starter tasks](docs/starter.md) |

## License

MIT
