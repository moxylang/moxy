#!/bin/sh
# Differential check: the same inputs through the original cJSON and through
# the Moxy port's C API must give the same output, byte for byte: parse
# result, return_parse_end and cJSON_GetErrorPtr offsets, compact and
# formatted prints, cJSON_Compare against a cJSON_Duplicate, and cJSON_Minify.
#   CJSON=/path/to/cJSON MOXY=/path/to/moxy sh differ/run.sh [count] [seeds]
set -u
here=$(cd "$(dirname "$0")" && pwd)
MOXY=${MOXY:-moxy}
CC=${CC:-cc}
: "${CJSON:?set CJSON to a cJSON 1.7.19 checkout}"
count=${1:-20000}
seeds=${2:-"1 2 3 4 5"}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

"$MOXY" emit "$here/../capi/index.mxy" -o "$tmp/port.c" || exit 1
"$CC" -O2 -c "$tmp/port.c" -o "$tmp/port.o" || exit 1
"$CC" -O1 -I"$CJSON" "$here/probe.c" "$CJSON/cJSON.c" -lm -o "$tmp/original" || exit 1
"$CC" -O1 -I"$CJSON" "$here/probe.c" "$tmp/port.o" -lm -o "$tmp/port" || exit 1
"$MOXY" build --release "$here/cases.mxy" -o "$tmp/cases" > /dev/null || exit 1
status=0
for seed in $seeds; do
    "$tmp/cases" "$seed" "$count" "$tmp/in.bin" || exit 1
    "$tmp/original" < "$tmp/in.bin" > "$tmp/a.txt"
    "$tmp/port" < "$tmp/in.bin" > "$tmp/b.txt"
    ok=$(grep -c ': OK' "$tmp/a.txt")
    if cmp -s "$tmp/a.txt" "$tmp/b.txt"; then
        echo "ok   seed $seed: $count inputs ($ok parse) give the same output"
    else
        echo "FAIL seed $seed:"; diff "$tmp/a.txt" "$tmp/b.txt" | head -20; status=1
    fi
done
exit $status
