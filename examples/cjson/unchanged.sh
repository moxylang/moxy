#!/bin/sh
# Steps 1 and 2 of the port, on cJSON.c exactly as released:
#   1. rename cJSON.c to cjson.mxy, compile it with moxy, and run all of
#      cJSON's unit tests against the generated C;
#   2. run `moxy fix` on it and show what it rewrites or suggests.
#   CJSON=/path/to/cJSON MOXY=/path/to/moxy sh unchanged.sh
set -u
MOXY=${MOXY:-moxy}
CC=${CC:-cc}
: "${CJSON:?set CJSON to a cJSON 1.7.19 checkout}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

cp "$CJSON/cJSON.c" "$tmp/cjson.mxy"
cp "$CJSON/cJSON.h" "$CJSON/cJSON_Utils.h" "$CJSON/cJSON_Utils.c" "$tmp/"
cmp -s "$CJSON/cJSON.c" "$tmp/cjson.mxy" && echo "cjson.mxy is cJSON.c, byte for byte"
"$MOXY" emit "$tmp/cjson.mxy" -o "$tmp/emitted.c" 2> "$tmp/emit.err" || { cat "$tmp/emit.err"; exit 1; }
echo "moxy emit: $(grep -c '^warning' "$tmp/emit.err") warnings, $(grep -c '^error' "$tmp/emit.err") errors"
grep '^warning' "$tmp/emit.err" | sort | uniq -c | sed 's/^/    /'

# cJSON's tests include ../cJSON.c; point them at the C that moxy generated
cp -R "$CJSON/tests" "$tmp/tests"
sed 's|#include "../cJSON.c"|#include "../emitted.c"|' "$CJSON/tests/common.h" > "$tmp/tests/common.h"
cd "$tmp/tests"
"$CC" -O0 -w -c unity/src/unity.c -o unity.o || exit 1
pass=0; fail=0; status=0
for f in *.c; do
    t=${f%.c}
    case $t in unity_setup) continue ;; esac
    extra=""
    case $t in json_patch_tests | old_utils_tests | misc_utils_tests) extra=../cJSON_Utils.c ;; esac
    if ! "$CC" -O0 -w -I.. "$f" $extra unity.o -lm -o "$t" 2> "$t.build"; then
        echo "FAIL $t: does not build"; head -5 "$t.build"; status=1; continue
    fi
    ./"$t" > "$t.log" 2>&1
    line=$(grep -E '^[0-9]+ Tests' "$t.log")
    [ -n "$line" ] || { echo "FAIL $t: crashed"; status=1; continue; }
    set -- $line
    pass=$((pass + $1 - $3 - $5)); fail=$((fail + $3))
    [ "$3" = 0 ] || { echo "FAIL $t"; grep ':FAIL' "$t.log"; status=1; }
done
echo "cJSON tests against the generated C: $pass passed, $fail failed"

cd "$tmp"
"$MOXY" fix cjson.mxy > fix.diff 2> fix.err
echo "moxy fix: $(grep -c '^+[^+]' fix.diff) lines added by rewrites"
grep 'suggestion:' fix.err | sed 's/^/    /'
tail -1 fix.err
exit $status
