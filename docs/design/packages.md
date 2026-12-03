# Package index

Status: implemented (Phase 7). The index is [github.com/moxylang/packages](https://github.com/moxylang/packages), browsable at packages.moxy.codes. How to use it and publish to it: [docs/guide/packages.md](../guide/packages.md). The entry schema: [docs/schema.md](https://github.com/moxylang/packages/blob/main/docs/schema.md) in that repository.

## Goals

Names instead of URLs, and discovery, on top of the git dependencies goose already provides. No registry server, no accounts, no uploads: a package stays in its own git repository and the index only points at it.

## Decisions

**A git repository of files.** One YAML file per package, `packages/<name>.yaml`. Adding a package or a version is a pull request, so review and CI are the trust model, git history is the audit log, and the whole index is one shallow clone for the client. Directories are not sharded: git and GitHub handle a few thousand files in one directory well, and a client looks a name up by path, so sharding later means a client change; revisit at around ten thousand packages.

**YAML, read with libyaml.** `moxy.yaml` is YAML and goose already links libyaml, so the entries match the manifest and the client needs no second parser. The client reads entries leniently (unknown keys are skipped, so older clients read newer entries); `moxy publish --check` and the index's CI read them strictly. `moxy publish` writes one canonical form: every string double-quoted, versions newest first.

**Tags and commits.** Each version records its tag and the full commit the tag pointed at when published. `moxy add` checks the tag with `git ls-remote` before it writes `moxy.yaml`, and checks `moxy.lock` after the fetch, so a moved tag is an error instead of different code. A published version's tag and commit never change; versions are never removed, only yanked.

**Owners are GitHub logins.** The pull request author must be listed in the entry on `main` to change it, and in the new entry to create it. This needs no accounts or keys, and the index's maintainers settle disputes by hand.

**Names.** Lowercase letters and digits only, 2 to 40 characters, starting with a letter: a package name becomes a directory under `packages/` and a dependency key in `moxy.yaml`, and one spelling per name avoids `foo-bar` and `foo_bar` being different packages. A few names that would read as part of Moxy are reserved.

**Values reach a shell.** goose runs `git clone` through the shell with single-quoted arguments, so the schema limits repositories to `https://` URLs and tags to a safe character set, and `moxy add` refuses an entry outside them whichever index it came from.

## Commands

- `moxy search [words]` updates the cached clone (`~/.cache/moxy/index`, or a hashed sibling for another URL) and prints packages whose name, description or keywords contain every word, case-insensitively, name matches first, with each one's newest version that isn't yanked.
- `moxy add <name>[@version]` (or `--version`) applies when the argument has no `/`, `:` or `\`. It resolves the name, checks the tag, and runs the normal `moxy add <url> --name <name> --version <tag>`.
- `moxy publish` validates the project, builds and tests the tagged commit in a temporary clone, and prints the entry or writes it into a checkout of the index with `--index-dir`. It never pushes.
- `moxy publish --check <file|dir>...` applies the schema rules offline.

Location of the index, in order: `MOXY_INDEX`, `index:` under `build:` in `moxy.yaml`, then `https://github.com/moxylang/packages`.

## Not covered

Signing, a namespace per user or organization, and building every published version in CI. The index's CI checks that the tag still points at the listed commit when an entry changes, not continuously.
