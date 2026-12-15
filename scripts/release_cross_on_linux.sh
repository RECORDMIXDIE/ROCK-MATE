#!/bin/bash
# One command, on Linux: cross-build ROCK-MATE (x86_64 + arm64), join the slices, seal the bundle, check the slices,
# make the installer and read it back. docs/RELEASE.md, "Cross-build route".
#
#   scripts/release_cross_on_linux.sh /path/to/MacOSX.sdk [deliver-dir]
#
# deliver-dir (default: ../deliver beside this repository) receives
#   RECORDMIXDIE_ROCK-MATE_<version>_macOS_Universal_PREVIEW.pkg         (engine kind OPTIMISED)
#   RECORDMIXDIE_ROCK-MATE_<version>_macOS_Universal_<KIND>_ENGINE_ROUTE_TEST.pkg   (any other kind; needs RM_ROUTE_TEST=1)
# and <package>.logs/ (build, slice checks, imports per slice, inspection, the source state).
# Environment: RM_BUILD_ROOT (absolute; default ../build-cross beside this repository), RM_BOMUTILS (bomutils' build/bin;
# default ../bomutils/build/bin), RM_JUCE_DIR, RM_JOBS (default 2), RM_ROUTE_TEST=1 (a non-OPTIMISED engine),
# RM_SOURCE_NOTE (a line about the source recorded in the logs, e.g. for a tree exported without .git),
# RM_NATIVE_IMPORTS (a folder of imports-<arch>.txt of a native build: the slices' imports are compared with it).
# The SDK is read where it is and never copied. Exit 0 only when the build, every slice check and every inspection check
# passed.
set -euo pipefail
SDK="${1:-}"
[ -n "$SDK" ] && [ -f "$SDK/SDKSettings.json" ] || { echo "usage: $0 /path/to/MacOSX.sdk [deliver-dir]" >&2; exit 2; }
SDK="$(cd "$SDK" && pwd)"
cd "$(dirname "$0")/.."
REPO="$PWD"
PARENT="$(cd .. && pwd)"
DELIVER="${2:-$PARENT/deliver}"
export RM_BUILD_ROOT="${RM_BUILD_ROOT:-$PARENT/build-cross}"
export RM_JOBS="${RM_JOBS:-2}"
BOMBIN="${RM_BOMUTILS:-$PARENT/bomutils/build/bin}"
[ -x "$BOMBIN/mkbom" ] && [ -x "$BOMBIN/ls4mkbom" ] && [ -x "$BOMBIN/dumpbom" ] \
  || { echo "bomutils not found in $BOMBIN (github.com/hogliux/bomutils, built with make; set RM_BOMUTILS)" >&2; exit 2; }
case "$RM_BUILD_ROOT" in "$REPO"/*) case "$RM_BUILD_ROOT" in "$REPO"/build*) ;; *) echo "RM_BUILD_ROOT inside the repository must be a build*/ folder (git-ignored)" >&2; exit 2 ;; esac ;; esac

VERSION="$(sed -n 's/^project(ROCKMATE VERSION \([0-9][0-9.]*\).*/\1/p' CMakeLists.txt | head -n 1)"
KIND="$(sed -n 's/^kind: *//p' engine/ENGINE_SOURCE.txt | head -n 1 | tr -d '[:space:]')"
[ -n "$VERSION" ] && [ -n "$KIND" ] || { echo "cannot read the version (CMakeLists.txt) or the engine kind (engine/ENGINE_SOURCE.txt)" >&2; exit 2; }
ROUTE_ARGS=()
if [ "$KIND" = "OPTIMISED" ]; then
  SUFFIX="PREVIEW"
else
  [ "${RM_ROUTE_TEST:-0}" = "1" ] || { echo "engine kind $KIND is not OPTIMISED: set RM_ROUTE_TEST=1 for a route test" >&2; exit 2; }
  SUFFIX="${KIND}_ENGINE_ROUTE_TEST"; ROUTE_ARGS=(--route-test)
