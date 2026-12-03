#!/bin/sh
# Incremental project builds: nothing changed -> nothing runs; an edit -> emit; a changed C
# header -> cc only; identical emitted C -> cc skipped. Run from the repository root:
#   sh tests/incremental/run.sh
set -e
moxy=$(cd "$(dirname "${MOXY:-./build/moxy}")" && pwd)/$(basename "${MOXY:-./build/moxy}")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"

fail() { echo "incremental: $1" >&2; echo "$out" >&2; exit 1; }
step() {
  out=$("$moxy" "$@" 2>&1) || fail "'moxy $*' failed"
}

mkdir proj && cd proj
printf 'project:\n  name: "demo"\n  version: "0.1.0"\n' > moxy.yaml
mkdir src tests
printf '#define VALUE 5\n' > src/value.h
printf '#include "value.h"\n#include <stdio.h>\nint main() { printf("v=%%d\\n", VALUE); return 0; }\n' > src/main.mxy
printf '#include "../src/value.h"\nvoid main() { assert(VALUE == 5); }\n' > tests/basic.mxy

step build
echo "$out" | grep -q Compiling || fail "first build should compile"
test "$("./build/debug/demo" | tr -d '\r')" = "v=5" || fail "wrong output"

step build
echo "$out" | grep -q Fresh || fail "second build should be fresh"
echo "$out" | grep -q Compiling && fail "second build should not compile"

touch src/main.mxy
step build
echo "$out" | grep -q Fresh || fail "touching a file is not a change"

# a comment on an existing line leaves the C identical: emit runs, cc does not
sed -i.bak '2s|$| // note|' src/main.mxy && rm src/main.mxy.bak
step build
echo "$out" | grep -q Compiling || fail "an edit should emit"
echo "$out" | grep -q Unchanged || fail "identical C should skip cc"

printf '#define VALUE 6\n' > src/value.h
step build
echo "$out" | grep -q Finished || fail "a changed header should rebuild"
echo "$out" | grep -q Compiling && fail "a changed header should not re-emit"
test "$("./build/debug/demo" | tr -d '\r')" = "v=6" || fail "header change not picked up"

step build --release
echo "$out" | grep -q Compiling || fail "release has its own cache"
step build --release
echo "$out" | grep -q Fresh || fail "release should be fresh"

printf '#define VALUE 5\n' > src/value.h
step test
echo "$out" | grep -q "1 passed" || fail "test should pass"
step test
echo "$out" | grep -q "1 passed" || fail "cached test should still pass"
printf '#define VALUE 7\n' > src/value.h
if out=$("$moxy" test 2>&1); then fail "a changed header must rerun the test, which now fails"; fi

echo "  incremental ok"
