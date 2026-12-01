#!/bin/sh
# Builds test/sample.mxy, stops in stop(), and compares what LLDB prints with test/lldb.expected.
# Needs lldb with permission to debug (a normal developer shell).  Addresses are normalised.
#   sh test/run.sh            compare
#   sh test/run.sh --update   rewrite lldb.expected
set -e
here=$(cd "$(dirname "$0")" && pwd)
moxy=${MOXY:-$here/../../../build/moxy}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

"$moxy" build "$here/sample.mxy" -o "$tmp/sample"
vars="s empty words l none grid flags cs fs ds ls m m2 ml sh sc sd shapes mt w k r e g nv p ann ben nobody people oi onone os osh oann ol om"
lldb -b \
  -o "command script import $here/../moxylldb.py" \
  -o "b stop" -o "run" -o "up" \
  -o "frame variable $vars" \
  -o "p sh" -o "p ann" -o "v -P 2 l" \
  "$tmp/sample" </dev/null 2>&1 \
  | sed -n '/^(lldb) frame variable/,$p' \
  | sed -e 's/0x[0-9a-f][0-9a-f]*/0xADDR/g' -e '/^Process .* exited/d' -e '/^(lldb) quit/d' > "$tmp/out"

if [ "$1" = "--update" ]; then
  cp "$tmp/out" "$here/lldb.expected"
  echo "updated lldb.expected"
  exit 0
fi
if diff -u "$here/lldb.expected" "$tmp/out"; then
  echo "lldb formatter output matches"
else
  echo "lldb formatter output differs" >&2
  exit 1
fi
