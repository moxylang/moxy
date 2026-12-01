// The benchmark list. Each entry says how to build and run the Moxy and C sides.
// Paths are relative to the repository root.

export type Side = {
  build: string[] | null; // null: nothing to build
  run: string[];
};

export type Bench = {
  name: string;
  moxy: Side;
  c: Side;
  rust?: Side;
  zig?: Side;
  compare: boolean; // every side must print the same thing
};

export type Lang = "moxy" | "c" | "rust" | "zig";
export const langs: Lang[] = ["moxy", "c", "rust", "zig"];

const out = (name: string, side: Lang) => `build/bench/${name}/${side}`;

// Zig 0.14 cannot link libc against a macOS newer than the ones it ships stubs
// for (26 and 27 fail with undefined _free, _sigaction, ...). Pinning the target
// OS to 15 uses its bundled stubs; the code generated is the same.
const zigTarget = process.platform === "darwin"
  ? ["-target", `${process.arch === "arm64" ? "aarch64" : "x86_64"}-macos.15.0`]
  : [];

const program = (name: string): Bench => ({
  name,
  compare: true,
  moxy: {
    build: ["./build/moxy", "build", `bench/${name}/main.mxy`, "-o", out(name, "moxy"), "--release"],
    run: [out(name, "moxy")],
  },
  c: {
    build: ["cc", "-O2", "-std=c11", `bench/${name}/main.c`, "-o", out(name, "c"), "-lm"],
    run: [out(name, "c")],
  },
  rust: {
    build: ["rustc", "-C", "opt-level=3", `bench/${name}/main.rs`, "-o", out(name, "rust")],
    run: [out(name, "rust")],
  },
  zig: {
    build: [
      "zig", "build-exe", "-O", "ReleaseFast", "-lc", ...zigTarget, `bench/${name}/main.zig`,
      `-femit-bin=${out(name, "zig")}`,
    ],
    run: [out(name, "zig")],
  },
});

// A gate variant runs the same program with its per-iteration work inside
// `gate { }` (bench/<name>/gate.mxy) against C with a bump arena reset per
// iteration instead of malloc and free (bench/<name>/arena.c): the ceiling
// the gate is measured against. Moxy and C only.
const gated = (name: string): Bench => {
  const id = `${name}gate`;
  return {
    name: id,
    compare: true,
    moxy: {
      build: ["./build/moxy", "build", `bench/${name}/gate.mxy`, "-o", out(id, "moxy"), "--release"],
      run: [out(id, "moxy")],
    },
    c: {
      build: ["cc", "-O2", "-std=c11", `bench/${name}/arena.c`, "-o", out(id, "c"), "-lm"],
      run: [out(id, "c")],
    },
  };
};

// selfcompile times the compiler on its own source. There is no C version of the
// compiler, so the baseline is a lexer-only pass over src/ in C: the ratio then
// moves when the compiler changes, not when the machine does.
const selfcompile: Bench = {
  name: "selfcompile",
  compare: false,
  moxy: { build: null, run: ["./build/moxy", "emit", "src/main.mxy"] },
  c: {
    build: ["cc", "-O2", "-std=c11", "bench/selfcompile/main.c", "-o", out("selfcompile", "c")],
    run: [out("selfcompile", "c")],
  },
};

export const suite: Bench[] = [
  program("binarytrees"),
  program("nbody"),
  program("wordcount"),
  program("jsonroundtrip"),
  program("listchurn"),
  gated("binarytrees"),
  gated("jsonroundtrip"),
  selfcompile,
];
