#!/bin/sh
# MoxyScript (.mxys): top-level statements, args and exit status, a #! line, includes
# of .mxy files and std, error locations, and the script cache (a hit runs without
# compiling, an edited include rebuilds, the cache stays bounded). Everything happens
# under a scratch MOXY_CACHE and TMPDIR. Run from the repository root:
#   sh tests/script/run.sh
set -e
moxy=$(cd "$(dirname "${MOXY:-./build/moxy}")" && pwd)/$(basename "${MOXY:-./build/moxy}")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export MOXY_CACHE="$dir/cache" TMPDIR="$dir/tmp"
unset XDG_CACHE_HOME CFLAGS MOXY_TIME
mkdir "$TMPDIR"
cd "$dir"

posix=1
case "$(uname)" in MINGW* | MSYS* | CYGWIN*) posix=0 ;; esac
fail() { echo "script: $1" >&2; [ -f log ] && cat log >&2; exit 1; }
entries() { ls "$MOXY_CACHE/scripts" | wc -l | tr -d ' '; }
# the eviction never takes an entry used in the last minute, so age them instead of waiting
age() { for d in "$MOXY_CACHE/scripts"/*; do touch -t 202001010000 "$d"; done; }
# runs a script with stage timings on stderr (log) and its output in `got`; its exit
# status is left in rc
run() { with MOXY_TIME=1 -- "$@"; }
# the same with variables set for that run only: with A=1 B=2 -- args
with() {
  vars=""
  while [ "$1" != "--" ]; do vars="$vars $1"; shift; done
  shift
  set +e
  # shellcheck disable=SC2086
  env $vars MOXY_TIME=1 "$moxy" "$@" > got 2> log
  rc=$?
  set -e
  return 0
}
same() { [ "$(tr -d '\r' < got)" = "$1" ] || { cat got >&2; fail "$2"; }; }

# statements, declarations in any order, args, an include and std
cat > lib.mxy << 'EOF'
int square(int n) { return n * n; }
EOF
cat > main.mxys << 'EOF'
#!/usr/bin/env moxy
#include "lib.mxy"
#include "std/string.mxy"

struct Pair { int a; int b; }

static int calls = 0;

int add(Pair p) {
    calls++;
    return p.a + p.b;
}

string who = args.len > 1 ? args[1] : "world";
print("hello, \(who)")
Pair p = Pair{ .a = 2, .b = 3 };
print(add(p), square(add(p)), calls)
print(reverse("duol"))
print(args.len)
EOF
run main.mxys; [ $rc = 0 ] || fail "main.mxys failed"
same "hello, world
5 25 2
loud
1" "main.mxys printed the wrong lines"
grep -q "moxy: moxy " log || fail "the first run did not compile"
run run main.mxys you two; [ $rc = 0 ] || fail "moxy run main.mxys failed"
same "hello, you
5 25 2
loud
3" "moxy run main.mxys with arguments"

# a second run with the same inputs starts the cached program without compiling
run main.mxys; [ $rc = 0 ] || fail "the second run failed"
grep -q "moxy: cached" log || fail "the second run was not a cache hit"
grep -q "moxy: moxy " log && fail "the second run compiled again"
[ "$(entries)" = 1 ] || fail "one script should make one cache entry, got $(entries)"
ls "$MOXY_CACHE/scripts"/*/ | grep -Eqv "^bin|^inputs$|^$" && fail "an entry holds more than the program and its inputs"

# editing an included file rebuilds; so does a different build mode
printf 'int square(int n) { return n * n + 1; }\n' > lib.mxy
run main.mxys; [ $rc = 0 ] || fail "the run after editing lib.mxy failed"
grep -q "moxy: moxy " log || fail "editing an included file did not rebuild"
grep -q "^5 26 2$" got || fail "the rebuild did not see the edit"
run main.mxys; [ $rc = 0 ] || fail "the run after the rebuild failed"
grep -q "moxy: cached" log || fail "the rebuilt entry was not reused"
run run --release main.mxys; [ $rc = 0 ] || fail "moxy run --release main.mxys failed"
grep -q "moxy: moxy " log || fail "--release reused the debug build"

# exit status: 0 at the end, a top-level return, exit(), and a panic
printf 'print("a")\nreturn 3\n' > ret.mxys
run ret.mxys
[ $rc = 3 ] || fail "return 3 gave $rc"
printf '#include <stdlib.h>\nprint("b")\nexit(4)\nprint("not reached")\n' > ex.mxys
run ex.mxys
[ $rc = 4 ] || fail "exit(4) gave $rc"
same "b" "exit(4) printed the wrong lines"
printf 'int[] xs = [1];\nprint(xs[3])\n' > oops.mxys
run oops.mxys
[ $rc != 0 ] || fail "a panic exited 0"
grep -q "oops.mxys:2:" log || fail "the panic does not name the script line"

# errors point at the script's own lines, counting the #! line
printf '#!/usr/bin/env moxy\nprint("ok")\nint n = "text";\n' > bad.mxys
run bad.mxys
[ $rc != 0 ] || fail "bad.mxys compiled"
grep -q -- "--> bad.mxys:3:9" log || fail "the error is not at bad.mxys:3:9"
"$moxy" check bad.mxys > log 2>&1 && fail "moxy check passed bad.mxys"
grep -q -- "--> bad.mxys:3:9" log || fail "moxy check does not report bad.mxys:3:9"
"$moxy" check main.mxys > log 2>&1 || fail "moxy check failed on main.mxys"
[ -z "$(ls "$TMPDIR")" ] || fail "a failed build left $(ls "$TMPDIR")"

# moxy fmt keeps the #! line, and moxy build makes a program of a script
cp main.mxys fmt.mxys
"$moxy" fmt fmt.mxys > log 2>&1 || fail "moxy fmt failed"
cmp -s main.mxys fmt.mxys || fail "moxy fmt changed main.mxys"
"$moxy" build main.mxys -o built > log 2>&1 || fail "moxy build main.mxys failed"
./built x > got || fail "the built script failed"
grep -q "hello, x" got || fail "the built script printed the wrong lines"

# run as a program through the #! line, with and without the .mxys extension
if [ $posix = 1 ]; then
  mkdir bin
  ln -s "$moxy" bin/moxy
  chmod +x main.mxys
  PATH="$dir/bin:$PATH" ./main.mxys sh > got 2> log || fail "./main.mxys failed"
  grep -q "hello, sh" got || fail "./main.mxys printed the wrong lines"
  cp main.mxys tool
  PATH="$dir/bin:$PATH" ./tool bare > got 2> log || fail "./tool failed"
  grep -q "hello, bare" got || fail "./tool printed the wrong lines"
fi

# a .mxys file is a test file too: its output against a .out file, and its test blocks
mkdir -p proj/tests
printf 'print("x")\ntest "t" { assert(1 + 1 == 2); }\n' > proj/tests/one.mxys
printf 'x\n' > proj/tests/one.out
(cd proj && "$moxy" test > ../log 2>&1) || fail "moxy test with a .mxys test failed"
grep -q "one.mxys ... ok" log || fail "moxy test did not run one.mxys"
grep -q "one.mxys: t ... ok" log || fail "moxy test did not run one.mxys's test block"

# the cache is bounded: MOXY_SCRIPT_KEEP entries at most, and a deleted script's entry goes
rm -rf "$MOXY_CACHE/scripts"
for v in 1 2 3; do
  printf 'print(%s)\n' $v > s$v.mxys
  run s$v.mxys; [ $rc = 0 ] || fail "s$v.mxys failed"
done
[ "$(entries)" = 3 ] || fail "expected 3 entries, got $(entries)"
age
run s1.mxys # a hit marks the entry as used
printf 'print(4)\n' > s4.mxys
with MOXY_SCRIPT_KEEP=2 -- s4.mxys; [ $rc = 0 ] || fail "s4.mxys failed"
[ "$(entries)" = 2 ] || fail "MOXY_SCRIPT_KEEP=2 should leave 2 entries, got $(entries)"
run s1.mxys
grep -q "moxy: cached" log || fail "the most recently used entry was evicted"
age
rm s1.mxys
run s2.mxys; [ $rc = 0 ] || fail "s2.mxys failed"
[ "$(entries)" = 2 ] || fail "expected s2 and s4, got $(entries) entries"
run s4.mxys
grep -q "moxy: cached" log || fail "s4's entry was evicted instead of the deleted script's"
age
with MOXY_SCRIPT_CACHE_MB=1 MOXY_SCRIPT_KEEP=100 -- s3.mxys; [ $rc = 0 ] || fail "s3.mxys failed"
[ "$(entries)" -le 3 ] || fail "MOXY_SCRIPT_CACHE_MB=1 kept $(entries) entries"

# moxy clean reports the scripts and removes them with --cache
"$moxy" clean --cache --dry-run > log 2>&1
grep -q "compiled scripts: [1-3]," log || fail "moxy clean --dry-run does not list the scripts"
"$moxy" clean --cache > log 2>&1
[ ! -d "$MOXY_CACHE/scripts" ] || fail "moxy clean --cache left the scripts"

# tcc, when one is installed, builds the scripts it can
tcc=${MOXY_TCC:-$(command -v tcc || true)}
if [ $posix = 1 ] && [ -n "$tcc" ] && [ "$tcc" != 0 ]; then
  with MOXY_TCC="$tcc" -- main.mxys t; [ $rc = 0 ] || fail "main.mxys with tcc failed"
  grep -q "moxy: tcc " log || fail "tcc did not build main.mxys"
  grep -q "hello, t" got || fail "the tcc build printed the wrong lines"
  with MOXY_TCC="$tcc" -- main.mxys; [ $rc = 0 ] || fail "the second tcc run failed"
  grep -q "moxy: cached" log || fail "the tcc build was not reused"
fi
echo "  script ok"
