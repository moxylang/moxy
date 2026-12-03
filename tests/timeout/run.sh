#!/bin/sh
# moxy test stops a test that runs past its time limit, kills what the test started,
# and kills a running test when it is itself ended by a signal.
# Run from the repository root: sh tests/timeout/run.sh
set -e
moxy=$(cd "$(dirname "${MOXY:-./build/moxy}")" && pwd)/$(basename "${MOXY:-./build/moxy}")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export MOXY_CACHE="$dir/cache"
unset MOXY_TEST_TIMEOUT
cd "$dir"

fail() { echo "timeout: $1" >&2; [ -f log ] && cat log >&2; exit 1; }
has() { grep -qF -- "$1" log || fail "missing: $1"; }

# runs moxy test in the background, killed after $1 seconds if it hasn't ended
bounded() {
  limit=$1
  shift
  "$moxy" test "$@" > log 2>&1 &
  pid=$!
  n=0
  while kill -0 "$pid" 2> /dev/null; do
    n=$((n + 1))
    [ "$n" -le $((limit * 10)) ] || { kill -9 "$pid"; fail "moxy test $* still running after ${limit}s"; }
    sleep 0.1
  done
  wait "$pid" || return $?
}

# true when the process is gone, waiting up to two seconds for it to be reaped
gone() {
  n=0
  while kill -0 "$1" 2> /dev/null; do
    n=$((n + 1))
    [ "$n" -le 20 ] || return 1
    sleep 0.1
  done
}

mkdir tests
cat > tests/spin.mxy <<'SRC'
int main() {
    volatile int spin = 1;
    while (spin) {
    }
    return 0;
}
SRC
cat > tests/zfine.mxy <<'SRC'
int main() {
    print("fine");
    return 0;
}
SRC
printf 'fine\n' > tests/zfine.out
cat > blocks.mxy <<'SRC'
test "spins" {
    volatile int spin = 1;
    while (spin) {
    }
}

test "after it" {
    assert(1 + 1 == 2);
}
SRC

# a test past its limit fails as timed out, and the run goes on to the next one
bounded 120 --timeout 2 tests && fail "a timed out test should fail the run"
has "test tests/spin.mxy ... FAILED (timed out after 2s)"
has "test tests/zfine.mxy ... ok"
has "1 passed, 1 failed"

# a test block too, and the blocks after it still run
bounded 120 --timeout=2 blocks.mxy && fail "a timed out block should fail the run"
has "test blocks.mxy: spins ... FAILED (timed out after 2s)"
has "test blocks.mxy: after it ... ok"

# MOXY_TEST_TIMEOUT when there is no --timeout
export MOXY_TEST_TIMEOUT=1
bounded 120 tests/spin.mxy && fail "MOXY_TEST_TIMEOUT should apply"
unset MOXY_TEST_TIMEOUT
has "FAILED (timed out after 1s)"

# MOXY_TEST_LOGS keeps a failed test's output
cat > tests/says.mxy <<'SRC'
#include <stdio.h>

int main() {
    print("to stdout");
    fprintf(stderr, "to stderr\n");
    return 3;
}
SRC
export MOXY_TEST_LOGS="$dir/logs"
bounded 120 tests/says.mxy && fail "an exit code of 3 should fail"
unset MOXY_TEST_LOGS
grep -qF "to stdout" logs/tests.says.mxy.out || fail "no stdout log: $(ls logs)"
grep -qF "to stderr" logs/tests.says.mxy.err || fail "no stderr log: $(ls logs)"

"$moxy" test --timeout soon tests/zfine.mxy > log 2>&1 && fail "--timeout soon should be refused"
has "--timeout takes whole seconds"

case $(uname -s) in
  MINGW* | MSYS* | CYGWIN*)
    echo "  timeout ok (process groups not checked on Windows)"
    exit 0
    ;;
esac

# a test that forks: on a timeout its child goes too
cat > fork.mxy <<'SRC'
#include <stdio.h>
#include <unistd.h>

static void note(const char *who) {
    FILE *f = fopen("pids", "a");
    fprintf(f, "%s %d\n", who, (int)getpid());
    fclose(f);
}

int main() {
    if (fork() == 0) {
        note("child");
        while (1) pause();
    }
    note("parent");
    while (1) pause();
    return 0;
}
SRC

check_gone() {
  [ "$(wc -l < pids | tr -d ' ')" = 2 ] || fail "expected two pids, got: $(cat pids)"
  while read -r who p; do
    gone "$p" || { kill -9 "$p"; fail "the test's $who ($p) is still running $1"; }
  done < pids
}

bounded 120 --timeout 2 fork.mxy && fail "the forking test should time out"
has "test fork.mxy ... FAILED (timed out after 2s)"
check_gone "after the timeout"

# moxy ended by SIGTERM or SIGHUP takes the running test, and what it started, with it
for s in TERM HUP; do
  rm -f pids
  "$moxy" test --timeout 0 fork.mxy > log 2>&1 &
  pid=$!
  n=0
  until [ -f pids ] && [ "$(wc -l < pids | tr -d ' ')" = 2 ]; do
    n=$((n + 1))
    [ "$n" -le 1200 ] || { kill -9 "$pid"; fail "the forking test never started"; }
    sleep 0.1
  done
  kill -"$s" "$pid"
  wait "$pid" 2> /dev/null && fail "moxy should die of SIG$s"
  check_gone "after SIG$s to moxy"
done
echo "  timeout ok"