fi
PKG_NAME="RECORDMIXDIE_ROCK-MATE_${VERSION}_macOS_Universal_${SUFFIX}.pkg"
PKG="$DELIVER/$PKG_NAME"
LOGS="$DELIVER/$PKG_NAME.logs"
BUNDLE="$RM_BUILD_ROOT/build-cross-universal/ROCK-MATE.vst3"
mkdir -p "$DELIVER" "$RM_BUILD_ROOT"
rm -rf "$LOGS" "$PKG"; mkdir -p "$LOGS"

{
  echo "date: $(date -u '+%Y-%m-%d %H:%M:%S UTC')"
  echo "commit: $(git rev-parse HEAD 2>/dev/null || echo unknown)${RM_SOURCE_NOTE:+ ($RM_SOURCE_NOTE)}"
  if ! git rev-parse --git-dir >/dev/null 2>&1; then
    echo "working tree: not a git checkout (state unknown)"
  elif [ -n "$(git status --porcelain 2>/dev/null)" ]; then
    echo "working tree: UNCOMMITTED CHANGES (built as they are):"; git status --porcelain | sed 's/^/  /'
  else
    echo "working tree: clean"
  fi
  echo "version: $VERSION   engine: $KIND   package: $PKG_NAME"
  echo "SDK: $(basename "$SDK") ($(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1])).get("Version","?"))' "$SDK/SDKSettings.json"))"
  echo "tools: $(clang-18 --version | head -n 1); $(ld64.lld-18 --version 2>/dev/null | head -n 1 || echo 'ld64.lld (clang-18 finds it)'); $(cmake --version | head -n 1); bomutils at $BOMBIN"
  echo "engine sources:"; sed -n '/^sha256:/,$p' engine/ENGINE_SOURCE.txt | sed 's/^/  /'
} > "$LOGS/source.txt"
cat "$LOGS/source.txt"

echo "== build (x86_64, arm64), join, seal: $LOGS/build.txt"
scripts/cross_build_macos_on_linux.sh "$SDK" > "$LOGS/build.txt" 2>&1 || { tail -n 30 "$LOGS/build.txt"; echo "BUILD FAILED" >&2; exit 1; }
tail -n 4 "$LOGS/build.txt"
echo "== slices: $LOGS/slices.txt"
CMP_ARGS=()
[ -n "${RM_NATIVE_IMPORTS:-}" ] && CMP_ARGS=(--compare "$RM_NATIVE_IMPORTS")
python3 -I scripts/check_slices_on_linux.py "$BUNDLE/Contents/MacOS/ROCK-MATE" --imports-out "$LOGS" "${CMP_ARGS[@]}" > "$LOGS/slices.txt" 2>&1 \
  || { grep -E '^FAIL' "$LOGS/slices.txt"; echo "SLICE CHECKS FAILED" >&2; exit 1; }
tail -n 1 "$LOGS/slices.txt"
echo "== package: $PKG"
scripts/package_installer_on_linux.sh "$BUNDLE" "$VERSION" "$PKG" "$BOMBIN" > "$LOGS/package.txt" 2>&1 \
  || { cat "$LOGS/package.txt"; echo "PACKAGING FAILED" >&2; exit 1; }
cat "$LOGS/package.txt"
echo "== inspect: $LOGS/inspect.txt"
EXTRACT="$RM_BUILD_ROOT/inspect-$SUFFIX"
rm -rf "$EXTRACT"
python3 -I scripts/inspect_pkg_on_linux.py "$PKG" "$EXTRACT" --version "$VERSION" --bundle "$BUNDLE" --bomutils "$BOMBIN" \
  "${ROUTE_ARGS[@]}" > "$LOGS/inspect.txt" 2>&1 || { grep -E '^FAIL' "$LOGS/inspect.txt"; echo "INSPECTION FAILED" >&2; exit 1; }
grep -c '^pass' "$LOGS/inspect.txt" | sed 's/^/inspection checks passed: /'
tail -n 1 "$LOGS/inspect.txt"
(cd "$DELIVER" && sha256sum "$PKG_NAME") | tee "$LOGS/sha256.txt"
echo "Wrote $PKG (cross-built on Linux, sealed ad hoc, unsigned package; not run on any Mac)"
