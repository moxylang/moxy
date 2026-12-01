#!/bin/sh
# Checks that two compilers emit byte-identical C, warnings and exit codes for every
# .mxy file in the repository (tests, examples, bench, std, tools, the compiler itself).
# Use it before and after a change that must not alter output, such as a speedup:
#
#   cp build/moxy /tmp/moxy.old && make && sh scripts/emitsame.sh /tmp/moxy.old build/moxy
set -u
old=${1:?usage: emitsame.sh old-moxy new-moxy}
new=${2:?usage: emitsame.sh old-moxy new-moxy}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
n=0
bad=0
for f in src/main.mxy $(find tests examples bench std tools playground -name '*.mxy' | sort); do
  for flags in "" "--no-lines"; do
    "$old" emit $flags "$f" > "$tmp/a.c" 2> "$tmp/a.err"; echo $? >> "$tmp/a.err"
    "$new" emit $flags "$f" > "$tmp/b.c" 2> "$tmp/b.err"; echo $? >> "$tmp/b.err"
    n=$((n + 1))
    if ! cmp -s "$tmp/a.c" "$tmp/b.c" || ! cmp -s "$tmp/a.err" "$tmp/b.err"; then
      echo "differs: emit $flags $f"
      bad=$((bad + 1))
    fi
  done
done
echo "$n emits compared, $bad differ"
[ "$bad" -eq 0 ]
