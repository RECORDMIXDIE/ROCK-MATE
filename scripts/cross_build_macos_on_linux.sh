#!/bin/bash
# Cross-build "ROCK-MATE.vst3" (Universal: x86_64 + arm64, macOS 11.0+) on Linux.
#
#   scripts/cross_build_macos_on_linux.sh /path/to/MacOSX.sdk [output-dir]
#   RM_BUILD_ROOT=/abs/folder RM_JUCE_DIR=/abs/JUCE RM_JOBS=2 scripts/cross_build_macos_on_linux.sh /path/to/MacOSX.sdk
#
# The route JIVA 0.1.0 PREVIEW was built by (15 Dec 2026, macOS 13.3 SDK, Clang / LLD 18.1.3), renamed for ROCK-MATE:
# docs/RELEASE.md, "Cross-build route". scripts/release_cross_on_linux.sh runs this, the packager and the inspector in one.
#
# Needs Clang 18 with lld and the llvm binutils, CMake, Ninja, JUCE 8.0.8 (RM_JUCE_DIR, or vendor/JUCE here, or
# ../vendor/JUCE), and a macOS SDK that you supply. The SDK is never copied. Build trees go to RM_BUILD_ROOT (default:
# this repository, where build*/ is git-ignored): build-cross-x86_64, build-cross-arm64, and the Universal bundle in
# build-cross-universal (or the output-dir given).
#
# What this gives you: a structurally valid Universal bundle, sealed ad hoc by scripts/adhoc_seal_bundle_on_linux.py (in
# each slice a bundle-level signature that binds Info.plist and the resource seal, in place of the linker's; and
# Contents/_CodeSignature/CodeResources). It has no moduleinfo.json (JUCE writes that by running a Mac program), no
# Developer ID signature, and is not notarised. Nothing built here can be run here, so it is NOT evidence that the plugin
# installs, scans, opens or draws on a Mac.
#
# Every path below is quoted; keep it so.
set -euo pipefail
SDK="${1:-${RM_MACOS_SDK:-}}"
if [ -z "$SDK" ] || [ ! -f "$SDK/SDKSettings.json" ]; then
  echo "usage: $0 /path/to/MacOSX.sdk [output-dir]" >&2; exit 2
