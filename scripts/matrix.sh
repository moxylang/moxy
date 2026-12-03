#!/bin/sh
# Differential matrix: the suite (tests/, the test blocks in std/, examples/*.mxy)
# built by every C compiler found, at -O0 and -O2, plain and under each sanitizer.
# The oracle is the suite's own expectations (.out, .code, .stderr files); examples
# have none, so each must print what the plain -O0 build with the first compiler
# printed. A sanitizer report fails the test it came from (exit status 86).
# Every cell is a debug build: optimized ones get -DMXY_DEBUG=1, so the
# overflow checks, the leak report and the rest stay on and the expectations
# hold at every level.
#
# Run from the repository root after `make`:
#
#   sh scripts/matrix.sh                                  # everything
#   sh scripts/matrix.sh --cc gcc --opt O2 --san thread   # one cell
#   sh scripts/matrix.sh --cc fast=clang                  # a compiler by command
#
# --cc takes names (appleclang, clang, gcc, zig) or name=command, comma separated or
# repeated; --opt O0,O2; --san none,address,undefined,thread; --suite
# tests,std,examples; -j cells at once (default 4). Logs and summary.md go to --out
# (default a temporary directory, printed at the end): per cell, the run's log
# (tests.log, std.log), each failed test's output under logs/, and each example's
# output under examples/. A test that runs past MOXY_TEST_TIMEOUT seconds (default
# 60, 180 in sanitizer cells) fails as timed out. A compiler that can't build
# and run a sanitized hello world gets "n/a" in that column rather than a failure.
set -u
moxy=$(cd "$(dirname "${MOXY:-./build/moxy}")" && pwd)/$(basename "${MOXY:-./build/moxy}")
root=$(pwd)
ccs=""
space=$IFS
opts="O0,O2"
sans="none,address,undefined,thread"
suites="tests,std,examples"
jobs=${MATRIX_JOBS:-4}
out=""
limit=${MATRIX_TIMEOUT:-5400}

