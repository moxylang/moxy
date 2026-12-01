#!/bin/sh
# Runs cJSON's own unit tests against the Moxy port's C API.
#   CJSON=/path/to/cJSON MOXY=/path/to/moxy sh check.sh
#   CFLAGS="-g -fsanitize=address,undefined" for a sanitizer run
# cJSON's tests include cJSON.c itself; compat/common.h replaces their
# common.h so only cJSON.h is seen. Test files that call cJSON.c's static
# functions can't link against another implementation and are listed as
# skipped; four such tests are cut out of misc_tests.c (see INTERNAL below).
set -u
here=$(cd "$(dirname "$0")" && pwd)
MOXY=${MOXY:-moxy}
CC=${CC:-cc}
CFLAGS=${CFLAGS:-}
: "${CJSON:?set CJSON to a cJSON 1.7.19 checkout}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

PUBLIC="parse_examples parse_with_opts compare_tests cjson_add readme_examples minify_tests misc_tests"
UTILS="json_patch_tests old_utils_tests misc_utils_tests"
PRIVATE="parse_number parse_hex4 parse_string parse_array parse_object parse_value print_string print_number print_array print_object print_value"
INTERNAL="ensure_should_fail_on_failed_realloc skip_utf8_bom_should_skip_bom skip_utf8_bom_should_not_skip_bom_if_not_at_beginning cjson_add_item_to_object_should_not_use_after_free_when_string_is_aliased"

"$MOXY" emit "$here/capi/index.mxy" -o "$tmp/port.c" || exit 1
"$CC" -O2 $CFLAGS -c "$tmp/port.c" -o "$tmp/port.o" || exit 1
cp -R "$CJSON/tests" "$tmp/tests"
cp "$CJSON/cJSON.h" "$CJSON/cJSON_Utils.h" "$CJSON/cJSON_Utils.c" "$tmp/"
cp "$here/compat/common.h" "$tmp/tests/common.h"

# cut a test function (from its definition to the closing brace in column 0)
# and its RUN_TEST line out of a file
cut_test() {
    awk -v name="$2" '
        $0 ~ "^static void " name "\\(void\\)" { skip = 1; next }
        skip && /^}/ { skip = 0; next }
        skip { next }
        $0 ~ "RUN_TEST\\(" name "\\);" { next }
        { print }
    ' "$1" > "$1.cut" && mv "$1.cut" "$1"
}
for t in $INTERNAL; do cut_test "$tmp/tests/misc_tests.c" "$t"; done

cd "$tmp/tests"
"$CC" -O0 -w -c unity/src/unity.c -o unity.o || exit 1
pass=0; fail=0; ran=0; status=0
for t in $PUBLIC $UTILS; do
    extra=""
    case " $UTILS " in *" $t "*) extra=../cJSON_Utils.c ;; esac
    if ! "$CC" -O0 -w $CFLAGS -I.. "$t.c" $extra unity.o ../port.o -lm -o "$t" 2> "$t.build"; then
        echo "FAIL $t: does not build"; sed 's/^/    /' "$t.build" | head -5; status=1; continue
    fi
    ./"$t" > "$t.log" 2>&1
    line=$(grep -E '^[0-9]+ Tests' "$t.log")
    if [ -z "$line" ]; then
        echo "FAIL $t: crashed"; tail -5 "$t.log" | sed 's/^/    /'; status=1; continue
    fi
    set -- $line
    p=$(($1 - $3 - $5)); pass=$((pass + p)); fail=$((fail + $3)); ran=$((ran + 1))
    [ "$3" = 0 ] && echo "ok   $t: $p passed${5:+, $5 ignored}" || {
        echo "FAIL $t: $3 of $1 failed"; grep ':FAIL' "$t.log" | sed 's/^/    /'; status=1; }
done
echo "skipped (test cJSON.c's static functions): $PRIVATE"
echo "cut from misc_tests (test static functions): $INTERNAL"
echo "$pass passed, $fail failed in $ran files"
exit $status