fi
SDK="$(cd "$SDK" && pwd)"
cd "$(dirname "$0")/.."
# Where the build trees go: RM_BUILD_ROOT (an absolute path; default: this repository, where build*/ is git-ignored).
BUILD_ROOT="${RM_BUILD_ROOT:-$PWD}"
case "$BUILD_ROOT" in /*) ;; *) echo "RM_BUILD_ROOT must be an absolute path" >&2; exit 2 ;; esac
OUT="${2:-$BUILD_ROOT/build-cross-universal}"
case "$OUT" in /*) ;; *) OUT="$BUILD_ROOT/$OUT" ;; esac
# JUCE 8.0.8: RM_JUCE_DIR, else vendor/JUCE here, else ../vendor/JUCE (as CMakeLists.txt looks for it).
JUCE_ARG=()
if [ -n "${RM_JUCE_DIR:-}" ]; then
  [ -f "$RM_JUCE_DIR/CMakeLists.txt" ] || { echo "no JUCE at RM_JUCE_DIR=$RM_JUCE_DIR" >&2; exit 2; }
  JUCE_ARG=("-DRM_JUCE_DIR=$RM_JUCE_DIR")
elif [ ! -f vendor/JUCE/CMakeLists.txt ] && [ ! -f ../vendor/JUCE/CMakeLists.txt ]; then
  echo "JUCE 8.0.8 not found: set RM_JUCE_DIR, or check it out into vendor/JUCE" >&2; exit 2
fi
[ -f engine/ENGINE_SOURCE.txt ] || { echo "engine/ENGINE_SOURCE.txt is missing" >&2; exit 2; }
LIPO="$(command -v llvm-lipo-18 || command -v llvm-lipo)"
JOBS="${RM_JOBS:-1}"
NAME="ROCK-MATE"
BUNDLE_NAME="$NAME.vst3"

# JUCE builds a small helper (juceaide) for the HOST during configuration. On a Linux machine without the Xrandr/
# Xinerama/Xcursor/Xrender development headers the helper needs these switches; they have no effect on the macOS code.
: "${RM_HOST_HELPER_FLAGS:=-DJUCE_USE_XRANDR=0 -DJUCE_USE_XINERAMA=0 -DJUCE_USE_XCURSOR=0 -DJUCE_USE_XRENDER=0}"

for arch in x86_64 arm64; do
  CXXFLAGS="$RM_HOST_HELPER_FLAGS" cmake -S . -B "$BUILD_ROOT/build-cross-$arch" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchain-macos-cross.cmake" \
    -DRM_MACOS_SDK="$SDK" -DRM_CROSS_ARCH="$arch" -DRM_BUILD_TESTS=OFF "${JUCE_ARG[@]}"
  cmake --build "$BUILD_ROOT/build-cross-$arch" --target RockMate_VST3 --parallel "$JOBS"
done

X86="$BUILD_ROOT/build-cross-x86_64/RockMate_artefacts/Release/VST3/$BUNDLE_NAME"
ARM="$BUILD_ROOT/build-cross-arm64/RockMate_artefacts/Release/VST3/$BUNDLE_NAME"
[ -f "$X86/Contents/MacOS/$NAME" ] || { echo "x86_64 slice missing: $X86/Contents/MacOS/$NAME" >&2; exit 1; }
[ -f "$ARM/Contents/MacOS/$NAME" ] || { echo "arm64 slice missing: $ARM/Contents/MacOS/$NAME" >&2; exit 1; }
DEST="$OUT/$BUNDLE_NAME"
rm -rf "$DEST"; mkdir -p "$OUT"
cp -R "$X86" "$OUT/"
"$LIPO" -create "$X86/Contents/MacOS/$NAME" "$ARM/Contents/MacOS/$NAME" -output "$DEST/Contents/MacOS/$NAME"
chmod 755 "$DEST/Contents/MacOS/$NAME"
echo "architectures: $("$LIPO" -archs "$DEST/Contents/MacOS/$NAME")"
# Resources: the bundle resources CMake staged (the same for both slices); copy any the bundle step did not place
mkdir -p "$DEST/Contents/Resources"
for f in "$BUILD_ROOT"/build-cross-x86_64/bundle_resources/Resources/*; do
  [ -f "$f" ] || continue
  [ -f "$DEST/Contents/Resources/$(basename "$f")" ] || cp "$f" "$DEST/Contents/Resources/"
done
cp engine/ENGINE_SOURCE.txt "$DEST/Contents/Resources/ENGINE_SOURCE.txt"
# The two slices must agree on everything but the binary
if ! diff -r -q -x "$NAME" -x _CodeSignature "$X86" "$ARM" >/dev/null; then
  echo "WARNING: the x86_64 and arm64 bundles differ outside the binary:" >&2
  diff -r -q -x "$NAME" -x _CodeSignature "$X86" "$ARM" >&2 || true
fi
echo "engine in bundle: $(cat "$DEST/Contents/Resources/ENGINE.txt") ($(sed -n 's/^kind: *//p' "$DEST/Contents/Resources/ENGINE_SOURCE.txt" | head -n 1)), editor: $(cat "$DEST/Contents/Resources/EDITOR.txt")"
# moduleinfo.json: not written (JUCE writes it by running a Mac program). RM_WITH_MODULEINFO=<file> copies one in.
if [ -n "${RM_WITH_MODULEINFO:-}" ]; then
  cp "$RM_WITH_MODULEINFO" "$DEST/Contents/Resources/moduleinfo.json"; echo "moduleinfo.json copied from $RM_WITH_MODULEINFO"
fi
# Seal the bundle: a bundle-level ad hoc signature in each slice and Contents/_CodeSignature/CodeResources, so that it
# arrives on the Mac complete and the installer has nothing to sign there (scripts/adhoc_seal_bundle_on_linux.py).
python3 -I scripts/adhoc_seal_bundle_on_linux.py "$DEST"
echo "Wrote $DEST (cross-built and sealed ad hoc; not run on any Mac)"
