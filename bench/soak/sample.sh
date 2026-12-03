#!/bin/sh
# Runs one soak workload and samples it from /proc, for a Linux machine
# without bun. Judge the samples afterwards with bench/soak.ts --judge.
# Memory there is VmRSS, so mem repeats rss.
#
#   sh bench/soak/sample.sh build/soak/http 14400 build/soak/http.csv [every]
set -e
bin=$1
seconds=$2
out=$3
every=${4:-10}
log="$out.log"
"$bin" "$seconds" > "$log" 2>&1 &
pid=$!
trap 'kill $pid 2>/dev/null' EXIT INT TERM
start=$(date +%s)
echo "t,rss,mem,fds,threads,stacks" > "$out"
while kill -0 "$pid" 2>/dev/null; do
    rss=$(awk '/^VmRSS:/ { print $2 * 1024 }' "/proc/$pid/status" 2>/dev/null) || break
    threads=$(awk '/^Threads:/ { print $2 }' "/proc/$pid/status" 2>/dev/null) || break
    fds=$(ls "/proc/$pid/fd" 2>/dev/null | wc -l)
    stacks=$(grep -o 'stacks=-*[0-9]*' "$log" | tail -n 1 | cut -d= -f2)
    [ -n "$rss" ] && echo "$(($(date +%s) - start)),$rss,$rss,$fds,$threads,${stacks:--1}" >> "$out"
    sleep "$every"
done
wait "$pid"
