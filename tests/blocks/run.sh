#!/bin/sh
# test blocks and doc examples from the command line: failures are isolated and named,
# builds leave the blocks out, --filter picks tests, and project runs are cached.
# Run from the repository root: sh tests/blocks/run.sh
set -e
moxy=$(cd "$(dirname "${MOXY:-./build/moxy}")" && pwd)/$(basename "${MOXY:-./build/moxy}")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export MOXY_CACHE="$dir/cache"
cd "$dir"

fail() { echo "blocks: $1" >&2; echo "$out" >&2; exit 1; }
has() { echo "$out" | grep -qF -- "$1" || fail "missing: $1"; }
lacks() { if echo "$out" | grep -qF -- "$1"; then fail "unexpected: $1"; fi; }

cat > mixed.mxy <<'SRC'
#include <stddef.h>

static int add(int a, int b) { return a + b; }

int main() {
    print("main ran");
    return 0;
}

test "passes" {
    assert(add(1, 2) == 3);
}

test "fails an assert" {
    int x = add(2, 2);
    assert(x == 5, "two and two");
}

test "panics" {
    int[] xs = [1];
    print(xs[3]);
}

test "crashes" {
    int *p = NULL;
    *p = 1;
}

test "still runs after the others" {
    assert(add(0, 0) == 0);
}
SRC

# each block in its own process: a failure ends only that block
out=$("$moxy" test mixed.mxy 2>&1) && fail "a failing block should fail the run"
has "test mixed.mxy ... ok"
has "test mixed.mxy: passes ... ok"
has "test mixed.mxy: fails an assert ... FAILED (assertion failed: x == 5 (left: 4, right: 5): two and two at mixed.mxy:16:5)"
has "test mixed.mxy: panics ... FAILED (panic: index 3 out of range"
has "test mixed.mxy: crashes ... FAILED ("
has "test mixed.mxy: still runs after the others ... ok"
has "3 passed, 3 failed"
has "    failed: mixed.mxy: panics"

# a block under a false #if is known from the binary before any block runs, so a block's
# own exit status (77 was once reserved for it) is never mistaken for one
cat > leftout.mxy <<'SRC'
#include <stdlib.h>

test "exits 77" {
    exit(77);
}

#if 0
test "under a false if" {
    assert(0);
}
#endif

test "after them" {
    assert(1);
}
SRC
out=$("$moxy" test leftout.mxy 2>&1) && fail "a block that exits 77 should fail"
has "test leftout.mxy: exits 77 ... FAILED (exit code 77)"
has "test leftout.mxy: under a false if ... ok (left out by #if"
has "test leftout.mxy: after them ... ok"
has "2 passed, 1 failed"

# --filter runs the blocks whose label contains the text, and the main only if its path does
out=$("$moxy" test mixed.mxy --filter "still runs" 2>&1) || fail "--filter should leave only a passing block"
has "test mixed.mxy: still runs after the others ... ok"
lacks "passes ..."
lacks "test mixed.mxy ... ok"
has "1 passed, 0 failed, 4 filtered out"

# builds never see test blocks
out=$("$moxy" emit mixed.mxy 2>&1) || fail "emit failed"
lacks "__mxy_test"
lacks "--moxy-test"
lacks "two and two"
"$moxy" build mixed.mxy -o mixed > /dev/null 2>&1 || fail "build failed"
out=$(./mixed --moxy-test 0 2>&1) || fail "the built program should not run tests"
[ "$(printf '%s' "$out" | tr -d '\r')" = "main ran" ] || fail "the built program ran something other than its main"

# moxy check type-checks the blocks, so editors see their errors
printf 'int one() { return 1; }\ntest "typo" {\n    string s = one();\n}\n' > typo.mxy
out=$("$moxy" check typo.mxy 2>&1) && fail "check should report the error in the block"
has "typo.mxy:3"
"$moxy" emit typo.mxy > /dev/null 2>&1 || fail "emit should not check test blocks"

