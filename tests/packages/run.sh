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
OUT=$("$MOXY" publish --keywords "geometry, math" 2>"$T/err"); RC=$?
[ $RC -eq 0 ] && ok "publish exits 0" || bad "publish exits 0 (rc=$RC)"
expect "entry names the package" "$OUT" '"name": "geom"'
expect "entry escapes the description" "$OUT" '"description": "2D geometry \"primitives\""'
expect "entry rewrites the ssh remote" "$OUT" '"repository": "https://example.com/user/geom.git"'
expect "entry lists the tagged commit" "$OUT" "\"v0.2.0\": \"$C2\""
expect "entry has keywords" "$OUT" '"keywords": ["geometry", "math"]'
refuse "entry lists only the current version" "$OUT" "v0.1.0"

echo "publish refusals"
echo dirty > dirty.txt
OUT=$("$MOXY" publish 2>&1); RC=$?
[ $RC -ne 0 ] && ok "dirty tree refused" || bad "dirty tree refused"
expect "dirty tree message" "$OUT" "not clean"
rm dirty.txt
git tag -d v0.2.0 >/dev/null
OUT=$("$MOXY" publish 2>&1); RC=$?
[ $RC -ne 0 ] && ok "missing tag refused" || bad "missing tag refused"
expect "missing tag message" "$OUT" "no git tag for version 0.2.0"
git tag -a v0.2.0 -m two "$C2"
printf 'project:\n  name: "Geom"\n  version: "0.2.0"\n' > moxy.yaml
git commit -q -am bad
OUT=$("$MOXY" publish 2>&1); RC=$?
[ $RC -ne 0 ] && ok "incomplete metadata refused" || bad "incomplete metadata refused"
expect "name rule" "$OUT" "project.name must be"
expect "description rule" "$OUT" "project.description is missing"
expect "license rule" "$OUT" "project.license is missing"
git reset -q --hard HEAD~1

# ---- index repository
IDX="$T/index"
mkdir -p "$IDX/packages"
cd "$IDX"
git init -q .
printf '{"name":"stats","description":"Descriptive statistics","repository":"%s","license":"MIT","keywords":["math","numbers"],"versions":{"v1.0.0":"%s"}}\n' "$LIB" "$C1" > packages/stats.json
git add -A && git commit -q -m init
cd "$LIB"

echo "publish --index-dir"
git remote set-url origin "$LIB"
OUT=$("$MOXY" publish --index-dir "$IDX" --keywords geometry,math 2>&1); RC=$?
[ $RC -eq 0 ] && ok "writes into the index" || bad "writes into the index: $OUT"
[ -f "$IDX/packages/geom.json" ] && ok "entry file exists" || bad "entry file exists"
expect "pull request instructions" "$OUT" "open a pull request"
expect "nothing pushed" "$OUT" "nothing has been pushed"
# the other version, added by a later publish, merges into the file
git checkout -q v0.1.0 2>/dev/null
git checkout -q main 2>/dev/null || git checkout -q master 2>/dev/null
cp "$IDX/packages/geom.json" "$T/before.json"
OUT=$("$MOXY" publish --index-dir "$IDX" 2>&1); RC=$?
[ $RC -eq 0 ] && ok "republish is idempotent" || bad "republish is idempotent: $OUT"
cmp -s "$T/before.json" "$IDX/packages/geom.json" && ok "republish leaves the file unchanged" || bad "republish leaves the file unchanged"
# a moved tag is refused
git tag -d v0.2.0 >/dev/null
git tag v0.2.0 "$C1"
OUT=$("$MOXY" publish --index-dir "$IDX" --tag v0.2.0 2>&1); RC=$?
[ $RC -ne 0 ] && ok "moved tag refused" || bad "moved tag refused"
expect "moved tag message" "$OUT" "cannot move"
git tag -d v0.2.0 >/dev/null
git tag -a v0.2.0 -m two "$C2"
# add the older version by tag
OUT=$("$MOXY" publish --index-dir "$IDX" --tag v0.1.0 2>&1); RC=$?
[ $RC -eq 0 ] && ok "second version publishes" || bad "second version publishes: $OUT"
expect "both versions listed" "$(cat "$IDX/packages/geom.json")" "\"v0.1.0\": \"$C1\","
(cd "$IDX" && git add -A && git commit -q -m geom)

# ---- search
echo "search"
export MOXY_INDEX="$IDX"
cd "$T"
OUT=$("$MOXY" search 2>"$T/err"); RC=$?
[ $RC -eq 0 ] && ok "search exits 0" || bad "search exits 0"
expect "lists geom with its latest version" "$OUT" "geom"
expect "latest is v0.2.0" "$OUT" "v0.2.0"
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
printf '{"name":"tools","description":"Small helpers","repository":"x","license":"MIT","keywords":[],"versions":{}}\n' > packages/tools.json
git add -A && git commit -q -m tools
cd "$T"
OUT=$("$MOXY" search helpers 2>&1)
expect "search sees a new index commit" "$OUT" "tools"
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

# ---- add
echo "add"
APP="$T/app"
mkdir -p "$APP" && cd "$APP"
"$MOXY" init >/dev/null 2>&1
OUT=$("$MOXY" add nosuchpackage 2>&1); RC=$?
[ $RC -ne 0 ] && ok "unknown name fails" || bad "unknown name fails"
expect "unknown name message" "$OUT" "no package 'nosuchpackage' in the index"
OUT=$("$MOXY" add geom --version v9.9.9 2>&1); RC=$?
[ $RC -ne 0 ] && ok "unknown version fails" || bad "unknown version fails"
expect "unknown version message" "$OUT" "no version 'v9.9.9'"
OUT=$("$MOXY" add geom 2>&1); RC=$?
[ $RC -eq 0 ] && ok "add by name" || bad "add by name (rc=$RC): $OUT"
MY=$(cat moxy.yaml)
expect "dependency is an ordinary git entry" "$MY" "git: \"$LIB\""
expect "latest version chosen" "$MY" 'version: "v0.2.0"'
expect "lock records the tagged commit" "$(cat moxy.lock)" "$C2"
[ -d packages/geom ] && ok "fetched into packages/" || bad "fetched into packages/"
OUT=$("$MOXY" remove geom 2>&1)
OUT=$("$MOXY" add geom --version v0.1.0 2>&1); RC=$?
[ $RC -eq 0 ] && ok "add pinned version" || bad "add pinned version: $OUT"
expect "pinned version recorded" "$(cat moxy.yaml)" 'version: "v0.1.0"'
expect "pinned commit locked" "$(cat moxy.lock)" "$C1"
"$MOXY" remove geom >/dev/null 2>&1
# a url still goes straight through
OUT=$("$MOXY" add "$LIB" --name direct --version v0.1.0 2>&1); RC=$?
[ $RC -eq 0 ] && ok "add by url unchanged" || bad "add by url unchanged: $OUT"
"$MOXY" remove direct >/dev/null 2>&1
# a tag that moved after publication is caught
(cd "$IDX" && sed -i.bak "s/$C1/0000000000000000000000000000000000000000/" packages/geom.json && rm packages/geom.json.bak && git commit -q -am tamper)
OUT=$("$MOXY" add geom --version v0.1.0 2>&1); RC=$?
[ $RC -ne 0 ] && ok "commit mismatch fails" || bad "commit mismatch fails"
expect "mismatch message" "$OUT" "the tag has moved"
"$MOXY" remove geom >/dev/null 2>&1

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
