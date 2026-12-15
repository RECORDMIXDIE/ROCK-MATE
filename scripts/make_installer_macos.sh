#!/usr/bin/env bash
# Builds the macOS installer package for ROCK-MATE from a built VST3 bundle (native route, on a Mac; RECORDMIXDIE).
#
#   scripts/make_installer_macos.sh "<path/to/ROCK-MATE.vst3>" "<output.pkg>" <version> ["<engine/ENGINE_SOURCE.txt>"]
#
# The package installs "ROCK-MATE.vst3" into /Library/Audio/Plug-Ins/VST3/RECORDMIXDIE (master BR03) and is not
# relocatable: Installer always writes there, even if another copy of the bundle exists elsewhere on the machine. Its
# preinstall (scripts/pkg/preinstall) normalises the vendor folder's spelling, removes a copy already at that path (an
# older version is replaced cleanly) and stray copies in misspelled vendor folders; its
# postinstall (scripts/pkg/postinstall) seals the INSTALLED bundle ad hoc, verifies it, and writes the result to the
# install log.
#
# Which engine: the fourth argument (default: engine/ENGINE_SOURCE.txt of this repository, written by
# scripts/assemble_from_workspace.sh) is copied into the bundle as Contents/Resources/ENGINE_SOURCE.txt before signing, so
# every installed copy says which engine it carries.
#
# Refused unless RM_ROUTE_TEST=1 (route tests only, never for delivery): a bundle whose engine is not the OPTIMISED one
# (ENGINE_SOURCE.txt "kind: STUB" = the shell owner's stub with trivial blips; "kind: REFERENCE" = the algo engineer's
# reference engine), or whose editor is not the full panel (Contents/Resources/EDITOR.txt = FULL).
#
# SIGNING STATUS (master BR05): the bundle is signed ad hoc ("-"), which is what Apple silicon requires to load any code
# at all. There is no Developer ID signature and no notarisation; the package itself is unsigned. Gatekeeper will
# therefore warn on first open (right-click the package and choose Open).
#
# Every path is quoted (the product name holds a hyphen; earlier products held an apostrophe and a space).
set -euo pipefail

if [ $# -lt 3 ] || [ $# -gt 4 ]; then
    echo "usage: $0 \"<path/to/ROCK-MATE.vst3>\" \"<output.pkg>\" <version> [\"<ENGINE_SOURCE.txt>\"]" >&2
    exit 2
fi

BUNDLE="$1"
OUT="$2"
VERSION="$3"
HERE="$(cd "$(dirname "$0")" && pwd)"
ENGINE_SOURCE="${4:-$HERE/../engine/ENGINE_SOURCE.txt}"

NAME="ROCK-MATE"
BUNDLE_NAME="$NAME.vst3"
BUNDLE_ID="com.recordmixdie.rockmate"
PKG_IDENTIFIER="com.recordmixdie.rockmate.vst3.pkg"
INSTALL_LOCATION="/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE"

fail() { echo "make_installer: $*" >&2; exit 1; }

[ "$(uname -s)" = "Darwin" ] || fail "this script runs on macOS only (ditto, codesign, pkgbuild)"
[ -d "$BUNDLE" ] || fail "bundle not found: $BUNDLE"
[ "$(basename "$BUNDLE")" = "$BUNDLE_NAME" ] || fail "expected a bundle named $BUNDLE_NAME, got $(basename "$BUNDLE")"
[ -f "$BUNDLE/Contents/Info.plist" ] || fail "no Contents/Info.plist in $BUNDLE"
[ -f "$BUNDLE/Contents/PkgInfo" ] || fail "no Contents/PkgInfo in $BUNDLE"
[ -f "$BUNDLE/Contents/MacOS/$NAME" ] || fail "no Contents/MacOS/$NAME in $BUNDLE"
[ -f "$BUNDLE/Contents/Resources/ENGINE.txt" ] || fail "no Contents/Resources/ENGINE.txt: cannot tell which engine it was built against"
[ -f "$BUNDLE/Contents/Resources/EDITOR.txt" ] || fail "no Contents/Resources/EDITOR.txt: cannot tell which editor it was built with"
[ -f "$ENGINE_SOURCE" ] || fail "no engine source record at $ENGINE_SOURCE (scripts/assemble_from_workspace.sh writes engine/ENGINE_SOURCE.txt)"
ENGINE="$(tr -d '[:space:]' < "$BUNDLE/Contents/Resources/ENGINE.txt")"
EDITOR="$(tr -d '[:space:]' < "$BUNDLE/Contents/Resources/EDITOR.txt")"
KIND="$(sed -n 's/^kind: *//p' "$ENGINE_SOURCE" | head -n 1 | tr -d '[:space:]')"
case "$KIND" in STUB|REFERENCE|OPTIMISED) ;; *) fail "engine source record has no 'kind: STUB|REFERENCE|OPTIMISED' line: $ENGINE_SOURCE" ;; esac
[ "$ENGINE" = "$KIND" ] || fail "the bundle was built against engine $ENGINE but the record says $KIND"
if [ "$EDITOR" != "FULL" ] || [ "$KIND" != "OPTIMISED" ]; then
    [ "${RM_ROUTE_TEST:-0}" = "1" ] || fail "the bundle carries engine $KIND / editor $EDITOR (not OPTIMISED / FULL); set RM_ROUTE_TEST=1 only for a route test"
    echo "make_installer: WARNING: engine $KIND / editor $EDITOR bundle: ROUTE TEST ONLY, NOT FOR THE USER" >&2
