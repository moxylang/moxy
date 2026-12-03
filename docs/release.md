# Releasing Moxy

The checklist for a release, run on a release candidate: the commit that will be released, with nothing else merged while it runs. It was written for 0.5.0, the first stable release after the feature freeze; every later release follows it too. Tick each item on the candidate itself, and when something fails, fix it, make a new candidate and start the list again from the item that failed.

## How a release happens

A release is cut by a change to `VERSION` reaching `main`: `.github/workflows/release.yml` runs on every push to `main` that touches `VERSION`, and nothing else starts it. It:

1. builds `moxy` and `moxylsp` for linux-amd64 (and runs the tests and the language server test), linux-arm64 (cross-built), linux-amd64-static (musl, with the language server smoke test, `tools/moxylsp/tests/smoke.mxys`), darwin-amd64 (cross-built on the arm64 runner) and darwin-arm64 (the tests again), each as `moxy-<version>-<target>.tar.gz`;
2. packages the Linux builds as `.deb` (amd64 and arm64), `.rpm` and an Arch `PKGBUILD`, and writes `install.sh`;
3. creates the GitHub release `v<version>` with generated notes, every archive and package, `install.sh` and `checksums.txt`;
4. commits the new `url` and `sha256` of the source tarball into `Formula/moxy.rb` on `main` ("Update Homebrew formula to v<version>").

There is no Windows archive; Windows users build from source (CI builds and tests it on every push). So `VERSION` is bumped last, after every other item below, and only on `main`.

## 1. The candidate

- [ ] Everything for the release is merged into the branch the release comes from (`roadmap`), and CI is green on its last commit.
- [ ] `ROADMAP.md`: the release's phase is done, or what isn't is moved to a later phase with a line saying why. Items still `[~]` say what is open.
- [ ] No other work merges until the release is out. A fix found by this list goes in as its own commit, and the list restarts at the item that found it.

## 2. Changes and breaking changes