# a C function named test, called at file scope, is not a test block
printf 'int test(int x) { return x; }\nint y = 1;\nvoid main() { assert(test(y) == 1); }\n' > named.mxy
out=$("$moxy" test named.mxy 2>&1) || fail "a function named test"
has "1 passed, 0 failed"

# doc examples: failures name the example's line, compile errors point into the comment
cat > docs.mxy <<'SRC'
/// ```moxy
/// assert(twice(2) == 4);
/// ```
///
/// ```moxy
/// assert(twice(2) == 5);
/// ```
///
/// ```moxy
/// print(twice(3)) // prints: 7
/// ```
///
/// ```moxy norun
/// panic("never runs");
/// ```
int twice(int x) { return x * 2; }
SRC
out=$("$moxy" test docs.mxy 2>&1) && fail "a failing example should fail the run"
has "test docs.mxy:1 (doc) ... ok"
has "test docs.mxy:5 (doc) ... FAILED (assertion failed: twice(2) == 5 (left: 4, right: 5) at docs.mxy:6:"
has "test docs.mxy:9 (doc) ... FAILED (output differs from its // prints: comments)"
has "test docs.mxy:13 (doc) ... ok (norun"
lacks "never runs"

cat > baddoc.mxy <<'SRC'
int one() { return 1; }

/// ```moxy
/// string s = one();
/// ```
int two() { return 2; }
SRC
out=$("$moxy" test baddoc.mxy 2>&1) && fail "an example that does not compile should fail"
has "baddoc.mxy:4:"
has "test baddoc.mxy (doc examples) ... FAILED (compile error)"

# moxy doc shows a norun example as an ordinary moxy fence
out=$("$moxy" doc docs.mxy --format md 2>&1) || fail "moxy doc failed"
has '```moxy'
lacks "norun"

# a project: blocks in src/ run (its main does not), and the test cache covers them
mkdir proj && cd proj
printf 'project:\n  name: "demo"\n  version: "0.1.0"\n' > moxy.yaml
mkdir -p src/util tests
printf '#include "util/index.mxy"\nint main() { print("app"); return 3; }\ntest "square" { assert(square(3) == 9); }\n' > src/main.mxy
cat > src/util/index.mxy <<'SRC'
/// ```moxy
/// assert(square(4) == 16);
/// ```
int square(int x) { return x * x; }

static int helper(int x) { return x + 1; }

test "helper" {
    assert(helper(1) == 2);
}
SRC
printf 'void main() { assert(1 + 1 == 2); }\n' > tests/one.mxy
out=$("$moxy" test 2>&1) || fail "project tests failed"
has "test tests/one.mxy ... ok"
has "test src/main.mxy: square ... ok"
has "test src/util/index.mxy: helper ... ok"
has "test src/util/index.mxy:1 (doc) ... ok"
lacks "app"
lacks "unused function"
tc=build/debug/cache/tests
[ "$(ls $tc | wc -l | tr -d ' ')" = 4 ] || fail "expected 4 test cache entries, got $(ls $tc)"
out=$("$moxy" test --filter helper 2>&1) || fail "project --filter"
has "test src/util/index.mxy: helper ... ok"
has "1 passed, 0 failed"
# an edited example is rebuilt, not served from the cache
sed 's/== 16/== 17/' src/util/index.mxy > x && mv x src/util/index.mxy
out=$("$moxy" test 2>&1) && fail "the edited example should fail"
has "test src/util/index.mxy:1 (doc) ... FAILED"
rm src/util/index.mxy
printf 'int square(int x) { return x * x; }\n' > src/util/index.mxy
out=$("$moxy" test 2>&1) || fail "project tests failed after removing the examples"
[ "$(ls $tc | wc -l | tr -d ' ')" = 2 ] || fail "entries of removed tests should go, got $(ls $tc)"
out=$("$moxy" build 2>&1) || fail "project build failed"
lacks "unused function"
echo "  blocks ok"
