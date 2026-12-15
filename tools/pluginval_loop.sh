#!/usr/bin/env bash
# ROCK-MATE tools (Linux): runs pluginval N times on a bundle under gdb and keeps the evidence of any crash: the exit
# status of every run, and for a run that receives a signal the backtrace of every thread and the list of shared
# libraries still loaded at that moment (whether ROCK-MATE.so was still mapped, i.e. whether the crash happened inside
# the plug-in or after it was unloaded).
#
#   tools/pluginval_loop.sh <pluginval> <ROCK-MATE.vst3> <strictness> <runs> <out dir> [extra pluginval args...]
#   PV_PRELOAD=/usr/lib/x86_64-linux-gnu/libasan.so.8 tools/pluginval_loop.sh ...   (an ASan-instrumented bundle)
#
# Needs xvfb-run and gdb. Each run gets its own random seed (pluginval's default); the seed is in each run's log.
set -uo pipefail
[ $# -ge 5 ] || { sed -n '2,10p' "$0" >&2; exit 2; }
PV="$1"; BUNDLE="$2"; STRICT="$3"; RUNS="$4"; OUT="$5"; shift 5
mkdir -p "$OUT"
summary="$OUT/summary.txt"
: > "$summary"
ok=0; failed=0; crashed=0
for i in $(seq 1 "$RUNS"); do
    log="$OUT/run_$i.txt"
    env_args=()
    if [ -n "${PV_PRELOAD:-}" ]; then env_args=(-ex "set environment LD_PRELOAD=$PV_PRELOAD"); fi
    timeout 1800 xvfb-run -a -s "-screen 0 1920x1200x24" gdb -q -batch -nx \
        "${env_args[@]}" \
        -ex "set pagination off" -ex "handle SIGPIPE nostop noprint" -ex "handle SIG32 nostop noprint" -ex "handle SIG34 nostop noprint" \
        -ex run \
        -ex "printf \"=== GDB: program state after run\\n\"" -ex "info program" \
        -ex "thread apply all bt 30" -ex "info sharedlibrary" \
        --args "$PV" --strictness-level "$STRICT" --validate-in-process --timeout-ms 600000 "$@" --validate "$BUNDLE" > "$log" 2>&1
    if grep -q "exited normally\|exited with code 00" "$log"; then
        if grep -q "^SUCCESS" "$log"; then ok=$((ok + 1)); r="ok"; else failed=$((failed + 1)); r="exit 0 without SUCCESS"; fi
    elif grep -q "received signal" "$log"; then
        crashed=$((crashed + 1))
        sig="$(grep -m1 "received signal" "$log")"
        loaded="no"; sed -n '/^From *To *Syms Read/,$p' "$log" | grep -q "ROCK-MATE.so" && loaded="yes"
        r="CRASH: $sig; SUCCESS printed before: $(grep -q '^SUCCESS' "$log" && echo yes || echo no); ROCK-MATE.so still loaded: $loaded"
    else
        failed=$((failed + 1)); r="FAILED ($(grep -m1 -E 'exited with code|FAIL|!!!' "$log" || echo 'see log'))"
    fi
    echo "run $i: $r" | tee -a "$summary"
done
echo "TOTAL: $RUNS runs, $ok passed, $failed failed, $crashed crashed (strictness $STRICT; extra args: $*)" | tee -a "$summary"
[ $failed -eq 0 ] && [ $crashed -eq 0 ]
