The machine was not idle for this run (load averages between 4.6 and 6.6 on 10 cores, against 13 to 17.5 for the previous page), so absolute times carry some noise and the ratios between languages are the useful part.

These numbers are for 0.4.0. Against the 0.3.1-era page, wordcount went from 2.43x C to 1.16x and jsonroundtrip from 1.90x to 1.22x: number formatting no longer goes through `printf`, string building concatenates in one allocation, `split` and map upsert stopped copying. The other three moved within the noise.

**Where Moxy loses.** Moxy is slower than C on every benchmark here, and slower than Rust and Zig on most. The summary is "within about 1.2x of C on allocation and string work, about 1.4x on tight loops over lists".

- **nbody (1.37x C).** No allocation in the loop; the cost left is the language's. Moxy list indexing is bounds-checked and the program keeps its bodies in a global list, so every field access goes through the list, where C, Rust and Zig use a fixed array of structs the optimizer keeps in registers. Rust and Zig finishing ahead of C is a compiler effect on this loop, not a different algorithm; I did not isolate which optimization.
- **listchurn (1.41x C).** One 16 byte header and a count per node. Rust (1.12x) and Zig (1.31x) are closer to C. Peak memory is within 11% of C.
- **wordcount memory (4.6x C).** Time is close now, memory is not: every word is still its own heap string with a header, where C, Rust and Zig borrow slices of one buffer. A borrowed string view is the fix.
- **Gates.** A gate is slower than C's hand-written bump arena: 1.60x on binarytrees and 2.17x on jsonroundtrip, with 1.8x and 2.5x the memory. Inside a gate the counts still run (only the per-object free and the drop walk are skipped), stores are checked so nothing in the gate escapes, and in jsonroundtrip every output piece is copied out to the heap. C does none of that. The gate rows are against C's arena code, not against plain Moxy: the plain binarytrees (152 ms) is slower than the gate version (49 ms).

**Where Moxy is close.**

- **binarytrees (1.17x C, Rust 1.15x, Zig 1.40x).** Allocation heavy; the 16 byte header keeps peak memory at 1.7x C (9.8 MB against 5.8 MB).
- **wordcount and jsonroundtrip time (1.16x and 1.22x).** Rust and Zig are well ahead of C on both (0.36x to 0.76x): better hash maps and borrowed strings, and for jsonroundtrip Zig's arena per tree.
- **Peak memory** is within 11% of C on nbody and listchurn.

**What this page does not measure.** Compile time (Moxy's `--release` build is Moxy to C to `cc`, so it costs more than `cc` alone), binary size (see `make budget`), and anything multi-threaded. The Zig times are for `-O ReleaseFast`, which removes safety checks; Rust's `opt-level=3` keeps bounds checks on, and Moxy list and string indexing are bounds-checked (its `--release` build drops the debug integer overflow checks). Those are the defaults a user gets, not a like-for-like safety level.

**The regression gate.** CI compares Moxy to C only (`bench/baseline.json`, 5% limit). Rust and Zig are for this page and are not gated.
