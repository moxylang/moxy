#!/bin/sh
# Builds every variant of the sample and checks each prints the same line.
# usage: MOXY=/path/to/moxy sh check.sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
MOXY=${MOXY:-moxy}
want="4 words: the quick  brown fox"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

expect() {
    got=$("$1")
    [ "$got" = "$want" ] || { echo "FAIL $2: got '$got'" >&2; exit 1; }
    echo "ok   $2"
}

copy() { mkdir -p "$tmp/$1"; cp -R "$here/$1/." "$tmp/$1/"; }

for v in before after library; do copy $v; done

(cd "$tmp/before" && make >/dev/null) && expect "$tmp/before/app" "make, plain C"
(cd "$tmp/after" && make MOXY="$MOXY" >/dev/null) && expect "$tmp/after/app" "make, one file in Moxy"
(cd "$tmp/library" && make MOXY="$MOXY" >/dev/null) && expect "$tmp/library/app" "make, Moxy static library"

if command -v cmake >/dev/null 2>&1; then
    export PATH="$(dirname "$MOXY"):$PATH"
    for v in before after; do
        cmake -S "$tmp/$v" -B "$tmp/$v/cm" >/dev/null && cmake --build "$tmp/$v/cm" >/dev/null
        expect "$tmp/$v/cm/app" "cmake, $v"
    done
else
    echo "skip cmake (not installed)"
fi

if command -v meson >/dev/null 2>&1 && command -v ninja >/dev/null 2>&1; then
    export PATH="$(dirname "$MOXY"):$PATH"
    meson setup "$tmp/after/mb" "$tmp/after" >/dev/null && meson compile -C "$tmp/after/mb" >/dev/null
    expect "$tmp/after/mb/app" "meson, after"
else
    echo "skip meson (not installed)"
fi
