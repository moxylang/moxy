#!/bin/sh
# Package index tests against a local git index; nothing touches the network.
# usage: sh tests/packages/run.sh [path/to/moxy]
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
MOXY=${1:-$ROOT/build/moxy}
case $MOXY in /*) ;; *) MOXY=$PWD/$MOXY ;; esac

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export XDG_CACHE_HOME="$T/cache"
unset MOXY_CACHE # it would win over XDG_CACHE_HOME
export GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@t GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@t

unset XDG_CONFIG_HOME
unset MOXY_INDEX

fails=0
ok() { printf '  ok   %s\n' "$1"; }
bad() { printf '  FAIL %s\n' "$1"; fails=$((fails + 1)); }
expect() { # name, haystack, needle
    case $2 in *"$3"*) ok "$1" ;; *) bad "$1: wanted '$3' in:"; printf '%s\n' "$2" ;; esac
}
refuse() { # name, haystack, needle
    case $2 in *"$3"*) bad "$1: unexpected '$3'" ;; *) ok "$1" ;; esac
}

# a library repository with two tagged versions
LIB="$T/geom"
mkdir -p "$LIB/src"
cd "$LIB"
git init -q .
cat > moxy.yaml <<'Y'
project:
  name: "geom"
  version: "0.1.0"
  description: "2D geometry \"primitives\""
  license: "MIT"
  type: "lib"
Y
printf 'int geom_one(void) { return 1; }\n' > src/lib.mxy
git add -A && git commit -q -m one && git tag v0.1.0
C1=$(git rev-parse HEAD)
printf 'int geom_two(void) { return 2; }\n' >> src/lib.mxy
sed -i.bak 's/0.1.0/0.2.0/' moxy.yaml && rm moxy.yaml.bak
git add -A && git commit -q -m two && git tag -a v0.2.0 -m two
C2=$(git rev-parse HEAD)
git remote add origin "git@example.com:user/geom.git"

# ---- publish
echo "publish"
OUT=$("$MOXY" publish --owner wess,Other --keywords "geometry, math" 2>"$T/err"); RC=$?
[ $RC -eq 0 ] && ok "publish exits 0" || { bad "publish exits 0 (rc=$RC)"; cat "$T/err"; }
expect "entry names the package" "$OUT" 'name: "geom"'
expect "entry escapes the description" "$OUT" 'description: "2D geometry \"primitives\""'
expect "entry rewrites the ssh remote" "$OUT" 'repository: "https://example.com/user/geom"'
expect "entry lists the version" "$OUT" 'version: "0.2.0"'
expect "entry lists the tag" "$OUT" 'tag: "v0.2.0"'
expect "entry lists the tagged commit" "$OUT" "commit: \"$C2\""
expect "entry has keywords" "$OUT" '  - "math"'
expect "entry has owners" "$OUT" '  - "Other"'
refuse "entry lists only the current version" "$OUT" "v0.1.0"
refuse "build output stays off stdout" "$OUT" "Building"
expect "the tagged commit is built" "$(cat "$T/err")" "Building the tagged commit"
[ -z "$(git status --porcelain)" ] && ok "the build leaves the tree clean" || bad "the build leaves the tree clean"
printf '%s' "$OUT" > "$T/geom.yaml"
OUT=$("$MOXY" publish --check "$T/geom.yaml" 2>&1); RC=$?
[ $RC -eq 0 ] && ok "the printed entry passes --check" || bad "the printed entry passes --check: $OUT"

echo "publish refusals"
OUT=$("$MOXY" publish --no-build 2>&1); RC=$?
[ $RC -ne 0 ] && ok "a new package needs an owner" || bad "a new package needs an owner"
expect "owner message" "$OUT" "needs --owner"
echo dirty > dirty.txt
OUT=$("$MOXY" publish --owner wess 2>&1); RC=$?
[ $RC -ne 0 ] && ok "dirty tree refused" || bad "dirty tree refused"
expect "dirty tree message" "$OUT" "not clean"
rm dirty.txt
git tag -d v0.2.0 >/dev/null
OUT=$("$MOXY" publish --owner wess 2>&1); RC=$?
[ $RC -ne 0 ] && ok "missing tag refused" || bad "missing tag refused"
expect "missing tag message" "$OUT" "no git tag for version 0.2.0"
git tag -a v0.2.0 -m two "$C2"
git remote set-url origin "$LIB"
OUT=$("$MOXY" publish --owner wess --no-build 2>&1); RC=$?
[ $RC -ne 0 ] && ok "a local origin refused" || bad "a local origin refused"
expect "https message" "$OUT" "no public https URL"
git remote set-url origin "https://example.com/user/geom.git"
printf 'project:\n  name: "Geom"\n  version: "0.2"\n' > moxy.yaml
git commit -q -am bad
OUT=$("$MOXY" publish --owner wess 2>&1); RC=$?
[ $RC -ne 0 ] && ok "incomplete metadata refused" || bad "incomplete metadata refused"
expect "name rule" "$OUT" "project.name must be"
expect "version rule" "$OUT" "project.version must be"
expect "description rule" "$OUT" "project.description is missing"
expect "license rule" "$OUT" "project.license is missing"
git reset -q --hard HEAD~1
# a tag whose tests fail is refused
git checkout -q "$C2"
mkdir -p tests && printf 'test "broken" { assert(1 == 2); }\n' > tests/broken.mxy
git add -A && git commit -q -m broken && git tag v0.2.0-rc.1
sed -i.bak 's/0.2.0/0.2.0-rc.1/' moxy.yaml && rm moxy.yaml.bak && git commit -q -am rc && git tag -f v0.2.0-rc.1 >/dev/null
OUT=$("$MOXY" publish --owner wess 2>&1); RC=$?
[ $RC -ne 0 ] && ok "failing tests refused" || bad "failing tests refused"
expect "failing tests message" "$OUT" "its tests fail"
OUT=$("$MOXY" publish --owner wess --no-build 2>&1); RC=$?
[ $RC -eq 0 ] && ok "--no-build skips the build" || bad "--no-build skips the build: $OUT"
git checkout -q main 2>/dev/null || git checkout -q master 2>/dev/null
git tag -d v0.2.0-rc.1 >/dev/null

# ---- index repository
IDX="$T/index"
mkdir -p "$IDX/packages"
cd "$IDX"
git init -q .
# hand-written YAML: plain scalars, a flow list, a comment
cat > packages/stats.yaml <<Y
# descriptive statistics
name: stats
description: Descriptive statistics
repository: $LIB
license: MIT
keywords: [math, numbers]
owners: [wess]
versions:
  - version: 1.0.0
    tag: v0.1.0
    commit: $C1
Y
git add -A && git commit -q -m init
cd "$LIB"

echo "publish --index-dir"
OUT=$("$MOXY" publish --index-dir "$IDX" --owner wess --keywords geometry,math --no-build 2>&1); RC=$?
[ $RC -eq 0 ] && ok "writes into the index" || bad "writes into the index: $OUT"
[ -f "$IDX/packages/geom.yaml" ] && ok "entry file exists" || bad "entry file exists"
expect "pull request instructions" "$OUT" "open a pull request"
expect "nothing pushed" "$OUT" "nothing has been pushed"
cp "$IDX/packages/geom.yaml" "$T/before.yaml"
OUT=$("$MOXY" publish --index-dir "$IDX" --no-build 2>&1); RC=$?
[ $RC -eq 0 ] && ok "republish is idempotent and keeps the owners" || bad "republish is idempotent: $OUT"
cmp -s "$T/before.yaml" "$IDX/packages/geom.yaml" && ok "republish leaves the file unchanged" || bad "republish leaves the file unchanged"
# a moved tag is refused
git tag -d v0.2.0 >/dev/null
git tag v0.2.0 "$C1"
OUT=$("$MOXY" publish --index-dir "$IDX" --tag v0.2.0 --no-build 2>&1); RC=$?
[ $RC -ne 0 ] && ok "moved tag refused" || bad "moved tag refused"
expect "moved tag message" "$OUT" "cannot move"
git tag -d v0.2.0 >/dev/null
git tag -a v0.2.0 -m two "$C2"
# the older version, by its tag and with its own manifest
git checkout -q v0.1.0
OUT=$("$MOXY" publish --index-dir "$IDX" --moxy 0.1.0 2>&1); RC=$?
[ $RC -eq 0 ] && ok "second version publishes" || bad "second version publishes: $OUT"
git checkout -q main 2>/dev/null || git checkout -q master 2>/dev/null
ENTRY=$(cat "$IDX/packages/geom.yaml")
expect "both versions listed" "$ENTRY" 'version: "0.1.0"'
expect "minimum moxy recorded" "$ENTRY" 'moxy: "0.1.0"'
case $ENTRY in *'"0.2.0"'*'"0.1.0"'*) ok "newest first" ;; *) bad "newest first" ;; esac
OUT=$("$MOXY" publish --check "$IDX/packages/geom.yaml" 2>&1); RC=$?
[ $RC -eq 0 ] && ok "merged entry passes --check" || bad "merged entry passes --check: $OUT"
(cd "$IDX" && git add -A && git commit -q -m geom)

# ---- publish --check
echo "publish --check"
mkdir -p "$T/bad"
cat > "$T/bad/Bad.yaml" <<'Y'
name: Bad
description: ""
repository: git@github.com:x/y
license: "MIT; rm -rf"
owners: []
extra: 1
versions:
  - version: 2.0.0
    tag: "--upload-pack=x"
    commit: abc
  - version: 3.0.0
    tag: v3.0.0
    commit: 0000000000000000000000000000000000000000
Y
printf 'name: [\n' > "$T/bad/broken.yaml"
printf 'name: other\n' > "$T/bad/renamed.yaml"
OUT=$("$MOXY" publish --check "$T/bad" 2>&1); RC=$?
[ $RC -ne 0 ] && ok "bad entries fail" || bad "bad entries fail"
expect "yaml errors name the line" "$OUT" "broken.yaml: not valid YAML: line 2"
expect "unknown keys" "$OUT" "unknown key 'extra'"
expect "name rule" "$OUT" "name 'Bad' must be"
expect "file must match the name" "$OUT" "the file is renamed.yaml, but the name says other.yaml"
expect "description" "$OUT" "description is missing"
expect "https repository" "$OUT" "must be an https URL"
expect "license characters" "$OUT" "license 'MIT; rm -rf'"
expect "owners required" "$OUT" "owners must list"
expect "tag characters" "$OUT" "tag '--upload-pack=x'"
expect "full sha" "$OUT" "commit 'abc'"
expect "order" "$OUT" "newest first"
expect "count" "$OUT" "3 of 3 entries failed"
OUT=$("$MOXY" publish --check "$IDX/packages" 2>&1); RC=$?
[ $RC -ne 0 ] && ok "a local repository is not a valid public entry" || bad "a local repository is not a valid public entry"
mkdir -p "$T/order"
cat > "$T/order/rc.yaml" <<'Y'
name: rc
description: semver order
repository: https://example.com/u/rc
license: MIT
owners: [u]
versions:
  - {version: 1.0.0, tag: v1.0.0, commit: "1111111111111111111111111111111111111111"}
  - {version: 1.0.0-rc.10, tag: v1.0.0-rc.10, commit: "2222222222222222222222222222222222222222"}
  - {version: 1.0.0-rc.9, tag: v1.0.0-rc.9, commit: "3333333333333333333333333333333333333333"}
  - {version: 1.0.0-beta, tag: v1.0.0-beta, commit: "4444444444444444444444444444444444444444"}
  - {version: 1.0.0-2, tag: v1.0.0-2, commit: "5555555555555555555555555555555555555555"}
Y
OUT=$("$MOXY" publish --check "$T/order/rc.yaml" 2>&1); RC=$?
[ $RC -eq 0 ] && ok "prereleases in semver order" || bad "prereleases in semver order: $OUT"

# ---- search
echo "search"
export MOXY_INDEX="$IDX"
cd "$T"
OUT=$("$MOXY" search 2>"$T/err"); RC=$?
[ $RC -eq 0 ] && ok "search exits 0" || bad "search exits 0"
expect "lists geom with its latest version" "$OUT" "geom"
expect "latest is 0.2.0" "$OUT" "0.2.0"
expect "lists stats" "$OUT" "stats"
[ -d "$XDG_CACHE_HOME/moxy" ] && ok "cache created" || bad "cache created"
OUT=$("$MOXY" search statistics 2>&1)
expect "matches the description" "$OUT" "stats"
refuse "filters others out" "$OUT" "geom"
OUT=$("$MOXY" search NUMBERS 2>&1)
expect "matches keywords, case-insensitively" "$OUT" "stats"
OUT=$("$MOXY" search math 2>&1)
expect "keyword shared by both" "$OUT" "geom"
OUT=$("$MOXY" search math geometry 2>&1)
refuse "every word must match" "$OUT" "stats"
OUT=$("$MOXY" search nothingmatchesthis 2>&1)
expect "no match message" "$OUT" "no packages match"
# the cache follows the index
cd "$IDX"
printf 'name: tools\ndescription: Small helpers\nrepository: x\nlicense: MIT\nfuture: kept\n' > packages/tools.yaml
git add -A && git commit -q -m tools
cd "$T"
OUT=$("$MOXY" search helpers 2>&1)
expect "search sees a new index commit, unknown keys and all" "$OUT" "tools"
# offline: the cached copy still answers
export MOXY_INDEX="$T/gone"
OUT=$("$MOXY" search statistics 2>&1)
expect "unreachable index" "$OUT" "could not fetch"
export MOXY_INDEX="$IDX"
mv "$IDX" "$IDX.away"
OUT=$("$MOXY" search statistics 2>&1)
expect "falls back to the cache with a warning" "$OUT" "using the cached copy"
expect "cache still answers" "$OUT" "stats"
mv "$IDX.away" "$IDX"
# an empty index
EMPTY="$T/empty"
mkdir -p "$EMPTY" && (cd "$EMPTY" && git init -q . && echo "# index" > README.md && git add -A && git commit -q -m empty)
OUT=$(MOXY_INDEX="$EMPTY" "$MOXY" search 2>&1); RC=$?
[ $RC -eq 0 ] && ok "an empty index is not an error" || bad "an empty index is not an error: $OUT"
expect "empty index message" "$OUT" "no packages yet"

# ---- add
echo "add"
# the entry add uses points at the local repository
cat > "$IDX/packages/geom.yaml" <<Y
name: geom
description: 2D geometry
repository: $LIB
license: MIT
owners: [wess]
versions:
  - version: 0.3.0
    tag: v0.2.0
    commit: $C2
    moxy: 99.0.0
  - version: 0.2.0
    tag: v0.2.0
    commit: $C2
  - version: 0.1.0
    tag: v0.1.0
    commit: $C1
  - version: 0.0.1
    tag: v0.1.0
    commit: $C1
    yanked: true
Y
(cd "$IDX" && git commit -q -am "geom for add")
APP="$T/app"
mkdir -p "$APP" && cd "$APP"
"$MOXY" init >/dev/null 2>&1
OUT=$("$MOXY" add nosuchpackage 2>&1); RC=$?
[ $RC -ne 0 ] && ok "unknown name fails" || bad "unknown name fails"
expect "unknown name message" "$OUT" "no package 'nosuchpackage' in the index"
OUT=$("$MOXY" add geom@9.9.9 2>&1); RC=$?
[ $RC -ne 0 ] && ok "unknown version fails" || bad "unknown version fails"
expect "unknown version message" "$OUT" "no version '9.9.9'"
OUT=$("$MOXY" add geom@0.0.1 2>&1); RC=$?
[ $RC -ne 0 ] && ok "yanked version refused" || bad "yanked version refused"
expect "yanked message" "$OUT" "is yanked"
OUT=$("$MOXY" add geom 2>&1); RC=$?
[ $RC -eq 0 ] && ok "add by name" || bad "add by name (rc=$RC): $OUT"
expect "a version needing a newer moxy is passed over" "$OUT" "needs moxy 99.0.0; using 0.2.0"
MY=$(cat moxy.yaml)
expect "dependency is an ordinary git entry" "$MY" "git: \"$LIB\""
expect "newest usable version chosen" "$MY" 'version: "v0.2.0"'
expect "lock records the tagged commit" "$(cat moxy.lock)" "$C2"
[ -d packages/geom ] && ok "fetched into packages/" || bad "fetched into packages/"
"$MOXY" remove geom >/dev/null 2>&1
OUT=$("$MOXY" add geom@0.1.0 2>&1); RC=$?
[ $RC -eq 0 ] && ok "add name@version" || bad "add name@version: $OUT"
expect "pinned version recorded" "$(cat moxy.yaml)" 'version: "v0.1.0"'
expect "pinned commit locked" "$(cat moxy.lock)" "$C1"
"$MOXY" remove geom >/dev/null 2>&1
OUT=$("$MOXY" add geom --version v0.1.0 2>&1); RC=$?
[ $RC -eq 0 ] && ok "add --version tag" || bad "add --version tag: $OUT"
"$MOXY" remove geom >/dev/null 2>&1
# a url still goes straight through
OUT=$("$MOXY" add "$LIB" --name direct --version v0.1.0 2>&1); RC=$?
[ $RC -eq 0 ] && ok "add by url unchanged" || bad "add by url unchanged: $OUT"
"$MOXY" remove direct >/dev/null 2>&1
# a tag that moved after publication is caught before moxy.yaml changes
cp moxy.yaml "$T/app.yaml"
(cd "$LIB" && git tag -f v0.1.0 "$C2" >/dev/null)
OUT=$("$MOXY" add geom@0.1.0 2>&1); RC=$?
[ $RC -ne 0 ] && ok "moved tag fails" || bad "moved tag fails"
expect "moved tag message" "$OUT" "the tag has moved"
cmp -s moxy.yaml "$T/app.yaml" && ok "moxy.yaml untouched" || bad "moxy.yaml untouched"
(cd "$LIB" && git tag -f v0.1.0 "$C1" >/dev/null)
# a tag the repository doesn't have
(cd "$IDX" && sed -i.bak 's/tag: v0.1.0/tag: v0.1.9/' packages/geom.yaml && rm packages/geom.yaml.bak && git commit -q -am gone)
OUT=$("$MOXY" add geom@0.1.0 2>&1); RC=$?
[ $RC -ne 0 ] && ok "missing tag fails" || bad "missing tag fails"
expect "missing tag message" "$OUT" "has no tag v0.1.9"
# an entry whose tag would reach a shell
(cd "$IDX" && sed -i.bak "s/tag: v0.1.9/tag: \"x'y\"/" packages/geom.yaml && rm packages/geom.yaml.bak && git commit -q -am quote)
OUT=$("$MOXY" add geom@0.1.0 2>&1); RC=$?
[ $RC -ne 0 ] && ok "unsafe tag refused" || bad "unsafe tag refused"
expect "unsafe tag message" "$OUT" "unusable tag"

# index from moxy.yaml survives add/remove rewrites
echo "index setting"
unset MOXY_INDEX
IDX="$IDX" perl -pi -e 's{^build:}{build:\n  index: "$ENV{IDX}"}' moxy.yaml
OUT=$("$MOXY" search stats 2>&1)
expect "moxy.yaml index is used" "$OUT" "stats"
"$MOXY" add "$LIB" --name direct --version v0.1.0 >/dev/null 2>&1
expect "index setting kept after a rewrite" "$(cat moxy.yaml)" "index: "

echo
if [ $fails -eq 0 ]; then echo "packages: all passed"; else echo "packages: $fails failed"; exit 1; fi
