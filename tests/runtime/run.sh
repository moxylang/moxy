#!/bin/sh
# moxy emit --runtime: a runtime source as a runtime header (src/gen/runtime.mxy).
# piece.h is what piece.src must generate (it isn't named .mxy, or moxy test would
# take it); a source that needs a program's frame is refused. Run from the
# repository root: sh tests/runtime/run.sh
set -e
moxy=${MOXY:-./build/moxy}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

cp tests/runtime/piece.src "$out/piece.mxy"
$moxy emit --runtime "$out/piece.mxy" > "$out/piece.h"
diff -u tests/runtime/piece.h "$out/piece.h" || { echo "runtime: piece.src generates something else" >&2; exit 1; }
printf 'int main(void) { return 0; }\n' > "$out/empty.mxy"

# the header compiles after the runtime, with and without threads
for defs in "" "-DMXY_THREADS=1"; do
  { echo '#define _GNU_SOURCE 1'; $moxy emit "$out/empty.mxy" | sed '/^\/\* directives \*\//,$d'; cat "$out/piece.h"; } > "$out/all.c"
  cc -std=c11 -Wall -Wextra -Werror -fsyntax-only $defs "$out/all.c" || { echo "runtime: piece.h does not compile ($defs)" >&2; exit 1; }
done

printf 'int mxy_piece_first(void) {\n    int[] xs = [1, 2];\n    return xs[0];\n}\n' > "$out/bad.mxy"
if $moxy emit --runtime "$out/bad.mxy" > /dev/null 2> "$out/err"; then
  echo "runtime: a source with a list was accepted" >&2; exit 1
fi
grep -q "can't use" "$out/err" || { cat "$out/err"; exit 1; }

# without --runtime, mxy_ names stay reserved
if $moxy emit "$out/piece.mxy" > /dev/null 2>&1; then
  echo "runtime: mxy_ names were accepted outside --runtime" >&2; exit 1
fi
echo "  runtime ok"
