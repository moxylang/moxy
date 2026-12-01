#!/bin/sh
# moxy fmt: input.src must format to expected.src, and expected.src must already be formatted.
# Run from the repository root: sh tests/fmt/run.sh
set -e
moxy=${MOXY:-./build/moxy}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

cp tests/fmt/input.src "$out/got.mxy"
$moxy fmt "$out/got.mxy" > /dev/null
if ! diff -u tests/fmt/expected.src "$out/got.mxy"; then
  echo "fmt: output differs from tests/fmt/expected.src" >&2
  exit 1
fi
cp tests/fmt/expected.src "$out/again.mxy"
$moxy fmt --check "$out/again.mxy" > /dev/null || { echo "fmt: expected.src is not a fixed point" >&2; exit 1; }
echo "  fmt ok"