- [ ] `docs/changes.md`: `## Unreleased` becomes `## <version>` (for 0.5.0, `## 0.5.0`). Every user-visible change since the last release has a line; internal refactors don't.
- [ ] Its `### Upgrading` section lists every change that can stop a program from compiling or make it behave differently, with what to do about it. Check it against the rest of the section: every new error code, every warning that became an error, every changed return type (0.5.0: `readln()` returning `string?`; W0204, W0205, W0207 and W0209 becoming E0910, E0911, E0530 and E0651).
- [ ] Each of those breaking changes is tried on the programs outside this repository that people run: [Moxy UI](https://github.com/moxylang/ui) and the kitchensink app (see 8). What breaks there is fixed there, or listed in Upgrading as a known case.
- [ ] Warnings that announced "an error from <version>" are errors now: `git grep -n "from <version>"` over `src/` and `docs/` finds nothing.

## 3. The version

`VERSION` is the only place the version is written by hand for the build: `scripts/genembed.sh` puts it into `src/embed/data.mxy` (`MOXY_VERSION_STR`, which `moxy --version`, the playground and the cache keys use), and the site reads it from `VERSION`. The other places that name the current version:

| Where | What changes | How |
|---|---|---|
| `VERSION` | `0.4.0` -> `0.5.0` | by hand, last (it starts the release) |
| `src/embed/data.mxy` | `MOXY_VERSION_STR` | `make` (or `sh scripts/genembed.sh`) after `VERSION` changes |
| `bootstrap/moxy.c` | the seed's own `MOXY_VERSION_STR` | `make seed`, after the bump (see 4) |
| `docs/stability.md` | "Moxy is at 0.4.0" | by hand |
| `bench/commentary.md` | "These numbers are for 0.4.0" | by hand, with the new benchmark page (see 6) |
| `docs/changes.md` | the `## Unreleased` heading | by hand (see 2) |
| `Formula/moxy.rb` | the tarball `url` and `sha256` | by the release workflow; don't edit by hand |
| `Formula/moxy.rb` | the `goose` resource (`url` and `sha256`) | by hand, only when `libs/goose` moved since the last release: the pinned commit must be `git submodule status libs/goose`'s |
| `tools/asdf` | nothing: it lists the GitHub releases | check it after the release (see 9) |

- [ ] The bump is one commit: `VERSION`, `src/embed/data.mxy`, `bootstrap/moxy.c`, `docs/stability.md`, and the `docs/changes.md` heading.
- [ ] `git grep -n "<old version>"` finds only history: `docs/changes.md`'s older sections, `ROADMAP.md`'s record and `docs/benchmarks.md` until it is regenerated.

## 4. The seed

- [ ] After the last change to `src/` and the version bump: `make seed`, then commit `bootstrap/moxy.c`. A seed built before the bump prints the old version from a fresh checkout's stage 0.
- [ ] From a clean tree, the bootstrap path works: `make clean && make && make verify` (stage 0 from the seed, stage 1, then `build/moxy` reproducing its own C and the runtime headers being what `runtime/*.mxy` generate).

## 5. Gates on the candidate

Locally, from the repository root, all of them passing:

- [ ] `make`, `make test`, `make verify`
- [ ] `./build/moxy fmt --check src tests examples std tools bench site runtime scripts`
- [ ] `make -C tools/moxylsp test`
- [ ] `make budget`, measured on a fresh cache after a test run: `C=$(mktemp -d); MOXY_CACHE=$C make test budget; rm -rf $C`. The budget is what one compiler leaves after the suite; a shared `~/.cache/moxy` also holds other compiler builds' headers and other projects' scripts (a site generator that embeds its assets is over 10 MB), so measuring it there says nothing about Moxy
- [ ] `./build/moxy bench/run.mxys --check`
- [ ] `make fuzz` (a minute per part), and no crash in `build/fuzz/findings`
- [ ] `make playground-test` and `make site site-check` (the wasm build emits what `build/moxy` emits; every link of the site resolves)

In CI (`.github/workflows/ci.yml`), every job green on the candidate's commit, none skipped or cancelled:

- [ ] `test` on Linux and macOS (suite, std, scripts, diagnostics, `-Wall -Wextra` C, examples, language server, formatting, budgets)
- [ ] `winseed` and `windows`: the Windows build from C generated on Linux, `make verify` and `make test` under MSYS2, and the Windows matrix cell (gcc `-O2`)
- [ ] `cross`: every test built for musl (and run), Windows and arm64 Linux with `zig cc`
- [ ] the sanitizer matrix, every cell: `matrix` (ubuntu x86_64 and arm64, gcc and clang, under none, address, undefined and thread), `matrixmac` (Apple clang, the same four) and `matrixzig` (none and undefined). `moxy scripts/matrix.mxys` runs the same cells locally; a failed job's artifact holds each failed test's output under `logs/`
- [ ] `sanitize`: the compiler under ASan and UBSan running the suite with `--sanitize`
- [ ] `fuzz`, and `bench` (the regression check against `bench/baseline.json`)
- [ ] `.github/workflows/site.yml`: the site builds and its links check

## 6. Benchmarks from a quiet machine

Every release publishes `docs/benchmarks.md`, measured on an idle machine. 0.4.0's page was taken at a load average of 4.6 to 6.6 and says so; a release's page must not.

- [ ] Make the machine quiet: no other builds, test runs, agents, VMs, indexing (Spotlight, Time Machine) or browsers with busy tabs. A laptop is on power, not in Low Power Mode (`pmset -g | grep lowpowermode` shows 0) and not throttled (`pmset -g therm` reports no CPU limit); on Linux the CPU governor is `performance` (`cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor`).
- [ ] Check it is idle: `uptime` (or `cat /proc/loadavg`) shows a one-minute load average under 1.0, and stays there for a few minutes. `top -o cpu` (macOS) or `top` (Linux) shows nothing else above a few percent.
- [ ] Run `./build/moxy bench/run.mxys --langs moxy,c,rust,zig --runs 21 --page`. `--page` refuses to start above a load of 1.0 (`--max-load` changes the limit; don't raise it for a release), and the page records the load when the run ended. That number is under 2 (the benchmarks themselves add one); if not, something else ran, and the run is repeated.
- [ ] Update `bench/commentary.md` for the new numbers and the new version ("These numbers are for 0.5.0", what got faster or slower and why), then `./build/moxy bench/run.mxys --render`.
- [ ] Commit `docs/benchmarks.md` and `bench/commentary.md`. Record new ratios in `bench/baseline.json` (`--update`) only when the release made something faster or accepted a slowdown, and say which in the commit.

## 7. Soak run

- [ ] `make soak SOAKMIN=240` on macOS and on Linux, the candidate's `build/moxy`: four hours of every workload (std/http server, actors, channels), and the soak passes (memory, descriptors, threads and task stacks flat after the warm-up). Note the platform, duration and the memory range of each workload in `ROADMAP.md`'s soak item.
- [ ] A soak that fails blocks the release until it is understood: a leak is fixed; an allocator effect (as the macOS resident memory creep was) is shown with the footprint and live bytes, and written down.

## 8. Compatibility outside this repository

- [ ] [Moxy UI](https://github.com/moxylang/ui) builds and passes its tests with the candidate's `build/moxy` (`make test` there, or `moxy test`), with no new warnings. 0.5.0: its `tests/fixtures/webpaint.mxy` has one E0910 (`texture_probe`) and two E0651 (`GrayscaleTextRendering`, `SubpixelTextRendering`), warnings in 0.4.
- [ ] The kitchensink app builds and runs against UI and the candidate. 0.5.0: 20 E0910 in its `src/` (`language.mxy`, `counter.mxy`, `model.mxy`, `motion.mxy`, `pathdemo.mxy`, `displays.mxy`, `main.mxy`, `exercise.mxy`), each a non-optional `ref struct` global, field or parameter left null; each needs `?` and its uses a check.
- [ ] [moxylang/editors](https://github.com/moxylang/editors): the VS Code extension, Neovim, Zed, Helix, Emacs and Sublime configurations start the new `moxylsp`, get diagnostics (now errors where 0.4 had warnings), hover, go to definition and the quick fixes; `.mxys` files are recognized. If the language server's protocol or capabilities changed, release the editors repository too.
- [ ] Packages published with `moxy publish` to the package index still resolve and build (`moxy add`, `moxy build` in a new project).

## 9. Cut the release

- [ ] Merge the candidate into `main`, then push the version bump (section 3) to `main`. The release workflow starts.
- [ ] Every job of `release.yml` succeeds: the five builds, `.deb`, `.rpm`, `PKGBUILD`, `install.sh`, the release and the Homebrew update.
- [ ] The release `v<version>` lists all of: five `.tar.gz` archives (each holding `moxy` and `moxylsp`), two `.deb`, one `.rpm`, `PKGBUILD`, `install.sh` and `checksums.txt`, and `sha256sum -c checksums.txt` passes on a download of them. Replace the generated notes with the version's section of `docs/changes.md`, Upgrading first.
- [ ] Homebrew: `main` has the "Update Homebrew formula to v<version>" commit, and the formula builds from it on macOS (`brew install --build-from-source ./Formula/moxy.rb`, then `brew test moxy`: a program runs and `moxylsp` answers `initialize`). `moxy --version` prints the new version.
- [ ] Packages: on a clean Debian or Ubuntu, Fedora and Arch (containers are enough), the package installs, `moxy --version` prints the new version, `moxylsp` is on `PATH`, and `moxy run` of a hello world works.
- [ ] `install.sh`: `curl -fsSL https://github.com/moxylang/moxy/releases/latest/download/install.sh | sh` on a machine without Moxy installs both binaries.
- [ ] asdf: `asdf plugin add moxy <repository>/tools/asdf` (or an update of it), then `asdf list all moxy` shows the version and `asdf install moxy <version>` works.

## 10. The site

- [ ] Redeploy moxy.codes from `main` after the release: from the devops repository, `bun run scripts/gohan.ts moxysite` runs `make site` in a checkout of `main` and rsyncs `site/dist` to gohan (`site/README.md`, Deploying).
- [ ] The live site shows the new version, the new `docs/changes.md` section, the new benchmark page, and the error pages for the new codes; the playground compiles a hello world and its version matches.

## 11. After

- [ ] `ROADMAP.md`: the release's items are marked, its record line says when it shipped and with which CI runs, and the phase after it starts (for 0.5.0: the freeze lifts).
- [ ] `docs/changes.md` has a new empty `## Unreleased` section at the top.
