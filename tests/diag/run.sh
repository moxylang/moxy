#!/bin/sh
# diagnostics outside `moxy test`: the code registry check (every diagnostic has a
# code, a docs entry whose examples compile as they claim, and a test), moxy
# explain, and the codes a .err file can't express: a file that can't be read,
# code nested past the compiler's stack, code generation errors, lint warnings,
# and an internal compiler error.
# Run from the repository root: sh tests/diag/run.sh
set -e
moxy=${MOXY:-./build/moxy}
case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*)
  echo "  diag skipped on Windows"
  exit 0
  ;;
esac
out=$(mktemp -d)
trap 'chmod -R u+rw "$out"; rm -rf "$out"' EXIT
fail() {
  [ -f "$out/log" ] && cat "$out/log"
  echo "diag: $1" >&2
  exit 1
}

$moxy run scripts/diagcheck.mxy "$moxy"

# moxy explain
$moxy explain E0805 > "$out/log" || fail "explain E0805 failed"
head -1 "$out/log" | grep -q "^E0805: match is not exhaustive; missing <" || fail "explain E0805 has the wrong title"
grep -q "Color::Blue => " "$out/log" || fail "explain E0805 left out the example"
$moxy explain e0805 > /dev/null || fail "explain takes lowercase codes"
if $moxy explain E9999 > "$out/log" 2>&1; then fail "explain accepted an unknown code"; fi
grep -q "no diagnostic has the code 'E9999'" "$out/log" || fail "explain E9999 message"
$moxy explain --list > "$out/log"
grep -q "^W0101  unused variable '<name>'$" "$out/log" || fail "explain --list misses W0101"

# E0002: a file that exists but can't be read, and a missing root file
printf '#include "locked.mxy"\nvoid main() {}\n' > "$out/main.mxy"
printf 'int x = 1;\n' > "$out/locked.mxy"
chmod 000 "$out/locked.mxy"
if ! cat "$out/locked.mxy" > /dev/null 2>&1; then
  if $moxy check "$out/main.mxy" > "$out/log" 2>&1; then fail "an unreadable include compiled"; fi
  grep -q "error\[E0002\]: cannot read '.*locked.mxy'" "$out/log" || fail "no E0002 for an unreadable include"
fi
chmod 644 "$out/locked.mxy"
if $moxy check "$out/nothere.mxy" > "$out/log" 2>&1; then fail "a missing file compiled"; fi
grep -q "error\[E0002\]: cannot read '.*nothere.mxy'" "$out/log" || fail "no E0002 for a missing file"

# E0003: parentheses nested past the compiler's stack are an error at the
# innermost one, not a crash (the stack limit is fixed so the depth is enough)
awk 'BEGIN { s = "int x = "; for (i = 0; i < 200000; i++) s = s "("; s = s "1"; for (i = 0; i < 200000; i++) s = s ")"; print s ";" }' > "$out/deep.mxy"
set +e
(ulimit -s 8192 2> /dev/null; $moxy check "$out/deep.mxy") > "$out/log" 2>&1
rc=$?
set -e
[ $rc -eq 1 ] || fail "deep nesting exited with $rc, not 1"
grep -q "^error\[E0003\]: this code is nested too deeply to compile" "$out/log" || fail "no E0003 for deep nesting"
grep -q "  --> .*deep.mxy:1:" "$out/log" || fail "E0003 has no location"

# E0901: gate nesting is checked by code generation, which a .err test doesn't run
awk 'BEGIN { s = "void main() { "; for (i = 0; i < 70; i++) s = s "gate { "; for (i = 0; i < 70; i++) s = s "} "; print s "}" }' > "$out/gates.mxy"
if $moxy emit "$out/gates.mxy" -o "$out/gates.c" > "$out/log" 2>&1; then fail "70 nested gates compiled"; fi
grep -q "error\[E0901\]: gates are nested more than" "$out/log" || fail "no E0901"

# W01xx: lint warnings, which moxy test doesn't turn on
cat > "$out/lint.mxy" << 'EOF'
void main() {
    int unused = 1;
    int x = 2;
    if (x > 1) {
    }
    for (int i = 0; i < 2; i++) {
        int x = i;
        print(x);
    }
    print(x);
}
EOF
$moxy lint "$out/lint.mxy" > "$out/log" 2>&1 || true
grep -q "warning\[W0101\]: unused variable 'unused'" "$out/log" || fail "no W0101"
grep -q "warning\[W0102\]: empty if body" "$out/log" || fail "no W0102"
grep -q "warning\[W0103\]: 'x' shadows a variable declared at line 3" "$out/log" || fail "no W0103"

# a crash in the compiler is an internal compiler error (exit 70), not a bare
# signal: a compile blocked opening a FIFO stands in for a compiler bug
if mkfifo "$out/fifo.mxy" 2> /dev/null; then
  $moxy check "$out/fifo.mxy" > "$out/log" 2>&1 &
  pid=$!
  sleep 1
  kill -SEGV $pid
  set +e
  wait $pid
  rc=$?
  set -e
  [ $rc -eq 70 ] || fail "a compiler crash exited with $rc, not 70"
  grep -q "^error: internal compiler error: the compiler crashed" "$out/log" || fail "no internal compiler error"
  grep -q "this is a bug in moxy, not in your program" "$out/log" || fail "the internal compiler error has no note"
fi
echo "  diag ok"
