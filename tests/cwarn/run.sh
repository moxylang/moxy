#!/bin/sh
# generated C must compile without warnings under -Wall -Wextra: the programs here,
# each a case that once warned, and a spread of the suite, emitted and checked with
# -Werror, as debug and as release (NDEBUG) builds.
# Run from the repository root: sh tests/cwarn/run.sh
set -e
moxy=${MOXY:-./build/moxy}
cc=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

check() {
  name=$(echo "$1" | tr -d '/.')
  $moxy emit "$1" -o "$out/$name.c" > "$out/log" 2>&1 || { cat "$out/log"; echo "cwarn: $1 did not compile" >&2; exit 1; }
  for mode in "" "-DNDEBUG"; do
    $cc -std=c11 -Wall -Wextra -Werror -fsyntax-only $mode "$out/$name.c" > "$out/log" 2>&1 ||
      { cat "$out/log"; echo "cwarn: the C for $1 has warnings ${mode:+($mode)}" >&2; exit 1; }
  done
}

for f in tests/cwarn/*.mxy; do
  check "$f"
done
echo "  cwarn ok"
