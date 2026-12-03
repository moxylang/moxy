#!/bin/sh
# moxy doc: the markdown output must match the golden file, and the html output must be
# complete and cross-linked. Run from the repository root: sh tests/doc/run.sh
set -e
moxy=${MOXY:-./build/moxy}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

# stdout is in text mode on Windows: \r\n line endings
$moxy doc tests/doc/sample.mxy --format md > "$out/raw.md"
tr -d '\r' < "$out/raw.md" > "$out/got.md"
if ! diff -u tests/doc/sample.md "$out/got.md"; then
  echo "doc: markdown output differs from tests/doc/sample.md" >&2
  exit 1
fi

$moxy doc tests/doc/sample.mxy -o "$out/html" > /dev/null
for f in index.html style.css tests.doc.sample.html tests.doc.part.html; do
  test -f "$out/html/$f" || { echo "doc: missing $f" >&2; exit 1; }
done
grep -q 'href="tests.doc.part.html#Point"' "$out/html/tests.doc.sample.html" || { echo "doc: no link to Point" >&2; exit 1; }
grep -q 'Pair&lt;T&gt;' "$out/html/tests.doc.sample.html" || { echo "doc: generic parameters missing" >&2; exit 1; }
grep -q 'id="geo::area"' "$out/html/tests.doc.sample.html" || { echo "doc: namespace item missing" >&2; exit 1; }
if grep -q hidden_helper "$out/html/tests.doc.sample.html"; then echo "doc: static function listed" >&2; exit 1; fi

# a file with a syntax error is reported and the exit status says so
printf 'int broken( {\n' > "$out/bad.mxy"
if $moxy doc "$out/bad.mxy" --format md > /dev/null 2>&1; then echo "doc: a broken file should fail" >&2; exit 1; fi
echo "  doc ok"
