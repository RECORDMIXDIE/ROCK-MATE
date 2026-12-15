#!/usr/bin/env bash
# ROCK-MATE (RECORDMIXDIE): drops an engine into this repository without touching the shell, the editor or the route.
#
#   scripts/assemble_from_workspace.sh                       # the STUB engine kept in engine-stub/ (kind STUB)
#   RM_ENGINE_ROOT=/home/claude/rockmate-work scripts/assemble_from_workspace.sh        # the algo engineer's REFERENCE
#   RM_ENGINE_ROOT=/home/claude/rockmate-work/cpu scripts/assemble_from_workspace.sh    # the CPU expert's OPTIMISED
#
# Variables (all optional):
#   RM_ENGINE_ROOT   where the engine is. Either a folder holding dsp/ (the engine's .cpp / .h files) and, optionally,
#                    engine/RmParams.cpp, or (the stub) a folder holding the .cpp / .h files themselves.
#                    Default: engine-stub/ of this repository.
#   RM_ENGINE_KIND   STUB, REFERENCE or OPTIMISED: what engine/ENGINE_SOURCE.txt records and what the workflow names the
#                    package after (STUB -> ..._STUB_ENGINE_ROUTE_TEST.pkg, REFERENCE -> ..._REFERENCE_ENGINE_ROUTE_TEST.pkg,
#                    OPTIMISED -> ..._PREVIEW.pkg). Default: STUB for engine-stub/, REFERENCE for a folder named like the
#                    workspace root, OPTIMISED for a folder named cpu.
#   RM_CONTRACT      the lead's contract header. Default: /home/claude/rockmate-work/EngineAPI.h if it exists, otherwise
#                    engine/EngineAPI.h of this repository (unchanged).
#
# What it writes (nothing else in the repository is touched):
#   dsp/                      mirrored from the engine's sources (*.cpp, *.h, *.hpp, *.inc); RmParams.cpp is moved to engine/
#   engine/RmParams.cpp       the engine's parameter table (dsp/RmParams.cpp or engine/RmParams.cpp of the root)
#   engine/EngineAPI.h        the contract (RM_CONTRACT); an engine root that carries its own copy must be byte-identical
#   engine/ENGINE_SOURCE.txt  kind, origin, and a SHA-256 for every file in dsp/ and engine/ (the workflow checks them)
# Run `git status` afterwards to see what changed. Never copies build folders, audio or files above 3000 kB.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="${RM_ENGINE_ROOT:-$REPO/engine-stub}"
fail() { echo "assemble: $*" >&2; exit 1; }
ROOT="$(cd "$ROOT" 2>/dev/null && pwd)" || fail "engine root not found: ${RM_ENGINE_ROOT:-}"

if [ -n "${RM_CONTRACT:-}" ]; then CONTRACT="$RM_CONTRACT"
elif [ -f /home/claude/rockmate-work/EngineAPI.h ]; then CONTRACT=/home/claude/rockmate-work/EngineAPI.h
else CONTRACT="$REPO/engine/EngineAPI.h"; fi
[ -f "$CONTRACT" ] || fail "contract header not found: $CONTRACT"

if [ -d "$ROOT/dsp" ]; then SRC="$ROOT/dsp"; else SRC="$ROOT"; fi
if [ -n "${RM_ENGINE_KIND:-}" ]; then KIND="$RM_ENGINE_KIND"
elif [ "$ROOT" = "$REPO/engine-stub" ]; then KIND=STUB
elif [ "$(basename "$ROOT")" = "cpu" ]; then KIND=OPTIMISED
else KIND=REFERENCE; fi
case "$KIND" in STUB|REFERENCE|OPTIMISED) ;; *) fail "RM_ENGINE_KIND must be STUB, REFERENCE or OPTIMISED, got: $KIND" ;; esac

PARAMS=""
for cand in "$SRC/RmParams.cpp" "$ROOT/engine/RmParams.cpp"; do
    if [ -f "$cand" ]; then PARAMS="$cand"; break; fi
done
[ -n "$PARAMS" ] || fail "no RmParams.cpp in $SRC or $ROOT/engine (the parameter table is part of the engine)"
ls "$SRC"/*.cpp > /dev/null 2>&1 || fail "no .cpp files in $SRC"
for own in "$SRC/EngineAPI.h" "$ROOT/engine/EngineAPI.h"; do
    if [ -f "$own" ] && ! cmp -s "$own" "$CONTRACT"; then fail "$own differs from the contract $CONTRACT"; fi
done
case "$REPO/" in "$ROOT"/*) [ "$ROOT" = "$REPO/engine-stub" ] || fail "the repository must not live inside the engine root" ;; esac

echo "assemble: engine root $ROOT  (kind $KIND)"
echo "assemble: sources     $SRC"
echo "assemble: parameters  $PARAMS"
echo "assemble: contract    $CONTRACT"

rm -rf "$REPO/dsp"
mkdir -p "$REPO/dsp" "$REPO/engine"
( cd "$SRC" && find . -maxdepth 1 -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.hpp' -o -name '*.inc' \) \
      ! -name 'RmParams.cpp' ! -name 'EngineAPI.h' -print ) | LC_ALL=C sort | while IFS= read -r f; do
    kb=$(( ( $(wc -c < "$SRC/$f") + 1023 ) / 1024 ))
    [ "$kb" -le 3000 ] || fail "$SRC/$f is larger than 3000 kB"
    cp -p "$SRC/$f" "$REPO/dsp/$f"
done
ls "$REPO"/dsp/*.cpp > /dev/null 2>&1 || fail "no engine .cpp landed in dsp/"
cp -p "$PARAMS" "$REPO/engine/RmParams.cpp"
if ! cmp -s "$CONTRACT" "$REPO/engine/EngineAPI.h"; then cp -p "$CONTRACT" "$REPO/engine/EngineAPI.h"; fi
# Ninja compares file times: an older copy replacing a newer object must still be rebuilt
touch "$REPO"/dsp/* "$REPO/engine/RmParams.cpp"

{
    echo "kind: $KIND"
    case "$KIND" in
        STUB)
            echo "note: the shell owner's ENGINE STUB (engine-stub/): the contract implemented at the interface level with"
            echo "note: deliberately trivial sine / noise blips. A package built from it is a ROUTE TEST of the build, test,"
            echo "note: packaging and install route and is NOT FOR THE USER." ;;
        REFERENCE)
            echo "note: the algo engineer's REFERENCE engine. A package built from it is a ROUTE TEST unless the lead decides"
            echo "note: otherwise; it is NOT FOR THE USER until the CPU expert's OPTIMISED engine replaces it." ;;
        OPTIMISED)
            echo "note: the CPU expert's optimised drop-in for the reference engine (same contract header)." ;;
    esac
    echo "assembled from: $SRC, $PARAMS, $CONTRACT"
    echo "sha256:"
    ( cd "$REPO" && find dsp engine -type f ! -name ENGINE_SOURCE.txt | LC_ALL=C sort | while IFS= read -r f; do
        if command -v sha256sum > /dev/null 2>&1; then sha256sum "$f"; else shasum -a 256 "$f"; fi
      done )
} > "$REPO/engine/ENGINE_SOURCE.txt"

echo "assemble: done. engine $KIND: $(find "$REPO/dsp" -maxdepth 1 -name '*.cpp' | wc -l | tr -d ' ') source(s) in dsp/."
echo "assemble: review with: git -C \"$REPO\" status --short"
