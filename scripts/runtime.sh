#!/bin/sh
# Generate runtime/X.h from each runtime/X.mxy with `moxy emit --runtime`. The headers
# are committed, as bootstrap/moxy.c is, so a build from the seed needs no Moxy for the
# runtime; `make runtime` regenerates them and `make verify` checks they are current.
#
#   sh scripts/runtime.sh [--check] [path/to/moxy]
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
CHECK=0
if [ "${1:-}" = "--check" ]; then
    CHECK=1
    shift
fi
MOXY=${1:-$ROOT/build/moxy}
TMP=$(mktemp "${TMPDIR:-/tmp}/moxyrt.XXXXXX")
trap 'rm -f "$TMP"' EXIT

cd "$ROOT"
stale=0
for src in runtime/*.mxy; do
    [ -f "$src" ] || continue
    out=${src%.mxy}.h
    st=0
    "$MOXY" emit --runtime "$src" > "$TMP" || st=$?
    if [ $st != 0 ]; then
        echo "$src: $MOXY emit --runtime exited with $st"
        exit $st
    fi
    if cmp -s "$TMP" "$out"; then continue; fi
    if [ $CHECK = 1 ]; then
        echo "$out is not what $src generates: run make runtime"
        if command -v diff >/dev/null 2>&1; then diff "$out" "$TMP" | head -n 40 || true; fi
        stale=1
    else
        cp "$TMP" "$out"
        echo "  $out"
    fi
done
exit $stale
