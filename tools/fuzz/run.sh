#!/bin/sh
# Runs the libFuzzer target (build/fuzz/moxyfuzz, built by `make fuzz`) on one stage
# of the pipeline, bounded in time, memory and disk. From the repository root:
#
#   sh tools/fuzz/run.sh [stage] [seconds] [jobs]
#
#   stage    lex, parse, check or emit (default emit; each runs every stage before it)
#   seconds  total time (default 60)
#   jobs     parallel fuzzing processes (default 2)
#
# The corpus lives in build/fuzz/corpus/<stage>, seeded from tests/, examples/ and
# std/, and is kept between runs. A crash, sanitizer report, hang (10 s), single
# allocation of 2 GB or worker past 4 GB stops the run and leaves the input in
# build/fuzz/crashes/; reproduce one with `build/fuzz/moxyfuzz <file>`.

set -e
stage=${1:-emit}
secs=${2:-60}
jobs=${3:-2}
fuzz=build/fuzz/moxyfuzz
corpus=build/fuzz/corpus/$stage
seeds=build/fuzz/seeds
crashes=build/fuzz/crashes

test -x "$fuzz" || { echo "no $fuzz; run make fuzz"; exit 2; }
mkdir -p "$corpus" "$crashes" "$seeds"

# one flat seed directory (libFuzzer does not recurse)
if [ -z "$(ls "$seeds")" ]; then
    find tests examples std -name '*.mxy' -size -64k | while read -r f; do
        cp "$f" "$seeds/$(echo "$f" | tr '/' '.')"
    done
fi

# fuzz inputs can write through #include paths only by reading; cap output files anyway
ulimit -f 2000000
ulimit -c 0

# the compiler never frees a program's AST, so memory grows with each input;
# -fork restarts the workers, which keeps most of that growth from reading as an
# OOM (an oom- finding that runs alone in little memory is that growth)
export ASAN_OPTIONS="detect_leaks=0:quarantine_size_mb=64:allocator_may_return_null=1:abort_on_error=0"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
export MOXY_FUZZ_STAGE=$stage

# FUZZ_KEEPGOING=1 (long runs) records every finding instead of stopping at the first
keep=
if [ "${FUZZ_KEEPGOING:-0}" = 1 ]; then
    keep="-ignore_crashes=1 -ignore_timeouts=1 -ignore_ooms=1"
fi

"$fuzz" \
    -fork="$jobs" $keep \
    -max_total_time="$secs" \
    -timeout=10 \
    -rss_limit_mb=4096 \
    -malloc_limit_mb=2048 \
    -max_len=16384 \
    -close_fd_mask=2 \
    -dict=tools/fuzz/moxy.dict \
    -artifact_prefix="$crashes/" \
    "$corpus" "$seeds"

# keep the corpus bounded: merge it down to the inputs that add coverage
if [ "$(du -sk "$corpus" | cut -f1)" -gt 65536 ]; then
    rm -rf "$corpus.min" && mkdir -p "$corpus.min"
    "$fuzz" -merge=1 -timeout=10 -rss_limit_mb=2048 -close_fd_mask=2 "$corpus.min" "$corpus" > /dev/null 2>&1
    rm -rf "$corpus" && mv "$corpus.min" "$corpus"
fi

# a slow unit is a report, not a failure: on a busy machine any input can take 10 s
rm -f "$crashes"/slow-unit-*
if [ -n "$(ls "$crashes")" ]; then
    echo "fuzz: findings in $crashes"
    exit 1
fi
