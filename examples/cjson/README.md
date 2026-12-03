# cJSON in Moxy

A port of [cJSON](https://github.com/DaveGamble/cJSON) 1.7.19 (commit `6d9f2443ab071f86e5d9b43025a40929ec41c46c`, 2026-09-16) to Moxy, done the way Moxy says C code should move over: compile the C file unchanged, let `moxy fix` modernize what it can, then rewrite by hand. cJSON is MIT licensed; its notice is in [LICENSE](LICENSE) and every file here names it. The write-up, with what went wrong, is [docs/port.md](../../docs/port.md).

| Path | What it is |
|---|---|
| `json/` | the port: a `Json` enum (arrays and objects are lists), `Json::parse`, `v.print()`, `v.pretty()`, `v.equal()`, `Json::minify`. Parse errors are `Result` values with cJSON's byte offsets. No manual memory management |
| `capi/` | cJSON's C API on top of `json/`, so C code written against `cJSON.h` links against the port unchanged. C-style Moxy: cJSON hands raw nodes to its callers, who free them |
| `compat/common.h` | cJSON's `tests/common.h` without `#include "../cJSON.c"`, so its tests link against the port |
| `check.mxys` | runs cJSON's own unit tests against `capi/` |
| `unchanged.mxys` | steps 1 and 2: cJSON.c renamed to `.mxy`, compiled, tested; then `moxy fix` |
| `differ/` | differential check: generated inputs through cJSON and through the port must print the same bytes |
| `bench/` | the benchmark: a generated 6 MB document parsed and printed |
| `count.mxys` | the line counts below |
| `lib/` | what the scripts share: running programs, copying and comparing files, reading Unity's summary |

Every script takes the cJSON checkout as `CJSON`:

```sh
git clone https://github.com/DaveGamble/cJSON /tmp/cjson
make
CJSON=/tmp/cjson MOXY=./build/moxy ./build/moxy examples/cjson/unchanged.mxys
CJSON=/tmp/cjson MOXY=./build/moxy ./build/moxy examples/cjson/check.mxys
CJSON=/tmp/cjson MOXY=./build/moxy ./build/moxy examples/cjson/differ/run.mxys
CJSON=/tmp/cjson ./build/moxy examples/cjson/count.mxys
CJSON=/tmp/cjson ./build/moxy examples/cjson/bench/run.mxys
```

## Using it

```c
#include "json/index.mxy"

match Json::parse(text) {
    Ok(v) => print(v.get("name")?.text() ?? "anonymous"),
    Err(e) => print("bad JSON: \(e)"),        // "expected ':' at byte 5"
}
```

From C, emit `capi/index.mxy` to C, compile it, and use `cJSON.h` from cJSON 1.7.19 as the header:

```sh
moxy emit examples/cjson/capi/index.mxy -o cjson.c
cc -O2 -c cjson.c
```

## Results

**Step 1, unchanged.** `cJSON.c` renamed to `cjson.mxy` compiles, and all of cJSON's tests pass against the generated C: 162 passed, 1 ignored (as upstream), 0 failed. That took four compiler fixes, made as part of this port; before them the file did not compile, and two of the problems were silent miscompilations that only cJSON's tests caught. Details in [docs/port.md](../../docs/port.md#step-1-compile-it-unchanged). It still prints 8 warnings, one per cJSON type constant (`cJSON_String` looks like a typo of `cJSON_IsString`).

**Step 2, `moxy fix`.** 0 rewrites, 9 suggestions, none applicable. Seven are cJSON's `goto fail` blocks, which run only on failure; `defer` runs on every exit.

**Step 3, by hand.** Lines of code, counted by `count.mxys`: comments and blank lines removed, and a second column also without lines holding only a brace, because cJSON puts every brace on its own line and the port doesn't. "Allocates" and "frees" are code lines calling an allocator or a release function; "goto fail" counts the jumps and their labels. The "core" of cJSON.c is the functions `json/` replaces (parsing, printing, minifying, comparing, and their buffers); the "api" is the rest, which `capi/` reimplements.

| | code | code without braces | allocates | frees | goto fail |
|---|---:|---:|---:|---:|---:|
| cJSON.c, core (parse, print, minify, compare) | 1239 | 807 | 25 | 11 | 35 |
| json/ (Moxy) | 540 | 430 | 0 | 0 | 0 |
| cJSON.c, api (nodes, tree, create) | 1288 | 786 | 31 | 33 | 12 |
| capi/ (Moxy, C-style) | 655 | 538 | 23 | 19 | 0 |
| cJSON.c, total | 2527 | 1593 | 56 | 44 | 47 |
| port, total | 1195 | 968 | 23 | 19 | 0 |

The core lost all 71 lines of memory management and error cleanup, and 47% of its lines once braces are left out. The C API layer keeps 42 lines of it, because its callers own the nodes.

**cJSON's tests against the port's C API** (`check.mxys`): 108 of 108 run pass, in 10 of cJSON's 21 test files, including the three cJSON_Utils suites with the original `cJSON_Utils.c` linked against the port. The other 55 tests can't run against any other implementation: 51 in 11 files call cJSON.c's static functions (`parse_number`, `print_string_ptr`, ...) through `#include "../cJSON.c"`, and 4 in `misc_tests.c` do the same and are cut out of it. They all pass under AddressSanitizer and UndefinedBehaviorSanitizer too.

**Differential check** (`differ/run.mxys`): 100,000 generated inputs (valid, broken and random JSON) through cJSON and through the port's C API give byte-identical output: parse result, error offsets, compact and formatted prints, `cJSON_Compare` against a duplicate, and `cJSON_Minify`.

**Speed and memory** (`bench/run.mxys`): a 6.2 MB formatted document of 20,000 records, parsed and printed compact 10 times per run, median of 3 runs. All four programs print the same bytes. Apple M1 Max, macOS 27.2.1, Apple clang 21; the machine was shared with other builds (load average 8 to 10), so treat differences under about 10% as noise.

| | total | vs cJSON | parse | print | free | peak memory |
|---|---:|---:|---:|---:|---:|---:|
| cJSON 1.7.19, cc -O2 | 1269 ms | 1.00x | 212 ms | 984 ms | 67 ms | 79.8 MB |
| Moxy port, Moxy API (--release) | 1277 ms | 1.01x | 272 ms | 942 ms | 50 ms | 77.7 MB |
| Moxy port, cJSON C API | 1592 ms | 1.25x | 409 ms | 1109 ms | 67 ms | 119.2 MB |
| cJSON.c compiled by moxy (step 1) | 1268 ms | 1.00x | 211 ms | 982 ms | 67 ms | 79.8 MB |

Two more runs of the script on the same loaded machine gave, against cJSON: Moxy API 1.03x and 1.04x (parse 1.31x and 1.33x), C API 1.25x and 1.63x, step 1 1.09x and 1.14x. Step 1 is cJSON's own code through `cc -O2`, so its spread is a fair measure of the noise: about 10%. Rerun on a quiet machine before quoting a figure.

Printing is mostly `snprintf("%1.15g")` and the `strtod` round-trip check cJSON does for every float, the same C calls in both, so the totals are close; parsing is where the languages differ, and the Moxy port parses about 1.3x slower. Through the C API it is slower still, because `cJSON_Parse` parses into a `Json` and then builds cJSON nodes from it, and printing reads the nodes back into a `Json` first.
