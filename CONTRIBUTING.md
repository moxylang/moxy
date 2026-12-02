# Contributing to Moxy

Bug reports, test cases, docs fixes and patches are all welcome. This page says how to build the project, what a good change looks like, and what to do before you start something large.

## Build and test

You need a C compiler, `make`, and the goose submodule:

```sh
git clone --recursive https://github.com/wess/moxy.git
cd moxy
make                 # build/moxy, bootstrapped from bootstrap/moxy.c
make test            # the suite in tests/ plus the examples
make verify          # build/moxy must reproduce its own generated C
```

If you cloned without `--recursive`, run `git submodule update --init libs/goose`.

The compiler is written in Moxy and compiles itself. `make verify` is the check that matters most: if your change alters what the compiler generates for itself, it must reach a fixed point.

CI also runs these. Run them yourself before you send a change:

```sh
make sanitize && ./build/asan/moxy test --sanitize tests   # if you touched runtime/ or code generation
./build/moxy fmt --check tests examples std tools bench
make budget                                                # after make test: sizes, memory, threads, cache (needs bun)
```

A change that makes a budget in `bench/budget.json` worse on purpose updates it (`bun bench/budget.ts --update`) in the same commit and says why. If you touched the runtime's tasks, fibers, channels, actors or std/net, also run the soak workloads for a while: `make soak SOAKMIN=30` (bun again) should end with every series flat. How the soak judges, and how to run one for hours, is in [Architecture](docs/book/architecture.md#soak-tests).

If you touched the lexer, parser, checker or code generation, a few minutes of fuzzing is worth it (`make fuzz`; it needs bun and a clang with libFuzzer). [Fuzzing](docs/book/architecture.md#fuzzing) covers longer runs and turning a finding into a test.

[Compiler internals](docs/api/index.md) maps the source tree, and [Architecture](docs/book/architecture.md) explains the pipeline.

## Two rules about the compiler's own source

- Don't use a language feature in `src/` that the committed bootstrap doesn't know. `make` builds the compiler from `bootstrap/moxy.c` first, and an older bootstrap can't parse newer syntax. A new feature lands in the compiler first and is used in `src/` only after the bootstrap is refreshed.
- Don't edit `bootstrap/moxy.c` by hand. Maintainers refresh it with `make seed` after `make verify` passes. Leave it out of your change.

## Making a change

1. **Open an issue first for anything that changes syntax or semantics.** Those go through the [language change process](docs/proposals/README.md). Bug fixes, diagnostics, tests, docs and tooling don't need a proposal.
2. **Keep it small and focused.** One change per pull request. Don't mix a fix with a reformat.
3. **Add a test.** Every behavior has a test. See below.
4. **Keep generated C readable.** If a change makes the output harder to read, say why in the description.
5. **Don't promise what isn't tested.** Docs describe what exists and what a test covers.

### Tests

Tests live in `tests/`, one directory per area. A test is a `.mxy` file with a `main`, plus optional files next to it:

| Next to `name.mxy` | Meaning |
|---|---|
| nothing | passes if it exits 0 (use `assert`) |
| `name.out` | standard output must match exactly |
| `name.code` | expected exit code (for example `101` for a panic) |
| `name.err` | compilation must fail with each listed message |
| `name.warn` | compilation must succeed with each listed warning; an empty file means no warnings at all |
| `name.stderr` | standard error must contain each listed line (with `name.code`, checks a failed `assert` or a panic) |
| `name.fix` | `moxy fix` must print exactly this diff and these suggestions, and the fixed program must pass the same checks |

A test also fails if its program prints the debug leak report (ref objects still alive when `main` returns).

A small check of one function can instead be a `test "name" { ... }` block next to it, or a ```` ```moxy ```` example in its doc comment; `moxy test` runs both. See [Testing](docs/book/reference.md#testing).

A new diagnostic needs a failure test: `tests/fail/<name>.mxy` with the expected message in `<name>.err`. Run one test with `./build/moxy test tests/strings/split.mxy`.

### Style

- Source files are small and focused: one concern each. A module is a directory whose `index.mxy` declares its types and includes the rest.
- File and directory names are lowercase, with no spaces, dashes or underscores (language- or tool-mandated names such as `Makefile` excepted). Prefer `dir/{index,part}.mxy` to `dir-part.mxy`.
- Run `moxy fmt` on `.mxy` files you touch. CI checks it.
- Comments say why, not what.
- Commit messages are plain and descriptive: what changed and why, in the imperative. No issue-tracker boilerplate.

### Where things go

| Change | Start in |
|---|---|
| a builtin method | `src/sema/method.mxy`, `src/gen/call.mxy`, a `runtime/*.h` function if needed |
| a diagnostic | `diag_error` / `diag_hint` at the check, plus a `tests/fail` test |
| a standard library module | `std/<name>.mxy` |
| a runtime function | `runtime/*.h` as `MXY_FN` |
| the formatter | `src/fmt/` |
| docs | `docs/`; the site is built from it (`site/`) |

The longer version of this table is in [Adding things](docs/api/index.md#adding-things).

## Finding something to work on

[docs/starter.md](docs/starter.md) lists small, concrete tasks with the file and line to start from. The [roadmap](ROADMAP.md) shows what is planned; check with the maintainers before picking up a roadmap item, since several depend on each other.

## Reporting bugs

Include the `.mxy` file (smaller is better), the command you ran, what you expected, and what happened. For a miscompile, include the output of `moxy emit file.mxy` around the part that is wrong. For a crash in the compiler itself, say so, and give the output of `moxy --version`.

Security problems: email the maintainer rather than opening a public issue.

## License

By contributing you agree that your work is released under the [MIT license](LICENSE).
