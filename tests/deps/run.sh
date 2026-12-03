#!/bin/sh
# A project that depends on a library with C sources: `moxy test`, and `moxy build` and
# `moxy run` on a single file, compile and link the library's sources and include paths
# as the project build does. Run from the repository root:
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
cat > twice/moxy.yaml <<'Y'
project:
  name: "twice"
  version: "0.1.0"
  type: "lib"

build:
  includes:
    - "include"
  sources:
    - "native/twice.c"
Y
printf '#include "twice.mxy"\n' > twice/src/lib.mxy
printf 'int twice_c(int n);\n\nint twice(int n) {\n    return twice_c(n);\n}\n' > twice/src/twice.mxy
printf '#define TWICE_FACTOR 2\n' > twice/include/twicefactor.h
printf '#include "twicefactor.h"\n\nint twice_c(int n) { return n * TWICE_FACTOR; }\n' > twice/native/twice.c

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
printf '#include "twice.mxy"\n\nvoid main() {\n    assert(twice(4) == 8);\n}\n' > app/tests/twice.mxy
printf '#include "twice.mxy"\n\nvoid main() {\n    print(twice(5));\n}\n' > app/tools/probe.mxy
cd app

step build
step run
[ "$out" != "${out%42}" ] || fail "the project run should print 42"

step test
case $out in *"1 passed"*) ;; *) fail "the test should pass" ;; esac
step test # again, from the test cache
case $out in *"1 passed"*) ;; *) fail "the cached test should pass" ;; esac

step run tools/probe.mxy
[ "$out" = 10 ] || fail "moxy run on a file should print 10"
step build tools/probe.mxy -o probe
[ "$(./probe)" = 10 ] || fail "moxy build on a file should link the dependency"

# from another directory, the dependency is still found next to the project
cd "$dir"
step run app/tools/probe.mxy
[ "$out" = 10 ] || fail "moxy run from outside the project should print 10"

echo "  deps ok"
