#!/bin/sh
# gates outside `moxy test`: lint lists copy-outs without failing, emit
# --explain-gates prints the decisions, and the memory and collection
# tests pass with every function body a gate (--gate-stress), where a value
# that escapes without being copied out reads protected memory and panics.
# Run from the repository root: sh tests/gates/run.sh
set -e
moxy=${MOXY:-./build/moxy}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

$moxy lint tests/gates/basic.mxy > "$out/lint" 2>&1 || { cat "$out/lint"; echo "gates: lint failed on copy-outs" >&2; exit 1; }
grep -q "copy-out: returned from inside a gate (string\[\], deep)" "$out/lint" || { cat "$out/lint"; echo "gates: lint missed a copy-out" >&2; exit 1; }
grep -q "copy-out: stored into 'kept', declared outside the gate (string, flat)" "$out/lint" || { echo "gates: lint missed a copy-out" >&2; exit 1; }

$moxy emit --explain-gates -o "$out/basic.c" tests/gates/basic.mxy 2> "$out/explain"
grep -q "basic.mxy:30:9: copies the Pair stored into 'p' out of the gate (deep)" "$out/explain" || { cat "$out/explain"; echo "gates: --explain-gates missed a decision" >&2; exit 1; }
if grep -q "moves '" "$out/explain"; then echo "gates: --explain-gates printed ownership decisions" >&2; exit 1; fi
# options also follow the file, as for build; an argument emit doesn't know is an error
$moxy emit tests/gates/basic.mxy -o "$out/after.c" --explain-gates 2> "$out/after"
cmp -s "$out/explain" "$out/after" || { echo "gates: --explain-gates after the file was ignored" >&2; exit 1; }
if $moxy emit tests/gates/basic.mxy --explain-gate > /dev/null 2>&1; then echo "gates: emit took an unknown option" >&2; exit 1; fi

# a program without gates gets none of their code: the runtime's gate parts
# stay behind #ifdef MXY_GATES, and nothing after the runtime mentions them
$moxy emit -o "$out/plain.c" tests/memory/lastuse.mxy
if grep -q "define MXY_GATES" "$out/plain.c" || sed -n '/^\/\* directives \*\//,$p' "$out/plain.c" | grep -q "mxy_gate"; then
  echo "gates: a program without gates got gate code" >&2
  exit 1
fi
MOXY_GATE_STRESS=1 $moxy emit -o "$out/stress.c" tests/memory/lastuse.mxy
grep -q "define MXY_GATE_STRESS" "$out/stress.c" || { echo "gates: MOXY_GATE_STRESS=1 made no gates" >&2; exit 1; }

# sharedreuse prints whether a list became shared after it was handed to a
# future; under stress the future is handed a copy, so it differs by design
files=$(ls tests/memory/*.mxy tests/collections/*.mxy | grep -v sharedreuse)
$moxy test --gate-stress $files > "$out/stress" 2>&1 || { tail -30 "$out/stress"; echo "gates: --gate-stress run failed" >&2; exit 1; }
echo "  gates ok"
