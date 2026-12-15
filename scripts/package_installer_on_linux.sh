#!/bin/bash
# Make the macOS installer (.pkg) for a cross-built "ROCK-MATE.vst3" on Linux.
#
#   scripts/package_installer_on_linux.sh "<ROCK-MATE.vst3>" <version> "<out.pkg>" [bomutils-bin-dir]
#   e.g. scripts/package_installer_on_linux.sh "build-cross-universal/ROCK-MATE.vst3" 0.1.0 \
#            "dist/RECORDMIXDIE_ROCK-MATE_0.1.0_macOS_Universal_PREVIEW.pkg" /tmp/bomutils/build/bin
#
# JIVA 0.1.0 PREVIEW's packager (15 Dec 2026; bomutils c247002), renamed for ROCK-MATE: docs/RELEASE.md, "Cross-build
# route".
#
# Needs: Python 3, and mkbom / ls4mkbom from bomutils (github.com/hogliux/bomutils, built with `make`; pass its build/bin
# directory or put the tools on PATH).
# The package installs "ROCK-MATE.vst3" into /Library/Audio/Plug-Ins/VST3/RECORDMIXDIE/, is not relocatable, and runs
# scripts/pkg/preinstall (the vendor folder's spelling, the copy already there, stray copies) and scripts/pkg/postinstall, which verifies the installed bundle
# (it must arrive sealed: this script refuses a bundle without Contents/_CodeSignature/CodeResources) and writes the
# result to the install log. The package is not signed or notarised.
# The same two scripts as the native route (scripts/make_installer_macos.sh).
# Refused unless RM_ROUTE_TEST=1 (route tests only): a bundle whose engine is not the OPTIMISED one (Contents/Resources/
# ENGINE.txt and ENGINE_SOURCE.txt "kind:", which must agree) or whose editor is not FULL.
# Every path is quoted (kept from the DISCOVER-95 route, whose name held an apostrophe and a space).
set -euo pipefail
[ $# -ge 3 ] || { echo "usage: $0 \"<ROCK-MATE.vst3>\" <version> \"<out.pkg>\" [bomutils-bin-dir]" >&2; exit 2; }
BUNDLE="$1"; VERSION="$2"; OUT="$3"; BOMBIN="${4:-}"
NAME="ROCK-MATE"
BUNDLE_NAME="$NAME.vst3"
here="$(cd "$(dirname "$0")" && pwd)"
[ "$(basename "$BUNDLE")" = "$BUNDLE_NAME" ] || { echo "expected a bundle named $BUNDLE_NAME, got $(basename "$BUNDLE")" >&2; exit 2; }
[ -f "$BUNDLE/Contents/MacOS/$NAME" ] || { echo "no Contents/MacOS/$NAME in $BUNDLE" >&2; exit 2; }
[ -f "$BUNDLE/Contents/Info.plist" ] || { echo "no Contents/Info.plist in $BUNDLE" >&2; exit 2; }
[ -f "$BUNDLE/Contents/_CodeSignature/CodeResources" ] || { echo "the bundle is not sealed (no Contents/_CodeSignature/CodeResources): run scripts/adhoc_seal_bundle_on_linux.py on it (scripts/cross_build_macos_on_linux.sh does)" >&2; exit 2; }
for f in ENGINE.txt EDITOR.txt ENGINE_SOURCE.txt; do
  [ -f "$BUNDLE/Contents/Resources/$f" ] || { echo "no Contents/Resources/$f in $BUNDLE: cannot tell how it was built" >&2; exit 2; }
done
ENGINE="$(tr -d '[:space:]' < "$BUNDLE/Contents/Resources/ENGINE.txt")"
EDITOR="$(tr -d '[:space:]' < "$BUNDLE/Contents/Resources/EDITOR.txt")"
KIND="$(sed -n 's/^kind: *//p' "$BUNDLE/Contents/Resources/ENGINE_SOURCE.txt" | head -n 1 | tr -d '[:space:]')"
[ "$ENGINE" = "$KIND" ] || { echo "ENGINE.txt ($ENGINE) and ENGINE_SOURCE.txt (kind: $KIND) disagree: the bundle was not built from this record" >&2; exit 2; }
if [ "$KIND" != "OPTIMISED" ] || [ "$EDITOR" != "FULL" ]; then
  [ "${RM_ROUTE_TEST:-0}" = "1" ] || { echo "the bundle was built with engine $KIND / editor $EDITOR (not OPTIMISED / FULL); set RM_ROUTE_TEST=1 only for a route test" >&2; exit 2; }
  echo "WARNING: engine $ENGINE ($KIND) / editor $EDITOR bundle (route test only, never for delivery)" >&2
fi
if [ "$EDITOR" = "FULL" ]; then
  n="$(find "$BUNDLE/Contents/Resources" -maxdepth 1 -name 'OFL-*.txt' | wc -l | tr -d ' ')"
  [ "$n" -gt 0 ] || { echo "a FULL editor embeds fonts, but Contents/Resources holds no licence text (SIL OFL)" >&2; exit 2; }
fi
case "$VERSION" in [0-9]*.[0-9]*.[0-9]*) ;; *) echo "version must look like 0.1.0, got: $VERSION" >&2; exit 2 ;; esac
mkbom="${BOMBIN:+$BOMBIN/}mkbom"; ls4mkbom="${BOMBIN:+$BOMBIN/}ls4mkbom"
command -v "$mkbom" >/dev/null 2>&1 || [ -x "$mkbom" ] || { echo "mkbom not found (bomutils)" >&2; exit 2; }
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
mkdir -p "$work/root" "$work/scripts"
cp -R "$BUNDLE" "$work/root/$BUNDLE_NAME"
find "$work/root" -type d -exec chmod 755 {} +
find "$work/root" -type f -exec chmod 644 {} +
chmod 755 "$work/root/$BUNDLE_NAME/Contents/MacOS/$NAME"
cp "$here/pkg/preinstall" "$work/scripts/preinstall"; cp "$here/pkg/postinstall" "$work/scripts/postinstall"
chmod 755 "$work/scripts/preinstall" "$work/scripts/postinstall"
"$ls4mkbom" -u 0 -g 0 "$work/root" > "$work/bom.txt"
"$mkbom" -i "$work/bom.txt" "$work/Bom"
mkdir -p "$(dirname "$OUT")"
python3 -I "$here/make_pkg_on_linux.py" "$work/root" "$work/scripts" "$work/Bom" \
    com.recordmixdie.rockmate.vst3.pkg "$VERSION" /Library/Audio/Plug-Ins/VST3/RECORDMIXDIE \
    "$BUNDLE_NAME" com.recordmixdie.rockmate "$OUT"
