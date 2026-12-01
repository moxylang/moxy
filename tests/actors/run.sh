#!/bin/sh
# actors outside `moxy test`, which fails any program with a leak report: a
# panic caught in a message abandons what its frames held, and the debug
# leak report says panics were caught. Run from the repository root:
# sh tests/actors/run.sh
set -e
moxy=${MOXY:-./build/moxy}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

cat > "$out/leak.mxy" <<'MXY'
ref struct Node { int v; }

actor Holder {
    int fail() {
        Node n = Node{ .v = 1 };
        panic("lost \(n.v)");
        return 0;
    }
}

int main() {
    Holder h = Holder{};
    Result<int> r = await h.fail().result();
    print(r.is_err());
    return 0;
}
MXY
$moxy run "$out/leak.mxy" > "$out/stdout" 2> "$out/stderr" || true
grep -q "^true" "$out/stdout" || { cat "$out/stderr"; echo "actors: the failed call wasn't an Err" >&2; exit 1; }
grep -q "leak: 1 Node object still alive" "$out/stderr" || { cat "$out/stderr"; echo "actors: no leak reported for the abandoned frame" >&2; exit 1; }
grep -q "note: 1 panic was caught in actor messages" "$out/stderr" || { cat "$out/stderr"; echo "actors: the leak report didn't note the caught panic" >&2; exit 1; }
echo "  actors ok"
