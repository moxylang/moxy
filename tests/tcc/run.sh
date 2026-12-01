#!/bin/sh
# the tcc fast path of `moxy run`: when a tcc is installed (on PATH, or named by
# MOXY_TCC), programs without threads compile with it and give the same output
# as with cc; programs with threads (async, futures) go to cc. Skipped without tcc.
# Run from the repository root: sh tests/tcc/run.sh
set -e
moxy=${MOXY:-./build/moxy}
tcc=${MOXY_TCC:-$(command -v tcc || true)}
if [ -z "$tcc" ] || [ "$tcc" = 0 ]; then
  echo "  tcc skipped (no tcc installed)"
  exit 0
fi
export MOXY_TCC="$tcc"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

check() {
  MOXY_TIME=1 $moxy run "$1" > "$out/got" 2> "$out/err" || { cat "$out/err"; echo "tcc: $1 failed" >&2; exit 1; }
  grep -q "moxy: $2 " "$out/err" || { cat "$out/err"; echo "tcc: $1 was not compiled by $2" >&2; exit 1; }
  cmp -s "$out/got" "${1%.mxy}.out" || { diff "$out/got" "${1%.mxy}.out"; echo "tcc: $1 output differs" >&2; exit 1; }
}

for f in tests/gates/basic.mxy tests/gates/arena.mxy tests/gates/ingate.mxy tests/gates/match.mxy \
         tests/memory/lastuse.mxy tests/collections/structs.mxy; do
  check "$f" tcc
done
check tests/gates/async.mxy cc
echo "  tcc ok"
