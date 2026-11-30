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
  compare: boolean; // both sides must print the same thing
};

const out = (name: string, side: "moxy" | "c") => `build/bench/${name}/${side}`;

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
});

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
  selfcompile,
];
