# Packages

A Moxy package is a git repository with a `moxy.yaml`. You can depend on one by its URL, or by its name through the package index at [github.com/moxylang/packages](https://github.com/moxylang/packages), browsable at [packages.moxy.codes](https://packages.moxy.codes). This guide covers both sides: adding packages to a project, and publishing your own.

## Using packages

```sh
moxy search json                 # name, description and keywords containing every word
moxy add geom                    # the newest version
moxy add geom@0.2.0              # a given version (0.2.0, v0.2.0 or the exact tag)
moxy add https://github.com/user/geom --version v0.2.0   # straight from a repository
```

`moxy add <name>` looks the name up in the index, picks a version, and writes an ordinary git dependency into `moxy.yaml`:

```yaml
dependencies:
  geom:
    git: "https://github.com/user/geom"
    version: "v0.2.0"
```

The commit is pinned in `moxy.lock`. Building never contacts the index, so a project keeps building if the index is gone or a package is removed from it.

The index records the exact commit each version's tag pointed at when it was published. Before it changes `moxy.yaml`, `moxy add` asks the repository where the tag points now (`git ls-remote`) and refuses if it has moved, so the same name and version always give the same code.

Without a version, `moxy add` takes the newest version that isn't yanked and doesn't need a newer compiler than the one running. Asking for a yanked version is an error; projects that already depend on it keep building, since their `moxy.yaml` and `moxy.lock` don't go through the index.

The index is a shallow git clone cached in `~/.cache/moxy/index` and updated by each `search` and `add`. When the update fails, the cached copy is used with a warning. To use another index, set `MOXY_INDEX` to any URL `git clone` accepts, or `index:` under `build:` in `moxy.yaml`.

## Publishing a package

Publishing adds one file, `packages/<name>.yaml`, to the index through a pull request. Nothing is uploaded: the index only points at your repository.

1. Make the package a public git repository with a `moxy.yaml` like this:

   ```yaml
   project:
     name: "geom"
     version: "0.2.0"
     description: "2D geometry primitives"
     license: "MIT"
     type: "lib"
   ```

2. Commit, tag the version and push the tag:

   ```sh
   git tag v0.2.0
   git push origin main v0.2.0
   ```

3. Fork [moxylang/packages](https://github.com/moxylang/packages), clone your fork, and run `moxy publish` in the package's directory:

   ```sh
   moxy publish --index-dir ../packages --owner your-github-login --keywords geometry,math
   ```

   It checks the project, builds and tests the tagged commit in a fresh clone, and writes `packages/geom.yaml` into the index checkout, keeping the versions and owners already listed there. It prints the git commands for the next step and never pushes anything.

4. Commit the file on a branch, push it to your fork, and open a pull request. The index's CI checks the entry, that the tag exists and points at the listed commit, and that you are one of its owners.

For a new version later: bump `version` in `moxy.yaml`, tag, push, run `moxy publish --index-dir ../packages` again (owners and keywords carry over), and open another pull request.

### Packages with native code

C and Objective-C files listed under `sources` compile into every project that depends on the package. Its `cflags` and `ldflags` apply to those projects too, with relative `-I`, `-L` and `-F` paths and library files taken from the package's directory, so `-Lbuild/native -lmynative` finds the package's own `build/native`.

For a library `sources` can't build, such as a Rust static library, give a command under `build.prepare`:

```yaml
build:
  ldflags: "-Lbuild/native -lmynative -framework AppKit"
  prepare: "make native"
```

It runs in the package's directory before every build of a project that uses it (and before the package's own builds), with `MOXY` set to the compiler doing the build, so it must be quick when there is nothing to do. List any tools it needs, such as Cargo, in the package's README: users need them installed. `moxy publish` builds and tests the tagged commit, so `prepare` runs there first.

### What `moxy publish` checks

- `name` is 2 to 40 lowercase letters and digits, starting with a letter, and not one of the reserved names (`moxy`, `std`, `core`, `runtime`, `test`, `tests`, `packages`, `build`, `src`, `main`, `goose`, `examples`, `lib`, `index`).
- `version` is `MAJOR.MINOR.PATCH`, optionally with a `-prerelease`.
- `description` is set, and `license` is set explicitly (goose would otherwise assume MIT).
- The working tree is clean and a tag for the version exists: `v<version>`, `<version>`, or the one given with `--tag`.
- `origin` has a public https URL (`git@host:path` is rewritten to `https://host/path`).
- The tagged commit builds, and its tests pass if it has `tests/` (`--no-build` skips this).
- A version or tag the index already lists is not published again with a different commit.

| Option | |
|---|---|
| `--index-dir dir` | write into `dir/packages/<name>.yaml` instead of printing the entry |
| `--owner a,b` | GitHub logins allowed to change the entry; required for a new package, replaces the list otherwise |
| `--keywords a,b` | up to 8 search keywords; replaces the list |
| `--tag t` | publish this tag instead of `v<version>` |
| `--moxy 0.5.0` | the oldest compiler the version builds with |
| `--no-build` | skip the build and tests |
| `--check file...` | validate entries (files or directories), as the index's CI does, offline |

### The entry

```yaml
name: "geom"
description: "2D geometry primitives"
repository: "https://github.com/user/geom"
license: "MIT"
keywords:
  - "geometry"
  - "math"
owners:
  - "user"
versions:
  - version: "0.2.0"
    tag: "v0.2.0"
    commit: "9b7e44c2d1f0e8a7b6c5d4e3f2a1b0c9d8e7f6a5"
    moxy: "0.5.0"
  - version: "0.1.0"
    tag: "v0.1.0"
    commit: "3f2c0a1d9e8b7c6a5f4e3d2c1b0a9f8e7d6c5b4a"
    yanked: true
```

The full schema, with every rule CI enforces, is [docs/schema.md](https://github.com/moxylang/packages/blob/main/docs/schema.md) in the index repository. `moxy publish --check` applies the same rules.

### Yanking

A version with a bug or a security problem can be yanked: set `yanked: true` on it in a pull request. `moxy add` stops choosing it, and the package's page marks it. Existing projects aren't affected. Versions are never removed and a published tag never changes commit; publish a new version instead.

### Ownership

`owners` lists the GitHub logins that may change an entry. CI compares the author of a pull request with the owners in the entry as it is on `main`; a pull request that adds or changes an owner must come from an existing one. Disputes, abandoned packages and transfers go through an issue on the index repository.
