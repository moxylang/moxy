#!/bin/sh
# generated C must compile without warnings under -Wall -Wextra: the programs here,
# each a case that once warned, and a spread of the suite, emitted and checked with
# -Werror, as debug and as release (NDEBUG) builds. A program that includes
# std/cycles.mxy is also checked with the cycle collector on (--cycles).
# Run from the repository root: sh tests/cwarn/run.sh
set -e
moxy=${MOXY:-./build/moxy}
cc=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

check() {
  name=$(echo "$1$2" | tr -d '/.-')
  $moxy emit $2 "$1" -o "$out/$name.c" > "$out/log" 2>&1 || { cat "$out/log"; echo "cwarn: $1 did not compile" >&2; exit 1; }
  for mode in "" "-DNDEBUG"; do
    $cc -std=c11 -Wall -Wextra -Werror -fsyntax-only $mode -I"$(dirname "$1")" "$out/$name.c" > "$out/log" 2>&1 ||
      { cat "$out/log"; echo "cwarn: the C for $1 $2 has warnings ${mode:+($mode)}" >&2; exit 1; }
  done
}

for f in tests/cwarn/*.mxy; do
  check "$f"
  if grep -q "std/cycles.mxy" "$f"; then check "$f" --cycles; fi
done

# a spread of the suite: one or two programs from each area
for f in tests/actors/deadlock.mxy tests/actors/results.mxy tests/assert/passing.mxy \
         tests/async/sharedreads.mxy tests/async/sockets.mxy tests/channels/select.mxy \
         tests/channels/workers.mxy tests/collections/specialized.mxy tests/collections/structs.mxy \
         tests/control/iterables.mxy tests/cycles/containers.mxy tests/cycles/uilike.mxy \
         tests/enums/simple.mxy tests/errors/typed.mxy tests/functions/closures.mxy \
         tests/functions/lambdas.mxy tests/gates/inside.mxy tests/gates/async.mxy \
         tests/generics/structs.mxy tests/generics/enums.mxy tests/interfaces/dyn.mxy \
         tests/match/edges.mxy tests/memory/lendshared.mxy tests/methods/kinds.mxy \
         tests/optionals/chain.mxy tests/parallel/for.mxy tests/reflection/json.mxy \
         tests/slices/methods.mxy tests/std/time.mxy tests/std/jsonconform.mxy \
         tests/strings/numbers.mxy tests/integers/wrapping.mxy tests/interop/libapi.mxy; do
  check "$f"
done
echo "  cwarn ok"
