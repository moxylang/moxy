#!/bin/sh
# Disk use: the precompiled-runtime cache keeps only the most recently used entries, the
# test cache drops entries of deleted tests, temporary directories go even when moxy is
# killed, and `moxy clean` removes what it reports. Everything happens under a scratch
# MOXY_CACHE and TMPDIR. Run from the repository root:
#   sh tests/cache/run.sh
set -e
moxy=$(cd "$(dirname "${MOXY:-./build/moxy}")" && pwd)/$(basename "${MOXY:-./build/moxy}")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export MOXY_CACHE="$dir/cache" TMPDIR="$dir/tmp"
unset XDG_CACHE_HOME CFLAGS
mkdir "$TMPDIR"
cd "$dir"

fail() { echo "cache: $1" >&2; echo "$out" >&2; exit 1; }
step() {
  out=$("$moxy" "$@" 2>&1) || fail "'moxy $*' failed"
}
entries() { ls "$MOXY_CACHE/pch" | wc -l | tr -d ' '; }
# the eviction never takes an entry used in the last minute, so age them instead of waiting
age() { for d in "$1"/*; do touch -t 202001010000 "$d"; done; }

printf 'int main() { printf("hi\\n"); return 0; }\n' > hi.mxy
# Windows hosts have no precompiled runtime, no signal cleanup and no stale sweep
posix=1
case "$(uname)" in MINGW* | MSYS* | CYGWIN*) posix=0 ;; esac
[ "${MOXY_FAST:-1}" = 0 ] && pch=0 || pch=$posix

# precompiled runtimes: one entry per flag set, trimmed to MOXY_PCH_KEEP on a new entry
if [ $pch = 1 ]; then
  for v in 1 2 3; do CFLAGS="-DV=$v" step build hi.mxy -o hi; done
  [ "$(entries)" = 3 ] || fail "expected 3 precompiled runtimes, got $(entries)"
  age "$MOXY_CACHE/pch"
  CFLAGS="-DV=1" step build hi.mxy -o hi # a hit marks the entry as used
  MOXY_PCH_KEEP=2 CFLAGS="-DV=4" step build hi.mxy -o hi
  [ "$(entries)" = 2 ] || fail "MOXY_PCH_KEEP=2 should leave 2 entries, got $(entries)"
  age "$MOXY_CACHE/pch"
  MOXY_PCH_KEEP=2 CFLAGS="-DV=1" step build hi.mxy -o hi
  [ "$(entries)" = 2 ] || fail "a hit should not add or evict"
  test "$(./hi | tr -d '\r')" = "hi" || fail "wrong output"
fi

# temporary directories: gone after a failed compile, and after SIGTERM mid-run
printf 'int main() { nope(; }\n' > bad.mxy
"$moxy" run bad.mxy > /dev/null 2>&1 && fail "bad.mxy should not compile"
[ -z "$(ls "$TMPDIR")" ] || fail "a failed compile left $(ls "$TMPDIR")"
if [ $posix = 1 ]; then
  printf '#include <unistd.h>\nint main() { sleep(20); return 0; }\n' > slow.mxy
  "$moxy" run slow.mxy &
  pid=$!
  i=0
  while [ -z "$(ls "$TMPDIR")" ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
  sleep 1
  { kill -TERM $pid && wait $pid; } 2>/dev/null || true
  pkill -f "$TMPDIR" 2>/dev/null || true
  [ -z "$(ls "$TMPDIR")" ] || fail "SIGTERM left $(ls "$TMPDIR")"
  # a directory from a process that no longer exists is swept by clean --cache
  sh -c 'mkdir "$TMPDIR/moxy$$.AbCdEf"'
  step clean --cache --dry-run
  echo "$out" | grep -q "1 stale temporary directory" || fail "dry run should report the stale directory"
  [ -n "$(ls "$TMPDIR")" ] || fail "a dry run removed something"
fi

# the test cache: one directory per test, dropped once its test is gone
mkdir proj && cd proj
printf 'project:\n  name: "demo"\n  version: "0.1.0"\n' > moxy.yaml
mkdir src tests
printf 'int main() { return 0; }\n' > src/main.mxy
printf 'void main() { assert(1 + 1 == 2); }\n' > tests/one.mxy
printf 'void main() { assert(2 + 2 == 4); }\n' > tests/two.mxy
step test
tc=build/debug/cache/tests
[ "$(ls $tc | wc -l | tr -d ' ')" = 2 ] || fail "expected 2 test cache entries"
rm tests/two.mxy
step test
[ "$(ls $tc | wc -l | tr -d ' ')" = 1 ] || fail "the deleted test's entry should go"
step build

# moxy clean: reports sizes, removes build/, leaves the user cache alone without --cache
step clean --dry-run
echo "$out" | grep -q "build output" || fail "dry run should list build/"
# the user cache is listed when there is one; nothing above fills it without precompiled runtimes
if [ -d "$MOXY_CACHE" ]; then
  echo "$out" | grep -q "kept; moxy clean --cache" || fail "dry run should show the cache size"
elif echo "$out" | grep -q "kept; moxy clean --cache"; then
  fail "dry run listed a cache that isn't there"
fi
[ -d build ] || fail "a dry run removed build/"
step clean
[ ! -d build ] || fail "clean should remove build/"
[ -d "$MOXY_CACHE/pch" ] || [ $pch = 0 ] || fail "clean without --cache removed the cache"
step clean --cache
[ ! -e "$MOXY_CACHE/pch" ] || fail "clean --cache should remove the precompiled runtimes"
[ -z "$(ls "$TMPDIR")" ] || fail "clean --cache should sweep stale temporary directories"
cd ..
mkdir keep && touch keep/data
MOXY_CACHE="$dir/keep" step clean --cache
[ -f keep/data ] || fail "clean --cache must only remove what moxy wrote"

echo "  cache ok"
