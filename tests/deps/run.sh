#!/bin/sh
# A project that depends on a library with C sources: `moxy test`, and `moxy build` and
# `moxy run` on a single file, compile and link the library's sources and include paths
# as the project build does. The library's cflags and ldflags reach the project rebased
# onto the library's directory, its build.prepare builds the archive they name before
# anything links, and `moxy check` sees the library. Run from the repository root:
#   sh tests/deps/run.sh
set -e
moxy=$(cd "$(dirname "${MOXY:-./build/moxy}")" && pwd)/$(basename "${MOXY:-./build/moxy}")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export MOXY_CACHE="$dir/cache"
unset XDG_CACHE_HOME
cd "$dir"

fail() { echo "deps: $1" >&2; echo "$out" >&2; exit 1; }
step() {
  out=$("$moxy" "$@" 2>&1) || fail "'moxy $*' failed"
}

# the library: a .mxy over a C function, a C header in include/, the C source in sources
mkdir -p twice/src twice/native twice/include
# prepare makes gen/offset.h (found through -Igen) and out/liboffset.a (linked through
# -Lout -loffset), and logs each run and the compiler it was given
cat > twice/moxy.yaml <<'Y'
project:
  name: "twice"
  version: "0.1.0"
  type: "lib"

build:
  cflags: "-Wall -Igen"
  ldflags: "-Lout -loffset"
  prepare: "sh prepare.sh"
  includes:
    - "include"
  sources:
    - "native/twice.c"
Y
cat > twice/prepare.sh <<'S'
set -e
[ -x "$MOXY" ] || { echo "prepare: MOXY is not the compiler" >&2; exit 1; }
echo run >> prepared.log
[ ! -f fail ] || exit 3
[ -f out/liboffset.a ] && exit 0
mkdir -p gen out
printf '#define TWICE_SCALE 1\n' > gen/offset.h
printf 'int offset_c(int n) { return n; }\n' > out/offset.c
cc -c out/offset.c -o out/offset.o
ar rcs out/liboffset.a out/offset.o
S
printf '#include "twice.mxy"\n' > twice/src/lib.mxy
printf 'int twice_c(int n);\n\nint twice(int n) {\n    return twice_c(n);\n}\n' > twice/src/twice.mxy
printf '#define TWICE_FACTOR 2\n' > twice/include/twicefactor.h
printf '#include "twicefactor.h"\n#include "offset.h"\n\nint offset_c(int n);\n\nint twice_c(int n) { return offset_c(n) * TWICE_FACTOR * TWICE_SCALE; }\n' > twice/native/twice.c

# the app depends on it by path
mkdir -p app/src app/tests app/tools
cat > app/moxy.yaml <<'Y'
project:
  name: "app"
  version: "0.1.0"

dependencies:
  twice:
    path: "../twice"
Y
printf '#include "twice.mxy"\n\nvoid main() {\n    print(twice(21));\n}\n' > app/src/main.mxy
printf '#include "twice.mxy"\n\nvoid main() {\n    assert(twice(4) == 8);\n}\n' > app/tests/doubled.mxy
printf '#include "twice.mxy"\n\nvoid main() {\n    print(twice(5));\n}\n' > app/tools/probe.mxy

printf '#include "twice.mxy"\n\nvoid main() {\n    assert(twice(5) == 10);\n}\n' > app/tests/again.mxy
cd app
prepared() { wc -l < ../twice/prepared.log | tr -d ' '; }

step check tests/doubled.mxy
step check src

step build
[ "$(prepared)" = 1 ] || fail "build should run the dependency's prepare once"
step run
[ "$out" != "${out%42}" ] || fail "the project run should print 42"

step test
case $out in *"2 passed"*) ;; *) fail "the tests should pass" ;; esac
[ "$(prepared)" = 3 ] || fail "moxy test should run the prepare once for both tests"
step test # again, from the test cache
case $out in *"2 passed"*) ;; *) fail "the cached tests should pass" ;; esac

step run tools/probe.mxy
[ "$out" = 10 ] || fail "moxy run on a file should print 10"
step build tools/probe.mxy -o probe
[ "$(./probe)" = 10 ] || fail "moxy build on a file should link the dependency"

# from another directory, the dependency is still found next to the project
cd "$dir"
step run app/tools/probe.mxy
[ "$out" = 10 ] || fail "moxy run from outside the project should print 10"
step check app/tools/probe.mxy

# a failing prepare stops the build with its command
touch twice/fail
cd app
out=$("$moxy" build 2>&1) && fail "build should fail when prepare fails"
case $out in *"build.prepare failed"*"sh prepare.sh"*) ;; *) fail "the failure should name the prepare command" ;; esac
out=$("$moxy" test 2>&1) && fail "test should fail when prepare fails"

echo "  deps ok"
