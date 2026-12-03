#!/bin/sh
# Starts a built moxylsp, sends `initialize` and checks that it answers with its
# capabilities. For binaries the full test (lsp.mxys) can't drive, such as release
# builds for another target: sh tools/moxylsp/tests/smoke.sh path/to/moxylsp
set -eu
server="${1:-tools/moxylsp/moxylsp}"
body='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"capabilities":{}}}'
out="$(printf 'Content-Length: %d\r\n\r\n%s' "${#body}" "$body" | "$server")"
case "$out" in
  *'"capabilities"'*) echo "  moxylsp answers initialize" ;;
  *) echo "moxylsp did not answer initialize: $out" >&2; exit 1 ;;
esac
