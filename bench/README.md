# Benchmarks

Each program exists in Moxy (`bench/<name>/main.mxy`), C (`main.c`), Rust (`main.rs`) and Zig (`main.zig`), with the same algorithm, sizes and output; `selfcompile` has Moxy and C only. The runner builds them, checks that they print the same thing, and compares time and peak memory. The published comparison is [docs/benchmarks.md](../docs/benchmarks.md).

| name | what it measures |
|---|---|
| `binarytrees` | allocating and walking many short-lived `ref struct` trees (depth 16) |
| `nbody` | float arithmetic and list indexing, 5,000,000 steps. Bodies live in a global list because a list passed to a function is copied on write |
| `wordcount` | `string[]`, `join`, `split` and `map[string, int]` over 500,000 words |
| `jsonroundtrip` | a hand-written JSON writer and parser (no whitespace, no escapes, integer numbers), 40 round trips of a 2,000 record document |
| `listchurn` | build, reverse, sum and drop a 10,000 node `ref struct` list, 400 times |
| `binarytreesgate` | `binarytrees` with each short-lived tree built and walked inside `gate { }` (`gate.mxy`), against C with a bump arena reset per tree instead of `malloc`/`free` (`arena.c`). Moxy and C only |
| `jsonroundtripgate` | `jsonroundtrip` with each round inside `gate { }`, against C with a bump arena per round. The program writes its output pieces into a global list, which lives outside every gate, so each piece is copied out to the heap: the cost of keeping a global, measured as written |
| `selfcompile` | `./build/moxy emit src/main.mxy`. There is no C compiler to compare against, so the C side is a lexer-only pass over `src/` (eight times over, so start-up doesn't dominate). The ratio follows the compiler, not the machine; it is not a claim about how fast a C compiler would be |

## Running

```sh
make                                  # builds ./build/moxy
make bench                            # same as: moxy bench/run.mxys
moxy bench/run.mxys --runs 21         # more runs, steadier medians
moxy bench/run.mxys --only nbody,wordcount
moxy bench/run.mxys --langs moxy,c,rust,zig   # also build and time Rust and Zig
moxy bench/run.mxys --langs moxy,c,rust,zig --runs 21 --page   # regenerate docs/benchmarks.md (refuses above a load of 1.0: --max-load)
moxy bench/run.mxys --render          # rewrite docs/benchmarks.md from the last results.json (after editing commentary.md)
moxy bench/run.mxys --check           # fail on a regression (what CI runs)
moxy bench/run.mxys --update          # rewrite bench/baseline.json from this run
```

The runner and the other tools here are MoxyScripts (`.mxys`, run by `./build/moxy` itself; `bench/lib/` holds their shared parts). They need `cc` and `/usr/bin/time`, plus `rustc` and `zig` (0.14) for `--langs` (`time -l` on macOS, `time -v` on Linux; Debian and Ubuntu: `apt install time`). Build outputs go to `build/bench/`. The Moxy side is built with `moxy build --release`, the C side with `cc -O2`, Rust with `rustc -C opt-level=3`, Zig with `zig build-exe -O ReleaseFast -lc`. On macOS the Zig target is pinned to `macos.15.0`: Zig 0.14 cannot link libc on macOS 26 or newer.

`bench/commentary.md` is the hand-written part of the benchmarks page; the tables, machine and toolchain versions are generated. The page is published with every release from a quiet machine; [docs/release.md](../docs/release.md) says how to check that it is.

## Reading the table

```
| name | moxy ms | c ms | ratio | moxy RSS | c RSS |
```

- Times are wall-clock milliseconds, the median of `--runs` runs (default 9) after one warm-up run. They include process start-up.
- `ratio` is `moxy ms / c ms`. 1.00x means equal; 2.00x means Moxy takes twice as long.
- RSS is peak resident memory, the median over the same runs.
- The same table lands in `bench/results.json` (ignored by git).

Loss numbers are published as they are. `listchurn` is the slowest: it uses no lists, and every node step is several atomic retains and releases of `ref struct` objects, which Phase 2 of the roadmap goes after. `nbody` was close behind (3.9x C) while each `b[i].vx -= ...` called an out-of-line, type-erased `mxy_list_at_mut` that read the element size from the list's value witness; with list operations specialized per element type (`mxy_list_at_mut__Body`, inlined, stride `sizeof(Body)`) it is about 1.4x. What remains there is a bounds check and a uniqueness check per access.

## The regression check

`bench/baseline.json` holds one ratio to C per benchmark. `--check` fails (exit 1) when a measured ratio is more than 5% above its baseline. It compares ratios, not milliseconds, so a slower or faster machine doesn't matter, only Moxy getting slower relative to C on that machine.

A benchmark that fails is measured again with three times the runs before it counts. Shared CI machines are still noisy, and the ratio of two noisy numbers is noisier: if the check is flaky on a benchmark, raise `--runs` before touching the threshold.

Names listed under `informational` in `baseline.json` are reported when they pass the threshold but don't fail the check. `selfcompile` is there for now: its 2.22 baseline predates the compile-speed work, so it no longer says anything. Re-record it on the CI machine (`moxy bench/run.mxys --only selfcompile --runs 21 --update`), then take it out of `informational`. Until then the self-compile budget below is what guards compile speed.

Update the baseline, with `--update` and a high `--runs`, only when a change makes Moxy faster, or when a slowdown is accepted on purpose. Commit the new `baseline.json` in the same change and say why.

## Resource budgets

`make budget` (`moxy bench/budget.mxys`, also in CI) measures the self-compile, binary and runtime sizes, idle memory and threads of a hello world and of an std/http server (`budget/hello.mxy`, `budget/server.mxy`), and the per-user cache on disk, and fails when one is over its limit in `budget.json`. The table and what each number means are in [Architecture](../docs/book/architecture.md#resource-budgets).

The self-compile is checked as a ratio: `./build/moxy emit src/main.mxy` must take at most twice the C lexer pass of the `selfcompile` benchmark, measured again with three times the runs before it fails. It is the roadmap's "compiling the compiler stays under 100 ms" rule: on an Apple silicon Mac the lexer pass takes about 45 ms, so 2x is about 90 ms. Unlike `--check`, it doesn't move when the baseline is updated. `--runs` and `--limit` change the run count and the ratio; `--update` records this machine's values, with headroom, as its platform's limits.

## Soak runs

`make soak` (`moxy bench/soak.mxys`) runs the workloads in `soak/` while sampling memory, descriptors, threads and task stacks, and fails when one keeps growing. Two minutes by default, which is a smoke test; `make soak SOAKMIN=240` for hours. See [Architecture](../docs/book/architecture.md#soak-tests).

To find where the time goes, build `build/moxy.c` with `-O2 -g` and profile it (`sample` on macOS, `perf` on Linux). A speedup must not change any output: `sh scripts/emitsame.sh old-moxy build/moxy` compares the emitted C, warnings and exit codes of every `.mxy` file in the repository.