fi
if [ "$EDITOR" = "FULL" ]; then
    n="$(find "$BUNDLE/Contents/Resources" -maxdepth 1 -name 'OFL-*.txt' | wc -l | tr -d ' ')"
    [ "$n" -gt 0 ] || fail "a FULL editor embeds fonts, but Contents/Resources holds no licence text (SIL OFL)"
fi
case "$VERSION" in
    [0-9]*.[0-9]*.[0-9]*) ;;
    *) fail "version must look like 0.1.0, got: $VERSION" ;;
esac

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
ROOT="$WORK/root"
SCRIPTS="$WORK/scripts"
mkdir -p "$ROOT" "$SCRIPTS"

echo "== stage"
ditto "$BUNDLE" "$ROOT/$BUNDLE_NAME"
cp "$ENGINE_SOURCE" "$ROOT/$BUNDLE_NAME/Contents/Resources/ENGINE_SOURCE.txt"
xattr -cr "$ROOT/$BUNDLE_NAME"
find "$ROOT" -type d -exec chmod 755 {} +
find "$ROOT" -type f -exec chmod 644 {} +
chmod 755 "$ROOT/$BUNDLE_NAME/Contents/MacOS/$NAME"
cp "$HERE/pkg/preinstall" "$SCRIPTS/preinstall"
cp "$HERE/pkg/postinstall" "$SCRIPTS/postinstall"
chmod 755 "$SCRIPTS/preinstall" "$SCRIPTS/postinstall"

echo "== version $VERSION"
PLIST="$ROOT/$BUNDLE_NAME/Contents/Info.plist"
set_plist() {
    /usr/libexec/PlistBuddy -c "Set :$1 $2" "$PLIST" 2>/dev/null || /usr/libexec/PlistBuddy -c "Add :$1 string $2" "$PLIST"
}
set_plist CFBundleVersion "$VERSION"
set_plist CFBundleShortVersionString "$VERSION"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$PLIST")" = "$NAME" ] || fail "CFBundleExecutable is not $NAME"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$PLIST")" = "$BUNDLE_ID" ] || fail "CFBundleIdentifier is not $BUNDLE_ID"

echo "== ad hoc signature (no Developer ID, no notarisation)"
codesign --force --deep --sign - "$ROOT/$BUNDLE_NAME"
codesign --verify --deep --strict --verbose=2 "$ROOT/$BUNDLE_NAME"

echo "== component plist"
COMPONENT_PLIST="$WORK/component.plist"
cat > "$COMPONENT_PLIST" <<PLIST_END
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
    <dict>
        <key>BundleHasStrictIdentifier</key>
        <true/>
        <key>BundleIsRelocatable</key>
        <false/>
        <key>BundleIsVersionChecked</key>
        <false/>
        <key>BundleOverwriteAction</key>
        <string>upgrade</string>
        <key>RootRelativeBundlePath</key>
        <string>$BUNDLE_NAME</string>
    </dict>
</array>
</plist>
PLIST_END
plutil -lint "$COMPONENT_PLIST"

echo "== pkgbuild"
mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"
pkgbuild \
    --root "$ROOT" \
    --component-plist "$COMPONENT_PLIST" \
    --scripts "$SCRIPTS" \
    --identifier "$PKG_IDENTIFIER" \
    --version "$VERSION" \
    --install-location "$INSTALL_LOCATION" \
    --ownership recommended \
    "$OUT"

echo "== check the package"
EXPANDED="$WORK/expanded"
pkgutil --expand "$OUT" "$EXPANDED"
INFO="$EXPANDED/PackageInfo"
[ -f "$INFO" ] || fail "expanded package has no PackageInfo"
cat "$INFO"
# A relocatable bundle is listed inside a <relocate> element.
if grep -q "<relocate" "$INFO" && sed -n '/<relocate/,/<\/relocate>/p' "$INFO" | grep -q "<bundle"; then
    fail "the package is relocatable; it must not be"
fi
grep -q "install-location=\"$INSTALL_LOCATION\"" "$INFO" || fail "install location is not $INSTALL_LOCATION"
grep -q "identifier=\"$PKG_IDENTIFIER\"" "$INFO" || fail "package identifier is not $PKG_IDENTIFIER"
grep -q "preinstall" "$INFO" || fail "the preinstall script is not declared"
grep -q "postinstall" "$INFO" || fail "the postinstall script is not declared"
pkgutil --payload-files "$OUT" | grep -qxF "./$BUNDLE_NAME/Contents/MacOS/$NAME" || fail "payload does not contain $BUNDLE_NAME/Contents/MacOS/$NAME"
pkgutil --payload-files "$OUT" | grep -qxF "./$BUNDLE_NAME/Contents/_CodeSignature/CodeResources" || fail "payload has no resource seal (_CodeSignature/CodeResources)"

echo "== done: $OUT"
ls -l "$OUT"
