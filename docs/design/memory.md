# Memory model design

Status: proposal, 2026-11-30; the cycle collector (the last item under [Cycles](#cycles)) shipped 2026-12-01 as `--cycles`. The user-facing rules live in [docs/book/memory.md](../book/memory.md); this page is about where they go next and why.

## Goal

Memory management that is easy to use and still holds up on four costs: run time, compile time, stability, and memory footprint. Dropping automatic memory management entirely (C, Zig) was on the table.

## Where 0.3.1 stands

Measured on an M1 Max (arm64), macOS, `cc -O2`, `moxy build --release`.

| Measurement | Result |
|---|---|
| binary-trees, depth 18 × 20 (10.5M nodes): C, malloc/free | 171 ms, 18.6 MB peak |
| same: Moxy `ref struct` | 216 ms, 35.5 MB peak |
| same: C, bump arena | 34 ms |
| atomic retain+release pair (uncontended) | 13.3 ns |
| plain increment+decrement pair | 2.5 ns |
| release of a 1,000,000-node `ref struct` chain | crash, exit 139 (stack overflow) |
| 1,000,000 two-node `ref struct` cycles | 130 MB leaked, no warning |
| 100,000 single-character `s = s + "x"` | 175 ms (quadratic) |

What those numbers say:

- **Reference counting is not the main cost.** Moxy is 1.26x C's malloc version on the most allocation-heavy benchmark there is. The real gap is malloc itself: an arena is 5x faster than malloc in either language.
- **The header is too big.** Every `ref struct` carries 40 bytes (strong count, weak count, `drop`, `fmt`, name). The node is 16 bytes. That's why peak memory is double C's.
- **Atomics are paid everywhere** even though only values passed to a `Future` ever cross a thread.
- **Release recurses**, so a long chain kills the program.
- **Collections go through a witness table**: every element copy, drop, compare and hash is an indirect call (`runtime/list.h`, `runtime/map.h`). Since fixed: the hot list, slice and map operations are generated per element type with direct calls (`src/gen/listops.mxy`, `mapops.mxy`); the witness remains for sorting, printing and the other rare paths.
- **Cycles leak silently.** `weak` exists, but nothing tells you that you needed it.

All of these are fixable without changing what users write.

## Options

| Option | Run time | Compile time | Stability | Footprint | Ease | Verdict |
|---|---|---|---|---|---|---|
| Manual (C, Zig) | best | best | worst: leaks, double frees, use-after-free | best | worst | no |
| Manual with explicit allocators (Zig) | best | best | poor | best | poor for strings and collections | no |
| Tracing GC (Go, Boehm) | good throughput, pauses | good | good | 2–3x heap | best | no: C can't hold GC pointers, no deterministic cleanup |
| Ownership and borrowing (Rust) | best | worst | best | best | worst | no: rejects ordinary C patterns |
| ARC as today (Swift) | fair | good | fair | fair | good | the base |
| ARC + compile-time elision + reuse (Perceus, Lobster) | good | good | good | good | good | adopt |
| Regions, here called gates (Cyclone, Vale, Verona) | best for batch work | good | good if checked | best | fair | adopt, opt-in |
| Generational references (Vale) | good | good | good | +8 bytes per object | good | no: costs a check on every dereference, nothing in it Moxy needs |

### Why not drop it and go manual

It would make Moxy a slower-to-write Zig with fewer features, in a space Zig, Odin and C3 already hold. Moxy's strings, lists, maps, closures, `Result` and futures only work because their memory is managed; manual memory means every one of them needs an allocator argument and a `deinit`, which is the busywork Moxy exists to remove. The measurements show the cost being paid for automation is small and mostly fixable. Manual memory stays available, as it is now: it's C.

## The design

Four layers. Users write the same code they write today; each layer makes it cheaper.

### 1. Lean objects

- One 64-bit word for counts: strong in the low 32 bits, weak in the high 32. Immortal values keep a reserved pattern.
- One pointer to a static per-type descriptor: `drop`, `fmt`, name, size.
- Header goes from 40 bytes to 16.
- Release uses an explicit worklist, so depth never touches the C stack.

### 2. Count only across threads

Every count starts non-atomic. When a value is handed to another thread (a `Future`'s arguments, its result, its captures), the compiler emits a call that marks it and everything reachable from it as shared, flipping a bit in the count word. Retain and release check that bit and use atomics only when it's set. Koka does this; Moxy can do it more cheaply because `Future` is the only way values cross threads, so the compiler sees every crossing.

Cost: one predictable branch per count operation on unshared values, saving about 10 ns per pair on arm64.

### 3. Remove counting at compile time

Moxy's values are already value-semantic and its ownership conventions (owned +1, borrowed +0) are already explicit in the code generator (`src/gen/own.mxy`). On top of that:

- **Last use moves.** If a variable is never read again, passing or storing it transfers the reference instead of retaining a copy and releasing the original.
- **Drop specialization.** A release followed by an allocation of the same size in the same function reuses the memory in place (Perceus "reuse"). Functional updates on uniquely owned lists and structs become in-place mutation.
- **Borrowing across calls.** Parameters the callee only reads are never retained (extends the current rule).
- **Monomorphized collections.** Once generics land, `T[]` and `map[K, V]` copy and drop elements with direct calls, and trivially copyable element types skip copy and drop entirely.

Each is a linear pass over a function, so compile time stays flat. Target: 90% of retain/release calls gone from the compiler's own generated C.

### 4. Gates: checked regions (the new part)

```c
string[] summary(string path) {
    gate {
        Doc d = parse(read_file(path).unwrap());   // thousands of allocations, all bump-allocated
        return d.headings.map((Heading h) => h.title);   // copied out to the heap on return
    }   // the whole arena is freed here in one step
}
```

A gate is shaped like Objective-C's `@autoreleasepool { }`, a scoped block that bounds the life of what's made inside it, but the semantics differ on purpose. An autorelease pool still reference counts everything and only postpones some releases, which Objective-C needs because it can't always tell who owns a returned object. Moxy's compiler already tracks ownership, so postponing releases would add work. A gate removes it instead.

`gate` is a contextual word: it means this only directly before `{`, so C code using `gate` as a name keeps compiling.

Inside `gate { }`:

- Every managed allocation comes from a bump arena owned by the block.
- Objects in the arena have no reference counting: retain and release on them compile to nothing.
- At the closing brace the arena is freed whole, with no per-object work.

What makes it safe is escape checking, done by the compiler:

- A value that leaves the gate (returned, assigned to something declared outside, stored into an outside collection, passed to a `Future`) is **deep-copied to the normal heap** at that point. Strings, lists, maps, structs and enums can always be copied, so this is automatic.
- A `ref struct` has identity and can't be copied silently. Letting one escape is a compile error that names the line and suggests moving the allocation out of the gate.
- Raw C pointers into gate memory are the user's responsibility, as with any C pointer.

Arenas exist in Zig, Odin and C, but unchecked: a pointer out of the arena dangles. Cyclone and Rust check region lifetimes, but by making you annotate them. Vale has designed regions but not shipped them. Regions that are checked, need no annotations, and handle escapes by copying values out automatically haven't been done in a C-family language. They fit Moxy because Moxy's values can always be copied, and that's what makes automatic escape handling possible.

The C arena result (34 ms against 171 ms for malloc) is roughly the ceiling for parse-transform-discard work: request handlers, compilers, game frames, batch jobs.

### Cycles

No collector by default. Instead:

- **Static warning:** the compiler builds the graph of `ref struct` types and their strong fields. A type that can reach itself through strong fields only gets a warning with a fix-it pointing at the field to make `weak`. Swift doesn't do this; it's cheap and catches the common case before it ships.
- **Debug leak report:** debug builds track live `ref struct`s and print any still alive at exit, with their allocation sites.
- **`unowned`:** a back-pointer with no weak-count bookkeeping, checked in debug builds.
- **Collector last:** an opt-in trial-deletion pass over `ref struct`s only (`--cycles`), built only if real programs still need it after the warning.

  Built (runtime/cycle.h). Decisions, and why:

  - *Zero cost without the flag.* The collector is appended to the runtime only under `--cycles`; the hooks elsewhere in the runtime are `#ifdef MXY_CYCLES`. Without the flag every program compiles to the same object code as before (checked on the benchmarks and 87 test programs, `-O0` and `-O2`).
  - *Header unchanged.* The 16-byte header has no free bits, and the debugger reads it. Per-object state (colour, buffered) is a word after the fields, and after the allocation site in debug builds, present only on types that can be in a cycle. A side table would cost a hash lookup on every buffered release.
  - *Candidates.* A type is one when it can reach itself through strong fields (one-way recursion counts: a `Node` with a `Node? next` can form a ring) or holds a closure or `dyn` value anywhere, since what those capture is out of sight. The descriptor gets a pointer to a `mxy_cyc` (field release and `Drop` apart); other types are never buffered.
  - *Children come from the share helpers.* Marking a value shared already walks every value shape (lists, maps, optionals, enums, value structs, closures, `dyn`). Under `--cycles` those helpers are generated even without threads, and a thread-local visitor turns marking into looking: `mxy_rc_mark` reports instead of marking, `mxy_obj_share` hands the object to the collector, weak and unowned fields are skipped. A container held more than once is not looked into (it may be held from outside); the root is kept for the next collection.
  - *When.* Never inside a release: between a release and the store after it a field can name an object it no longer counts. At a `ref struct` allocation once the buffer passes its limit (10,000, raised to the live objects the last collection walked), when `main` returns, when a pool task ends, and on `cycles::collect()`.
  - *Freeing.* Garbage is held, its internal counts restored, then every `Drop` runs with all fields intact, then every field is released, then memory is freed (or tombstoned for weak references). Weak loads of garbage return null from the moment it is found. A `Drop` that resurrects garbage panics.
  - *Threads.* Only unshared objects are candidates, buffers are thread-local, and a shared object counts as an outside reference. Shared cycles are not collected.

  Measured (release, M1 Max, load average 10 to 16): binary-trees 158 to 183 ms (+16%), list churn 102 to 125 ms (+23%), peak memory +42% and +29% (the extra word); a million two-node cycles 63 MB leaked without, 3.9 MB peak with.

## Order and checkpoints

1. Lean objects and iterative release. No language change, fixes the crash and halves `ref struct` memory.
2. Bench suite in CI with C baselines (`bench/`).
3. Thread-shared bit and non-atomic counts.
4. Ownership inference and reuse, after generics.
5. Checkpoint: allocation-heavy benchmarks within 1.5x of C malloc. If not, stop and rethink before gates.
6. Gates and escape checking.
7. Cycle warning, leak report, `unowned`.

## Risks

- **Escape checking misses a path.** A missed escape is a use-after-free. Mitigation: debug builds poison freed arenas and check every gate pointer on load; the whole test suite runs with that on.
- **Deep copies on escape are a hidden cost.** Mitigation: `moxy lint` reports every copy-out with its size class, and `--explain-gates` prints them.
- **The shared bit is set too eagerly.** Marking a large structure shared walks all of it. Mitigation: mark lazily, at the first retain from the other thread.
- **Compile time.** All analyses are per function and linear. The self-compile budget (under 100 ms) is checked in CI.