# one cell, run by the parallel driver below: --cell name command opt san dir
if [ "${1:-}" = "--cell" ]; then
  name=$2 cmd=$3 opt=$4 san=$5 dir=$6 suites=$7 ref=$8
  # "-" for no reference: BSD xargs drops an empty argument
  [ "$ref" = - ] && ref=""
  echo "matrix: $name -$opt $san" >&2
  mkdir -p "$dir/tmp" "$dir/examples"
  case $san in
    none) sflags="" ;;
    address) sflags="-fsanitize=address -fno-omit-frame-pointer" ;;
    # null stays recoverable so scripts/matrix/ubsan.supp can let the fault
    # handler's own tests reach their fault; halt_on_error stops on the rest
    undefined) sflags="-fsanitize=undefined -fno-sanitize-recover=all -fsanitize-recover=null" ;;
    thread) sflags="-fsanitize=thread" ;;
  esac
  # zig cc turns UBSan on by itself at -O0, with its own runtime, which reads
  # no suppressions file: null checks are left out there so the fault
  # handler's tests reach their fault (a real null read still faults, and
  # runtime/fault.h reports it as a panic)
  case $cmd in *zig\ cc*) sflags="$sflags -fno-sanitize=null" ;; esac
  export CC="$cmd" CFLAGS="-$opt -g -DMXY_DEBUG=1 $sflags" LDFLAGS="$sflags"
  # each failed test's own stdout and stderr, kept as logs/<test>.out and .err
  export MOXY_CACHE="$dir/cache" TMPDIR="$dir/tmp" MOXY_TEST_LOGS="$dir/logs"
  # the flags above sanitize the tests without moxy test --sanitize, which would
  # raise the time limit itself
  [ "$san" = none ] || export MOXY_TEST_TIMEOUT="${MOXY_TEST_TIMEOUT:-180}"
  # leak detection where LeakSanitizer exists (not Apple clang's ASan)
  leaks=1
  [ "$(uname)" = Darwin ] && [ "$name" = appleclang ] && leaks=0
  export ASAN_OPTIONS="detect_leaks=$leaks:exitcode=86:abort_on_error=0:suppressions=$root/scripts/matrix/asan.supp"
  export LSAN_OPTIONS="suppressions=$root/scripts/matrix/lsan.supp"
  export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1:exitcode=86:abort_on_error=0:suppressions=$root/scripts/matrix/ubsan.supp"
  export TSAN_OPTIONS="exitcode=86:abort_on_error=0:second_deadlock_stack=1:suppressions=$root/scripts/matrix/tsan.supp"
  pass=0 fail=0
  : > "$dir/failures"
  run() { if command -v timeout > /dev/null; then timeout "$limit" "$@"; else "$@"; fi; }
  for s in $(echo "$suites" | tr , ' '); do
    case $s in
      tests | std)
        run "$moxy" test "$s" > "$dir/$s.log" 2>&1
        p=$(sed -n 's/^  \([0-9]*\) passed, \([0-9]*\) failed.*/\1/p' "$dir/$s.log")
        f=$(sed -n 's/^  \([0-9]*\) passed, \([0-9]*\) failed.*/\2/p' "$dir/$s.log")
        # no summary line: the run died or timed out; count it as one failure
        [ -n "$p" ] || { p=0 f=1; echo "$s: no summary (crashed or timed out)" >> "$dir/failures"; }
        pass=$((pass + p)) fail=$((fail + f))
        sed -n 's/^    failed: /'"$s"': /p' "$dir/$s.log" >> "$dir/failures"
        ;;
      examples)
        for f in examples/*.mxy; do
          grep -qE "(void|int) main" "$f" || continue
          e=$(basename "$f" .mxy)
          (cd "$root" && run "$moxy" run "$f" < /dev/null > "$dir/examples/$e.out" 2> "$dir/examples/$e.err")
          rc=$?
          if [ "$rc" -eq 0 ] && { [ -z "$ref" ] || cmp -s "$ref/examples/$e.out" "$dir/examples/$e.out"; }; then
            pass=$((pass + 1))
          else
            fail=$((fail + 1))
            echo "examples: $f (exit $rc)" >> "$dir/failures"
          fi
        done
        ;;
    esac
  done
  echo "$pass $fail" > "$dir/result"
  # the binaries are hundreds of megabytes per cell; the logs are what's kept
  [ -n "${MATRIX_KEEP:-}" ] || rm -rf "$dir/cache" "$dir/tmp"
  exit 0
fi

while [ $# -gt 0 ]; do
  case $1 in
    --cc) ccs="$ccs,$2"; shift ;;
    --opt) opts=$2; shift ;;
    --san) sans=$2; shift ;;
    --suite) suites=$2; shift ;;
    --out) out=$2; shift ;;
    -j) jobs=$2; shift ;;
    *) echo "usage: matrix.sh [--cc names] [--opt O0,O2] [--san ...] [--suite ...] [--out dir] [-j n]" >&2; exit 2 ;;
  esac
  shift
done
[ -x "$moxy" ] || { echo "matrix: no $moxy; run make first" >&2; exit 2; }
[ -n "$out" ] || out=$(mktemp -d)
mkdir -p "$out"
out=$(cd "$out" && pwd)

# the command for a compiler name; empty when it isn't installed
command_for() {
  case $1 in
    *=*) echo "${1#*=}" ;;
    appleclang) [ "$(uname)" = Darwin ] && [ -x /usr/bin/clang ] && echo /usr/bin/clang ;;
    clang)
      if [ "$(uname)" = Darwin ]; then
        for c in /opt/homebrew/opt/llvm/bin/clang /usr/local/opt/llvm/bin/clang; do
          [ -x "$c" ] && { echo "$c"; return; }
        done
      else
        command -v clang
      fi
      ;;
    gcc)
      # macOS's gcc is Apple clang under another name
      [ "$(uname)" = Darwin ] || command -v gcc
      ;;
    # zig 0.14 can't identify macOS 26 and later as the native target; name it
    zig)
      command -v zig > /dev/null || return
      if [ "$(uname)" = Darwin ]; then
        echo "zig cc -target $(uname -m | sed 's/arm64/aarch64/')-macos"
      else
        echo "zig cc"
      fi
      ;;
  esac
}

if [ -z "$ccs" ]; then
  [ "$(uname)" = Darwin ] && ccs="appleclang,clang,zig" || ccs="gcc,clang,zig"
fi

probe=$out/probe
mkdir -p "$probe"
printf '#include <stdio.h>\nint main(void) { printf("ok\\n"); return 0; }\n' > "$probe/hello.c"
# 0 when `cmd` builds and runs a hello world under sanitizer `san`
supports() {
  f=""
  [ "$2" = none ] || f="-fsanitize=$2"
  rm -f "$probe/hello"
  # shellcheck disable=SC2086
  $1 -std=c11 $f "$probe/hello.c" -o "$probe/hello" > "$probe/log" 2>&1 &&
    ASAN_OPTIONS=detect_leaks=0 "$probe/hello" > /dev/null 2>&1
}

cells=$out/cells
: > "$cells"
names=""
ref=""
# split on commas only: a command given as name=command may hold spaces
set -f
IFS=,
for n in $ccs; do
  IFS=$space
  [ -n "$n" ] || continue
  cmd=$(command_for "$n")
  name=${n%%=*}
  if [ -z "$cmd" ]; then
    echo "matrix: $name not found, skipped" >&2
    continue
  fi
  names="$names $name"
  echo "$cmd" > "$out/$name.cmd"
  for o in $(echo "$opts" | tr , ' '); do
    for s in $(echo "$sans" | tr , ' '); do
      d=$out/$name.$o.$s
      rm -rf "$d"
      if ! supports "$cmd" "$s"; then
        mkdir -p "$d" && echo "n/a" > "$d/result"
        continue
      fi
      # the first plain -O0 cell is the examples' reference: it runs first, alone
      if [ -z "$ref" ] && [ "$o" = O0 ] && [ "$s" = none ]; then
        ref=$d
        sh "$0" --cell "$name" "$cmd" "$o" "$s" "$d" "$suites" ""
      else
        printf '%s\t%s\t%s\t%s\t%s\n' "$name" "$cmd" "$o" "$s" "$d" >> "$cells"
      fi
    done
  done
done
IFS=$space
set +f

echo "matrix: $(wc -l < "$cells" | tr -d ' ') more cells, $jobs at a time, logs in $out" >&2
script=$(cd "$(dirname "$0")" && pwd)/$(basename "$0")
# NUL-separated fields so a command with spaces ("zig cc -target ...") stays one argument
while IFS="$(printf '\t')" read -r name cmd o s d; do
  printf '%s\0%s\0%s\0%s\0%s\0%s\0%s\0' "$name" "$cmd" "$o" "$s" "$d" "$suites" "${ref:--}"
done < "$cells" | { [ -s "$cells" ] && xargs -0 -n 7 -P "$jobs" sh "$script" --cell; }

# the table: one row per compiler and level, one column per sanitizer
bad=0
{
  printf '| compiler | opt |'
  for s in $(echo "$sans" | tr , ' '); do printf ' %s |' "$s"; done
  printf '\n|---|---|'
  for s in $(echo "$sans" | tr , ' '); do printf -- '---|'; done
  printf '\n'
  for name in $names; do
    for o in $(echo "$opts" | tr , ' '); do
      printf '| %s | -%s |' "$name" "$o"
      for s in $(echo "$sans" | tr , ' '); do
        r=$(cat "$out/$name.$o.$s/result" 2> /dev/null || echo "missing")
        case $r in
          n/a) printf ' n/a |' ;;
          missing) printf ' did not run |'; bad=1 ;;
          *)
            set -- $r
            [ "$2" -eq 0 ] && printf ' %s/%s |' "$1" $(($1 + $2)) || { printf ' **%s/%s** |' "$1" $(($1 + $2)); bad=1; }
            ;;
        esac
      done
      printf '\n'
    done
  done
} > "$out/summary.md"
cat "$out/summary.md"
for f in "$out"/*/failures; do
  [ -s "$f" ] || continue
  echo
  echo "$(basename "$(dirname "$f")"):"
  sed 's/^/  /' "$f"
done
echo
echo "logs: $out"
exit $bad
